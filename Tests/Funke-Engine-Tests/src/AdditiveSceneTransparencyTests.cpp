#include <doctest/doctest.h>
#include "GpuTestEvidence.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Core/Application.hpp"
#include "Core/GraphicsSettings.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/GameViews.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/PrimitiveMesh.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace Funke;

namespace {
	// GFX-068: glass and a particle in one scene; in the other the opaque room behind them and panes on both sides.
	class AdditiveTransparencyApplication final : public Application {
	public:
		struct Result { int Split = 255, Swapped = 255, Pane = 0, Particle = 0, Outline = 0; };
		static inline const std::array<std::string, 4> k_Setups = { "default", "ambient occlusion and reflections", "MSAA", "editor view with edges and an outline" };
		bool AdapterValid = false, Completed = false;
		std::array<Result, 4> Results;

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke additive transparency", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			AdapterValid = GpuTestEvidence::Adapter("additive-transparency");
			Renderer = std::make_unique<Renderer3D>();
			Target = std::make_unique<Framebuffer>(k_Size, k_Size);
			AddGlass(k_Glass, Color(0.9f, 0.1f, 0.1f, 0.5f));
			AddGlass(k_OtherGlass, Color(0.1f, 0.2f, 0.9f, 0.5f));
			if (AdapterValid && Renderer->Initialize() && Target->IsValid()) Completed = Compare();
			RenderApi::BindDefaultFramebuffer();
			Renderer->Shutdown();
			Renderer.reset();
			Target.reset();
			Application::Quit();
		}

	private:
		using Image = std::vector<uint8_t>;
		enum Part { Camera = 1, Clear = 2, Room = 4, OtherPanes = 8 };
		static constexpr int k_Size = 192;
		static constexpr uint64_t k_Glass = 0x6FB068A1, k_OtherGlass = 0x6FB068A2;
		std::unique_ptr<Renderer3D> Renderer;
		std::unique_ptr<Framebuffer> Target;
		bool EditorView = false;

		static void AddGlass(uint64_t id, const Color& color) {
			Material material;
			material.BaseColor = color;
			material.Surface = MaterialSurface::Transparent;
			MaterialLibrary::Set(id, material);
		}

		static std::shared_ptr<Scene> Build(int parts) {
			std::shared_ptr<Scene> scene = Scene::CreateDetachedScene("Additive");
			auto add = [&](const Vec3& position, const Vec3& scale = { 1, 1, 1 }) {
				Entity entity = scene->CreateEmptyEntity();
				auto& transform = entity.AddComponent<Transform3DComponent>();
				transform.Position = position;
				transform.Scale = scale;
				return entity;
			};
			auto cube = [&](const Vec3& position, const Vec3& scale, uint64_t material = 0) {
				auto& renderer = add(position, scale).AddComponent<MeshRendererComponent>();
				renderer.Mesh = PrimitiveMeshType::Cube;
				renderer.Material = material;
			};
			if (parts & Camera) {
				auto& camera = add({ 0, 1.5f, 6 }).AddComponent<Camera3DComponent>();
				camera.Background = CameraBackground::SolidColor;
				camera.ClearColor = Color(0, 0, 0, 1);
				camera.Output = { CameraTarget::Screen, CameraClear::Background, 0, 0, 0, 1, 1 };
				Entity sun = add({ 0, 0, 0 });
				sun.GetComponent<Transform3DComponent>().Rotation = { -40.0f, 20.0f, 0.0f };
				sun.AddComponent<DirectionalLightComponent>();
			}
			if (parts & Clear) {
				cube({ -0.9f, 1.5f, 1 }, { 1.8f, 1.8f, 0.05f }, k_Glass);
				auto& particles = add({ 1.5f, 1.5f, 0 }).AddComponent<ParticleSystem3DComponent>();
				particles.PlayOnAwake = false;
				particles.Shape = ParticleShape3D::Sphere;
				particles.Radius = 0.0f;
				particles.Speed = 0.0f;
				particles.Size = 1.6f;
				particles.Color = Color(1.0f, 0.6f, 0.0f, 0.8f);
				particles.SetEmitterWorld(glm::translate(glm::mat4(1.0f), glm::vec3(1.5f, 1.5f, 0.0f)));
				particles.Emit(1);
			}
			if (parts & Room) {
				cube({ 0, 2, -4 }, { 14, 8, 0.5f });
				cube({ 0, -0.5f, 0 }, { 14, 1, 9 });
			}
			if (parts & OtherPanes) {
				cube({ -0.2f, 1.7f, -1.5f }, { 2.6f, 1.6f, 0.05f }, k_OtherGlass);
				cube({ -1.0f, 1.2f, 2.5f }, { 1.0f, 0.8f, 0.05f }, k_OtherGlass);
			}
			return scene;
		}

