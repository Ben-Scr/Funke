#include <doctest/doctest.h>
#include "GpuTestEvidence.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Core/Application.hpp"
#include "Core/UUID.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Graphics/CustomShader.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Scene/Entity.hpp"
#include "Scene/EntityPicker3D.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <thread>

using namespace Funke;

namespace {
	bool HasWarning(const ShaderParseResult& result, std::string_view text) {
		return std::any_of(result.Diagnostics.begin(), result.Diagnostics.end(), [&](const ShaderDiagnostic& diagnostic) {
			return !diagnostic.IsError && diagnostic.Message.find(text) != std::string::npos;
		});
	}
}

TEST_CASE("fn vertex without @displacement is a warning on Mesh3D shaders only") {
	const char* surface = "fn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n";
	const char* vertex = "fn vertex(v: VertexData) -> VertexData { return v; }\n";
	const ShaderParseResult undeclared = ParseCustomShader(std::string(surface) + vertex);
	CHECK_FALSE(undeclared.HasErrors());
	CHECK(HasWarning(undeclared, "@displacement"));
	CHECK_FALSE(HasWarning(ParseCustomShader(std::string("// @displacement 0.5\n") + surface + vertex), "@displacement"));
	CHECK_FALSE(HasWarning(ParseCustomShader(std::string(surface)), "@displacement"));
	CHECK_FALSE(HasWarning(ParseCustomShader(std::string("// @target Sprite2D\n") + surface + vertex), "@displacement"));
}

TEST_CASE("MeasureDisplacement reports object-space distance outside the stored mesh bounds") {
	auto scene = Scene::CreateDetachedScene("MeasureDisplacement");
	Entity cube = scene->CreateEmptyEntity();
	auto& transform = cube.AddComponent<Transform3DComponent>();
	transform.Position = { 10.0f, 0.0f, 0.0f };
	transform.Scale = { 2.0f, 2.0f, 2.0f };
	cube.AddComponent<MeshRendererComponent>();
	Transform3DHierarchySystem::Propagate(*scene);

	// A unit cube scaled by 2: its surface is 1 world unit (0.5 object units) from the centre.
	CHECK(EntityPicker3D::MeasureDisplacement(*scene, cube.GetHandle(), { 10.0f, 1.0f, 0.0f }) == doctest::Approx(0.0f));
	CHECK(EntityPicker3D::MeasureDisplacement(*scene, cube.GetHandle(), { 10.0f, 3.0f, 0.0f }) == doctest::Approx(1.0f));
	CHECK(EntityPicker3D::MeasureDisplacement(*scene, cube.GetHandle(), { 13.0f, 0.0f, 2.0f }) == doctest::Approx(1.0f));
	// No shader with fn vertex: no displacement, so the picking box is the mesh box.
	CHECK(EntityPicker3D::GetVertexShader(*scene, cube.GetHandle()) == nullptr);
	CHECK(EntityPicker3D::GetLocalBounds(*scene, cube.GetHandle()).HalfExtents.y == doctest::Approx(0.5f));
}

namespace {
	struct PickTempDirectory {
		std::filesystem::path Root;
		explicit PickTempDirectory(const char* prefix) {
			const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
			Root = std::filesystem::temp_directory_path() / (std::string(prefix) + std::to_string(suffix));
			std::filesystem::create_directories(Root);
		}
		~PickTempDirectory() {
			std::error_code ec;
			std::filesystem::remove_all(Root, ec);
		}
	};

	uint64_t RegisterPickMaterial(const PickTempDirectory& files, const char* name, const char* wgsl) {
		const uint64_t shaderId = Funke::UUID(), materialId = Funke::UUID();
		const std::string shader = Path::ToUtf8(files.Root / (std::string(name) + ".wgsl"));
		const std::string material = Path::ToUtf8(files.Root / (std::string(name) + ".material"));
		REQUIRE(File::WriteAllText(shader, wgsl));
		REQUIRE(File::WriteAllText(material, "{\"shader\":\"" + std::to_string(shaderId) + "\"}"));
		AssetRegistry::RegisterBuiltInAsset(shader, shaderId, AssetKind::Shader);
		AssetRegistry::RegisterBuiltInAsset(material, materialId, AssetKind::Material);
		return materialId;
	}

	// Moves the whole cube 2 units up but declares only 0.25: the box is far too small for the surface.
	constexpr const char* k_MovedShader = R"WGSL(// @target Mesh3D
// @displacement 0.25
fn vertex(v: VertexData) -> VertexData {
 var o = v;
 o.worldPosition.y += 2.0;
 return o;
}
fn surface(in: SurfaceInput) -> SurfaceOutput {
 return defaultSurface(in);
}
)WGSL";

	// Moved the same way, but every fragment is discarded: an alpha-tested surface with nothing left.
	constexpr const char* k_DiscardShader = R"WGSL(// @target Mesh3D
