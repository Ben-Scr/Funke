#include <Funke/Scripting.hpp>

#include <doctest/doctest.h>
#include "Core/Application.hpp"
#include "Project/FunkeProject.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scripting/ScriptDiscovery.hpp"
#include "Scripting/NativeScriptFieldProperties.hpp"
#include "Scripting/NativeScriptHost.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptEditorGui.hpp"
#include "Serialization/Path.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <type_traits>

namespace Game {
    struct Input {};
    static_assert(!std::is_same_v<Input, Funke::Input>);
}

static_assert(sizeof(Funke::ButtonComponent) > 0);
static_assert(sizeof(Funke::AudioSourceComponent) > 0);
static_assert(sizeof(Funke::Rigidbody2DComponent) > 0);
static_assert(sizeof(Funke::Rigidbody3DComponent) > 0);

TEST_CASE("Native scripting convenience template preserves lifecycle and registration") {
    const auto source = Funke::EditorScriptDiscovery::BuildNativeScriptSource("Player");
    CHECK(source.starts_with("#include <Funke/Scripting.hpp>\n\nusing namespace Funke;"));
    CHECK(source.find("public NativeScript") != std::string::npos);
    for (const auto* method : {"OnAwake", "OnEnable", "Start", "Update", "FixedUpdate", "OnDisable", "OnDestroy"})
        CHECK(source.find(std::string("void ") + method + "() override") != std::string::npos);
    CHECK(source.find("REGISTER_SCRIPT(Player)") != std::string::npos);
}