		// What GameViews draws for an editor view in Mixed mode with the glass selected.
		bool RenderEditorView(const std::vector<Scene*>& scenes, Image& pixels) {
			MeshOutline3D outline;
			Camera3DView view;
			Scene* cameraScene = nullptr;
			for (Scene* scene : scenes) {
				for (const auto [entity, camera] : scene->GetRegistry().view<Camera3DComponent>().each()) {
					cameraScene = scene;
					view = Renderer3D::MakePreciseView(glm::translate(glm::dmat4(1.0), glm::dvec3(0.0, 1.5, 6.0)), camera, 1.0f);
				}
				for (const auto [entity, mesh] : scene->GetRegistry().view<MeshRendererComponent>().each()) {
					if (mesh.Material != k_Glass) continue;
					outline.Owner = scene;
					outline.Entities.insert(entity);
				}
			}
			outline.Tint = Color(0, 1, 0, 1);
			view.Outline = &outline;
			RenderApi::BindFramebuffer(*Target);
			RenderApi::SetViewport(0, 0, k_Size, k_Size);
			RenderApi::SetClearColor(Color(0, 0, 0, 1));
			RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
			Renderer->ResetViewFrame(true);
			Renderer->BeginView([&](const std::function<void(Scene&)>& draw) { for (Scene* scene : scenes) draw(*scene); }, cameraScene);
			Renderer->RenderScenes(view);
			const auto previous = RenderApi::GetPolygonMode();
			RenderApi::SetPolygonMode(PolygonMode::Wireframe);
			Renderer->RenderScenes(view);
			RenderApi::SetPolygonMode(previous);
			Renderer->EndView();
			return Target->ReadPixelsRGBA8(pixels);
		}

		bool Render(const std::vector<Scene*>& scenes, Image& pixels) {
			if (EditorView) return RenderEditorView(scenes, pixels);
			// The path of a game's explicit screen cameras, the editor view and render targets.
			const GameViews::Scenes provider = [&](const auto& draw) { for (Scene* scene : scenes) draw(*scene); };
			return GameViews::Render(provider, nullptr, Renderer.get(), nullptr, Target.get()) && Target->ReadPixelsRGBA8(pixels);
		}

		static int Difference(const Image& a, const Image& b) {
			if (a.size() != b.size() || a.empty()) return 255;
			int result = 0;
			for (size_t i = 0; i < a.size(); ++i) result = std::max(result, std::abs(int(a[i]) - int(b[i])));
			return result;
		}
		static int DifferenceAt(const Image& a, const Image& b, float x, float y) {
			const size_t at = (static_cast<size_t>(y * k_Size) * k_Size + static_cast<size_t>(x * k_Size)) * 4;
			int result = 0;
			for (size_t i = at; i < at + 3; ++i) result = std::max(result, std::abs(int(a[i]) - int(b[i])));
			return result;
		}

		bool Compare() {
			const auto whole = Build(Camera | Clear | Room | OtherPanes), bare = Build(Camera | Room | OtherPanes);
			const auto main = Build(Camera | Clear), piece = Build(Room | OtherPanes);
			for (size_t setup = 0; setup < k_Setups.size(); ++setup) {
				GraphicsSettings settings;
				settings.ToneMapping = ToneMappingMode::None;
				if (setup == 1) {
					settings.AmbientOcclusion = AmbientOcclusionQualityLevel::High;
					settings.ScreenSpaceReflections = ScreenSpaceReflectionsQualityLevel::High;
				}
				if (setup == 2) settings.AntiAliasing = AntiAliasingMode::MSAA4x;
				EditorView = setup == 3;
				Renderer->SetGraphicsSettings(settings);
				Result& result = Results[setup];
				Image expected, image;
				if (!Render({ whole.get() }, expected) || !Render({ bare.get() }, image)) return false;
				result.Pane = DifferenceAt(expected, image, 0.3f, 0.45f);
				result.Particle = DifferenceAt(expected, image, 0.72f, 0.5f);
				for (size_t i = 0; i < expected.size(); i += 4) result.Outline += expected[i + 1] > std::max(expected[i], expected[i + 2]) + 60;
				if (!Render({ main.get(), piece.get() }, image)) return false;
				result.Split = Difference(expected, image);
				if (!Render({ piece.get(), main.get() }, image)) return false;
				result.Swapped = Difference(expected, image);
			}
			return true;
		}
	};
}

TEST_CASE("GPU glass and particles stay in front of the opaque geometry of additive scenes" * doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	struct RunCleanup {
		~RunCleanup() { Application::SetCommandLineArgs(0, nullptr); RunAutomation::Reset(); }
	} cleanup;
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	char name[] = "Funke-Additive-Transparency-Test", background[] = "--background";
	char* arguments[] = { name, background };
	Application::SetCommandLineArgs(2, arguments);
	AdditiveTransparencyApplication application;
	CHECK(application.Run() == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	for (size_t setup = 0; setup < application.Results.size(); ++setup) {
		const auto& result = application.Results[setup];
		CAPTURE(application.k_Setups[setup]);
		CHECK(result.Pane > 25);
		CHECK(result.Particle > 25);
		CHECK(result.Split <= 2);
		CHECK(result.Swapped <= 2);
		// The black edges cover the outline on three sides of the pane; the fourth is about 60 pixels high.
		if (setup == 3) CHECK(result.Outline > 40);
	}
}
