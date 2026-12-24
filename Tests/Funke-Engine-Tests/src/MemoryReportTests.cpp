#include <doctest/doctest.h>
#include "Diagnostics/MemoryReport.hpp"

#include "Components/General/Transform3DComponent.hpp"
#include "Core/Application.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"

#include <chrono>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace Funke;
using namespace Funke::Diagnostics;

namespace {
    const MemoryDomainInfo& Domain(const MemoryReport& report, MemoryDomain domain) { return report[static_cast<size_t>(domain)]; }

    // Loads and unloads the same scene. The heap may keep what the first cycles build up, but not grow with every cycle.
    class SceneCycleApplication final : public Application {
    public:
        MemoryDomainInfo Warm, End;
        MemoryReport Running;
        ApplicationConfig GetConfiguration() const override {
            auto config = ApplicationConfig::Headless();
            config.EnableAudio = config.EnableScripting = config.EnablePhysics2D = config.EnablePackageHost = false;
            config.JobSystemWorkerCount = 1;
            return config;
        }
        void ConfigureScenes() override {
            SceneManager::RegisterScene("Memory base").WithoutDefaultCamera2D().SetAsStartupScene();
            SceneManager::RegisterScene("Memory cycle").WithoutDefaultCamera2D().OnLoad([](Scene& scene) {
                for (int i = 0; i < 2000; ++i) scene.CreateEntity("Entity " + std::to_string(i));
            });
        }
        void Start() override {}
        void Update() override {
            if (m_Loaded) {
                SceneManager::UnloadScene("Memory cycle");
                ++m_Cycles;
                if (m_Cycles == 10) Warm = QueryNativeHeap();
                if (m_Cycles == 50) {
                    End = QueryNativeHeap();
                    Running = CaptureMemoryReport();
                    Quit();
                }
            }
            else SceneManager::LoadSceneAdditive("Memory cycle");
            m_Loaded = !m_Loaded;
        }
    private:
        int m_Cycles = 0;
        bool m_Loaded = false;
    };
}

TEST_CASE("Memory report names every domain and gives a reason for each unknown one") {
    const MemoryReport report = CaptureMemoryReport();
    for (const MemoryDomainInfo& domain : report) {
        CAPTURE(domain.Name);
        CHECK(std::strlen(domain.Name) > 0);
        CHECK(std::strlen(domain.Note) > 0);
        CHECK((std::strlen(domain.Source) > 0) == domain.Known);
        if (!domain.Known) CHECK(domain.UsedBytes + domain.ReservedBytes == 0);
    }
#if defined(FNK_TRACK_MEMORY) && defined(FNK_DEBUG) && defined(FNK_PLATFORM_WINDOWS)
    CHECK(Domain(report, MemoryDomain::TrackedNew).Known);
#endif
    MemoryReport empty{};
    empty[0].Name = "Gpu";
    empty[0].Note = "no graphics device";
    CHECK(FormatMemoryReport(empty).starts_with("Gpu: unknown (no graphics device)"));
}

TEST_CASE("The native heap figure follows an allocation and its release") {
    const MemoryDomainInfo before = QueryNativeHeap();
    if (!before.Known) { // a sanitizer owns malloc
        MESSAGE("native heap unknown: ", before.Note);
        return;
    }
    constexpr size_t k_Blocks = 4096, k_Size = 4096;
    std::vector<std::unique_ptr<char[]>> blocks(k_Blocks);
    for (auto& block : blocks) block = std::make_unique<char[]>(k_Size);
    const MemoryDomainInfo during = QueryNativeHeap();
    for (auto& block : blocks) block.reset();
    const auto start = std::chrono::steady_clock::now();
    const MemoryDomainInfo after = QueryNativeHeap();
    const double milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    MESSAGE("before ", before.UsedBytes, ", during ", during.UsedBytes, ", after ", after.UsedBytes, " bytes; one reading ", milliseconds, " ms");
    CHECK(during.UsedBytes >= before.UsedBytes + k_Blocks * k_Size);
    CHECK(after.UsedBytes < before.UsedBytes + 256 * 1024);
}

TEST_CASE("Repeated scene changes do not grow the native heap") {
    SceneCycleApplication application;
    application.Run();
    CHECK(Domain(application.Running, MemoryDomain::Arenas).Known);
    CHECK_FALSE(Domain(application.Running, MemoryDomain::ManagedHeap).Known);
    if (!application.Warm.Known) return;
    MESSAGE("after 10 cycles ", application.Warm.UsedBytes, ", after 50 cycles ", application.End.UsedBytes, " bytes");
    MESSAGE(FormatMemoryReport(application.Running));
    CHECK(application.End.UsedBytes < application.Warm.UsedBytes + 512 * 1024);
}