// @displacement 2.5
fn vertex(v: VertexData) -> VertexData {
 var o = v;
 o.worldPosition.y += 2.0;
 return o;
}
fn surface(in: SurfaceInput) -> SurfaceOutput {
 if (in.uv.x > -1.0) {
  discard;
 }
 return defaultSurface(in);
}
)WGSL";

	class SurfacePickApplication final : public Application {
	public:
		SurfacePickApplication(uint64_t moved, uint64_t discarded) : m_Moved(moved), m_Discarded(discarded) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke surface pick", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		struct Probe {
			SurfacePickStatus Status = SurfacePickStatus::None;
			SurfacePickResult Result;
			bool FirstPollPending = false;
			int Polls = 0;
			double WaitMs = 0.0;
		};

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("surface-pick");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup {
				Renderer3D& Value;
				~RendererCleanup() { Value.Shutdown(); }
			} rendererCleanup{ renderer };
			// Not square and not the window's size: the pick must follow the target's own pixel grid.
			constexpr int k_Width = 240;
			constexpr int k_Height = 130;
			Framebuffer target(k_Width, k_Height);
			if (!renderer.Initialize() || !target.IsValid()) return;

			auto scene = Scene::CreateDetachedScene("SurfacePick");
			auto cube = [&](const glm::vec3& position, uint64_t material) {
				Entity entity = scene->CreateEmptyEntity();
				entity.AddComponent<Transform3DComponent>().Position = { position.x, position.y, position.z };
				entity.AddComponent<MeshRendererComponent>().Material = material;
				return entity.GetHandle();
			};
			Moved = cube({ 0.0f, 0.0f, 0.0f }, m_Moved);
			Plain = cube({ 2.5f, 0.0f, 0.0f }, 0);
			Discarded = cube({ -2.5f, 0.0f, 0.0f }, m_Discarded);
			Entity sun = scene->CreateEmptyEntity();
			sun.AddComponent<Transform3DComponent>().Rotation = { -50.0f, 30.0f, 0.0f };
			sun.AddComponent<DirectionalLightComponent>();

			Camera3DView view;
			view.Position = { 0.0f, 1.0f, 8.0f };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0.0f, 1.0f, 0.0f), glm::vec3(0, 1, 0));
			view.Projection = glm::perspectiveRH_ZO(glm::radians(50.0f), static_cast<float>(k_Width) / k_Height, 0.1f, 100.0f);
			const glm::mat4 viewProjection = view.Projection * view.View;
			MeshOutline3D outline{ scene.get(), { Moved, Discarded }, Color(1, 0, 1, 1) };
			view.Outline = &outline;

			auto pickAt = [&](const glm::vec3& world, Probe& probe) {
				const glm::vec4 clip = viewProjection * glm::vec4(world, 1.0f);
				const glm::vec2 ndc = glm::vec2(clip) / clip.w;
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Width, k_Height);
				RenderApi::SetClearColor(Color(0, 0, 0, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.RequestSurfacePick(*scene, ndc);
				renderer.RenderScene(*scene, view);
				const auto start = std::chrono::steady_clock::now();
				for (;;) {
					probe.Status = renderer.PollSurfacePick(probe.Result);
					++probe.Polls;
					if (probe.Polls == 1) probe.FirstPollPending = probe.Status == SurfacePickStatus::Pending;
					if (probe.Status != SurfacePickStatus::Pending) break;
					if (std::chrono::steady_clock::now() - start > std::chrono::seconds(5)) break;
					std::this_thread::sleep_for(std::chrono::milliseconds(1));
				}
				probe.WaitMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
				// The bounds picker on the same pixel, for the documented difference.
				const glm::mat4 inverse = glm::inverse(viewProjection);
				glm::vec4 nearPoint = inverse * glm::vec4(ndc, 0.0f, 1.0f);
				glm::vec4 farPoint = inverse * glm::vec4(ndc, 1.0f, 1.0f);
				nearPoint /= nearPoint.w;
				farPoint /= farPoint.w;
				std::vector<EntityHandle> boundsHits;
				EntityPicker3D::PickAll(*scene, glm::vec3(nearPoint), glm::normalize(glm::vec3(farPoint - nearPoint)), boundsHits);
				return boundsHits;
			};

			// The moved cube's front face centre where the shader puts it, and where the mesh itself is.
			BoundsOnMoved = pickAt({ 0.0f, 2.0f, 0.5f }, OnMoved);
			BoundsOnOriginal = pickAt({ 0.0f, 0.0f, 0.5f }, OnOriginal);
			BoundsOnDiscarded = pickAt({ -2.5f, 2.0f, 0.5f }, OnDiscarded);
			pickAt({ 2.5f, 0.0f, 0.5f }, OnPlain);
			if (!OnMoved.Result.Hits.empty()) {
				MeasuredDisplacement = EntityPicker3D::MeasureDisplacement(*scene, Moved, OnMoved.Result.Hits.front().WorldPosition);
			}
			std::vector<uint8_t> pixels;
			if (!target.ReadPixelsRGBA8(pixels)) return;
			const glm::vec4 clip = viewProjection * glm::vec4(0, 2, 0.5f, 1);
			const float centerY = (1.0f - clip.y / clip.w) * k_Height * 0.5f;
			for (int y = 0; y < k_Height; ++y) {
				for (int x = 0; x < k_Width; ++x) {
					const auto* pixel = &pixels[(y * k_Width + x) * 4];
					if (pixel[0] < 250 || pixel[1] > 5 || pixel[2] < 250) continue;
					if (std::abs(x - k_Width / 2) <= 12 && std::abs(y - centerY) <= 12) ++MovedOutlinePixels;
					else ++UnexpectedOutlinePixels;
				}
			}
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		int MovedOutlinePixels = 0;
		int UnexpectedOutlinePixels = 0;
		bool AdapterValid = false;
		bool Completed = false;
		EntityHandle Moved = entt::null, Plain = entt::null, Discarded = entt::null;
		Probe OnMoved, OnOriginal, OnDiscarded, OnPlain;
		std::vector<EntityHandle> BoundsOnMoved, BoundsOnOriginal, BoundsOnDiscarded;
		float MeasuredDisplacement = 0.0f;
	private:
		uint64_t m_Moved;
		uint64_t m_Discarded;
	};

	template <typename TApplication>
	int RunSurfacePickApplication(TApplication& application, char* name) {
		struct RunCleanup {
			~RunCleanup() { Application::SetCommandLineArgs(0, nullptr); RunAutomation::Reset(); }
		} cleanup;
		RunAutomation::Options options;
		options.Background = true;
		RunAutomation::Configure(options);
		char background[] = "--background";
		char* arguments[] = { name, background };
		Application::SetCommandLineArgs(2, arguments);
		return application.Run();
	}

	bool Contains(const std::vector<EntityHandle>& entities, EntityHandle entity) {
		return std::find(entities.begin(), entities.end(), entity) != entities.end();
	}
}