// The integration driver supplies an isolated directory and the built SDK library.
TEST_CASE("Native scripting convenience emits real project fixtures" * doctest::skip(std::getenv("FUNKE_NATIVE_TEST_PROJECT") == nullptr)) {
    using namespace Funke;
    const auto root = Path::FromUtf8(std::getenv("FUNKE_NATIVE_TEST_PROJECT"));
    FunkeProject project;
    project.Name = "Convenience";
    project.RootDirectory = Path::ToUtf8(root);
    project.AssetsDirectory = Path::ToUtf8(root / "Assets");
    project.NativeScriptsDir = Path::ToUtf8(root / "NativeScripts");
    project.NativeSourceDir = Path::ToUtf8(root / "NativeScripts/Source");
    std::filesystem::create_directories(root / "Assets");
    project.EnsureNativeScriptProjectFiles();
    std::ofstream(root / "Assets/Generated.cpp") << EditorScriptDiscovery::BuildNativeScriptSource("Generated")
        << EditorScriptDiscovery::BuildNativeScriptSource("ProbeWindow", EditorScriptDiscovery::NativeTemplate::EditorWindow);
    std::ofstream(root / "Assets/Gameplay.cpp") << R"cpp(#include <Funke/Scripting.hpp>
#include <memory>
#include <stdexcept>

using namespace Funke;

namespace Convenience {
    struct Value { std::unique_ptr<int> Number; };
    struct Tag {};
    class Health : public NativeScript {
    public:
        int Starts = 0;
        void Start() override { ++Starts; }
    };
}
REGISTER_SCRIPT(Convenience::Health)

class Gameplay : public NativeScript {
public:
    int Updates = 0;
    int Checks = 0;
    void Check(bool condition) {
        if (!condition) throw std::runtime_error("Native convenience check " + std::to_string(Checks));
        ++Checks;
    }
    void Start() override {
        Print("Convenience script started");
        Check(GetEntity().GetScene() == GetScene());
        Check(GetEntity().GetHandle() == GetEntityHandle());
        Check(TryGetComponent<Convenience::Value>() == nullptr);
        auto& value = GetOrAddComponent<Convenience::Value>(std::make_unique<int>(17));
        auto unused = std::make_unique<int>(99);
        Check(&GetOrAddComponent<Convenience::Value>(std::move(unused)) == &value);
        Check(unused != nullptr && *value.Number == 17);
        Check(TryGetComponent<Convenience::Value>() == &value);
        Convenience::Value* out = nullptr;
        Check(TryGetComponent(out) && out == &value);
        const Gameplay& readOnly = *this;
        Check(readOnly.TryGetComponent<Convenience::Value>() == &value);
        const Convenience::Value* constOut = nullptr;
        Check(readOnly.TryGetComponent(constOut) && constOut == &value);
        GetOrAddComponent<Convenience::Tag>();
        GetOrAddComponent<Convenience::Tag>();
        Check(HasComponent<Convenience::Tag>());
        RemoveComponent<Convenience::Tag>();
        RemoveComponent<Convenience::Value>();
        Check(!TryGetComponent(out) && out == nullptr);
        Check(!readOnly.TryGetComponent(constOut) && constOut == nullptr);

        auto* health = AddComponent<Convenience::Health>();
        Check(health != nullptr && health->Starts == 1);
        Check(HasComponent<Convenience::Health>());
        Check(GetComponent<Convenience::Health>() == health);
        Check(GetOrAddComponent<Convenience::Health>() == health && health->Starts == 1);
        Check(TryGetComponent<Convenience::Health>() == health);
        Check(readOnly.GetComponent<Convenience::Health>() == health);
        Check(readOnly.TryGetComponent<Convenience::Health>() == health);
        Convenience::Health* scriptOut = nullptr;
        const Convenience::Health* constScriptOut = nullptr;
        Check(TryGetComponent(scriptOut) && scriptOut == health);
        Check(readOnly.TryGetComponent(constScriptOut) && constScriptOut == health);
        Check(GetEntity().GetComponent<Convenience::Health>() == health);
        Check(GetEntity().TryGetComponent<Convenience::Health>() == health);
        Check(std::as_const(GetScene()->GetRegistry()).storage<Convenience::Health>() == nullptr);
        RemoveComponent<Convenience::Health>();
        Check(!HasComponent<Convenience::Health>());
        Check(!TryGetComponent(scriptOut) && scriptOut == nullptr);
        Check(!readOnly.TryGetComponent(constScriptOut) && constScriptOut == nullptr);
        health = GetOrAddComponent<Convenience::Health>();
        Check(health != nullptr && health->Starts == 1);
        Check(GetEntity().GetOrAddComponent<Convenience::Health>() == health);
        GetEntity().RemoveComponent<Convenience::Health>();
        health = GetEntity().GetOrAddComponent<Convenience::Health>();
        Check(health != nullptr && health->Starts == 1);
        Check(std::as_const(readOnly).GetEntity().GetHandle() == GetEntityHandle());
        RemoveComponent<Convenience::Health>();
    }
    void Update() override {
        ++Updates;
        if (Input::GetKeyDown(KeyCode::Space)) Print("Jump");
        auto* activeScene = SceneManager::GetActiveScene();
        (void)activeScene;
        if (GetScene() && HasComponent<Transform2DComponent>())
            GetComponent<Transform2DComponent>().SetPosition({float(Updates), 2.0f});
    }
    FNK_NATIVE_FIELDS(NativeFields::Make<&Gameplay::Updates>("Updates"), NativeFields::Make<&Gameplay::Checks>("Checks"))
};
REGISTER_SCRIPT(Gameplay)

struct Tuning { float Gain = 2.5f; int Index = 4; };
struct Slot { int Rank = 3; std::string Label = "default"; };
class AutomaticProbe final : public NativeScript {
    int Private = 9;
    int Hidden = 7;
public:
    static inline int Shared = 8;
    int Internal = 8;
    Entity Owner = Entity::Null;
    ComponentRef<Gameplay> Actor;
    ComponentRef<Transform2DComponent> Location;
    std::string Target;
    FNK_NATIVE_OVERRIDES(
        NativeFields::Hide("Internal"),
        FNK_NATIVE_FIELD(AutomaticProbe, Hidden).WithHeader("Settings").WithSpace(6).EnabledIf("Ready"),
        NativeFields::Component<&AutomaticProbe::Target>("Target", "cpp:Gameplay"))
    float Speed = 12.0f;
    Tuning Config;
    std::vector<int> Scores = {5, 6};
    std::vector<Slot> Slots = {{4, "test"}};
    std::vector<std::vector<int>> Levels = {{1, 2}, {}};
    std::map<std::string, float> Weights = {{"test", 0.25f}};
    int Stage = 0;
    bool Ready = false;
    Coroutine Sequence() {
        Stage = 1;
        co_await WaitForNextFrame{};
        Stage = 2;
        co_await WaitForFrames{2};
        Stage = 3;
        co_await WaitForFixedUpdate{};
        Stage = 4;
        co_await WaitForSeconds{0.5f};
        Stage = 5;
        co_await WaitUntil{[this] { return Ready; }};
        Stage = 6;
    }
    Coroutine Cancelled() {
        co_await WaitForNextFrame{};
        Stage = 100;
    }
    void Start() override {
        StopCoroutine(RunCoroutine(Cancelled()));
        RunCoroutine(Sequence());
    }
};
REGISTER_SCRIPT(AutomaticProbe)

class Events : public NativeScript {
public:
    int Count = 0;
    void OnAwake() override { Count *= 2; }
    void OnEnable() override { ++Count; }
    void Start() override { Count += 10; }
    void Update() override { Count += 100; }
    void FixedUpdate() override { Count += 1000; }
    void OnDisable() override { Count -= 1; }
    void OnCollisionEnter2D(const ScriptHostContact& c) override { Count += int(c.Other); }
    void OnTriggerStay3D(const ScriptHostContact& c) override { Count += int(c.NormalZ); }
    void OnApplicationFocus(bool focused) override { if (focused) Count += 20; }
    FNK_NATIVE_FIELDS(FNK_NATIVE_FIELD(Events, Count))
};
REGISTER_SCRIPT(Events)
class Zone : public Events {};
REGISTER_SCENE_SYSTEM(Zone)
class Global : public Events {};
REGISTER_GLOBAL_SYSTEM(Global)
class Score : public NativeScript {
public:
    int Points = 5;
    FNK_NATIVE_FIELDS(FNK_NATIVE_FIELD(Score, Points))
};
REGISTER_DATA_ASSET(Score)
)cpp";
    std::ofstream(root / "Assets/Legacy.cpp") << R"cpp(#include <Scripting/NativeScript.hpp>
