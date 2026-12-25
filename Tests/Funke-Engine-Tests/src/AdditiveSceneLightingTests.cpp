#include <doctest/doctest.h>
#include "GpuTestEvidence.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/PointLightComponent.hpp"
#include "Core/Application.hpp"
#include "Core/GraphicsSettings.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/PrimitiveMesh.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>
#include <vector>

using namespace Funke;

namespace {
	// WLD-006: a floor, two casters, a sun and a shadowed point light, spread over one or two scenes of the same view.
	class AdditiveLightingApplication final : public Application {
	public:
		bool AdapterValid = false, Completed = false;
		int RepeatDifference = 255, SplitDifference = 255, SwappedDifference = 255, LightsApartDifference = 255;
		int AfterViewDifference = 0, WithoutCasterDifference = 0;

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke additive lighting", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			AdapterValid = GpuTestEvidence::Adapter("additive-lighting");
			Renderer = std::make_unique<Renderer3D>();
			Target = std::make_unique<Framebuffer>(k_Size, k_Size);
			if (AdapterValid && Renderer->Initialize() && Target->IsValid()) Completed = Compare();
			Renderer->Shutdown();
			Renderer.reset();
			Target.reset();
			Application::Quit();
		}

	private:
		using Image = std::vector<uint8_t>;
		enum Part { Floor = 1, Casters = 2, Lights = 4 };
		static constexpr int k_Size = 192;
		std::unique_ptr<Renderer3D> Renderer;
		std::unique_ptr<Framebuffer> Target;

		static std::shared_ptr<Scene> Build(int parts) {
			std::shared_ptr<Scene> scene = Scene::CreateDetachedScene("Additive");
			auto add = [&](const Vec3& position, const Vec3& scale) {
				Entity entity = scene->CreateEmptyEntity();
				auto& transform = entity.AddComponent<Transform3DComponent>();
				transform.Position = position;
				transform.Scale = scale;
				return entity;
			};
			if (parts & Floor) add({ 0, -0.5f, 0 }, { 14, 1, 14 }).AddComponent<MeshRendererComponent>().Mesh = PrimitiveMeshType::Cube;
			if (parts & Casters) {
				add({ -1.5f, 1.5f, 0 }, { 1, 1, 1 }).AddComponent<MeshRendererComponent>().Mesh = PrimitiveMeshType::Cube;
				add({ 2.0f, 1.0f, 1.0f }, { 1, 1, 1 }).AddComponent<MeshRendererComponent>().Mesh = PrimitiveMeshType::Cube;
			}
			if (parts & Lights) {
				Entity sun = add({ 0, 0, 0 }, { 1, 1, 1 });
				sun.GetComponent<Transform3DComponent>().Rotation = { -55.0f, 30.0f, 0.0f };
				sun.AddComponent<DirectionalLightComponent>();
				auto& lamp = add({ 2.0f, 3.5f, 1.0f }, { 1, 1, 1 }).AddComponent<PointLightComponent>();
				lamp.Color = Color(1.0f, 0.3f, 0.1f, 1.0f);
				lamp.CastShadows = true;
			}
			return scene;
		}

		bool Render(const std::vector<Scene*>& scenes, Image& pixels, bool sharedView = true) {
			Camera3DView view;
			view.Position = { 0.0f, 7.0f, 9.0f };
			view.View = glm::lookAtRH(glm::vec3(0.0f, 7.0f, 9.0f), glm::vec3(0.0f), glm::vec3(0, 1, 0));
			view.Projection = glm::perspectiveRH_ZO(glm::radians(55.0f), 1.0f, 0.1f, 100.0f);
			GraphicsSettings settings;
			settings.ToneMapping = ToneMappingMode::None;
			Renderer->SetGraphicsSettings(settings);
			RenderApi::BindFramebuffer(*Target);
			RenderApi::SetViewport(0, 0, k_Size, k_Size);
			RenderApi::SetClearColor(Color(0, 0, 0, 1));
			RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
			Renderer->ResetViewFrame(true);
			if (sharedView) {
				Renderer->BeginView([&](const std::function<void(Scene&)>& draw) { for (Scene* scene : scenes) draw(*scene); }, scenes.front());
				Renderer->RenderScenes(view);
				Renderer->EndView();
			}
			else for (Scene* scene : scenes) Renderer->RenderScene(*scene, view);
			const bool read = Target->ReadPixelsRGBA8(pixels);
			RenderApi::BindDefaultFramebuffer();
			return read;
		}

		static int Difference(const Image& a, const Image& b) {
			if (a.size() != b.size() || a.empty()) return 255;
			int result = 0;
			for (size_t i = 0; i < a.size(); ++i) result = std::max(result, std::abs(int(a[i]) - int(b[i])));
			return result;
		}

		bool Compare() {
			const auto whole = Build(Floor | Casters | Lights), floor = Build(Floor), rest = Build(Casters | Lights);
			const auto meshes = Build(Floor | Casters), lights = Build(Lights), lit = Build(Floor | Lights);
			Image expected, image;
			if (!Render({ whole.get() }, expected) || !Render({ whole.get() }, image)) return false;
			RepeatDifference = Difference(expected, image);
			if (!Render({ floor.get(), rest.get() }, image)) return false;
			SplitDifference = Difference(expected, image);
			if (!Render({ rest.get(), floor.get() }, image)) return false;
			SwappedDifference = Difference(expected, image);
			// The first scene of the view has no mesh of its own.
			if (!Render({ lights.get(), meshes.get() }, image)) return false;
			LightsApartDifference = Difference(expected, image);
			// Controls: the casters' shadows are in the picture, and without a shared view each scene stands alone.
			if (!Render({ lit.get() }, image)) return false;
			WithoutCasterDifference = Difference(expected, image);
			if (!Render({ floor.get(), rest.get() }, image, false)) return false;
			AfterViewDifference = Difference(expected, image);
			return true;
		}
	};
}

TEST_CASE("GPU additive scenes of one view share their lights and shadow casters" * doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	struct RunCleanup {
		~RunCleanup() { Application::SetCommandLineArgs(0, nullptr); RunAutomation::Reset(); }
	} cleanup;
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	char name[] = "Funke-Additive-Lighting-Test", background[] = "--background";
	char* arguments[] = { name, background };
	Application::SetCommandLineArgs(2, arguments);
	AdditiveLightingApplication application;
	CHECK(application.Run() == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	CHECK(application.RepeatDifference == 0);
	CHECK(application.SplitDifference <= 2);
	CHECK(application.SwappedDifference <= 2);
	CHECK(application.LightsApartDifference <= 2);
	CHECK(application.WithoutCasterDifference > 40);
	CHECK(application.AfterViewDifference > 40);
}