TEST_CASE("GPU surface pick selects the surface fn vertex draws, not the mesh bounds" * doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	PickTempDirectory files("FunkeSurfacePick_");
	const uint64_t moved = RegisterPickMaterial(files, "moved", k_MovedShader);
	const uint64_t discarded = RegisterPickMaterial(files, "discarded", k_DiscardShader);
	SurfacePickApplication application(moved, discarded);
	char name[] = "Funke-SurfacePick-Test";
	CHECK(RunSurfacePickApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	CHECK(application.MovedOutlinePixels > 0);
	CHECK(application.UnexpectedOutlinePixels == 0);
	using Probe = SurfacePickApplication::Probe;
	for (const Probe* probe : { &application.OnMoved, &application.OnOriginal, &application.OnDiscarded, &application.OnPlain }) {
		CHECK(probe->Status == SurfacePickStatus::Ready);
		MESSAGE("surface pick: " << probe->Polls << " polls, " << probe->WaitMs << " ms until the readback was mapped; first poll "
			<< (probe->FirstPollPending ? "pending" : "ready"));
		// Polling right after the frame does not wait: the readback is still in flight.
		CHECK(probe->FirstPollPending);
	}

	// Today's bounds picking: the box grown by the declared 0.25 still sits around the stored mesh, so it claims
	// the original position and misses the moved surface the view shows.
	CHECK(Contains(application.BoundsOnOriginal, application.Moved));
	CHECK_FALSE(Contains(application.BoundsOnMoved, application.Moved));

	// The surface pick drew the moved cube for the clicked pixel and found it where the vertex stage put it.
	const SurfacePickResult& onMoved = application.OnMoved.Result;
	CHECK(Contains(onMoved.Candidates, application.Moved));
	CHECK(Contains(onMoved.Candidates, application.Discarded));
	CHECK_FALSE(Contains(onMoved.Candidates, application.Plain));
	CHECK_FALSE(onMoved.Truncated);
	REQUIRE(onMoved.Hits.size() == 1);
	CHECK(onMoved.Hits[0].Entity == application.Moved);
	// The pick samples the centre of the target pixel under the point: about 0.04 units wide here.
	CHECK(std::abs(onMoved.Hits[0].WorldPosition.x) < 0.05f);
	CHECK(std::abs(onMoved.Hits[0].WorldPosition.y - 2.0f) < 0.05f);
	CHECK(std::abs(onMoved.Hits[0].WorldPosition.z - 0.5f) < 0.05f);
	// The front face lies 1.5 units outside the stored cube: the declared 0.25 is provably too small.
	CHECK(application.MeasuredDisplacement == doctest::Approx(1.5f).epsilon(0.05));

	// Where the mesh is stored nothing is drawn any more.
	CHECK(Contains(application.OnOriginal.Result.Candidates, application.Moved));
	CHECK(application.OnOriginal.Result.Hits.empty());
	// Discarded fragments are no surface, although the box covers them.
	CHECK(Contains(application.BoundsOnDiscarded, application.Discarded));
	CHECK(Contains(application.OnDiscarded.Result.Candidates, application.Discarded));
	CHECK(application.OnDiscarded.Result.Hits.empty());
	// A standard-shaded mesh is never a candidate: bounds picking stays responsible for it.
	CHECK_FALSE(Contains(application.OnPlain.Result.Candidates, application.Plain));
	CHECK(application.OnPlain.Result.Hits.empty());
}