#include <Core/Input.hpp>
namespace Game {
    struct Input {};
    class Legacy : public Funke::NativeScript {
        void Update() override { (void)Funke::Input::GetKeyDown(Funke::KeyCode::Space); }
    };
}
REGISTER_SCRIPT(Game::Legacy)
)cpp";
    const auto module = root / "NativeScripts/FunkeNativeScripts.cmake";
    const auto moduleTime = std::filesystem::last_write_time(module);
    const auto sourceTime = std::filesystem::last_write_time(root / "Assets/Generated.cpp");
    std::ofstream(root / "NativeScripts/CMakeLists.txt", std::ios::app | std::ios::binary)
        << "\ntarget_compile_definitions(${PROJECT_NAME} PRIVATE USER_SETTING=1)\n";
    const auto customTime = std::filesystem::last_write_time(root / "NativeScripts/CMakeLists.txt");
    project.EnsureNativeScriptProjectFiles();
    CHECK(std::filesystem::last_write_time(module) == moduleTime);
    CHECK(std::filesystem::last_write_time(root / "NativeScripts/CMakeLists.txt") == customTime);
    CHECK(std::filesystem::last_write_time(root / "Assets/Generated.cpp") == sourceTime);
}

TEST_CASE("Native scripting convenience loads multiple scripts and reloads lifecycle" * doctest::skip(std::getenv("FUNKE_NATIVE_TEST_DLL") == nullptr)) {
    using namespace Funke;
    Application application;
    RegisterBuiltInComponents(SceneManager::GetComponentRegistry());
    auto& host = ScriptSystem::GetNativeHost();
    REQUIRE(host.LoadDLL(std::getenv("FUNKE_NATIVE_TEST_DLL")));
    struct Unload { NativeScriptHost& Host; ~Unload() { Host.UnloadDLL(); } } unload{host};
    for (const auto* name : {"Generated", "Gameplay", "Game::Legacy"}) CHECK(host.HasClass(name));
    CHECK_FALSE(host.HasClass("Unregistered"));
    {
        const auto fields = BuildNativeScriptFieldProperties("AutomaticProbe");
        const auto field = [&](const std::string& name) -> const PropertyDescriptor* {
            for (const auto& descriptor : fields) if (descriptor.Name == name) return &descriptor;
            return nullptr;
        };
        REQUIRE(field("Config.Gain"));
        CHECK(field("Config.Gain")->Type == PropertyType::Float);
        CHECK_FALSE(field("Private"));
        CHECK_FALSE(field("Internal"));
        REQUIRE(field("Hidden"));
        CHECK(field("Hidden")->Metadata.HeaderContent == "Settings");
        CHECK(field("Hidden")->Metadata.SpaceHeight == 6);
        CHECK(static_cast<bool>(field("Hidden")->Metadata.EnabledIfFn));
        REQUIRE(field("Owner"));
        CHECK(field("Owner")->Type == PropertyType::EntityRef);
        REQUIRE(field("Actor"));
        CHECK(field("Actor")->Metadata.ComponentTypeName == "cpp:Gameplay");
        REQUIRE(field("Location"));
        CHECK_FALSE(field("Location")->Metadata.ComponentTypeName.empty());
        REQUIRE(field("Target"));
        CHECK(field("Target")->Metadata.ComponentTypeName == "cpp:Gameplay");
        CHECK_FALSE(field("Shared"));
        CHECK_FALSE(field("Start"));
        REQUIRE(field("Scores"));
        CHECK(field("Scores")->Metadata.ListItemType == PropertyType::Int32);
        REQUIRE(field("Slots"));
        CHECK(field("Slots")->Metadata.ListItemFields.size() == 2);
        REQUIRE(field("Levels"));
        CHECK(field("Levels")->Type == PropertyType::NestedList);
        REQUIRE(field("Weights"));
        CHECK(field("Weights")->Type == PropertyType::Dictionary);
        auto* probe = host.CreateInstance("AutomaticProbe", entt::null, nullptr);
        REQUIRE(probe);
        auto read = [&](const char* name) {
            std::string value;
            CHECK(host.GetFieldValue(probe, name, value));
            return value;
        };
        CHECK(read("Config.Gain") == "2.5");
        CHECK(host.SetFieldValue(probe, "Config.Gain", "7.5"));
        CHECK(read("Config.Gain") == "7.5");
        CHECK(read("Scores") == "\n5\n6");
        CHECK(host.SetFieldValue(probe, "Scores", "\n4\n5\n6"));
        CHECK_FALSE(host.SetFieldValue(probe, "Scores", "\n5\nbad"));
        CHECK(read("Scores") == "\n4\n5\n6");
        for (auto name : {"Slots", "Weights", "Levels"}) {
            const auto before = read(name);
            CHECK_FALSE(before.empty());
            CHECK(host.SetFieldValue(probe, name, before));
            CHECK(read(name) == before);
        }
        CHECK_FALSE(host.SetFieldValue(probe, "Weights", "[]"));
        probe->Start();
        CHECK(read("Stage") == "1");
        ScriptEngine::PumpCoroutinesFixedUpdate();
        CHECK(read("Stage") == "1");
        ScriptEngine::PumpCoroutinesUpdate(0.1f);
        CHECK(read("Stage") == "2");
        ScriptEngine::PumpCoroutinesUpdate(0.1f);
        CHECK(read("Stage") == "2");
        ScriptEngine::PumpCoroutinesUpdate(0.1f);
        CHECK(read("Stage") == "3");
        ScriptEngine::PumpCoroutinesFixedUpdate();
        CHECK(read("Stage") == "4");
        ScriptEngine::PumpCoroutinesUpdate(0.25f);
        CHECK(read("Stage") == "4");
        ScriptEngine::PumpCoroutinesUpdate(0.25f);
        CHECK(read("Stage") == "5");
        ScriptEngine::PumpCoroutinesUpdate(1.0f);
        CHECK(read("Stage") == "5");
        REQUIRE(host.SetFieldValue(probe, "Ready", "true"));
        ScriptEngine::PumpCoroutinesUpdate(0.1f);
        CHECK(read("Stage") == "6");
        probe->Start();
        host.DestroyInstance(probe);
        ScriptEngine::PumpCoroutinesUpdate(1.0f);
    }
    {
        auto scene = Scene::CreateDetachedScene("NativeEvents");
        auto entity = scene->CreateEntity("Probe");
        auto& scripts = entity.AddComponent<ScriptComponent>();
        scripts.AddScript("Events", ScriptType::Native);
        scripts.PendingFieldValues["Events.Count"] = "2";
        ScriptSystem system;
        system.Update(*scene);
        system.FixedUpdate(*scene);
        auto& instance = scripts.Scripts.front();
        REQUIRE(instance.HasNativeInstance());
        std::string count;
        REQUIRE(host.GetFieldValue(instance.GetNativePtr(), "Count", count));
        CHECK(count == "1115");
        ScriptSystem::SetScriptsEnabled(entity, false);
        REQUIRE(host.GetFieldValue(instance.GetNativePtr(), "Count", count));
        CHECK(count == "1114");
        ScriptSystem::SetScriptsEnabled(entity, true);
        ScriptEngine::SetScene(scene.get());
        ScriptHostContact contact;
        contact.Other = 7;
        contact.NormalZ = 3;
        ScriptHosts::Dispatch(instance, entity.GetHandle(), ScriptHostEvent::CollisionEnter2D, contact);
        ScriptHosts::Dispatch(instance, entity.GetHandle(), ScriptHostEvent::TriggerStay3D, contact);
        ScriptHosts::Dispatch(instance, entity.GetHandle(), ScriptHostEvent::FocusGained);
        ScriptEngine::SetScene(nullptr);
        REQUIRE(host.GetFieldValue(instance.GetNativePtr(), "Count", count));
        CHECK(count == "1145");
        CHECK(ScriptSystem::RemoveScript(entity, 0));
        for (const bool global : {false, true}) {
            const auto handle = ScriptHosts::CreateSystem(global ? "cpp:global:Global" : "cpp:scene:Zone", global ? nullptr : scene.get(), global);
            REQUIRE(handle != 0);
            ScriptHosts::SetSystemField(handle, "Count", "9");
            ScriptHosts::InvokeSystem(handle, ScriptHostEvent::Enable);
            ScriptHosts::InvokeSystem(handle, ScriptHostEvent::Start);
            CHECK(std::string(ScriptHosts::SystemFields(handle)).find("\"20\"") != std::string::npos);
            ScriptHosts::ReleaseSystem(handle);
        }
        CHECK(ScriptHosts::AppendDataAssetTypes("[]").find("cpp:data:Score") != std::string::npos);
        REQUIRE(ScriptHosts::CreateDataAsset("cpp:data:Score", 88));
        ScriptHosts::SetDataAssetField(88, "Points", "73");
        CHECK(ScriptHosts::GetDataAssetFields(88).find("\"73\"") != std::string::npos);
        REQUIRE(host.Reload());
        CHECK(ScriptHosts::GetDataAssetFields(88).find("\"73\"") != std::string::npos);
        CHECK(ScriptHosts::AppendEditorWindowTypes("[]").find("cpp:window:ProbeWindow") != std::string::npos);
        const auto* previous = ScriptEditorGui::GetBackend();
        static std::string text;
        EditorGuiBackend gui{};
        gui.Text = [](const char* label, int) { text = label; };
        ScriptEditorGui::SetBackend(&gui);
        CHECK(ScriptHosts::DrawEditorWindow("cpp:window:ProbeWindow") == 1);
        ScriptEditorGui::SetBackend(previous);
        CHECK(text == "ProbeWindow");
        ScriptHosts::CloseEditorWindow("cpp:window:ProbeWindow");
        ScriptHosts::DestroyDataAsset(88);
        CHECK_FALSE(ScriptHosts::HasDataAsset(88));
    }
    for (int reload = 0; reload < 2; ++reload) {
        auto scene = Scene::CreateDetachedScene("Convenience");
        auto entity = scene->CreateEntity("Player");
        if (!entity.HasComponent<Transform2DComponent>()) entity.AddComponent<Transform2DComponent>();
        auto* script = host.CreateInstance("Gameplay", entity.GetHandle(), scene.get());
        REQUIRE(script);
        script->Start();
        std::string checks;
        REQUIRE(host.GetFieldValue(script, "Checks", checks));
        CHECK(checks == "31");
        CHECK(host.SetFieldValue(script, "Updates", "40"));
        script->Update();
        std::string value;
        CHECK(host.GetFieldValue(script, "Updates", value));
        CHECK(value == "41");
        CHECK(entity.GetComponent<Transform2DComponent>().LocalPosition.x == 41.0f);
        host.DestroyInstance(script);
        // Custom component storage owns vtables from the script DLL, even after removing its last component.
        scene.reset();
        REQUIRE(host.Reload());
    }
}

TEST_CASE("Native Print and logging macros report the user call site") {
    static std::string file, message;
    static int line;
    Funke::NativeEngineAPI api{};
    api.LogInfo = [](const char* text, const char* path, int number) { message = text; file = path; line = number; };
    auto* previous = Funke::g_EngineAPI;
    Funke::g_EngineAPI = &api;
    Funke::NativeScript script;
    const int first = __LINE__ + 1;
    script.Print("value ", 42);
    CHECK(line == first);
    CHECK(file == __FILE__);
    CHECK(message == "value 42");
    const int second = __LINE__ + 1;
    FNK_NATIVE_LOG_INFO("same message");
    CHECK(line == second);
    script.Print();
    CHECK(message.empty());
    Funke::g_EngineAPI = previous;
}
