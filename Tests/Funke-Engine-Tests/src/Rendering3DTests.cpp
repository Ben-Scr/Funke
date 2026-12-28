#include <random>
#include <doctest/doctest.h>
#include "Components/General/NameComponent.hpp"
#include "GpuTestEvidence.hpp"
#include <glm/gtc/matrix_transform.hpp>

#include "Assets/AssetRegistry.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Graphics/GameViews.hpp"
#include "Graphics/CameraTextures.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/PointLightComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Components/Graphics/PostProcessing2DComponent.hpp"
#include "Components/Graphics/SpotLightComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/UI/InteractableComponent.hpp"
#include "Gui/GuiRenderer.hpp"
#include "Systems/UIFocusSystem.hpp"
#include "Core/Application.hpp"
#include "Core/Window.hpp"
#include "Core/GraphicsSettings.hpp"
#include "Core/UUID.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Components/Tags.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Graphics/CustomShaderGpu.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/FbxImporter.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/Frustum.hpp"
#include "Graphics/Lighting3D.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/SkeletalAnimation.hpp"
#include "Graphics/PostProcessing/PostProcessor.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer2D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Graphics/SkyAmbient.hpp"
#include "Project/FunkeProject.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"

#include <glm/ext/matrix_clip_space.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <optional>
#include <cmath>
#include <cstdlib>
#include <filesystem>

using namespace Funke;

TEST_CASE("Large-coordinate rendering preserves camera children and submillimeter motion") {
    glm::vec3 reference(0.0f);
    for (float offset : { 0.0f, 10000.0f, -10000.0f, 100000.0f, -100000.0f, 1000000.0f, -1000000.0f }) {
        entt::registry registry;
        const auto root = registry.create(), eye = registry.create(), held = registry.create();
        registry.emplace<Transform3DComponent>(root).Position = { offset + 0.5f, 65.0f, offset + 0.5f };
        auto& eyeTransform = registry.emplace<Transform3DComponent>(eye);
        eyeTransform.Position = { 0.00015f, 1.6377f, 0.0f };
        eyeTransform.Rotation = { -12.0f, 30.0f, 0.0f };
        registry.emplace<HierarchyComponent>(eye).Parent = root;
        registry.emplace<Transform3DComponent>(held).Position = { 0.265f, -0.205f, -0.64f };
        registry.emplace<HierarchyComponent>(held).Parent = eye;
        const auto cameraWorld = Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, eye);
        CHECK(cameraWorld[3].x - (double(offset) + 0.5) == doctest::Approx(0.00015).epsilon(0.00001));
        Camera3DComponent camera;
        const auto view = Renderer3D::MakePreciseView(cameraWorld, camera, 16.0f / 9.0f);
        const auto origin = view.RenderOrigin();
        auto heldWorld = Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, held);
        heldWorld[3] -= glm::dvec4(origin, 0.0);
        const auto clip = view.Projection * view.RelativeView(origin) * glm::mat4(heldWorld) * glm::vec4(0.001f, 0.002f, 0.003f, 1.0f);
        const auto ndc = glm::vec3(clip) / clip.w;
        if (offset == 0.0f) reference = ndc;
        CHECK(glm::length(ndc - reference) < 0.00001f);
        const auto frustum = ExtractFrustum(view.Projection * view.RelativeView(origin));
        CHECK(IntersectsFrustum(frustum, glm::vec3(heldWorld[3]), glm::vec3(0.05f)));
        eyeTransform.Position.x += 0.0002f;
        const auto moved = Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, eye);
        CHECK(moved[3].x - cameraWorld[3].x == doctest::Approx(0.0002).epsilon(0.00001));
    }
}

TEST_CASE("World version changes exactly when the world matrix is rebuilt") {
    auto scene = Scene::CreateDetachedScene("WorldVersion");
    Entity parent = scene->CreateEmptyEntity(), child = scene->CreateEmptyEntity(), other = scene->CreateEmptyEntity();
    for (Entity* entity : { &parent, &child, &other }) entity->AddComponent<Transform3DComponent>();
    child.GetComponent<Transform3DComponent>().Position = { 1.0f, 0.0f, 0.0f };
    child.SetParent(parent);
    Transform3DHierarchySystem::Propagate(*scene);
    const auto version = [](Entity& entity) { return entity.GetComponent<Transform3DComponent>().WorldVersion; };
    const uint32_t parentBefore = version(parent), childBefore = version(child), otherBefore = version(other);
    CHECK(parentBefore != 0);
    CHECK(childBefore != 0);
    CHECK(otherBefore != 0);
    Transform3DHierarchySystem::Propagate(*scene);
    CHECK(version(parent) == parentBefore);
    CHECK(version(child) == childBefore);
    parent.GetComponent<Transform3DComponent>().Position.x = 5.0f;
    Transform3DHierarchySystem::Propagate(*scene);
    CHECK(version(parent) != parentBefore);
    CHECK(version(child) != childBefore);
    CHECK(version(other) == otherBefore);
}

TEST_CASE("Light probe faces skip only boxes that none of their pixels can show") {
	CHECK(GetCubeFacesSeeingBox({ 10, 0, 0 }, glm::vec3(1), 100.0f) == 0b000001);
	CHECK(GetCubeFacesSeeingBox({ 0, 0, -10 }, glm::vec3(1), 100.0f) == 0b100000);
	CHECK(GetCubeFacesSeeingBox({ 10, 10, 0 }, glm::vec3(1), 100.0f) == 0b000101);
	CHECK(GetCubeFacesSeeingBox({ 0, 0, 0 }, glm::vec3(1), 100.0f) == 0b111111);
	CHECK(GetCubeFacesSeeingBox({ 200, 0, 0 }, glm::vec3(1), 100.0f) == 0);

	// Every point of a box lies in the face of its largest axis; that face must be set.
	uint32_t seed = 1;
	auto random = [&seed] { seed = seed * 1664525u + 1013904223u; return static_cast<float>(seed >> 8) / 8388608.0f - 1.0f; };
	int missed = 0;
	for (int box = 0; box < 2000; ++box) {
		const glm::vec3 center = glm::vec3(random(), random(), random()) * 20.0f;
		const glm::vec3 extent = glm::abs(glm::vec3(random(), random(), random())) * 6.0f;
		const uint8_t faces = GetCubeFacesSeeingBox(center, extent, 100.0f);
		for (int i = 0; i < 20; ++i) {
			const glm::vec3 point = center + extent * glm::vec3(random(), random(), random());
			const glm::vec3 size = glm::abs(point);
			const int axis = size.x >= size.y && size.x >= size.z ? 0 : size.y >= size.z ? 1 : 2;
			missed += !(faces >> (axis * 2 + (point[axis] < 0.0f ? 1 : 0)) & 1);
		}
	}
	CHECK(missed == 0);
}

TEST_CASE("Early mesh culling preserves off-camera shadow casters and unbounded vertex displacement") {
	const FrustumPlanes camera = ExtractFrustum(glm::orthoRH_ZO(-2.0f, 2.0f, -2.0f, 2.0f, 1.0f, 10.0f));
	const FrustumPlanes shadow = ExtractFrustum(glm::orthoRH_ZO(-10.0f, 10.0f, -10.0f, 10.0f, 1.0f, 20.0f));
	const glm::vec3 extent(0.5f);
	const MeshVisibility visible = ClassifyMeshVisibility(camera, &shadow, { 0, 0, -5 }, extent, true, false);
	CHECK(visible.Visible);
	CHECK_FALSE(visible.CastsShadow);
	CHECK(visible.IsNeeded());
	const MeshVisibility caster = ClassifyMeshVisibility(camera, &shadow, { 5, 0, -5 }, extent, true, true);
	CHECK_FALSE(caster.Visible);
	CHECK(caster.CastsShadow);
	CHECK(caster.IsNeeded());
	CHECK_FALSE(ClassifyMeshVisibility(camera, &shadow, { 5, 0, -5 }, extent, true, false).IsNeeded());
	CHECK_FALSE(ClassifyMeshVisibility(camera, nullptr, { 5, 0, -5 }, extent, true, true).IsNeeded());
	CHECK_FALSE(ClassifyMeshVisibility(camera, &shadow, { 20, 0, -5 }, extent, true, true).IsNeeded());
	const MeshVisibility displaced = ClassifyMeshVisibility(camera, &shadow, { 20, 0, -5 }, extent, false, true);
	CHECK(displaced.Visible);
	CHECK(displaced.CastsShadow);
	CHECK(displaced.IsNeeded());
}

namespace {
	struct TempDirectory {
		std::filesystem::path Root;
		explicit TempDirectory(const char* prefix) {
			const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
			Root = std::filesystem::temp_directory_path() / (std::string(prefix) + std::to_string(suffix));
			std::filesystem::create_directories(Root / "Assets");
		}
		~TempDirectory() {
			std::error_code ec;
			std::filesystem::remove_all(Root, ec);
		}
	};

	Lighting3D::LightCandidate MakePoint(const glm::vec3& position, float range) {
		Lighting3D::LightCandidate light;
		light.Type = Lighting3D::LightType::Point;
		light.Position = position;
		light.Range = range;
		light.Radiance = glm::vec3(1.0f);
		return light;
	}

	Json::Value RoundTrip(const ComponentInfo& info, Entity source, Entity target) {
		const Json::Value json = info.serialize(source);
		info.deserialize(target, Json::Parse(Json::Stringify(json)));
		return json;
	}

	class PostProcessRegressionApplication final : public Application {
	public:
		explicit PostProcessRegressionApplication(uint64_t material) : m_Material(material) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke post-process regression", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("postprocess");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup {
				Renderer3D& Value;
				~RendererCleanup() { Value.Shutdown(); }
			} rendererCleanup{ renderer };
			if (!renderer.Initialize()) return;
			Framebuffer first(128, 96), second(128, 96), source(128, 96);
			if (!first.IsValid() || !second.IsValid() || !source.IsValid()) return;
			auto main = Scene::CreateDetachedScene("Main");
			auto empty = Scene::CreateDetachedScene("Empty additive");
			Entity cube = main->CreateEmptyEntity();
			cube.AddComponent<Transform3DComponent>();
			cube.AddComponent<MeshRendererComponent>();
			Entity sun = main->CreateEmptyEntity();
			sun.AddComponent<Transform3DComponent>();
			sun.AddComponent<DirectionalLightComponent>();
			Camera3DView view;
			view.Position = { 0, 0, 5 };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0), glm::vec3(0, 1, 0));
			view.Projection = glm::perspectiveRH_ZO(glm::radians(60.0f), 128.0f / 96.0f, 0.1f, 50.0f);
			PostProcessing2DComponent effects;
			effects.CustomEffects[0] = m_Material;
			auto draw = [&](Framebuffer& target, bool appendEmpty) {
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, 128, 96);
				RenderApi::SetClearColor(Color::Black());
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				if (!renderer.BeginPostProcess(&effects, Color::Black())) return false;
				renderer.RenderScene(*main, view);
				if (appendEmpty) renderer.RenderScene(*empty, view);
				renderer.EndPostProcess();
				return true;
			};
			if (draw(first, false) && draw(second, true)) {
				std::vector<uint8_t> a, b;
				first.ReadPixelsRGBA8(a);
				second.ReadPixelsRGBA8(b);
				const auto reference = GpuTestEvidence::Solid(128, 96, { 255, 0, 0, 255 });
				const bool firstMatches = GpuTestEvidence::Compare("postprocess-main", 128, 96, a, reference);
				const bool secondMatches = GpuTestEvidence::Compare("postprocess-additive", 128, 96, b, reference);
				EmptyScenePreservesInputs = firstMatches && secondMatches && a == b;
			}

			PostProcessor processor;
			if (processor.Initialize()) {
				const wgpu::TextureView firstView(reinterpret_cast<WGPUTextureView>(first.GetColorTextureBackendId()));
				const wgpu::TextureView secondView(reinterpret_cast<WGPUTextureView>(second.GetColorTextureBackendId()));
				PostProcessScene red, green;
				red.SunRadiance = { 0.5f, 0, 0, 1 };
				red.Position = { 0.5f, 0, 0 };
				green.SunRadiance = { 0, 0.5f, 0, 1 };
				green.Position = { 0, 0.5f, 0 };
				processor.Run(source, firstView, wgpu::TextureFormat::RGBA8Unorm, 128, 96,
					&effects, PostProcessingQualityLevel::High, true, &red);
				processor.Run(source, secondView, wgpu::TextureFormat::RGBA8Unorm, 128, 96,
					&effects, PostProcessingQualityLevel::High, true, &green);
				std::vector<uint8_t> a, b;
				first.ReadPixelsRGBA8(a);
				second.ReadPixelsRGBA8(b);
				const bool firstMatches = GpuTestEvidence::Compare("postprocess-red", 128, 96, a,
					GpuTestEvidence::Solid(128, 96, { 255, 0, 0, 255 }));
				const bool secondMatches = GpuTestEvidence::Compare("postprocess-green", 128, 96, b,
					GpuTestEvidence::Solid(128, 96, { 0, 255, 0, 255 }));
				ConsecutiveCustomPassesRetainUniforms = firstMatches && secondMatches;
				// Reset to the view color, rotate RGB, halve, rotate, halve. A later reset or a lost pass changes the result.
				effects.CustomEffects = { m_Material, Rotate, Halve, Rotate, Halve };
				processor.Run(source, firstView, wgpu::TextureFormat::RGBA8Unorm, 128, 96,
					&effects, PostProcessingQualityLevel::High, true, &red);
				effects.DisabledEffects = 1u << 3;
				processor.Run(source, secondView, wgpu::TextureFormat::RGBA8Unorm, 128, 96,
					&effects, PostProcessingQualityLevel::High, true, &green);
				first.ReadPixelsRGBA8(a);
				second.ReadPixelsRGBA8(b);
				FiveEffects = GpuTestEvidence::Compare("five-effects", 128, 96, a,
					GpuTestEvidence::Solid(128, 96, { 0, 64, 0, 255 }))
					&& GpuTestEvidence::Compare("four-active", 128, 96, b,
						GpuTestEvidence::Solid(128, 96, { 64, 0, 0, 255 }));
			}
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		bool Completed = false;
		bool AdapterValid = false;
		bool EmptyScenePreservesInputs = false;
		bool ConsecutiveCustomPassesRetainUniforms = false;
		bool FiveEffects = false;
		uint64_t Rotate = 0, Halve = 0;
	private:
		uint64_t m_Material;
	};

	// A PostProcess shader writes display colour; the stored byte must match on Unorm and sRGB destinations.
	class SrgbPostProcessApplication final : public Application {
	public:
		explicit SrgbPostProcessApplication(uint64_t material) : m_Material(material) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke sRGB post-process", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("srgb-postprocess");
			if (!AdapterValid) return;
			Framebuffer source(16, 16);
			PostProcessor processor;
			wgpu::Device device = WebGPUBackend::GetDevice();
			if (!source.IsValid() || !device || !processor.Initialize()) return;
			PostProcessing2DComponent effects;
			effects.CustomEffects[0] = m_Material;
			const wgpu::TextureFormat formats[] = { wgpu::TextureFormat::RGBA8Unorm, wgpu::TextureFormat::RGBA8UnormSrgb };
			for (size_t i = 0; i < 2; ++i) {
				wgpu::TextureDescriptor desc{};
				desc.size = { 16, 16, 1 };
				desc.format = formats[i];
				desc.usage = wgpu::TextureUsage::RenderAttachment | wgpu::TextureUsage::CopySrc;
				wgpu::Texture texture = device.CreateTexture(&desc);
				processor.Run(source, texture.CreateView(), formats[i], 16, 16, &effects, PostProcessingQualityLevel::High, true);
				std::vector<uint8_t> pixels;
				if (!WebGPUBackend::ReadTextureRGBA8(texture, formats[i], 16, 16, pixels) || pixels.size() < 4) return;
				Stored[i] = pixels[0];
			}
			Completed = true;
		}

		bool AdapterValid = false;
		bool Completed = false;
		int Stored[2] = { -1, -1 };
	private:
		uint64_t m_Material;
	};

	// A disabled renderer is never drawn, so only Prewarm can compile its shader.
	class PrewarmApplication final : public Application {
	public:
		// wholeScene: Prewarm(scene, null) instead of the hidden entity's subtree.
		// coldMaterial: a second hidden renderer outside the prewarmed subtree, shown afterwards for comparison.
		explicit PrewarmApplication(uint64_t material, bool wholeScene = false, uint64_t coldMaterial = 0)
			: m_Material(material), m_WholeScene(wholeScene), m_ColdMaterial(coldMaterial) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke prewarm", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("prewarm");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup {
				Renderer3D& Value;
				~RendererCleanup() { Value.Shutdown(); }
			} rendererCleanup{ renderer };
			Framebuffer target(64, 64);
			if (!renderer.Initialize() || !target.IsValid()) return;
			auto scene = Scene::CreateDetachedScene("Prewarm");
			Entity visible = scene->CreateEmptyEntity();
			visible.AddComponent<Transform3DComponent>();
			visible.AddComponent<MeshRendererComponent>();
			Entity hidden = scene->CreateEmptyEntity();
			hidden.AddComponent<Transform3DComponent>();
			hidden.AddComponent<MeshRendererComponent>().Material = m_Material;
			hidden.AddComponent<DisabledTag>();
			std::optional<Entity> cold;
			if (m_ColdMaterial != 0) {
				cold = scene->CreateEmptyEntity();
				cold->AddComponent<Transform3DComponent>().Position = { 1, 0, 0 };
				cold->AddComponent<MeshRendererComponent>().Material = m_ColdMaterial;
				cold->AddComponent<DisabledTag>();
			}
			Camera3DView view;
			view.Position = { 0, 0, 5 };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0), glm::vec3(0, 1, 0));
			view.Projection = glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 50.0f);
			auto draw = [&] {
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, 64, 64);
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.RenderScene(*scene, view);
			};
			const size_t before = CustomShaderLibrary::GetCompiledCount();
			draw();
			CompiledWithoutPrewarm = CustomShaderLibrary::GetCompiledCount() - before;
			const size_t pipelinesBefore = Renderer3D::GetPipelineCreationCount();
			Queued = renderer.Prewarm(*scene, m_WholeScene ? EntityHandle(entt::null) : hidden.GetHandle());
			auto timed = [&] {
				const auto start = std::chrono::steady_clock::now();
				draw();
				return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
			};
			PrewarmFrameMs = timed();
			CompiledWithPrewarm = CustomShaderLibrary::GetCompiledCount() - before;
			PipelinesWithPrewarm = Renderer3D::GetPipelineCreationCount() - pipelinesBefore;
			const Material* material = MaterialLibrary::Get(m_Material);
			const CustomShaderProgram* program = material ? CustomShaderGpu::GetProgram(material->Shader, ShaderTarget::Mesh3D) : nullptr;
			UsesFallback = program && program->IsFallback;
			// The warmed renderer's first visible frame must find everything prepared.
			const size_t compiledBeforeShow = CustomShaderLibrary::GetCompiledCount();
			const size_t pipelinesBeforeShow = Renderer3D::GetPipelineCreationCount();
			hidden.RemoveComponent<DisabledTag>();
			WarmFirstDrawMs = timed();
			CompiledOnFirstVisibleDraw = CustomShaderLibrary::GetCompiledCount() - compiledBeforeShow;
			PipelinesOnFirstVisibleDraw = Renderer3D::GetPipelineCreationCount() - pipelinesBeforeShow;
			if (m_ColdMaterial != 0) {
				const size_t compiled = CustomShaderLibrary::GetCompiledCount();
				const size_t pipelines = Renderer3D::GetPipelineCreationCount();
				cold->RemoveComponent<DisabledTag>();
				ColdFirstDrawMs = timed();
				ColdCompiledOnFirstDraw = CustomShaderLibrary::GetCompiledCount() - compiled;
				ColdPipelinesOnFirstDraw = Renderer3D::GetPipelineCreationCount() - pipelines;
			}
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		bool AdapterValid = false;
		bool Completed = false;
		bool UsesFallback = false;
		size_t Queued = 0;
		size_t CompiledWithoutPrewarm = 0;
		size_t CompiledWithPrewarm = 0;
		size_t PipelinesWithPrewarm = 0;
		size_t CompiledOnFirstVisibleDraw = 0;
		size_t PipelinesOnFirstVisibleDraw = 0;
		size_t ColdCompiledOnFirstDraw = 0;
		size_t ColdPipelinesOnFirstDraw = 0;
		double PrewarmFrameMs = 0.0;
		double WarmFirstDrawMs = 0.0;
		double ColdFirstDrawMs = 0.0;
	private:
		uint64_t m_Material;
		bool m_WholeScene;
		uint64_t m_ColdMaterial;
	};

	// Renders a ground plane under a far-reaching sun with one shadow map and with cascades.
	class ShadowCascadeApplication final : public Application {
	public:
		explicit ShadowCascadeApplication(uint64_t slabMaterial) : m_SlabMaterial(slabMaterial) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke shadow cascades", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		struct Luminance {
			float Lit = 0.0f;      // brightest ground pixel
			float Darkest = 1.0f;  // relative to Lit
			int Shadowed = 0;      // pixels below 80 % of Lit; full shadow is about 56 % after tone mapping
		};

		static Luminance Measure(const std::vector<uint8_t>& pixels, int x0, int y0, int x1, int y1, int width) {
			Luminance result;
			auto at = [&](int x, int y) {
				const uint8_t* p = &pixels[(static_cast<size_t>(y) * width + x) * 4];
				return (0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2]) / 255.0f;
			};
			for (int y = y0; y < y1; ++y) for (int x = x0; x < x1; ++x) result.Lit = std::max(result.Lit, at(x, y));
			if (result.Lit <= 0.0f) return result;
			for (int y = y0; y < y1; ++y) {
				for (int x = x0; x < x1; ++x) {
					const float relative = at(x, y) / result.Lit;
					result.Darkest = std::min(result.Darkest, relative);
					if (relative < 0.8f) ++result.Shadowed;
				}
			}
			return result;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("shadow-cascades");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup {
				Renderer3D& Value;
				~RendererCleanup() { Value.Shutdown(); }
			} rendererCleanup{ renderer };
			constexpr int k_Size = 256;
			Framebuffer target(k_Size, k_Size);
			if (!renderer.Initialize() || !target.IsValid()) return;

			auto scene = Scene::CreateDetachedScene("ShadowCascades");
			auto box = [&](const glm::vec3& position, const glm::vec3& scale, bool castShadows, uint64_t material = 0) {
				Entity entity = scene->CreateEmptyEntity();
				auto& transform = entity.AddComponent<Transform3DComponent>();
				transform.Position = { position.x, position.y, position.z };
				transform.Scale = { scale.x, scale.y, scale.z };
				auto& mesh = entity.AddComponent<MeshRendererComponent>();
				mesh.CastShadows = castShadows;
				mesh.Material = material;
				return entity;
			};
			Entity receiver = box({ 0, -0.5f, 0 }, { 1200, 1, 1200 }, false);
			// A 12 cm bar above the view: only its shadow is on screen.
			box({ 0, 3, 0 }, { 2, 0.12f, 0.12f }, true);
			// A custom-shaded slab 45 m out, whose shadow falls into a farther cascade.
			Entity slab = box({ 0, 6, -45 }, { 12, 1, 12 }, true, m_SlabMaterial);
			// Casters spread over the whole shadow distance for the cost comparison.
			for (int z = 0; z < 24; ++z) {
				for (int x = -12; x < 12; ++x) box({ x * 14.0f + 60.0f, 0.5f, -20.0f - z * 14.0f }, { 1, 1, 1 }, true);
			}
			Entity sun = scene->CreateEmptyEntity();
			sun.AddComponent<Transform3DComponent>().Rotation = { -80.0f, 0.0f, 0.0f };
			sun.AddComponent<DirectionalLightComponent>();

			auto lookFrom = [](const glm::vec3& eye, const glm::vec3& target) {
				Camera3DView view;
				view.Position = eye;
				view.View = glm::lookAtRH(eye, target, glm::vec3(0, 1, 0));
				view.Projection = glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.1f, 1000.0f);
				return view;
			};
			const Camera3DView nearView = lookFrom({ 0, 1.5f, 2.5f }, { 0, 0, -0.5f });
			const Camera3DView farView = lookFrom({ 0, 6, 0 }, { 0, 0, -46 });

			auto render = [&](const Camera3DView& view, int cascades, std::vector<uint8_t>& pixels) {
				GraphicsSettings settings;
				settings.ShadowQuality = ShadowQualityLevel::Medium;
				settings.ShadowDistance = 400.0f;
				settings.ShadowCascades = cascades;
				renderer.SetGraphicsSettings(settings);
				const uint64_t shadowTriangles = renderer.GetGeometryTotals().ShadowTriangles;
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Size, k_Size);
				RenderApi::SetClearColor(Color(0, 0, 0, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.RenderScene(*scene, view);
				const bool read = target.ReadPixelsRGBA8(pixels);
				return read ? renderer.GetGeometryTotals().ShadowTriangles - shadowTriangles : 0;
			};

			std::vector<uint8_t> pixels;
			for (int cascades : { 1, 2, 4 }) {
				const uint64_t triangles = render(nearView, cascades, pixels);
				if (pixels.size() != static_cast<size_t>(k_Size) * k_Size * 4) return;
				// The lower half of the image is ground and the bar's shadow only.
				const Luminance ground = Measure(pixels, 0, k_Size / 2, k_Size, k_Size, k_Size);
				(cascades == 1 ? NearSingle : cascades == 2 ? NearTwo : NearFour) = ground;
				(cascades == 1 ? TrianglesSingle : cascades == 2 ? TrianglesTwo : TrianglesFour) = triangles;
			}
			for (int cascades : { 1, 4 }) {
				render(farView, cascades, pixels);
				if (pixels.size() != static_cast<size_t>(k_Size) * k_Size * 4) return;
				// The view centre looks at the middle of the slab's shadow; the image bottom is lit ground.
				const Luminance lit = Measure(pixels, k_Size / 2 - 8, k_Size - 24, k_Size / 2 + 8, k_Size - 8, k_Size);
				Luminance centre = Measure(pixels, k_Size / 2 - 4, k_Size / 2 - 4, k_Size / 2 + 4, k_Size / 2 + 4, k_Size);
				(cascades == 1 ? SlabSingle : SlabFour) = lit.Lit > 0.0f ? centre.Lit / lit.Lit : 1.0f;
			}
			// A custom vertex shader can depend on time. Once removed, the unchanged
			// depth atlas should survive another draw, including off-camera casters.
			CustomRedrawn = render(farView, 4, pixels) > 0;
			auto& slabMesh = slab.GetComponent<MeshRendererComponent>();
			slabMesh.Material = 0;
			if (!render(farView, 4, pixels)) return;
			const auto reference = pixels;
			Reused = render(farView, 4, pixels) == 0 && pixels == reference;
			receiver.GetComponent<Transform3DComponent>().Position.y -= 1.0f;
			ReceiverReused = render(farView, 4, pixels) == 0 && pixels.size() == reference.size() && pixels != reference;
			receiver.GetComponent<Transform3DComponent>().Position.y += 1.0f;
			slabMesh.Color = Color(1, 0, 0, 1);
			TintReused = render(farView, 4, pixels) == 0 && pixels.size() == reference.size() && pixels != reference;
			slabMesh.Color = Color(1, 1, 1, 1);
			EditsRestored = render(farView, 4, pixels) == 0 && pixels == reference;
			slab.GetComponent<Transform3DComponent>().Position.x += 20.0f;
			MovementUpdated = render(farView, 4, pixels) > 0 && pixels != reference;
			slab.GetComponent<Transform3DComponent>().Position.x -= 20.0f;
			Restored = render(farView, 4, pixels) > 0 && pixels == reference;
			slabMesh.Mesh = PrimitiveMeshType::Sphere;
			MeshUpdated = render(farView, 4, pixels) > 0 && pixels != reference;
			sun.GetComponent<Transform3DComponent>().Rotation.x = -60.0f;
			LightUpdated = render(farView, 4, pixels) > 0;
			AtlasUpdated = render(farView, 1, pixels) > 0;
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		bool AdapterValid = false;
		bool Completed = false;
		bool ReceiverReused = false, TintReused = false, EditsRestored = false;
		bool CustomRedrawn = false, Reused = false, MovementUpdated = false, Restored = false;
		bool MeshUpdated = false, LightUpdated = false, AtlasUpdated = false;
		Luminance NearSingle, NearTwo, NearFour;
		uint64_t TrianglesSingle = 0, TrianglesTwo = 0, TrianglesFour = 0;
		// Brightness in the slab's shadow relative to lit ground.
		float SlabSingle = 1.0f, SlabFour = 1.0f;
	private:
		uint64_t m_SlabMaterial;
	};

	// GFX-019: nested transparent cubes with one centre, so the sorted path falls back to submission order.
	class TransparencyModeApplication final : public Application {
	public:
		struct Materials { uint64_t SortedShell, SortedCore, BlendedShell, BlendedCore, SortedSingle, BlendedSingle; };
		explicit TransparencyModeApplication(const Materials& materials) : m_Materials(materials) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke transparency modes", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		static int MaxDifference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
			if (a.size() != b.size() || a.empty()) return 255;
			int result = 0;
			for (size_t i = 0; i < a.size(); ++i) result = std::max(result, std::abs(int(a[i]) - int(b[i])));
			return result;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("transparency-modes");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup { Renderer3D& Value; ~RendererCleanup() { Value.Shutdown(); } } rendererCleanup{ renderer };
			constexpr int k_Size = 64;
			Framebuffer target(k_Size, k_Size);
			if (!renderer.Initialize() || !target.IsValid()) return;

			Camera3DView view;
			view.Position = { 0, 0, 5 };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0), glm::vec3(0, 1, 0));
			view.Projection = glm::orthoRH_ZO(-1.0f, 1.0f, -1.0f, 1.0f, 0.1f, 10.0f);
			// Cubes in the given order, all centred on the origin.
			auto render = [&](std::initializer_list<std::pair<uint64_t, float>> cubes, std::vector<uint8_t>& pixels) {
				auto scene = Scene::CreateDetachedScene("TransparencyModes");
				for (const auto& [material, scale] : cubes) {
					Entity cube = scene->CreateEmptyEntity();
					cube.AddComponent<Transform3DComponent>().Scale = glm::vec3(scale);
					auto& mesh = cube.AddComponent<MeshRendererComponent>();
					mesh.Material = material;
					mesh.CastShadows = false;
				}
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Size, k_Size);
				RenderApi::SetClearColor(Color(0, 0, 1, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.RenderScene(*scene, view);
				return target.ReadPixelsRGBA8(pixels);
			};
			std::vector<uint8_t> a, b;
			const Materials& m = m_Materials;
			if (!render({ { m.SortedSingle, 1.0f } }, a) || !render({ { m.BlendedSingle, 1.0f } }, b)) return;
			SingleLayerDifference = MaxDifference(a, b);
			if (!render({ { m.SortedShell, 1.5f }, { m.SortedCore, 1.0f } }, a) || !render({ { m.SortedCore, 1.0f }, { m.SortedShell, 1.5f } }, b)) return;
			SortedOrderDifference = MaxDifference(a, b);
			if (!render({ { m.BlendedShell, 1.5f }, { m.BlendedCore, 1.0f } }, a) || !render({ { m.BlendedCore, 1.0f }, { m.BlendedShell, 1.5f } }, b)) return;
			BlendedOrderDifference = MaxDifference(a, b);
			// Centre pixel: both layers composited over the blue clear colour.
			const uint8_t* centre = &a[(static_cast<size_t>(k_Size / 2) * k_Size + k_Size / 2) * 4];
			BlendedCentre = { centre[0], centre[1], centre[2] };
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		bool AdapterValid = false;
		bool Completed = false;
		int SingleLayerDifference = 255;
		int SortedOrderDifference = 0;
		int BlendedOrderDifference = 255;
		glm::ivec3 BlendedCentre{ 0 };
	private:
		Materials m_Materials;
	};

	// A cube on a ground slab seen from above at an angle: ambient occlusion Off, High, Low and Off again.
	class AmbientOcclusionApplication final : public Application {
	public:
		explicit AmbientOcclusionApplication(uint64_t material) : m_Material(material) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke ambient occlusion", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("ambient-occlusion");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup { Renderer3D& Value; ~RendererCleanup() { Value.Shutdown(); } } rendererCleanup{ renderer };
			constexpr int k_Size = 160;
			Framebuffer target(k_Size, k_Size);
			if (!renderer.Initialize() || !target.IsValid()) return;

			auto scene = Scene::CreateDetachedScene("AmbientOcclusion");
			auto box = [&](const glm::vec3& position, const glm::vec3& scale) {
				Entity entity = scene->CreateEmptyEntity();
				auto& transform = entity.AddComponent<Transform3DComponent>();
				transform.Position = { position.x, position.y, position.z };
				transform.Scale = { scale.x, scale.y, scale.z };
				auto& mesh = entity.AddComponent<MeshRendererComponent>();
				mesh.CastShadows = false;
				mesh.Material = m_Material;
			};
			box({ 0, -0.5f, 0 }, { 20, 1, 20 });
			box({ 0, 0.5f, 0 }, { 1, 1, 1 });
			// Ambient and sky light only: occlusion touches nothing else.
			Entity light = scene->CreateEmptyEntity();
			light.AddComponent<Transform3DComponent>();
			light.AddComponent<DirectionalLightComponent>().Intensity = 0.0f;

			Camera3DView view;
			view.Position = { 0, 3, 4 };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0), glm::vec3(0, 1, 0));
			view.Projection = glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.1f, 100.0f);
			auto pixelOf = [&](const glm::vec3& world) {
				const glm::vec4 clip = view.Projection * view.View * glm::vec4(world, 1.0f);
				const glm::vec2 ndc = glm::vec2(clip) / clip.w;
				return glm::ivec2(static_cast<int>((ndc.x * 0.5f + 0.5f) * k_Size), static_cast<int>((0.5f - ndc.y * 0.5f) * k_Size));
			};
			auto render = [&](AmbientOcclusionQualityLevel quality, std::vector<uint8_t>& pixels) {
				GraphicsSettings settings;
				settings.ShadowQuality = ShadowQualityLevel::Off;
				settings.AmbientOcclusion = quality;
				renderer.SetGraphicsSettings(settings);
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Size, k_Size);
				RenderApi::SetClearColor(Color(0, 0, 0, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.RenderScene(*scene, view);
				return target.ReadPixelsRGBA8(pixels);
			};
			auto luma = [&](const std::vector<uint8_t>& pixels, const glm::ivec2& p) {
				const uint8_t* texel = &pixels[(static_cast<size_t>(p.y) * k_Size + p.x) * 4];
				return int(texel[0]) + int(texel[1]) + int(texel[2]);
			};
			std::vector<uint8_t> off, high, low, offAgain;
			if (!render(AmbientOcclusionQualityLevel::Off, off) || !render(AmbientOcclusionQualityLevel::High, high)
				|| !render(AmbientOcclusionQualityLevel::Low, low) || !render(AmbientOcclusionQualityLevel::Off, offAgain)) {
				return;
			}
			OffRepeatDifference = MaxDifference(off, offAgain);
			// Ground just in front of the cube's base (the crease), and open ground away from it.
			const glm::ivec2 crease = pixelOf({ 0.0f, 0.0f, 0.53f });
			const glm::ivec2 open = pixelOf({ -1.5f, 0.0f, 1.5f });
			for (const glm::ivec2& pixel : { crease, open }) {
				REQUIRE(glm::all(glm::greaterThanEqual(pixel, glm::ivec2(0))));
				REQUIRE(glm::all(glm::lessThan(pixel, glm::ivec2(k_Size))));
			}
			CreaseOff = luma(off, crease);
			CreaseHigh = luma(high, crease);
			CreaseLow = luma(low, crease);
			OpenDifference = std::abs(luma(off, open) - luma(high, open));
			for (size_t i = 0; i + 3 < off.size(); i += 4) {
				for (size_t c = 0; c < 3; ++c) Brightened = std::max(Brightened, int(high[i + c]) - int(off[i + c]));
			}
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		static int MaxDifference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
			if (a.size() != b.size() || a.empty()) return 255;
			int result = 0;
			for (size_t i = 0; i < a.size(); ++i) result = std::max(result, std::abs(int(a[i]) - int(b[i])));
			return result;
		}

		bool AdapterValid = false;
		bool Completed = false;
		int OffRepeatDifference = 255;
		int CreaseOff = 0, CreaseHigh = 0, CreaseLow = 0;
		int OpenDifference = 255;
		int Brightened = 0;
	private:
		uint64_t m_Material = 0;
	};

	// Half a slab over grey ground under a vertical sun, seen from below the slab: width of its shadow edge on the ground
	// for a low and a high slab, with the sun's Angular Size and the Soft Shadows setting on and off.
	class SoftShadowApplication final : public Application {
	public:
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke soft shadows", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("soft-shadows");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup { Renderer3D& Value; ~RendererCleanup() { Value.Shutdown(); } } rendererCleanup{ renderer };
			constexpr int k_Size = 320;
			Framebuffer target(k_Size, k_Size);
			if (!renderer.Initialize() || !target.IsValid()) return;

			Camera3DView view;
			view.Position = { 0, 0.8f, 7 };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0, 0, 2), glm::vec3(0, 1, 0));
			view.Projection = glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.1f, 100.0f);
			auto render = [&](float height, float angularSize, SoftShadowsQualityLevel quality, int cascades, std::vector<uint8_t>& pixels) {
				auto scene = Scene::CreateDetachedScene("SoftShadows");
				auto box = [&](const glm::vec3& position, const glm::vec3& scale) {
					Entity entity = scene->CreateEmptyEntity();
					auto& transform = entity.AddComponent<Transform3DComponent>();
					transform.Position = { position.x, position.y, position.z };
					transform.Scale = { scale.x, scale.y, scale.z };
					entity.AddComponent<MeshRendererComponent>();
				};
				box({ 0, -0.5f, 0 }, { 30, 1, 30 });
				box({ -4, height, 0 }, { 8, 0.1f, 30 });
				Entity light = scene->CreateEmptyEntity();
				light.AddComponent<Transform3DComponent>().Rotation = { -90.0f, 0.0f, 0.0f };
				auto& sun = light.AddComponent<DirectionalLightComponent>();
				sun.Intensity = 1.0f;
				sun.AngularSize = angularSize;
				GraphicsSettings settings;
				settings.ShadowQuality = ShadowQualityLevel::High;
				settings.ShadowDistance = 20.0f;
				settings.ShadowCascades = cascades;
				settings.SoftShadows = quality;
				renderer.SetGraphicsSettings(settings);
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Size, k_Size);
				RenderApi::SetClearColor(Color(0, 0, 0, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.RenderScene(*scene, view);
				return target.ReadPixelsRGBA8(pixels);
			};
			auto edgeWidth = [&](const std::vector<uint8_t>& pixels) {
				std::vector<int> line;
				for (float x = -1.2f; x <= 1.2f; x += 0.01f) {
					const glm::vec4 clip = view.Projection * view.View * glm::vec4(x, 0.0f, 2.0f, 1.0f);
					const glm::vec2 ndc = glm::vec2(clip) / clip.w;
					const size_t px = static_cast<size_t>((ndc.x * 0.5f + 0.5f) * k_Size), py = static_cast<size_t>((0.5f - ndc.y * 0.5f) * k_Size);
					line.push_back(pixels[(py * k_Size + px) * 4]);
				}
				const int dark = line.front(), lit = line.back();
				Contrast = std::min(Contrast, lit - dark);
				Lines.push_back(std::to_string(dark) + " " + std::to_string(line[line.size() / 2]) + " " + std::to_string(lit));
				int inside = 0;
				for (int value : line) inside += value > dark + (lit - dark) * 0.15f && value < lit - (lit - dark) * 0.15f;
				return inside * 0.01f;
			};
			std::vector<uint8_t> low, high;
			for (int cascades : { 1, 3 }) {
				for (auto quality : { SoftShadowsQualityLevel::Low, SoftShadowsQualityLevel::High }) {
					if (!render(1.0f, 5.0f, quality, cascades, low) || !render(8.0f, 5.0f, quality, cascades, high)) return;
					Results.push_back({ edgeWidth(low), edgeWidth(high) });
				}
				if (!render(8.0f, 5.0f, SoftShadowsQualityLevel::Off, cascades, low) || !render(8.0f, 0.0f, SoftShadowsQualityLevel::High, cascades, high)) return;
				HardWidth = std::max(HardWidth, edgeWidth(low));
				OffIdentical = OffIdentical && low == high;
			}
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		struct Result { float Low, High; };
		bool AdapterValid = false;
		bool Completed = false;
		bool OffIdentical = true;
		int Contrast = 255;
		float HardWidth = 0.0f;
		std::vector<Result> Results;
		std::vector<std::string> Lines;  // red below the slab, at its edge and in the open
	};

	// A small white cube lit from the front, with bloom: under a light of 20 or 200 it looks equally white on screen.
	class HdrSceneColorApplication final : public Application {
	public:
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke HDR scene color", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("hdr-scene-color");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup { Renderer3D& Value; ~RendererCleanup() { Value.Shutdown(); } } rendererCleanup{ renderer };
			constexpr int k_Size = 320;
			Framebuffer target(k_Size, k_Size);
			if (!renderer.Initialize() || !target.IsValid()) return;

			Camera3DView view;
			view.Position = { 0, 0, 6 };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0), glm::vec3(0, 1, 0));
			view.Projection = glm::perspectiveRH_ZO(glm::radians(40.0f), 1.0f, 0.1f, 100.0f);
			auto render = [&](float light, bool hdr, bool bloom, ToneMappingMode toneMapping, AntiAliasingMode antiAliasing, std::vector<uint8_t>& pixels) {
				auto scene = Scene::CreateDetachedScene("HdrSceneColor");
				Entity cube = scene->CreateEmptyEntity();
				cube.AddComponent<Transform3DComponent>().Rotation = { 0.0f, 0.0f, 20.0f };
				cube.AddComponent<MeshRendererComponent>();
				Entity sun = scene->CreateEmptyEntity();
				sun.AddComponent<Transform3DComponent>();
				auto& directional = sun.AddComponent<DirectionalLightComponent>();
				directional.Intensity = light;
				directional.CastShadows = false;
				PostProcessing2DComponent effects;
				effects.Bloom.Enabled = bloom;
				effects.Bloom.Intensity = 0.05f;
				effects.Vignette.Enabled = !bloom;
				effects.Vignette.Intensity = 0.0f;
				GraphicsSettings settings;
				settings.HdrSceneColor = hdr;
				settings.ToneMapping = toneMapping;
				settings.AntiAliasing = antiAliasing;
				renderer.SetGraphicsSettings(settings);
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Size, k_Size);
				if (!renderer.BeginPostProcess(&effects, Color(0, 0, 0, 1))) return false;
				renderer.RenderScene(*scene, view);
				renderer.EndPostProcess();
				return target.ReadPixelsRGBA8(pixels);
			};
			auto at = [](const std::vector<uint8_t>& pixels, int x, int y) { return static_cast<int>(pixels[(y * k_Size + x) * 4]); };
			std::vector<uint8_t> weak, strong, plain, hdrPlain;
			for (auto mode : { ToneMappingMode::None, ToneMappingMode::ACES }) {
				for (auto aa : { AntiAliasingMode::Off, AntiAliasingMode::MSAA4x }) {
					Result result;
					if (!render(20.0f, false, true, mode, aa, weak) || !render(200.0f, false, true, mode, aa, strong)) return;
					// Beside the cube, which spans about 74 pixels around the middle.
					result.PlainWeak = at(weak, 210, 160);
					result.PlainStrong = at(strong, 210, 160);
					if (!render(20.0f, true, true, mode, aa, weak) || !render(200.0f, true, true, mode, aa, strong)) return;
					result.HdrWeak = at(weak, 210, 160);
					result.HdrStrong = at(strong, 210, 160);
					result.Center = std::min(at(weak, 160, 160), at(strong, 160, 160));
					for (float light : { 1.0f, 1000.0f }) {
						if (!render(light, false, false, mode, aa, plain) || !render(light, true, false, mode, aa, hdrPlain)) return;
						for (size_t i = 0; i < plain.size(); ++i) {
							const int difference = std::abs(static_cast<int>(plain[i]) - static_cast<int>(hdrPlain[i]));
							// Edge pixels average light above white with MSAA, so only the image without it has to match exactly.
							if (aa == AntiAliasingMode::Off || (light < 2.0f && mode == ToneMappingMode::ACES)) Difference = std::max(Difference, difference);
						}
					}
					Results.push_back(result);
				}
			}
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		struct Result { int PlainWeak = 0, PlainStrong = 0, HdrWeak = 0, HdrStrong = 0, Center = 0; };
		bool AdapterValid = false;
		bool Completed = false;
		int Difference = 0;
		std::vector<Result> Results;
	};

	// A wall in fog with a sun from above, half of it blocked by a roof, or with one point light.
	class VolumetricFogApplication final : public Application {
	public:
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke volumetric fog", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("volumetric-fog");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup { Renderer3D& Value; ~RendererCleanup() { Value.Shutdown(); } } rendererCleanup{ renderer };
			constexpr int k_Size = 256;
			Framebuffer target(k_Size, k_Size);
			if (!renderer.Initialize() || !target.IsValid()) return;

			struct Setup {
				bool Sun = true;
				float Density = 0.1f;
				float HeightFalloff = 0.0f;
				VolumetricFogQualityLevel Quality = VolumetricFogQualityLevel::High;
				AntiAliasingMode AntiAliasing = AntiAliasingMode::Off;
				bool Fog = true;
			};
			auto render = [&](const Setup& setup, std::vector<uint8_t>& pixels) {
				auto scene = Scene::CreateDetachedScene("VolumetricFog");
				auto box = [&](glm::vec3 position, glm::vec3 scale) {
					Entity entity = scene->CreateEmptyEntity();
					auto& transform = entity.AddComponent<Transform3DComponent>();
					transform.Position = position;
					transform.Scale = scale;
					entity.AddComponent<MeshRendererComponent>().Color = Color(0.2f, 0.2f, 0.2f, 1.0f);
				};
				box({ 0, 0, -6 }, { 40, 40, 1 });
				if (setup.Sun) box({ -10, 8, 0 }, { 20, 1, 20 });
				Entity light = scene->CreateEmptyEntity();
				auto& transform = light.AddComponent<Transform3DComponent>();
				if (setup.Sun) {
					transform.Rotation = { -90.0f, 0.0f, 0.0f };
					auto& sun = light.AddComponent<DirectionalLightComponent>();
					sun.Ambient = Color(0, 0, 0, 1);
					sun.Intensity = 3.0f;
				}
				else {
					auto& lamp = light.AddComponent<PointLightComponent>();
					lamp.Range = 3.0f;
					lamp.Intensity = 4.0f;
				}
				Camera3DComponent camera;
				camera.FieldOfView = 50.0f;
				camera.FarClip = 100.0f;
				camera.Background = CameraBackground::SolidColor;
				camera.SkyAmbient = 0.0f;
				camera.VolumetricFog = setup.Fog;
				camera.VolumetricDensity = setup.Density;
				camera.VolumetricHeightFalloff = setup.HeightFalloff;
				camera.VolumetricAnisotropy = 0.0f;
				const Camera3DView view = Renderer3D::MakeView(glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, 8)), camera, 1.0f);
				GraphicsSettings settings;
				settings.VolumetricFog = setup.Quality;
				settings.AntiAliasing = setup.AntiAliasing;
				renderer.SetGraphicsSettings(settings);
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Size, k_Size);
				RenderApi::SetClearColor(Color(0, 0, 0, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				const bool post = renderer.BeginPostProcess(nullptr, Color(0, 0, 0, 1), &view.Environment);
				Redirected = post;
				renderer.RenderScene(*scene, view);
				if (post) renderer.EndPostProcess();
				return target.ReadPixelsRGBA8(pixels);
			};
			auto at = [](const std::vector<uint8_t>& pixels, int x, int y) { return static_cast<int>(pixels[(y * k_Size + x) * 4]); };
			std::vector<uint8_t> plain, image;
			if (!render({ .Fog = false }, plain)) return;
			OffRedirected = Redirected;
			for (const Setup& off : { Setup{ .Density = 0.0f }, Setup{ .Quality = VolumetricFogQualityLevel::Off } }) {
				if (!render(off, image)) return;
				OffRedirected = OffRedirected || Redirected;
				for (size_t i = 0; i < plain.size(); ++i) OffDifference = std::max(OffDifference, std::abs(int(plain[i]) - int(image[i])));
			}
			for (auto quality : { VolumetricFogQualityLevel::Low, VolumetricFogQualityLevel::High }) {
				for (auto aa : { AntiAliasingMode::Off, AntiAliasingMode::MSAA4x }) {
					Result result;
					if (!render({ .Quality = quality, .AntiAliasing = aa }, image)) return;
					result.Shaded = at(image, 40, 128) - at(plain, 40, 128);
					result.Sunlit = at(image, 216, 128) - at(plain, 216, 128);
					if (!render({ .Sun = false, .Quality = quality, .AntiAliasing = aa }, image)) return;
					result.Lamp = at(image, 128, 128);
					result.BesideLamp = at(image, 20, 128);
					Results.push_back(result);
				}
			}
			// The falloff thins the fog above y = 0 only.
			std::vector<uint8_t> layered;
			if (!render({}, image) || !render({ .HeightFalloff = 2.0f }, layered)) return;
			AboveEven = at(image, 216, 40); AboveLayered = at(layered, 216, 40);
			BelowEven = at(image, 216, 200); BelowLayered = at(layered, 216, 200);
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		struct Result { int Shaded = 0, Sunlit = 0, Lamp = 0, BesideLamp = 0; };
		bool AdapterValid = false;
		bool Completed = false;
		bool Redirected = false;
		bool OffRedirected = false;
		int OffDifference = 0;
		int AboveEven = 0, AboveLayered = 0, BelowEven = 0, BelowLayered = 0;
		std::vector<Result> Results;
	};

	// A panel under a vertical sun whose shader discards one half: only the other half may shade the ground.
	class CutoutShadowApplication final : public Application {
	public:
		explicit CutoutShadowApplication(uint64_t material) : m_Material(material) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke cutout shadows", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("cutout-shadows");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup { Renderer3D& Value; ~RendererCleanup() { Value.Shutdown(); } } rendererCleanup{ renderer };
			constexpr int k_Size = 160;
			Framebuffer target(k_Size, k_Size);
			if (!renderer.Initialize() || !target.IsValid()) return;

			auto scene = Scene::CreateDetachedScene("CutoutShadows");
			auto box = [&](const glm::vec3& position, const glm::vec3& scale, uint64_t material) {
				Entity entity = scene->CreateEmptyEntity();
				auto& transform = entity.AddComponent<Transform3DComponent>();
				transform.Position = { position.x, position.y, position.z };
				transform.Scale = { scale.x, scale.y, scale.z };
				entity.AddComponent<MeshRendererComponent>().Material = material;
			};
			box({ 0, -0.5f, 0 }, { 20, 1, 20 }, 0);
			box({ 0, 3, 0 }, { 4, 0.1f, 2 }, m_Material);
			Entity light = scene->CreateEmptyEntity();
			light.AddComponent<Transform3DComponent>().Rotation = { -90.0f, 0.0f, 0.0f };
			light.AddComponent<DirectionalLightComponent>().Intensity = 1.0f;

			Camera3DView view;
			view.Position = { 0, 1.5f, 8 };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0), glm::vec3(0, 1, 0));
			view.Projection = glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.1f, 100.0f);
			std::vector<uint8_t> pixels;
			auto luma = [&](const glm::vec3& world) {
				const glm::vec4 clip = view.Projection * view.View * glm::vec4(world, 1.0f);
				const glm::vec2 ndc = glm::vec2(clip) / clip.w;
				const size_t x = static_cast<size_t>((ndc.x * 0.5f + 0.5f) * k_Size), y = static_cast<size_t>((0.5f - ndc.y * 0.5f) * k_Size);
				const uint8_t* texel = &pixels[(y * k_Size + x) * 4];
				return int(texel[0]) + int(texel[1]) + int(texel[2]);
			};
			for (int cascades : { 1, 2 }) {
				GraphicsSettings settings;
				settings.ShadowQuality = ShadowQualityLevel::High;
				settings.ShadowCascades = cascades;
				settings.AmbientOcclusion = AmbientOcclusionQualityLevel::High;
				renderer.SetGraphicsSettings(settings);
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Size, k_Size);
				RenderApi::SetClearColor(Color(0, 0, 0, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.RenderScene(*scene, view);
				if (!target.ReadPixelsRGBA8(pixels)) return;
				Results.push_back({ luma({ -1, 0, 0 }), luma({ 1, 0, 0 }), luma({ 3, 0, 0 }) });
			}
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		struct Result { int Kept, Cut, Open; };
		bool AdapterValid = false;
		bool Completed = false;
		std::vector<Result> Results;
	private:
		uint64_t m_Material = 0;
	};

	// A glowing red wall standing on grey ground, lit by ambient light only: indirect light Off, High (twice: the first
	// frame only fills the history) and Off again.
	class IndirectDiffuseApplication final : public Application {
	public:
		IndirectDiffuseApplication(uint64_t ground, uint64_t wall) : m_Ground(ground), m_Wall(wall) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke indirect light", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("indirect-diffuse");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup { Renderer3D& Value; ~RendererCleanup() { Value.Shutdown(); } } rendererCleanup{ renderer };
			constexpr int k_Size = 160;
			Framebuffer target(k_Size, k_Size);
			if (!renderer.Initialize() || !target.IsValid()) return;

			auto scene = Scene::CreateDetachedScene("IndirectDiffuse");
			auto box = [&](const glm::vec3& position, const glm::vec3& scale, uint64_t material) {
				Entity entity = scene->CreateEmptyEntity();
				auto& transform = entity.AddComponent<Transform3DComponent>();
				transform.Position = { position.x, position.y, position.z };
				transform.Scale = { scale.x, scale.y, scale.z };
				auto& mesh = entity.AddComponent<MeshRendererComponent>();
				mesh.CastShadows = false;
				mesh.Material = material;
			};
			box({ 0, -0.5f, 0 }, { 30, 1, 30 }, m_Ground);
			box({ 0, 1.0f, -1.0f }, { 4, 2, 0.4f }, m_Wall);
			Entity light = scene->CreateEmptyEntity();
			light.AddComponent<Transform3DComponent>();
			light.AddComponent<DirectionalLightComponent>().Intensity = 0.0f;

			Camera3DView view;
			view.Position = { 0, 2.5f, 4 };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0, 0, -0.5f), glm::vec3(0, 1, 0));
			view.Projection = glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 100.0f);
			auto pixelOf = [&](const glm::vec3& world) {
				const glm::vec4 clip = view.Projection * view.View * glm::vec4(world, 1.0f);
				const glm::vec2 ndc = glm::vec2(clip) / clip.w;
				return glm::ivec2(static_cast<int>((ndc.x * 0.5f + 0.5f) * k_Size), static_cast<int>((0.5f - ndc.y * 0.5f) * k_Size));
			};
			auto render = [&](IndirectDiffuseQualityLevel quality, std::vector<uint8_t>& pixels) {
				GraphicsSettings settings;
				settings.ShadowQuality = ShadowQualityLevel::Off;
				settings.IndirectDiffuse = quality;
				settings.IndirectDiffuseRadius = 2.0f;
				renderer.SetGraphicsSettings(settings);
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Size, k_Size);
				RenderApi::SetClearColor(Color(0, 0, 0, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.RenderScene(*scene, view);
				return target.ReadPixelsRGBA8(pixels);
			};
			std::vector<uint8_t> off, first, high, offAgain;
			if (!render(IndirectDiffuseQualityLevel::Off, off) || !render(IndirectDiffuseQualityLevel::High, first)
				|| !render(IndirectDiffuseQualityLevel::High, high) || !render(IndirectDiffuseQualityLevel::Off, offAgain)) {
				return;
			}
			OffRepeatDifference = MaxDifference(off, offAgain);
			FirstFrameDifference = MaxDifference(off, first);
			auto texel = [&](const std::vector<uint8_t>& pixels, const glm::ivec2& p) {
				const uint8_t* value = &pixels[(static_cast<size_t>(p.y) * k_Size + p.x) * 4];
				return glm::ivec3(value[0], value[1], value[2]);
			};
			// Ground right in front of the wall, and open ground 3.1 m from it (beyond the 2 m radius).
			const glm::ivec2 beside = pixelOf({ 0.0f, 0.0f, -0.55f });
			const glm::ivec2 open = pixelOf({ -1.2f, 0.0f, 2.3f });
			for (const glm::ivec2& pixel : { beside, open }) {
				REQUIRE(glm::all(glm::greaterThanEqual(pixel, glm::ivec2(0))));
				REQUIRE(glm::all(glm::lessThan(pixel, glm::ivec2(k_Size))));
			}
			NearOff = texel(off, beside);
			NearHigh = texel(high, beside);
			const glm::ivec3 openDelta = glm::abs(texel(high, open) - texel(off, open));
			OpenDifference = std::max({ openDelta.x, openDelta.y, openDelta.z });
			Darkened = 0;
			for (size_t i = 0; i + 3 < off.size(); i += 4) {
				for (size_t c = 0; c < 3; ++c) Darkened = std::max(Darkened, int(off[i + c]) - int(high[i + c]));
			}
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		static int MaxDifference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
			if (a.size() != b.size() || a.empty()) return 255;
			int result = 0;
			for (size_t i = 0; i < a.size(); ++i) result = std::max(result, std::abs(int(a[i]) - int(b[i])));
			return result;
		}

		bool AdapterValid = false;
		bool Completed = false;
		int OffRepeatDifference = 255;
		int FirstFrameDifference = 255;
		glm::ivec3 NearOff{ 0 }, NearHigh{ 0 };
		int OpenDifference = 255;
		int Darkened = 255;
	private:
		uint64_t m_Ground = 0;
		uint64_t m_Wall = 0;
	};

	// A spot and a point light over a ground plane, each with a slab between light and ground; shadows on and off.
	class LocalShadowApplication final : public Application {
	public:
		explicit LocalShadowApplication(uint64_t slabMaterial) : m_SlabMaterial(slabMaterial) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke local shadows", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("local-shadows");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup {
				Renderer3D& Value;
				~RendererCleanup() { Value.Shutdown(); }
			} rendererCleanup{ renderer };
			constexpr int k_Size = 256;
			Framebuffer target(k_Size, k_Size);
			if (!renderer.Initialize() || !target.IsValid()) return;
			GraphicsSettings settings;
			settings.ShadowQuality = ShadowQualityLevel::Medium;
			renderer.SetGraphicsSettings(settings);

			auto scene = Scene::CreateDetachedScene("LocalShadows");
			auto box = [&](const glm::vec3& position, const glm::vec3& scale, bool castShadows, uint64_t material = 0) {
				Entity entity = scene->CreateEmptyEntity();
				auto& transform = entity.AddComponent<Transform3DComponent>();
				transform.Position = { position.x, position.y, position.z };
				transform.Scale = { scale.x, scale.y, scale.z };
				auto& mesh = entity.AddComponent<MeshRendererComponent>();
				mesh.CastShadows = castShadows;
				mesh.Material = material;
				return entity;
			};
			box({ 0, -0.5f, 0 }, { 40, 1, 40 }, false);
			// Slabs halfway between light and ground, 2 m towards +z: their shadows fall around z = 4.
			Entity spotSlab = box({ -4, 2.5f, 2 }, { 1.2f, 0.2f, 1.2f }, true, m_SlabMaterial);
			box({ 4, 2.5f, 2 }, { 1.2f, 0.2f, 1.2f }, true);
			Entity spotEntity = scene->CreateEmptyEntity();
			auto& spotTransform = spotEntity.AddComponent<Transform3DComponent>();
			spotTransform.Position = { -4, 5, 0 };
			spotTransform.Rotation = { -90, 0, 0 };
			auto& spot = spotEntity.AddComponent<SpotLightComponent>();
			spot.Intensity = 40.0f;
			spot.InnerAngle = 50.0f;
			spot.OuterAngle = 60.0f;
			spot.Range = 15.0f;
			Entity pointEntity = scene->CreateEmptyEntity();
			pointEntity.AddComponent<Transform3DComponent>().Position = { 4, 5, 0 };
			auto& point = pointEntity.AddComponent<PointLightComponent>();
			point.Intensity = 40.0f;
			point.Range = 15.0f;
			// Dim flat ambient only, so the local lights dominate the ground.
			Entity sun = scene->CreateEmptyEntity();
			sun.AddComponent<Transform3DComponent>().Rotation = { -90, 0, 0 };
			auto& sunLight = sun.AddComponent<DirectionalLightComponent>();
			sunLight.Intensity = 0.0f;
			sunLight.CastShadows = false;
			sunLight.Ambient = Color(0.05f, 0.05f, 0.05f, 1.0f);

			Camera3DView view;
			view.Position = { 0, 20, 0.01f };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0), glm::vec3(0, 1, 0));
			view.Projection = glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.1f, 100.0f);
			const glm::mat4 viewProjection = view.Projection * view.View;
			auto luminanceAt = [&](const std::vector<uint8_t>& pixels, const glm::vec3& world) {
				const glm::vec4 clip = viewProjection * glm::vec4(world, 1.0f);
				const int x = std::clamp(static_cast<int>((clip.x / clip.w * 0.5f + 0.5f) * k_Size), 2, k_Size - 3);
				const int y = std::clamp(static_cast<int>((0.5f - clip.y / clip.w * 0.5f) * k_Size), 2, k_Size - 3);
				float sum = 0.0f;
				for (int dy = -2; dy <= 2; ++dy) {
					for (int dx = -2; dx <= 2; ++dx) {
						const uint8_t* p = &pixels[(static_cast<size_t>(y + dy) * k_Size + (x + dx)) * 4];
						sum += (0.2126f * p[0] + 0.7152f * p[1] + 0.0722f * p[2]) / 255.0f;
					}
				}
				return sum / 25.0f;
			};
			auto render = [&](Readings& probe) {
				std::vector<uint8_t> pixels;
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Size, k_Size);
				RenderApi::SetClearColor(Color(0, 0, 0, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.RenderScene(*scene, view);
				if (!target.ReadPixelsRGBA8(pixels) || pixels.size() != static_cast<size_t>(k_Size) * k_Size * 4) return false;
				probe.Spot = luminanceAt(pixels, { -4, 0, 4 });
				probe.SpotLit = luminanceAt(pixels, { -4, 0, -2.5f });
				probe.Point = luminanceAt(pixels, { 4, 0, 4 });
				probe.PointLit = luminanceAt(pixels, { 4, 0, -2.5f });
				return true;
			};
			if (!render(Off)) return;
			spot.CastShadows = true;
			point.CastShadows = true;
			const uint64_t trianglesBefore = renderer.GetGeometryTotals().ShadowTriangles;
			if (!render(On)) return;
			ShadowTriangles = renderer.GetGeometryTotals().ShadowTriangles - trianglesBefore;
			Stats = renderer.GetLocalShadowStats();
			// Over budget: a second shadowed point light farther from the camera (in view, out of the probes' reach)
			// keeps the nearer lights' maps.
			Entity extra = scene->CreateEmptyEntity();
			extra.AddComponent<Transform3DComponent>().Position = { 0, 3, -8 };
			auto& extraLight = extra.AddComponent<PointLightComponent>();
			extraLight.CastShadows = true;
			extraLight.Range = 4.0f;
			if (!render(OverBudget)) return;
			OverBudgetStats = renderer.GetLocalShadowStats();
			// Toggling and reusing lights across frames: maps and tiles are recycled.
			extra.AddComponent<DisabledTag>();
			pointEntity.AddComponent<DisabledTag>();
			if (!render(Toggled)) return;
			ToggledStats = renderer.GetLocalShadowStats();
			pointEntity.RemoveComponent<DisabledTag>();
			if (!render(Reenabled)) return;

			spotSlab.GetComponent<MeshRendererComponent>().Material = 0;
			Readings first, repeated, moved;
			if (!render(first)) return;
			const auto triangles = renderer.GetGeometryTotals().ShadowTriangles;
			if (!render(repeated)) return;
			Reused = renderer.GetGeometryTotals().ShadowTriangles == triangles
				&& first.Spot == repeated.Spot && first.Point == repeated.Point;
			pointEntity.GetComponent<Transform3DComponent>().Position.x += 2.0f;
			if (!render(moved)) return;
			LightUpdated = renderer.GetGeometryTotals().ShadowTriangles > triangles && moved.Point != first.Point;
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		bool AdapterValid = false;
		bool Completed = false;
		struct Readings { float Spot = 0, SpotLit = 0, Point = 0, PointLit = 0; };
		bool Reused = false, LightUpdated = false;
		Readings Off, On, OverBudget, Toggled, Reenabled;
		LocalShadowStats Stats, OverBudgetStats, ToggledStats;
		uint64_t ShadowTriangles = 0;
	private:
		uint64_t m_SlabMaterial;
	};

	class GpuBaselineApplication final : public Application {
	public:
		explicit GpuBaselineApplication(bool preflight, bool precision = false) : m_Preflight(preflight), m_Precision(precision) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke GPU evidence", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter(m_Preflight ? "preflight" : m_Precision ? "precision" : "basics");
			if (!AdapterValid || m_Preflight) return;
			Framebuffer target(64, 64);
			if (!target.IsValid()) return;
			auto clear = [&] {
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, 64, 64);
				RenderApi::SetClearColor(Color(0, 0, 1, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
			};
			{
				Renderer2D renderer;
				renderer.Initialize();
				struct Cleanup { Renderer2D& Value; ~Cleanup() { Value.Shutdown(); } } cleanup{ renderer };
				renderer.SetPostProcessingEnabled(false);
				const uint8_t white[] = { 255, 255, 255, 255 };
				const uint64_t texture = TextureManager::CreateRuntimeTexture(1, 1, white, Filter::Point);
				if (!texture) return;
				auto scene = Scene::CreateDetachedScene("GPU sprite baseline");
				Entity entity = scene->CreateEmptyEntity();
				entity.AddComponent<Transform2DComponent>();
				auto& sprite = entity.AddComponent<SpriteRendererComponent>();
				sprite.TextureHandle = TextureManager::LoadTextureByUUID(texture);
				sprite.Color = Color(1, 0, 0, 1);
				clear();
				renderer.RenderSceneWithVP(*scene, glm::orthoRH_ZO(-1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f),
					AABB({ -1, -1 }, { 1, 1 }));
				std::vector<uint8_t> pixels;
				target.ReadPixelsRGBA8(pixels);
				auto reference = GpuTestEvidence::Solid(64, 64, { 0, 0, 255, 255 });
				GpuTestEvidence::Rectangle(reference, 64, 16, 16, 48, 48, { 255, 0, 0, 255 });
				SpriteCorrect = GpuTestEvidence::Compare("sprite2d", 64, 64, pixels, reference);
				TextureManager::DestroyRuntimeTexture(texture);
			}
			{
				Renderer3D renderer;
				struct Cleanup { Renderer3D& Value; ~Cleanup() { Value.Shutdown(); } } cleanup{ renderer };
				if (!renderer.Initialize()) return;
				auto scene = Scene::CreateDetachedScene("GPU depth baseline");
				Entity root = scene->CreateEmptyEntity();
				root.AddComponent<Transform3DComponent>();
				std::vector<Entity> cubes;
				for (int index = 0; index < 2; ++index) {
					Entity cube = scene->CreateEmptyEntity();
					cubes.push_back(cube);
					cube.SetParent(root);
					auto& transform = cube.AddComponent<Transform3DComponent>();
					transform.Position.z = index == 0 ? 0.0f : -1.0f;
					transform.Scale = glm::vec3(index == 0 ? 1.0f : 1.5f);
					auto& mesh = cube.AddComponent<MeshRendererComponent>();
					mesh.Lit = false;
					mesh.CastShadows = false;
					mesh.Color = index == 0 ? Color(1, 0, 0, 1) : Color(0, 1, 0, 1);
				}
				Camera3DView view;
				view.Position = { 0, 0, 5 };
				view.View = glm::lookAtRH(view.Position, glm::vec3(0), glm::vec3(0, 1, 0));
				view.Projection = glm::orthoRH_ZO(-1.0f, 1.0f, -1.0f, 1.0f, 0.1f, 10.0f);
				clear();
				renderer.RenderScene(*scene, view);
				std::vector<uint8_t> pixels;
				target.ReadPixelsRGBA8(pixels);
				auto reference = GpuTestEvidence::Solid(64, 64, { 0, 0, 255, 255 });
				GpuTestEvidence::Rectangle(reference, 64, 8, 8, 56, 56, { 0, 255, 0, 255 });
				GpuTestEvidence::Rectangle(reference, 64, 16, 16, 48, 48, { 255, 0, 0, 255 });
				DepthCorrect = GpuTestEvidence::Compare("depth3d", 64, 64, pixels, reference);
				if (!m_Precision) {
					MeshOutline3D outline{ scene.get(), { cubes[1].GetHandle() }, Color(1, 1, 0, 1) };
					view.Outline = &outline;
					auto& rear = cubes[1].GetComponent<Transform3DComponent>();
					rear.Scale = glm::vec3(0.5f);
					clear();
					renderer.RenderScene(*scene, view);
					target.ReadPixelsRGBA8(pixels);
					auto hidden = GpuTestEvidence::Solid(64, 64, { 0, 0, 255, 255 });
					GpuTestEvidence::Rectangle(hidden, 64, 16, 16, 48, 48, { 255, 0, 0, 255 });
					OutlineCorrect = GpuTestEvidence::Compare("outline-hidden", 64, 64, pixels, hidden);

					// Two overlapping instances form a step. Only their combined perimeter should be outlined.
					outline.Entities.insert(cubes[0].GetHandle());
					rear.Position.x = 0.5f;
					clear();
					renderer.RenderScene(*scene, view);
					target.ReadPixelsRGBA8(pixels);
					auto expected = hidden;
					GpuTestEvidence::Rectangle(expected, 64, 48, 24, 56, 40, { 0, 255, 0, 255 });
					auto inside = [](int x, int y) {
						return (x >= 16 && x < 48 && y >= 16 && y < 48) || (x >= 48 && x < 56 && y >= 24 && y < 40);
					};
					for (int y = 0; y < 64; ++y) {
						for (int x = 0; x < 64; ++x) {
							if (inside(x, y)) continue;
							const bool edge = inside(x - 1, y) || inside(x + 1, y) || inside(x, y - 1) || inside(x, y + 1);
							const bool corner = inside(x - 1, y - 1) || inside(x + 1, y - 1) || inside(x - 1, y + 1) || inside(x + 1, y + 1);
							if (edge || corner) {
								const uint8_t amount = edge ? 255 : 106;
								GpuTestEvidence::Rectangle(expected, 64, x, y, x + 1, y + 1, { amount, amount, uint8_t(255 - amount), 255 });
							}
						}
					}
					OutlineCorrect &= GpuTestEvidence::Compare("outline-step", 64, 64, pixels, expected);
					GraphicsSettings settings;
					settings.AntiAliasing = AntiAliasingMode::MSAA4x;
					renderer.SetGraphicsSettings(settings);
					clear();
					if (!renderer.BeginPostProcess(nullptr, Color(0, 0, 1, 1))) return;
					renderer.RenderScene(*scene, view);
					renderer.EndPostProcess();
					target.ReadPixelsRGBA8(pixels);
					OutlineCorrect &= GpuTestEvidence::Compare("outline-msaa", 64, 64, pixels, expected);
					view.Outline = nullptr;

					// MSAA draws the sky and the meshes in one pass; pixel-aligned cubes must come out as without it.
					view.Environment.Background = CameraBackground::Skybox;
					view.Environment.SkyTop = view.Environment.SkyHorizon = view.Environment.SkyGround = Color(1, 0, 1, 1);
					std::vector<uint8_t> images[2];
					for (int multisampled = 0; multisampled < 2; ++multisampled) {
						settings.AntiAliasing = multisampled ? AntiAliasingMode::MSAA4x : AntiAliasingMode::Off;
						renderer.SetGraphicsSettings(settings);
						clear();
						if (renderer.BeginPostProcess(nullptr, Color(0, 0, 1, 1)) != (multisampled == 1)) return;
						renderer.RenderSky(view, scene.get());
						renderer.RenderScene(*scene, view);
						if (multisampled) renderer.EndPostProcess();
						target.ReadPixelsRGBA8(images[multisampled]);
					}
					auto sky = GpuTestEvidence::Solid(64, 64, { 255, 0, 255, 255 });
					GpuTestEvidence::Rectangle(sky, 64, 48, 24, 56, 40, { 0, 255, 0, 255 });
					GpuTestEvidence::Rectangle(sky, 64, 16, 16, 48, 48, { 255, 0, 0, 255 });
					SkyCorrect = GpuTestEvidence::Compare("sky-direct", 64, 64, images[0], sky)
						&& GpuTestEvidence::Compare("sky-msaa", 64, 64, images[1], sky);

					// The same renderer and camera must pick up edits after a steady frame.
					settings.AntiAliasing = AntiAliasingMode::Off;
					renderer.SetGraphicsSettings(settings);
					view.Environment = {};
					rear.Position.x = 0.0f;
					rear.Scale = glm::vec3(1.5f);
					auto checkFrame = [&](const char* name, const std::vector<uint8_t>& expectedPixels) {
						Transform3DHierarchySystem::Propagate(*scene);
						clear();
						renderer.RenderScene(*scene, view);
						target.ReadPixelsRGBA8(pixels);
						return GpuTestEvidence::Compare(name, 64, 64, pixels, expectedPixels);
					};
					ReuseCorrect = checkFrame("primitive-initial", reference);
					ReuseCorrect &= checkFrame("primitive-steady", reference);
					auto& front = cubes[0].GetComponent<Transform3DComponent>();
					front.Position.x = 0.25f;
					auto exposed = GpuTestEvidence::Solid(64, 64, { 0, 0, 255, 255 });
					GpuTestEvidence::Rectangle(exposed, 64, 8, 8, 56, 56, { 0, 255, 0, 255 });
					auto shifted = exposed;
					GpuTestEvidence::Rectangle(shifted, 64, 24, 16, 56, 48, { 255, 0, 0, 255 });
					ReuseCorrect &= checkFrame("primitive-moved", shifted);
					front.Position.x = 4;
					ReuseCorrect &= checkFrame("primitive-exit", exposed);
					ReuseCorrect &= checkFrame("primitive-culled", exposed);
					front.Position.x = 0;
					ReuseCorrect &= checkFrame("primitive-return", reference);
					cubes[0].GetComponent<MeshRendererComponent>().Color = Color(1, 1, 0, 1);
					GpuTestEvidence::Rectangle(exposed, 64, 16, 16, 48, 48, { 255, 255, 0, 255 });
					ReuseCorrect &= checkFrame("primitive-tint", exposed);
					view.Projection = glm::orthoRH_ZO(2.0f, 4.0f, -1.0f, 1.0f, 0.1f, 10.0f);
					ReuseCorrect &= checkFrame("primitive-camera", GpuTestEvidence::Solid(64, 64, { 0, 0, 255, 255 }));
				}
				if (m_Precision) {
					PrecisionCorrect = true;
					for (float offset : { 1000.0f, 10000.0f, 1000000.0f, 10000000.0f }) {
						root.GetComponent<Transform3DComponent>().Position.x = offset;
						for (int frame = 0; frame < 3; ++frame) {
							const float movement = frame * 0.0002f;
							for (Entity cube : cubes) cube.GetComponent<Transform3DComponent>().Position.x = movement;
							Transform3DHierarchySystem::Propagate(*scene);
							view.Position.x = offset;
							view.PositionRemainder.x = movement;
							clear();
							renderer.RenderScene(*scene, view);
							target.ReadPixelsRGBA8(pixels);
							const std::string name = "precision-" + std::to_string(static_cast<int>(offset)) + "-" + std::to_string(frame);
							PrecisionCorrect &= GpuTestEvidence::Compare(name.c_str(), 64, 64, pixels, reference);
						}
					}
				}
			}
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		bool AdapterValid = false;
		bool Completed = false;
		bool SpriteCorrect = false;
		bool DepthCorrect = false;
		bool ReuseCorrect = false;
		bool OutlineCorrect = false;
		bool SkyCorrect = false;
		bool PrecisionCorrect = false;
	private:
		bool m_Preflight;
		bool m_Precision;
	};

	class GpuSpriteWindowApplication final : public Application {
	public:
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Sprite window evidence", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		static void SetLimit(const std::string& value) {
#ifdef FNK_PLATFORM_WINDOWS
			_putenv_s("FUNKE_TEST_SPRITE_BUFFER_INSTANCES", value.c_str());
#else
			if (value.empty()) unsetenv("FUNKE_TEST_SPRITE_BUFFER_INSTANCES");
			else setenv("FUNKE_TEST_SPRITE_BUFFER_INSTANCES", value.c_str(), 1);
#endif
		}

		void Update() override {
			Application::Quit();
			if (!GpuTestEvidence::Adapter("windows")) return;
			struct EnvironmentScope {
				std::string Previous = GpuTestEvidence::Environment("FUNKE_TEST_SPRITE_BUFFER_INSTANCES");
				~EnvironmentScope() { SetLimit(Previous); }
			} environment;
			Framebuffer target(64, 64);
			if (!target.IsValid()) return;
			Renderer2D renderer;
			renderer.Initialize();
			struct RendererScope { Renderer2D& Value; ~RendererScope() { Value.Shutdown(); } } cleanup{ renderer };
			renderer.SetPostProcessingEnabled(false);
			const uint8_t white[] = { 255, 255, 255, 255 };
			const uint8_t maskPixels[] = { 255, 255, 255, 255, 255, 255, 255, 0 };
			const uint64_t texture = TextureManager::CreateRuntimeTexture(1, 1, white, Filter::Point);
			const uint64_t mask = TextureManager::CreateRuntimeTexture(2, 1, maskPixels, Filter::Point);
			if (!texture || !mask) return;
			const auto handle = TextureManager::LoadTextureByUUID(texture);
			const auto maskHandle = TextureManager::LoadTextureByUUID(mask);
			std::vector<Instance44> instances;
			for (int i = 0; i < 7; ++i) {
				auto& instance = instances.emplace_back(Vec2{ 0, 0 }, Vec2{ 1, 1 }, 0.0f,
					i % 2 ? Color(0, 1, 0, 0.5f) : Color(1, 0, 0, 0.5f), handle, static_cast<short>(i), 0);
			}
			const uint32_t token = Renderer2D::RegisterInstanceContributor(
				[&](const Scene&, const AABB&, std::vector<Instance44>& out) {
					const uint32_t textureMask = Renderer2D::AddTextureMask({ .Texture = maskHandle, .RectMin = { -0.5f, -0.5f }, .RectMax = { 0.5f, 0.5f } });
					for (size_t i = 0; i < instances.size(); ++i) {
						out.push_back(instances[i]);
						if (i % 3 != 0) out.back().TextureMask = textureMask;
					}
				});
			struct ContributorScope { uint32_t Token; ~ContributorScope() { Renderer2D::UnregisterInstanceContributor(Token); } } contribution{ token };
			auto scene = Scene::CreateDetachedScene("Sprite window limits");
			auto capture = [&](const char* limit, std::vector<uint8_t>& pixels) {
				SetLimit(limit);
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, 64, 64);
				RenderApi::SetClearColor(Color(0, 0, 1, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				const auto before = renderer.GetRenderedInstancesTotal();
				renderer.RenderSceneWithVP(*scene, glm::orthoRH_ZO(-1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f), AABB({ -1, -1 }, { 1, 1 }));
				target.ReadPixelsRGBA8(pixels);
				return renderer.GetRenderedInstancesTotal() == before + 7 && renderer.GetRenderedInstancesCount() == 7 && pixels.size() == 64 * 64 * 4;
			};
			std::vector<uint8_t> reference, two, one;
			const bool captured = capture("", reference) && capture("2", two) && capture("1", one);
			if (captured) {
				const size_t left = (32 * 64 + 24) * 4, right = (32 * 64 + 40) * 4;
				const bool visible = reference[left] > 100 && reference[left + 2] < 100 && reference[left] != reference[right];
				const bool twoMatches = GpuTestEvidence::Compare("sprite-windows-two", 64, 64, two, reference);
				const bool oneMatches = GpuTestEvidence::Compare("sprite-windows-one", 64, 64, one, reference);
				Passed = visible && twoMatches && oneMatches;
			}
			{
				Window::SetUIRegion(0, 0, 64, 64);
				GuiRenderer gui;
				gui.Initialize();
				struct GuiScope { GuiRenderer& Value; ~GuiScope() { Value.Shutdown(); Window::ClearUIRegion(); } } uiCleanup{ gui };
				auto uiScene = Scene::CreateDetachedScene("Focus draw order");
				Entity back = uiScene->CreateEmptyEntity(), front = uiScene->CreateEmptyEntity();
				for (Entity entity : { back, front }) {
					entity.AddComponent<RectTransform2DComponent>().SizeDelta = { 32, 32 };
					entity.AddComponent<ImageComponent>().TextureHandle = handle;
				}
				back.GetComponent<ImageComponent>().Color = Color(0, 1, 0, 1);
				back.GetComponent<ImageComponent>().SortingOrder = 20;
				front.GetComponent<ImageComponent>().Color = Color(1, 0, 0, 1);
				front.GetComponent<ImageComponent>().SortingOrder = 10;
				front.AddComponent<InteractableComponent>().Focusable = true;
				back.AddComponent<InteractableComponent>().Focusable = true;
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, 64, 64);
				RenderApi::SetClearColor(Color(0, 0, 1, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				gui.RenderScene(*uiScene, false);
				std::vector<uint8_t> pixels;
				target.ReadPixelsRGBA8(pixels);
				auto expected = GpuTestEvidence::Solid(64, 64, { 0, 0, 255, 255 });
				GpuTestEvidence::Rectangle(expected, 64, 16, 16, 48, 48, { 0, 255, 0, 255 });
				Passed &= GpuTestEvidence::Compare("ui-focus-order", 64, 64, pixels, expected);
				Passed &= UIFocusSystem::PickFocusable(*uiScene, { 0, 0 }) == back.GetHandle();
			}
			TextureManager::DestroyRuntimeTexture(mask);
			TextureManager::DestroyRuntimeTexture(texture);
			RenderApi::BindDefaultFramebuffer();
		}
		bool Passed = false;
	};

	int RunGpuBaseline(Application& application) {
		struct Cleanup {
			~Cleanup() { Application::SetCommandLineArgs(0, nullptr); RunAutomation::Reset(); }
		} cleanup;
		RunAutomation::Options options;
		options.Background = true;
		RunAutomation::Configure(options);
		char executable[] = "Funke-GPU-Test", background[] = "--background";
		char* arguments[] = { executable, background };
		Application::SetCommandLineArgs(2, arguments);
		return application.Run();
	}
}

TEST_CASE("GPU adapter preflight" * doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	GpuBaselineApplication application(true);
	CHECK(RunGpuBaseline(application) == 0);
	CHECK(application.AdapterValid);
}

TEST_CASE("GPU fixed sprite and mesh depth readbacks" * doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	GpuBaselineApplication application(false);
	CHECK(RunGpuBaseline(application) == 0);
	CHECK(application.AdapterValid);
	CHECK(application.Completed);
	CHECK(application.SpriteCorrect);
	CHECK(application.DepthCorrect);
	CHECK(application.ReuseCorrect);
	CHECK(application.OutlineCorrect);
	CHECK(application.SkyCorrect);
}

TEST_CASE("GPU sprite buffer windows preserve alpha masks and all instances" * doctest::skip(!GpuTestEvidence::Requested())) {
	GpuSpriteWindowApplication application;
	CHECK(RunGpuBaseline(application) == 0);
	CHECK(application.Passed);
}

TEST_CASE("GPU large-coordinate hierarchy preserves small relative motion" * doctest::skip(!GpuTestEvidence::Requested())) {
	GpuBaselineApplication application(false, true);
	CHECK(RunGpuBaseline(application) == 0);
	CHECK(application.AdapterValid);
	CHECK(application.Completed);
	CHECK(application.DepthCorrect);
	CHECK(application.PrecisionCorrect);
}

namespace { uint64_t RegisterProbeMaterial(const TempDirectory&, const char*, const char*); }

TEST_CASE("GPU custom post processing preserves empty additive scenes and consecutive uniform uploads"
	* doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	TempDirectory files("FunkePostProcessRegression_");
	const uint64_t shaderId = Funke::UUID(), materialId = Funke::UUID();
	const std::string shader = Path::ToUtf8(files.Root / "probe.wgsl");
	const std::string material = Path::ToUtf8(files.Root / "probe.material");
	REQUIRE(File::WriteAllText(shader, R"WGSL(// @target PostProcess
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out: SurfaceOutput;
 let shadow = select(0.0, 1.0, scene.shadowParams.x > 0.0);
 out.color = vec4<f32>(select(scene.sunRadiance.rgb + globals.cameraPosition.xyz,
  vec3<f32>(shadow, 0.0, 0.0), scene.flags.x > 0.5), 1.0);
 return out;
}
)WGSL"));
	REQUIRE(File::WriteAllText(material, "{\"shader\":\"" + std::to_string(shaderId) + "\"}"));
	AssetRegistry::RegisterBuiltInAsset(shader, shaderId, AssetKind::Shader);
	AssetRegistry::RegisterBuiltInAsset(material, materialId, AssetKind::Material);
	struct RunCleanup {
		~RunCleanup() { Application::SetCommandLineArgs(0, nullptr); RunAutomation::Reset(); }
	} cleanup;
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	char executable[] = "Funke-PostProcess-Test", background[] = "--background";
	char* arguments[] = { executable, background };
	Application::SetCommandLineArgs(2, arguments);
	PostProcessRegressionApplication application(materialId);
	application.Rotate = RegisterProbeMaterial(files, "rotate", R"WGSL(// @target PostProcess
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out: SurfaceOutput;
 out.color = in.screenColor.gbra;
 return out;
}
)WGSL");
	application.Halve = RegisterProbeMaterial(files, "halve", R"WGSL(// @target PostProcess
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out: SurfaceOutput;
 out.color = vec4<f32>(in.screenColor.rgb * 0.5, 1.0);
 return out;
}
)WGSL");
	CHECK(application.Run() == 0);
	CHECK(application.AdapterValid);
	CHECK(application.Completed);
	CHECK(application.EmptyScenePreservesInputs);
	CHECK(application.ConsecutiveCustomPassesRetainUniforms);
	CHECK(application.FiveEffects);
}

namespace {
	uint64_t RegisterProbeMaterial(const TempDirectory& files, const char* name, const char* wgsl) {
		const uint64_t shaderId = Funke::UUID(), materialId = Funke::UUID();
		const std::string shader = Path::ToUtf8(files.Root / (std::string(name) + ".wgsl"));
		const std::string material = Path::ToUtf8(files.Root / (std::string(name) + ".material"));
		REQUIRE(File::WriteAllText(shader, wgsl));
		REQUIRE(File::WriteAllText(material, "{\"shader\":\"" + std::to_string(shaderId) + "\"}"));
		AssetRegistry::RegisterBuiltInAsset(shader, shaderId, AssetKind::Shader);
		AssetRegistry::RegisterBuiltInAsset(material, materialId, AssetKind::Material);
		return materialId;
	}

	template <typename TApplication>
	int RunBackgroundGpuApplication(TApplication& application, char* name) {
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
}

TEST_CASE("Camera outputs share rounded edges, serialize and project in game-surface pixels") {
	CameraOutput left{ CameraTarget::Screen, CameraClear::Background, 2, 0, 0, 0.375f, 1 };
	CameraOutput right{ CameraTarget::Screen, CameraClear::Transparent, 9, 0.375f, 0.25f, 0.625f, 0.75f };
	const auto a = left.Pixels(801, 601), b = right.Pixels(801, 601);
	CHECK(a.Width == b.X);
	CHECK(a.Width + b.Width == 801);
	CHECK_FALSE(a.Contains(b.X, 300));
	CHECK(b.Contains(b.X, 300));
	CHECK_FALSE(b.Contains(800, 0));
	auto scene = Scene::CreateDetachedScene("Camera outputs");
	Entity e2 = scene->CreateEmptyEntity(), e3 = scene->CreateEmptyEntity();
	e2.AddComponent<Camera2DComponent>().Output = left;
	auto& camera = e3.AddComponent<Camera3DComponent>();
	camera.Output = right;
	const auto two = SceneSerializer::SerializeComponent(*scene, e2.GetHandle(), "Camera2D");
	const auto three = SceneSerializer::SerializeComponent(*scene, e3.GetHandle(), "Camera3D");
	e2.GetComponent<Camera2DComponent>().Output = {};
	camera.Output = {};
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, e2.GetHandle(), "Camera2D", two));
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, e3.GetHandle(), "Camera3D", three));
	CHECK(e2.GetComponent<Camera2DComponent>().Output == left);
	CHECK(camera.Output == right);
	const glm::vec2 center(b.X + b.Width * 0.5f, b.Y + b.Height * 0.5f);
	for (auto projection : { CameraProjection::Perspective, CameraProjection::Orthographic }) {
		camera.Projection = projection;
		glm::vec3 screen;
		CHECK(Camera3DComponent::WorldToScreenPoint(glm::mat4(1), camera, {0, 0, -4}, {801, 601}, screen));
		CHECK(glm::distance(glm::vec2(screen), center) < 0.001f);
		const auto ray = Camera3DComponent::ScreenPointToRay(glm::mat4(1), camera, center, {801, 601});
		CHECK(glm::length(ray.Direction - glm::vec3(0, 0, -1)) < 0.001f);
		CHECK(glm::length(glm::vec2(ray.Origin)) < 0.001f);
	}
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, e3.GetHandle(), "Camera3D", Json::Value::MakeObject()));
	CHECK(camera.Output == CameraOutput{});
	CHECK_FALSE(SceneSerializer::SerializeComponent(*scene, e3.GetHandle(), "Camera3D").FindMember("output"));
}

namespace {
	class SplitViewApplication final : public Application {
	public:
		uint64_t Effect = 0;
		bool Completed = false;
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Camera views", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			if (!GpuTestEvidence::Adapter("camera-views")) return;
			Renderer2D sprites;
			Renderer3D meshes;
			GuiRenderer gui;
			sprites.Initialize();
			gui.Initialize();
			struct Cleanup {
				Renderer2D& Sprites;
				Renderer3D& Meshes;
				GuiRenderer& UI;
				~Cleanup() {
					RenderApi::BindDefaultFramebuffer();
					Window::ClearUIRegion();
					UI.Shutdown();
					Meshes.Shutdown();
					Sprites.Shutdown();
				}
			} cleanup{sprites, meshes, gui};
			if (!meshes.Initialize()) return;
			const uint8_t white[] = {255, 255, 255, 255};
			const uint64_t texture = TextureManager::CreateRuntimeTexture(1, 1, white, Filter::Point);
			if (!texture) return;
			const auto handle = TextureManager::LoadTextureByUUID(texture);
			Window::SetUIRegion(0, 0, 128, 80);
			Framebuffer frame(128, 80);
			auto scene = Scene::CreateDetachedScene("Split views");
			auto add3D = [&](CameraOutput output, float x) {
				auto entity = scene->CreateEmptyEntity();
				entity.AddComponent<Transform3DComponent>().Position = { x, 0, 4 };
				auto& camera = entity.AddComponent<Camera3DComponent>();
				camera.Background = CameraBackground::SolidColor;
				camera.ClearColor = Color(0, 0, 1, 1);
				camera.Output = output;
				return entity;
			};
			auto left = add3D({ CameraTarget::Screen, CameraClear::Background, 0, 0, 0, 0.375f, 1 }, 1);
			left.AddComponent<PostProcessing2DComponent>().CustomEffects[0] = Effect;
			auto right = add3D({ CameraTarget::Screen, CameraClear::Background, 1, 0.375f, 0, 0.625f, 1 }, 10);
			auto monitor = add3D({ CameraTarget::Texture, CameraClear::Background, 3, 0, 0, 0.5f, 0.5f }, 0);
			monitor.GetComponent<Camera3DComponent>().ClearColor = Color(1, 0, 1, 1);
			auto overlay = scene->CreateEmptyEntity();
			overlay.AddComponent<Transform2DComponent>();
			auto& two = overlay.AddComponent<Camera2DComponent>();
			two.SetOrthographicSize(2);
			two.Output = { CameraTarget::Screen, CameraClear::Transparent, 2, 0.375f, 0, 0.625f, 1 };
			auto dot = scene->CreateEmptyEntity();
			dot.AddComponent<Transform2DComponent>();
			auto& sprite = dot.AddComponent<SpriteRendererComponent>();
			sprite.TextureHandle = handle;
			sprite.Color = Color(0, 1, 0, 1);
			auto hud = scene->CreateEmptyEntity();
			hud.AddComponent<RectTransform2DComponent>().SizeDelta = { 8, 8 };
			hud.AddComponent<ImageComponent>().TextureHandle = handle;
			GameViews::Scenes scenes = [&](const auto& render) { render(*scene); };
			if (!GameViews::Render(scenes, &sprites, &meshes, &gui, &frame)) return;
			CameraTextures::Render(&sprites, &meshes, &scenes);
			glm::mat4 worldVP;
			Vec2 ndc;
			CHECK(GameViews::WorldPointer(*scene, 128, 80, {88, 40}, worldVP, ndc) == GameViews::PointerView::Projected);
			CHECK(ndc.x == doctest::Approx(0));
			CHECK(ndc.y == doctest::Approx(0));
			const auto projected = worldVP * glm::vec4(10, 0, 0, 1);
			CHECK(std::abs(projected.x) < 0.0001f);
			CHECK(GameViews::WorldPointer(*scene, 128, 80, {128, 10}, worldVP, ndc) == GameViews::PointerView::Miss);
			std::vector<uint8_t> pixels;
			if (!frame.ReadPixelsRGBA8(pixels)) return;
			auto expected = GpuTestEvidence::Solid(128, 80, {0, 0, 255, 255});
			GpuTestEvidence::Rectangle(expected, 128, 0, 0, 48, 80, {255, 0, 0, 255});
			GpuTestEvidence::Rectangle(expected, 128, 78, 30, 98, 50, {0, 255, 0, 255});
			GpuTestEvidence::Rectangle(expected, 128, 60, 36, 68, 44, {255, 255, 255, 255});
			CHECK(GpuTestEvidence::Compare("split-views", 128, 80, pixels, expected));
			const auto* target = GameViews::GetTarget(*scene, monitor.GetHandle());
			if (!target || !target->ReadPixelsRGBA8(pixels)) return;
			CHECK(GpuTestEvidence::Compare("camera-texture", 64, 40, pixels, GpuTestEvidence::Solid(64, 40, {255, 0, 255, 255})));
			CameraTextures::Info info;
			REQUIRE(CameraTextures::GetInfo(*scene, monitor.GetHandle(), true, info));
			CHECK(TextureManager::IsRuntimeTextureUUID(info.Texture));
			CHECK((info.Width == 64 && info.Height == 40 && !info.Acquired && info.RenderCount == 1));
			two.Output.Order = -1;
			monitor.SetEnabled(false);
			if (!GameViews::Render(scenes, &sprites, &meshes, nullptr, &frame)) return;
			CameraTextures::Render(&sprites, &meshes, &scenes);
			CHECK_FALSE(GameViews::GetTarget(*scene, monitor.GetHandle()));
			CHECK_FALSE(TextureManager::IsRuntimeTextureUUID(info.Texture));
			if (!frame.ReadPixelsRGBA8(pixels)) return;
			GpuTestEvidence::Rectangle(expected, 128, 48, 0, 128, 80, {0, 0, 255, 255});
			CHECK(GpuTestEvidence::Compare("split-order", 128, 80, pixels, expected));
			right.SetEnabled(false);
			left.SetEnabled(false);
			overlay.SetEnabled(false);
			CHECK_FALSE(GameViews::Render(scenes, &sprites, &meshes, nullptr, &frame));
			TextureManager::DestroyRuntimeTexture(texture);
			Completed = true;
		}
	};
}

TEST_CASE("GPU split views isolate cameras, effects, screen UI and texture targets" * doctest::skip(!GpuTestEvidence::Requested())) {
	TempDirectory files("FunkeSplitViews_");
	SplitViewApplication application;
	application.Effect = RegisterProbeMaterial(files, "camera", R"WGSL(// @target PostProcess
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out: SurfaceOutput;
 out.color = vec4<f32>(globals.cameraPosition.x, 0.0, 0.0, 1.0);
 return out;
}
)WGSL");
	char name[] = "Funke-Split-Views";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(application.Completed);
}

TEST_CASE("Geometric LOD holds its level within the hysteresis band and follows teleports") {
	MeshRendererComponent mesh;
	mesh.LodDistance = 10;
	mesh.LodHysteresis = 1;
	CHECK_FALSE(mesh.UseFarMesh(10000, true));
	mesh.FarMesh = 1;
	bool useFar = false;
	for (float d : { 10.1f, 9.9f, 10.9f, 10.0f }) {
		useFar = mesh.UseFarMesh(d * d, useFar);
		CHECK_FALSE(useFar);
	}
	CHECK(mesh.UseFarMesh(10000, false));
	CHECK(mesh.UseFarMesh(90, true));
	CHECK_FALSE(mesh.UseFarMesh(1, true));
}

namespace {
	class GeometryModesApplication final : public Application {
	public:
		bool Completed = false;
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Geometry modes", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			if (!GpuTestEvidence::Adapter("geometry-modes")) return;
			Renderer3D renderer;
			if (!renderer.Initialize()) return;
			const uint64_t cube = MeshLibrary::CreateRuntime();
			struct Cleanup {
				Renderer3D& Renderer;
				uint64_t Cube;
				~Cleanup() { Renderer.Shutdown(); MeshLibrary::DestroyRuntime(Cube); }
			} cleanup{renderer, cube};
			if (!MeshLibrary::SetRuntimeData(cube, BuildPrimitiveMesh(PrimitiveMeshType::Cube))) return;
			Framebuffer frame(128, 128);
			if (!frame.IsValid()) return;
			Camera3DView view;
			view.Projection = glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 200.0f);
			double submitUs = 0;
			auto draw = [&](Scene& scene, float distance, uint64_t camera, float roll = 0.0f) {
				view.LodViewId = camera;
				view.Position = { 0, 0, distance };
				view.View = glm::lookAtRH(view.Position, glm::vec3(0), glm::vec3(std::sin(roll), std::cos(roll), 0));
				RenderApi::BindFramebuffer(frame);
				RenderApi::SetViewport(0, 0, 128, 128);
				RenderApi::SetClearColor(Color::Black());
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				const auto before = renderer.GetGeometryTotals().Triangles;
				const auto calls = renderer.GetDrawCallsCount();
				const auto start = std::chrono::steady_clock::now();
				renderer.RenderScene(scene, view);
				submitUs = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count();
				std::vector<uint8_t> pixels;
				frame.ReadPixelsRGBA8(pixels);
				return std::tuple(renderer.GetGeometryTotals().Triangles - before, renderer.GetDrawCallsCount() - calls, std::move(pixels));
			};
			auto scene = Scene::CreateDetachedScene("LOD");
			constexpr unsigned count = 128;
			for (unsigned i = 0; i < count; ++i) {
				auto entity = scene->CreateEmptyEntity();
				auto& transform = entity.AddComponent<Transform3DComponent>();
				transform.Position = { (static_cast<float>(i % 16) - 7.5f) * 0.2f, (static_cast<float>(i / 16) - 3.5f) * 0.2f, 0 };
				transform.Scale = glm::vec3(0.18f);
				auto& mesh = entity.AddComponent<MeshRendererComponent>();
				mesh.Mesh = PrimitiveMeshType::Sphere;
				mesh.FarMesh = cube;
				mesh.LodDistance = 10;
				mesh.LodHysteresis = 1;
				mesh.DebugLod = true;
				mesh.CastShadows = false;
			}
			const auto [nearTris, nearCalls, nearPixels] = draw(*scene, 5, 1);
			const auto [farTris, farCalls, farPixels] = draw(*scene, 12, 1);
			MESSAGE("LOD 128 instances: near ", nearTris, " triangles in ", nearCalls, " draws, far ", farTris, " in ", farCalls);
			CHECK(nearTris > farTris);
			CHECK(farTris == count * 12);
			CHECK(nearCalls == 1);
			CHECK(farCalls == 1);
			CHECK(std::get<0>(draw(*scene, 10, 1)) == farTris);
			CHECK(std::get<0>(draw(*scene, 10, 2)) == nearTris);
			CHECK(std::get<0>(draw(*scene, 5, 1)) == nearTris);
			// Compare the same far view with and without a level change. Each readback completes before the next sample.
			std::array<double, 15> switching{}, steady{};
			for (size_t sample = 0; sample < switching.size(); ++sample) {
				draw(*scene, 5, 1);
				CHECK(std::get<0>(draw(*scene, 12, 1)) == farTris);
				switching[sample] = submitUs;
				CHECK(std::get<0>(draw(*scene, 12, 1)) == farTris);
				steady[sample] = submitUs;
			}
			std::sort(switching.begin(), switching.end());
			std::sort(steady.begin(), steady.end());
			MESSAGE("LOD 128 instances, median CPU submission (us): near to far ", switching[switching.size() / 2],
				", steady far ", steady[steady.size() / 2]);
			auto particles = Scene::CreateDetachedScene("Particles");
			auto entity = particles->CreateEmptyEntity();
			entity.AddComponent<Transform3DComponent>();
			auto& ps = entity.AddComponent<ParticleSystem3DComponent>();
			ps.Size = 1;
			ps.Radius = ps.ConeAngle = 0;
			ps.Speed = 10;
			ps.SimulationSpace = ParticleSpace3D::Local;
			ps.StretchSeconds = 0.2f;
			ps.Emit(2);
			const auto live = ps.GetParticles().size();
			CHECK(live > 0);
			const auto dot = draw(*particles, 5, 1);
			ps.RenderMode = ParticleRenderMode3D::StretchedBillboard;
			const auto stretch = draw(*particles, 5, 1);
			const auto rolled = draw(*particles, 5, 1, glm::radians(90.0f));
			auto visible = [](const auto& result) {
				const auto& pixels = std::get<2>(result);
				size_t n = 0;
				for (size_t i = 0; i < pixels.size(); i += 4) n += pixels[i] > 16;
				return n;
			};
			CHECK(visible(dot) > 0);
			CHECK(visible(stretch) > visible(dot) * 2);
			CHECK(visible(rolled) > visible(dot) * 2);
			auto& emitter = entity.GetComponent<Transform3DComponent>();
			emitter.Position = { 0, 3.8f, 0 };
			CHECK(visible(draw(*particles, 5, 1)) > 0);
			CHECK(visible(draw(*particles, 5, 1, glm::radians(90.0f))) > 0);
			emitter.Position = { 0, 0, 0 };
			ps.StopAndReset();
			ps.Speed = 0;
			ps.Emit(2);
			CHECK(std::get<2>(draw(*particles, 5, 1)) == std::get<2>(dot));
			ps.RenderMode = ParticleRenderMode3D::Mesh;
			ps.ParticleMesh = cube;
			const auto solid = draw(*particles, 5, 1);
			CHECK(std::get<0>(solid) == 12 * live);
			CHECK(std::get<1>(solid) == 1);
			CHECK(visible(solid) > 0);
			emitter.Position = { 4, 0, 0 };
			CHECK(visible(draw(*particles, 5, 1)) == 0);
			ps.StopAndReset();
			ps.Size = 4;
			ps.Emit(2);
			CHECK(visible(draw(*particles, 5, 1)) > 0);
			ps.Lit = true;
			ps.SoftFadeDistance = 0.5f;
			ps.BlendMode = ParticleBlendMode3D::Additive;
			CHECK(std::get<0>(draw(*particles, 5, 1)) == 12 * live);
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}
	};
}

TEST_CASE("GPU geometric LOD and particle render modes" * doctest::skip(!GpuTestEvidence::Requested())) {
	GeometryModesApplication application;
	char name[] = "Funke-Geometry-Modes";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(application.Completed);
}

TEST_CASE("GPU custom post effects write the same display colour to Unorm and sRGB targets"
	* doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	TempDirectory files("FunkeSrgbPostProcess_");
	const uint64_t material = RegisterProbeMaterial(files, "grey", R"WGSL(// @target PostProcess
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out: SurfaceOutput;
 out.color = vec4<f32>(0.5, 0.5, 0.5, 1.0);
 return out;
}
)WGSL");
	SrgbPostProcessApplication application(material);
	char name[] = "Funke-SrgbPostProcess-Test";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(CustomShaderLibrary::GetCompiledCount() == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	CHECK(std::abs(application.Stored[0] - 128) <= 1);
	// Without the decode the hardware encodes 0.5 again and stores about 188.
	CHECK(std::abs(application.Stored[1] - application.Stored[0]) <= 1);
}

TEST_CASE("GPU Prewarm compiles the shaders of disabled renderers" * doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	TempDirectory files("FunkePrewarm_");
	const uint64_t material = RegisterProbeMaterial(files, "hidden", R"WGSL(// @target Mesh3D
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out = defaultSurface(in);
 out.baseColor = vec3<f32>(0.25, 0.5, 0.75);
 return out;
}
)WGSL");
	const uint64_t coldMaterial = RegisterProbeMaterial(files, "cold", R"WGSL(// @target Mesh3D
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out = defaultSurface(in);
 out.baseColor = vec3<f32>(0.75, 0.5, 0.25);
 return out;
}
)WGSL");
	PrewarmApplication application(material, false, coldMaterial);
	char name[] = "Funke-Prewarm-Test";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	CHECK(application.Queued == 1);
	CHECK(application.CompiledWithoutPrewarm == 0);
	CHECK(application.CompiledWithPrewarm == 1);
	CHECK(application.PipelinesWithPrewarm > 0);
	CHECK_FALSE(application.UsesFallback);
	CHECK(application.CompiledOnFirstVisibleDraw == 0);
	CHECK(application.PipelinesOnFirstVisibleDraw == 0);
	// The renderer that was not prewarmed compiles on its first visible frame: the cost Prewarm moves.
	CHECK(application.ColdCompiledOnFirstDraw == 1);
	CHECK(application.ColdPipelinesOnFirstDraw > 0);
	MESSAGE("first visible draw: prewarmed " << application.WarmFirstDrawMs << " ms, not prewarmed " << application.ColdFirstDrawMs
		<< " ms; prewarm frame " << application.PrewarmFrameMs << " ms");
}

TEST_CASE("GPU scene Prewarm reports a broken shader and prepares its fallback" * doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	TempDirectory files("FunkePrewarmBroken_");
	const uint64_t material = RegisterProbeMaterial(files, "broken", R"WGSL(// @target Mesh3D
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out = defaultSurface(in);
 out.baseColor = not_a_function(in.uv);
 return out;
}
)WGSL");
	PrewarmApplication application(material, true);
	char name[] = "Funke-Prewarm-Broken-Test";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	CHECK(application.Queued == 2);
	CHECK(application.UsesFallback);
	CHECK(application.CompiledOnFirstVisibleDraw == 0);
	CHECK(application.PipelinesOnFirstVisibleDraw == 0);
}

TEST_CASE("GPU shadow cascades keep nearby detail at a long shadow distance" * doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	TempDirectory files("FunkeShadowCascades_");
	// fn vertex routes the slab through the custom shadow pipeline, which reads the cascade's light matrix
	// from its own copy of the frame uniforms.
	const uint64_t material = RegisterProbeMaterial(files, "slab", R"WGSL(// @target Mesh3D
fn vertex(v: VertexData) -> VertexData {
 return v;
}
fn surface(in: SurfaceInput) -> SurfaceOutput {
 return defaultSurface(in);
}
)WGSL");
	ShadowCascadeApplication application(material);
	char name[] = "Funke-ShadowCascades-Test";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	CHECK(application.CustomRedrawn);
	CHECK(application.ReceiverReused);
	CHECK(application.TintReused);
	CHECK(application.EditsRestored);
	CHECK(application.Reused);
	CHECK(application.MovementUpdated);
	CHECK(application.Restored);
	CHECK(application.MeshUpdated);
	CHECK(application.LightUpdated);
	CHECK(application.AtlasUpdated);
	MESSAGE("12 cm bar, 400 m shadow distance, 2048 map: darkest shadow pixel relative to lit ground "
		<< application.NearSingle.Darkest << " (1 map), " << application.NearTwo.Darkest << " (2 cascades), "
		<< application.NearFour.Darkest << " (4 cascades); pixels below 80 %: " << application.NearSingle.Shadowed << " / "
		<< application.NearTwo.Shadowed << " / " << application.NearFour.Shadowed);
	MESSAGE("shadow triangles per frame: " << application.TrianglesSingle << " (1 map), " << application.TrianglesTwo
		<< " (2 cascades), " << application.TrianglesFour << " (4 cascades)");
	MESSAGE("custom-shaded slab at 45 m, shadow brightness relative to lit ground: " << application.SlabSingle
		<< " (1 map), " << application.SlabFour << " (4 cascades)");
	// One 2048 map over 400 m has texels far wider than the bar: its shadow is lost or a faint smear. Two
	// cascades still spread 1024 texels over the first 100 m, which is no better for a 12 cm bar.
	CHECK(application.NearSingle.Shadowed == 0);
	CHECK(application.NearSingle.Darkest > 0.9f);
	CHECK(application.NearTwo.Darkest > 0.9f);
	// Four cascades put a 1024 map over the first 27 m, which resolves the bar as a line close to full shadow.
	CHECK(application.NearFour.Darkest < 0.7f);
	CHECK(application.NearFour.Shadowed >= 100);
	// The slab's shadow is selected from a cascade past the first and drawn by the custom shadow pipeline.
	CHECK(application.SlabSingle < 0.6f);
	CHECK(application.SlabFour == doctest::Approx(application.SlabSingle).epsilon(0.05));
	// Cascades draw casters again, but each only the casters that reach its volume.
	CHECK(application.TrianglesSingle > 0);
	CHECK(application.TrianglesFour > application.TrianglesSingle);
	CHECK(application.TrianglesFour < application.TrianglesSingle * 4);
}

TEST_CASE("GPU shaders that discard cut the same holes into their shadow" * doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	TempDirectory files("FunkeCutoutShadows_");
	CutoutShadowApplication application(RegisterProbeMaterial(files, "cutout", R"WGSL(// @target Mesh3D
fn surface(in: SurfaceInput) -> SurfaceOutput {
 if (in.localPosition.x > 0.0) { discard; }
 return defaultSurface(in);
}
)WGSL"));
	char name[] = "Funke-CutoutShadows-Test";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	for (const auto& result : application.Results) {
		MESSAGE("ground below the kept half " << result.Kept << ", below the discarded half " << result.Cut << ", open " << result.Open);
		CHECK(result.Kept < result.Open * 0.8);
		CHECK(std::abs(result.Cut - result.Open) <= 6);
	}
}

TEST_CASE("GPU soft shadows widen with the distance to the caster and are off without an angular size"
	* doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	SoftShadowApplication application;
	char name[] = "Funke-SoftShadows-Test";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	for (const std::string& line : application.Lines) MESSAGE("below, edge, open: " << line);
	CHECK(application.Contrast > 40);
	CHECK(application.OffIdentical);
	for (const auto& result : application.Results) {
		// A 5 degree sun spreads an edge over 0.087 m per metre of height; 15..85 % of a disc's edge is about 0.6 of that.
		MESSAGE("edge width at 1 m " << result.Low << ", at 8 m " << result.High << ", fixed filter " << application.HardWidth);
		CHECK(result.High > result.Low * 3.0f);
		CHECK(result.High > 0.25f);
		CHECK(result.High < 0.7f);
	}
}

TEST_CASE("GPU HDR scene color lets bloom follow the real strength of a light and keeps the image without bloom"
	* doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	HdrSceneColorApplication application;
	char name[] = "Funke-HdrSceneColor-Test";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	MESSAGE("largest difference without bloom " << application.Difference);
	CHECK(application.Difference <= 1);
	for (const auto& result : application.Results) {
		MESSAGE("glow beside a white cube, light 20 and 200: " << result.PlainWeak << ", " << result.PlainStrong << "; HDR "
			<< result.HdrWeak << ", " << result.HdrStrong << "; cube " << result.Center);
		CHECK(result.Center == 255);
		CHECK(std::abs(result.PlainStrong - result.PlainWeak) <= 1);
		CHECK(result.HdrStrong > result.HdrWeak + 40);
	}
}

TEST_CASE("GPU volumetric fog glows in the sun and around lamps, not in shadow, and costs nothing when off"
	* doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	VolumetricFogApplication application;
	char name[] = "Funke-VolumetricFog-Test";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	CHECK(application.OffDifference == 0);
	CHECK_FALSE(application.OffRedirected);
	for (const auto& result : application.Results) {
		MESSAGE("added light in shadow " << result.Shaded << ", in the sun " << result.Sunlit << "; at the lamp " << result.Lamp
			<< ", beside its range " << result.BesideLamp);
		CHECK(result.Shaded <= 1);
		CHECK(result.Sunlit > 40);
		CHECK(result.Lamp > result.BesideLamp + 40);
		CHECK(result.BesideLamp <= 1);
	}
	MESSAGE("with height falloff: above " << application.AboveEven << " -> " << application.AboveLayered << ", below "
		<< application.BelowEven << " -> " << application.BelowLayered);
	CHECK(application.AboveLayered < application.AboveEven - 20);
	CHECK(std::abs(application.BelowLayered - application.BelowEven) <= 2);
}

TEST_CASE("GPU ambient occlusion darkens the crease at a cube's base and leaves open ground and AO Off untouched"
	* doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	TempDirectory files("FunkeAmbientOcclusion_");
	// Mid grey: a bright albedo bounces most of the occluded light back (multi-bounce), which would hide the effect.
	const std::string path = Path::ToUtf8(files.Root / "grey.material");
	REQUIRE(File::WriteAllText(path, R"({"baseColor":{"r":0.5,"g":0.5,"b":0.5,"a":1}})"));
	const uint64_t material = Funke::UUID();
	AssetRegistry::RegisterBuiltInAsset(path, material, AssetKind::Material);
	AmbientOcclusionApplication application(material);
	char name[] = "Funke-AmbientOcclusion-Test";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	MESSAGE("crease luma (r+g+b): off " << application.CreaseOff << ", low " << application.CreaseLow << ", high "
		<< application.CreaseHigh << "; open ground difference " << application.OpenDifference
		<< "; largest brightening " << application.Brightened);
	// Off, then AO on and off again: the targets are released and nothing of them is left in the image.
	CHECK(application.OffRepeatDifference == 0);
	CHECK(application.CreaseHigh < application.CreaseOff * 0.9);
	CHECK(application.CreaseLow < application.CreaseOff * 0.93);
	CHECK(application.OpenDifference <= 3);
	// Occlusion only removes ambient light.
	CHECK(application.Brightened <= 1);
}

TEST_CASE("GPU indirect light bounces a glowing wall's colour onto the ground beside it and leaves Off untouched"
	* doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	TempDirectory files("FunkeIndirectDiffuse_");
	const std::string groundPath = Path::ToUtf8(files.Root / "ground.material");
	const std::string wallPath = Path::ToUtf8(files.Root / "wall.material");
	REQUIRE(File::WriteAllText(groundPath, R"({"baseColor":{"r":0.7,"g":0.7,"b":0.7,"a":1}})"));
	REQUIRE(File::WriteAllText(wallPath,
		R"({"baseColor":{"r":0.8,"g":0.05,"b":0.05,"a":1},"emissiveColor":{"r":1,"g":0.05,"b":0.05,"a":1},"emissiveIntensity":1.5})"));
	const uint64_t ground = Funke::UUID();
	const uint64_t wall = Funke::UUID();
	AssetRegistry::RegisterBuiltInAsset(groundPath, ground, AssetKind::Material);
	AssetRegistry::RegisterBuiltInAsset(wallPath, wall, AssetKind::Material);
	IndirectDiffuseApplication application(ground, wall);
	char name[] = "Funke-IndirectDiffuse-Test";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	MESSAGE("ground before the wall: off " << application.NearOff.x << "," << application.NearOff.y << "," << application.NearOff.z
		<< ", high " << application.NearHigh.x << "," << application.NearHigh.y << "," << application.NearHigh.z
		<< "; open ground difference " << application.OpenDifference << "; largest darkening " << application.Darkened
		<< "; first frame difference " << application.FirstFrameDifference);
	// Off, then on and off again: the targets are released and nothing of them is left in the image.
	CHECK(application.OffRepeatDifference == 0);
	// The first frame has no history yet, so nothing bounces.
	CHECK(application.FirstFrameDifference <= 1);
	// Red light from the wall: the ground turns redder, not just brighter.
	CHECK(application.NearHigh.x >= application.NearOff.x + 12);
	CHECK(application.NearHigh.x - application.NearOff.x > 2 * (application.NearHigh.y - application.NearOff.y));
	CHECK(application.OpenDifference <= 1);
	// Bounced light only adds.
	CHECK(application.Darkened <= 1);
}

TEST_CASE("GPU weighted blended transparency is independent of submission order and exact for one layer"
	* doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	TempDirectory files("FunkeTransparencyModes_");
	auto material = [&](const char* name, const char* color, int transparency) {
		const uint64_t id = Funke::UUID();
		const std::string path = Path::ToUtf8(files.Root / (std::string(name) + ".material"));
		REQUIRE(File::WriteAllText(path, std::string(R"({"surface":1,"lit":false,"baseColor":)") + color
			+ R"(,"transparency":)" + std::to_string(transparency) + "}"));
		AssetRegistry::RegisterBuiltInAsset(path, id, AssetKind::Material);
		return id;
	};
	const char* green = R"({"r":0,"g":1,"b":0,"a":0.5})";
	const char* red = R"({"r":1,"g":0,"b":0,"a":0.5})";
	TransparencyModeApplication::Materials materials{
		material("sortedShell", green, 0), material("sortedCore", red, 0),
		material("blendedShell", green, 2), material("blendedCore", red, 2),
		material("sortedSingle", red, 0), material("blendedSingle", red, 2) };
	TransparencyModeApplication application(materials);
	char name[] = "Funke-TransparencyModes-Test";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	MESSAGE("max channel difference: one layer sorted vs weighted blended " << application.SingleLayerDifference
		<< "; swapped submission order: sorted " << application.SortedOrderDifference << ", weighted blended "
		<< application.BlendedOrderDifference << "; blended centre " << application.BlendedCentre.r << ","
		<< application.BlendedCentre.g << "," << application.BlendedCentre.b);
	// One layer reduces to plain alpha blending (RGBA16F/R8 targets round slightly differently).
	CHECK(application.SingleLayerDifference <= 2);
	// Equal centres: the sorted path composites in submission order, so swapping it changes the image.
	CHECK(application.SortedOrderDifference > 20);
	CHECK(application.BlendedOrderDifference <= 1);
	// A weighted average of both layers (the nearer green weighs slightly more) over the 25 % blue that shows through.
	CHECK(application.BlendedCentre.r > 60);
	CHECK(application.BlendedCentre.g >= application.BlendedCentre.r);
	CHECK(application.BlendedCentre.g - application.BlendedCentre.r <= 25);
	CHECK(application.BlendedCentre.b > 40);
}

// The mesh shaders without unused lighting paths, which phones use: "1" on, "0" off.
struct MeshVariantScope {
	explicit MeshVariantScope(const char* value) { Set(value); }
	~MeshVariantScope() { Set(nullptr); }
	static void Set(const char* value) {
#ifdef FNK_PLATFORM_WINDOWS
		_putenv_s("FUNKE_TEST_MESH_VARIANTS", value ? value : "");
#else
		if (value) setenv("FUNKE_TEST_MESH_VARIANTS", value, 1);
		else unsetenv("FUNKE_TEST_MESH_VARIANTS");
#endif
	}
};

static void CheckLocalShadows() {
	TempDirectory files("FunkeLocalShadows_");
	// fn vertex routes the spot's slab through the custom shadow pipeline with the tile's own frame copy.
	const uint64_t material = RegisterProbeMaterial(files, "slab", R"WGSL(// @target Mesh3D
fn vertex(v: VertexData) -> VertexData {
 return v;
}
fn surface(in: SurfaceInput) -> SurfaceOutput {
 return defaultSurface(in);
}
)WGSL");
	LocalShadowApplication application(material);
	char name[] = "Funke-LocalShadows-Test";
	CHECK(RunBackgroundGpuApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	CHECK(application.Reused);
	CHECK(application.LightUpdated);
	const auto& off = application.Off;
	const auto& on = application.On;
	MESSAGE("ground luminance in the slab shadow / lit, shadows off: spot " << off.Spot << " / " << off.SpotLit
		<< ", point " << off.Point << " / " << off.PointLit << "; shadows on: spot " << on.Spot << " / " << on.SpotLit
		<< ", point " << on.Point << " / " << on.PointLit << "; shadow triangles " << application.ShadowTriangles);
	// Without shadows both probes are lit by their light.
	CHECK(off.Spot > 0.2f);
	CHECK(off.Point > 0.2f);
	// The slabs' shadows darken the ground behind them (the spot probe also gets the point light, which reaches
	// it unblocked); ground outside the shadows stays as it was.
	CHECK(on.Spot < off.Spot * 0.75f);
	CHECK(on.Point < off.Point * 0.5f);
	CHECK(on.SpotLit == doctest::Approx(off.SpotLit).epsilon(0.03));
	CHECK(on.PointLit == doctest::Approx(off.PointLit).epsilon(0.03));
	CHECK(application.ShadowTriangles > 0);
	CHECK(application.Stats.Requested == 2u);
	CHECK(application.Stats.Shadowed == 2u);
	CHECK(application.Stats.Dropped == 0u);
	CHECK(application.Stats.TilesUsed == 7u);
	CHECK(application.Stats.TileSize == 512u);
	// A third shadowed light past the budget is reported and leaves the others' shadows alone.
	CHECK(application.OverBudgetStats.Requested == 3u);
	CHECK(application.OverBudgetStats.Dropped == 1u);
	CHECK(application.OverBudget.Spot == doctest::Approx(on.Spot).epsilon(0.03));
	CHECK(application.OverBudget.Point == doctest::Approx(on.Point).epsilon(0.03));
	// Turning the point light off and on again reuses the atlas without stale shadows.
	CHECK(application.ToggledStats.TilesUsed == 1u);
	CHECK(application.Toggled.PointLit < off.PointLit * 0.5f);
	CHECK(application.Reenabled.Point == doctest::Approx(on.Point).epsilon(0.03));
	CHECK(application.Reenabled.Spot == doctest::Approx(on.Spot).epsilon(0.03));
}

TEST_CASE("GPU point and spot lights cast shadows within the local shadow budget" * doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	CheckLocalShadows();
}

TEST_CASE("GPU mesh shaders without unused lighting paths draw lights and shadows that are switched on later"
	* doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	struct Variants {
		explicit Variants(const char* value) { Set(value); }
		~Variants() { Set(nullptr); }
		static void Set(const char* value) {
#ifdef FNK_PLATFORM_WINDOWS
			_putenv_s("FUNKE_TEST_MESH_VARIANTS", value ? value : "");
#else
			if (value) setenv("FUNKE_TEST_MESH_VARIANTS", value, 1);
			else unsetenv("FUNKE_TEST_MESH_VARIANTS");
#endif
		}
	};
	const auto countPipelines = [](const char* variants) {
		const Variants scope(variants);
		const size_t before = Renderer3D::GetPipelineCreationCount();
		CheckLocalShadows();
		return Renderer3D::GetPipelineCreationCount() - before;
	};
	const size_t general = countPipelines("0");
	CHECK(countPipelines("1") > general);
}

TEST_CASE("Billboard bounds contain shader corners for every rotation and camera basis") {
	const glm::vec3 rights[] = { { 1, 0, 0 }, { 0.6f, 0.3f, -0.8f }, { 2, -0.5f, 0.25f } };
	const glm::vec3 ups[] = { { 0, 1, 0 }, { -0.2f, 0.9f, 0.3f }, { 1, 0.25f, -2 } };
	for (size_t basis = 0; basis < 3; ++basis) {
		const glm::vec3 extent = BillboardBoundsExtent(rights[basis], ups[basis]);
		for (int degrees = 0; degrees < 360; degrees += 5) {
			const float angle = glm::radians(static_cast<float>(degrees));
			for (float x : { -0.5f, 0.5f }) {
				for (float y : { -0.5f, 0.5f }) {
					const glm::vec2 rotated(x * std::cos(angle) - y * std::sin(angle), x * std::sin(angle) + y * std::cos(angle));
					const glm::vec3 corner = rights[basis] * rotated.x + ups[basis] * rotated.y;
					for (int axis = 0; axis < 3; ++axis) CHECK(std::abs(corner[axis]) <= extent[axis] + 1e-6f);
				}
			}
		}
	}
}

TEST_CASE("Particle frustum bounds preserve rotated edge billboards and reject offscreen emitters") {
	for (CameraProjection projection : { CameraProjection::Orthographic, CameraProjection::Perspective }) {
		Camera3DComponent camera;
		camera.Projection = projection;
		camera.FieldOfView = 90.0f;
		camera.OrthographicSize = 1.0f;
		camera.NearClip = 0.1f;
		camera.FarClip = 50.0f;
		const glm::mat4 view = glm::lookAtRH(glm::vec3(4, 3, 2), glm::vec3(-1, 1, -4), glm::vec3(0, 1, 0));
		const glm::mat4 inverseView = glm::inverse(view);
		const glm::mat4 viewProjection = camera.GetProjectionMatrix(1.0f) * view;
		const FrustumPlanes frustum = ExtractFrustum(viewProjection);
		const glm::vec3 right(view[0][0], view[1][0], view[2][0]);
		const glm::vec3 up(view[0][1], view[1][1], view[2][1]);
		const glm::vec3 extent = BillboardBoundsExtent(right, up);
		const float edge = projection == CameraProjection::Orthographic ? 1.0f : 5.0f;
		const glm::vec3 center = glm::vec3(inverseView * glm::vec4(edge + 0.6f, 0, -5, 1));
		const glm::vec3 visibleCorner = center - right * std::sqrt(0.5f);
		const glm::vec4 clip = viewProjection * glm::vec4(visibleCorner, 1);
		REQUIRE(std::abs(clip.x) < clip.w);
		REQUIRE(std::abs(clip.y) < clip.w);
		REQUIRE(clip.z > 0.0f);
		REQUIRE(clip.z < clip.w);
		CHECK(IntersectsFrustum(frustum, center, extent));

		const glm::mat4 emitter = glm::scale(glm::translate(glm::mat4(1), glm::vec3(30, -20, 10)), glm::vec3(-3, 0.25f, 2));
		const glm::vec3 local = glm::vec3(glm::inverse(emitter) * glm::vec4(center, 1));
		CHECK(IntersectsFrustum(frustum, glm::vec3(emitter * glm::vec4(local, 1)), extent));
		CHECK_FALSE(IntersectsFrustum(frustum, glm::vec3(inverseView * glm::vec4(100, 0, -5, 1)), extent));
		CHECK_FALSE(IntersectsFrustum(frustum, glm::vec3(inverseView * glm::vec4(0, 0, 60, 1)), extent));
		CHECK_FALSE(IntersectsFrustum(frustum, glm::vec3(inverseView * glm::vec4(0, 0, -60, 1)), extent));
	}
}

TEST_CASE("WebGPU frustum rejects geometry before the near plane and keeps crossing bounds") {
	for (CameraProjection projection : { CameraProjection::Orthographic, CameraProjection::Perspective }) {
		Camera3DComponent camera;
		camera.Projection = projection;
		camera.NearClip = 2.0f;
		camera.FarClip = 20.0f;
		const FrustumPlanes frustum = ExtractFrustum(camera.GetProjectionMatrix(1.0f));
		CHECK_FALSE(IntersectsFrustum(frustum, { 0, 0, -1 }, glm::vec3(0.1f)));
		CHECK(IntersectsFrustum(frustum, { 0, 0, -1.9f }, glm::vec3(0.2f)));
		CHECK(IntersectsFrustum(frustum, { 0, 0, -10 }, glm::vec3(0.1f)));
		CHECK_FALSE(IntersectsFrustum(frustum, { 0, 0, -21 }, glm::vec3(0.1f)));
	}
}

TEST_CASE("Light range spheres keep offscreen lights reaching the view with unnormalized planes") {
	FrustumPlanes frustum = ExtractFrustum(glm::orthoRH_ZO(-2.0f, 2.0f, -2.0f, 2.0f, 1.0f, 9.0f));
	for (int scale = 0; scale < 2; ++scale) {
		CHECK(IntersectsFrustumSphere(frustum, { 0, 0, -5 }, 0.0f));
		CHECK(IntersectsFrustumSphere(frustum, { 3, 0, -5 }, 1.0f));
		CHECK_FALSE(IntersectsFrustumSphere(frustum, { 3.01f, 0, -5 }, 1.0f));
		CHECK(IntersectsFrustumSphere(frustum, { -3, 0, -5 }, 1.0f));
		CHECK_FALSE(IntersectsFrustumSphere(frustum, { -3.01f, 0, -5 }, 1.0f));
		CHECK(IntersectsFrustumSphere(frustum, { 0, 3, -5 }, 1.0f));
		CHECK_FALSE(IntersectsFrustumSphere(frustum, { 0, 3.01f, -5 }, 1.0f));
		CHECK(IntersectsFrustumSphere(frustum, { 0, -3, -5 }, 1.0f));
		CHECK_FALSE(IntersectsFrustumSphere(frustum, { 0, -3.01f, -5 }, 1.0f));
		CHECK(IntersectsFrustumSphere(frustum, { 0, 0, 0 }, 1.0f));
		CHECK_FALSE(IntersectsFrustumSphere(frustum, { 0, 0, 0.01f }, 1.0f));
		CHECK(IntersectsFrustumSphere(frustum, { 0, 0, -10 }, 1.0f));
		CHECK_FALSE(IntersectsFrustumSphere(frustum, { 0, 0, -10.01f }, 1.0f));
		for (auto& plane : frustum.Planes) plane *= 7.0f;
	}
}

TEST_CASE("Light sphere culling retains every sampled illuminated point inside a rotated camera") {
	Camera3DComponent camera;
	camera.FarClip = 50.0f;
	const glm::mat4 view = glm::lookAtRH(glm::vec3(7, 3, 2), glm::vec3(-1, 1, -4), glm::vec3(0, 1, 0));
	for (CameraProjection projection : { CameraProjection::Orthographic, CameraProjection::Perspective }) {
		camera.Projection = projection;
		const glm::mat4 vp = camera.GetProjectionMatrix(1.7f) * view;
		const glm::mat4 inverse = glm::inverse(vp);
		const FrustumPlanes frustum = ExtractFrustum(vp);
		for (float x : { -0.99f, 0.0f, 0.99f }) {
			for (float y : { -0.99f, 0.0f, 0.99f }) {
				for (float z : { 0.01f, 0.5f, 0.99f }) {
					const glm::vec4 world = inverse * glm::vec4(x, y, z, 1);
					const glm::vec3 point = glm::vec3(world) / world.w;
					for (const glm::vec3 offset : { glm::vec3(4, 0, 0), glm::vec3(0, -4, 0), glm::vec3(0, 0, 4) }) {
						CHECK(IntersectsFrustumSphere(frustum, point + offset, 4.01f));
					}
				}
			}
		}
	}
}

TEST_CASE("Material JSON round-trips every field and keeps 64-bit texture GUIDs exact") {
	Material material;
	material.BaseColor = Color(0.2f, 0.4f, 0.6f, 1.0f);
	material.BaseColorTexture = 18446744073709551557ull;
	material.Metallic = 0.75f;
	material.Roughness = 0.2f;
	material.EmissiveColor = Color(1.0f, 0.5f, 0.0f, 1.0f);
	material.EmissiveIntensity = 3.0f;
	material.Tiling = { 2.0f, 4.0f };
	material.Offset = { 0.25f, 0.5f };
	material.Lit = false;
	material.Surface = MaterialSurface::Transparent;

	const Material loaded = MaterialFromJson(Json::Parse(Json::Stringify(MaterialToJson(material))));
	CHECK(loaded == material);
	CHECK(MaterialToJson(material).FindMember("baseColorTexture")->IsString());
}

TEST_CASE("Material JSON falls back to defaults for missing keys and clamps ranges") {
	const Material defaults{};
	CHECK(MaterialFromJson(Json::Parse("{}")) == defaults);

	const Material clamped = MaterialFromJson(Json::Parse(R"({"metallic": 4, "roughness": -1, "emissiveIntensity": -2})"));
	CHECK(clamped.Metallic == doctest::Approx(1.0f));
	CHECK(clamped.Roughness == doctest::Approx(0.0f));
	CHECK(clamped.EmissiveIntensity == doctest::Approx(0.0f));
	CHECK(clamped.Lit);
	CHECK(clamped.Surface == MaterialSurface::Opaque);

	CHECK(MaterialFromJson(Json::Parse(R"({"surface": 1})")).Surface == MaterialSurface::Transparent);
	CHECK(MaterialFromJson(Json::Parse(R"({"surface": 7})")).Surface == MaterialSurface::Opaque);

	// Fog defaults on; only the opt-out is written.
	CHECK(defaults.Fog);
	CHECK_FALSE(MaterialToJson(defaults).FindMember("fog"));
	Material skyDome;
	skyDome.Fog = false;
	CHECK_FALSE(MaterialFromJson(Json::Parse(Json::Stringify(MaterialToJson(skyDome)))).Fog);
}

TEST_CASE("Material transparency mode and transparent shadows are opt-in, round-trip and reject unknown values") {
	const Material defaults{};
	CHECK(defaults.Transparency == MaterialTransparency::Sorted);
	CHECK(defaults.TransparentShadows == TransparentShadowMode::Opaque);
	// Existing files keep their bytes: the defaults are not written.
	CHECK_FALSE(MaterialToJson(defaults).FindMember("transparency"));
	CHECK_FALSE(MaterialToJson(defaults).FindMember("transparentShadows"));

	Material glass;
	glass.Surface = MaterialSurface::Transparent;
	glass.DoubleSided = true;
	for (MaterialTransparency mode : { MaterialTransparency::SortedBackFacesFirst, MaterialTransparency::WeightedBlended }) {
		for (TransparentShadowMode shadows : { TransparentShadowMode::None, TransparentShadowMode::Dithered }) {
			glass.Transparency = mode;
			glass.TransparentShadows = shadows;
			CHECK(MaterialFromJson(Json::Parse(Json::Stringify(MaterialToJson(glass)))) == glass);
		}
	}
	CHECK(MaterialFromJson(Json::Parse(R"({"transparency": 2, "transparentShadows": 2})")).Transparency == MaterialTransparency::WeightedBlended);
	const Material invalid = MaterialFromJson(Json::Parse(R"({"transparency": 9, "transparentShadows": -1})"));
	CHECK(invalid.Transparency == MaterialTransparency::Sorted);
	CHECK(invalid.TransparentShadows == TransparentShadowMode::Opaque);
}

TEST_CASE("FBX imports static ASCII geometry and animated binary geometry in meters") {
	// gmake passes a relative __FILE__ ("src/..."), so walk up from it and from the working directory.
	const auto relative = std::filesystem::path("Tests") / "Funke-Engine-Tests" / "fixtures" / "models";
	std::filesystem::path root;
	for (auto directory : { std::filesystem::absolute(std::filesystem::path(__FILE__)).parent_path(), std::filesystem::current_path() }) {
		for (; root.empty(); directory = directory.parent_path()) {
			if (std::filesystem::exists(directory / relative)) root = directory / relative;
			if (directory == directory.parent_path()) break;
		}
	}
	REQUIRE_FALSE(root.empty());
	CHECK(IsMeshFileExtension(".fbx"));
	MeshAsset asset;
	REQUIRE(MeshLibrary::LoadAssetFromFile(Path::ToUtf8(root / "cube-ascii.fbx"), asset));
	CHECK(asset.Data.Indices.size() == 36);
	CHECK_FALSE(asset.Skin);
	REQUIRE(asset.Submeshes.size() == 1);
	CHECK(asset.Materials.at(asset.Submeshes.front().MaterialIndex).Key == "default");

	REQUIRE(MeshLibrary::LoadAssetFromFile(Path::ToUtf8(root / "slide.fbx"), asset));
	REQUIRE(asset.Data.Indices.size() == 36);
	REQUIRE(asset.Materials.size() == 2);
	REQUIRE(asset.Submeshes.size() == 2);
	CHECK(asset.Materials[0].Key == "name:Red");
	CHECK(asset.Materials[1].Key == "name:Blue");
	CHECK(asset.Materials[1].Surface.BaseColor.b == doctest::Approx(1));
	CHECK(asset.Materials[1].Surface.BaseColor.r == doctest::Approx(0));
	for (const auto& v : asset.Data.Vertices) {
		for (float coordinate : v.Position) CHECK(std::abs(coordinate) == doctest::Approx(1));
	}
	REQUIRE(asset.Skin);
	const auto& skin = *asset.Skin;
	REQUIRE(skin.Clips.size() == 1);
	CHECK(skin.FindNode("Bone") >= 0);
	CHECK(skin.Clips[0].Duration == doctest::Approx(1));
	std::vector<glm::mat4> nodes, joints;
	std::vector<MeshVertex> vertices;
	SkeletalAnimation::EvaluatePose(skin, { .Clip = 0, .Time = .5f }, nodes);
	SkeletalAnimation::ComputeJointMatrices(skin, nodes, joints);
	SkeletalAnimation::SkinVertices(skin, joints, vertices);
	REQUIRE(vertices.size() == asset.Data.Vertices.size());
	for (size_t i = 0; i < vertices.size(); ++i)
		CHECK(vertices[i].Position[0] == doctest::Approx(asset.Data.Vertices[i].Position[0] + .5f));

	TempDirectory fixture("BrokenFbx_");
	const auto bad = Path::ToUtf8(fixture.Root / "broken.fbx");
	REQUIRE(File::WriteAllText(bad, "not an FBX document"));
	CHECK_FALSE(MeshLibrary::LoadAssetFromFile(bad, asset));
	CHECK(asset.Data.Indices.empty());
}

namespace {
	// A 1 x 2 x 3 corner tetrahedron, wound counter-clockwise seen from outside.
	std::string TetrahedronFbx(const std::string& globals, const std::string& model, const std::string& geometry = {}, const std::string& more = {}) {
		return "; FBX 7.4.0 project file\nFBXHeaderExtension:  {\n FBXHeaderVersion: 1003\n FBXVersion: 7400\n}\n"
			"GlobalSettings:  {\n Properties70:  {\n" + globals + " }\n}\n"
			"Objects:  {\n Geometry: 1, \"Geometry::T\", \"Mesh\" {\n"
			"  Vertices: *12 {\n   a: 0,0,0,1,0,0,0,2,0,0,0,3\n  }\n"
			"  PolygonVertexIndex: *12 {\n   a: 0,2,-2,0,1,-4,0,3,-3,1,2,-4\n  }\n" + geometry + " }\n"
			" Model: 2, \"Model::T\", \"Mesh\" {\n  Version: 232\n  Properties70:  {\n" + model + "  }\n }\n" + more + "}\n"
			"Connections:  {\n C: \"OO\",1,2\n C: \"OO\",2,0\n" + (more.empty() ? "" : " C: \"OO\",10,2\n C: \"OO\",11,2\n") + "}\n";
	}
	std::string FbxVector(const std::string& name, const std::string& value) {
		return "   P: \"" + name + "\", \"Vector3D\", \"Vector\", \"\"," + value + "\n";
	}
	std::string FbxInt(const std::string& name, int value) { return "  P: \"" + name + "\", \"int\", \"Integer\", \"\"," + std::to_string(value) + "\n"; }
	std::string FbxUnit(double value) { return "  P: \"UnitScaleFactor\", \"double\", \"Number\", \"\"," + std::to_string(value) + "\n"; }
	std::string FbxAxes(int up, int upSign, int front, int frontSign, int right, int rightSign) {
		return FbxInt("UpAxis", up) + FbxInt("UpAxisSign", upSign) + FbxInt("FrontAxis", front) + FbxInt("FrontAxisSign", frontSign)
			+ FbxInt("CoordAxis", right) + FbxInt("CoordAxisSign", rightSign);
	}
	bool ParseFbxText(const std::string& text, MeshAsset& asset, std::string* error = nullptr) {
		return ParseFbx({ reinterpret_cast<const uint8_t*>(text.data()), text.size() }, {}, asset, error);
	}
}

TEST_CASE("FBX converts units, axes, pivots and mirrored scale") {
	const std::string meters = FbxUnit(100);
	struct Case { const char* Name; std::string Text; glm::vec3 Min, Max; };
	const Case cases[] = {
		{ "meters", TetrahedronFbx(meters, ""), { 0, 0, 0 }, { 1, 2, 3 } },
		{ "centimeters", TetrahedronFbx(FbxUnit(1), ""), { 0, 0, 0 }, { .01f, .02f, .03f } },
		{ "inches", TetrahedronFbx(FbxUnit(2.54), ""), { 0, 0, 0 }, { .0254f, .0508f, .0762f } },
		{ "Z up", TetrahedronFbx(meters + FbxAxes(2, 1, 1, -1, 0, 1), ""), { 0, 0, -2 }, { 1, 3, 0 } },
		{ "left-handed Y up", TetrahedronFbx(meters + FbxAxes(1, 1, 2, 1, 0, -1), ""), { -1, 0, 0 }, { 0, 2, 3 } },
		{ "scale", TetrahedronFbx(meters, FbxVector("Lcl Scaling", "2,3,4")), { 0, 0, 0 }, { 2, 6, 12 } },
		{ "one mirrored axis", TetrahedronFbx(meters, FbxVector("Lcl Scaling", "1,1,-2")), { 0, 0, -6 }, { 1, 2, 0 } },
		{ "three mirrored axes", TetrahedronFbx(meters, FbxVector("Lcl Scaling", "-1,-1,-1")), { -1, -2, -3 }, { 0, 0, 0 } },
		{ "translation", TetrahedronFbx(meters, FbxVector("Lcl Translation", "10,0,-1")), { 10, 0, -1 }, { 11, 2, 2 } },
		{ "rotation pivot", TetrahedronFbx(meters, FbxVector("RotationPivot", "1,0,0") + FbxVector("Lcl Rotation", "0,0,90")), { -1, -1, 0 }, { 1, 0, 3 } },
		{ "geometric pivot", TetrahedronFbx(meters, FbxVector("GeometricTranslation", "0,5,0") + FbxVector("Lcl Scaling", "2,2,2")), { 0, 10, 0 }, { 2, 14, 6 } },
	};
	for (const Case& entry : cases) {
		CAPTURE(entry.Name);
		MeshAsset asset;
		std::string error;
		REQUIRE_MESSAGE(ParseFbxText(entry.Text, asset, &error), error);
		REQUIRE(asset.Data.Indices.size() == 12);
		glm::vec3 low(1e9f), high(-1e9f);
		float volume = 0;
		for (size_t i = 0; i < 12; i += 3) {
			glm::vec3 p[3], normal(0.f);
			for (size_t k = 0; k < 3; ++k) {
				const auto& v = asset.Data.Vertices.at(asset.Data.Indices[i + k]);
				p[k] = { v.Position[0], v.Position[1], v.Position[2] };
				normal += glm::vec3(v.Normal[0], v.Normal[1], v.Normal[2]) / 3.f;
				low = glm::min(low, p[k]);
				high = glm::max(high, p[k]);
			}
			const glm::vec3 face = glm::cross(p[1] - p[0], p[2] - p[0]);
			volume += glm::dot(p[0], glm::cross(p[1], p[2]));
			// Lighting and culling must agree, or a mirrored model turns inside out.
			CHECK(glm::dot(glm::normalize(face), normal) == doctest::Approx(1).epsilon(.001));
		}
		const glm::vec3 size = entry.Max - entry.Min;
		CHECK(volume == doctest::Approx(size.x * size.y * size.z).epsilon(.001));
		for (int axis = 0; axis < 3; ++axis) {
			CHECK(std::abs(low[axis] - entry.Min[axis]) < 1e-4f);
			CHECK(std::abs(high[axis] - entry.Max[axis]) < 1e-4f);
		}
	}
}

TEST_CASE("FBX keeps material order, flips UVs and rejects unsupported files with a reason") {
	const std::string layers = "  LayerElementMaterial: 0 {\n   MappingInformationType: \"ByPolygon\"\n   ReferenceInformationType: \"IndexToDirect\"\n   Materials: *4 {\n    a: 1,0,0,1\n   }\n  }\n"
		"  LayerElementUV: 0 {\n   MappingInformationType: \"ByPolygonVertex\"\n   ReferenceInformationType: \"Direct\"\n   UV: *24 {\n    a: 0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25,0.25\n   }\n  }\n"
		"  Layer: 0 {\n   LayerElement:  {\n    Type: \"LayerElementMaterial\"\n    TypedIndex: 0\n   }\n   LayerElement:  {\n    Type: \"LayerElementUV\"\n    TypedIndex: 0\n   }\n  }\n";
	const auto material = [](int id, const std::string& name, const std::string& color) {
		return " Material: " + std::to_string(id) + ", \"Material::" + name + "\", \"\" {\n  ShadingModel: \"phong\"\n  Properties70:  {\n"
			"   P: \"DiffuseColor\", \"Color\", \"\", \"A\"," + color + "\n  }\n }\n";
	};
	MeshAsset asset;
	std::string error;
	REQUIRE_MESSAGE(ParseFbxText(TetrahedronFbx(FbxUnit(100), "", layers, material(10, "Hull", "1,0,0") + material(11, "Glow", "0,1,0")), asset, &error), error);
	REQUIRE(asset.Materials.size() == 2);
	const std::string expected[] = { "name:Glow", "name:Hull", "name:Glow" };
	REQUIRE(asset.Submeshes.size() == 3);
	for (size_t i = 0; i < 3; ++i) {
		const auto& slot = asset.Materials.at(asset.Submeshes[i].MaterialIndex);
		CHECK(slot.Key == expected[i]);
		CHECK(slot.Surface.BaseColor.g == doctest::Approx(slot.Key == "name:Glow" ? 1 : 0));
	}
	for (const auto& v : asset.Data.Vertices) CHECK(v.UV[1] == doctest::Approx(.75));

	const auto rejected = [&](const std::string& text) {
		error.clear();
		CHECK_FALSE(ParseFbxText(text, asset, &error));
		CHECK(asset.Data.Indices.empty());
		return error;
	};
	const std::string valid = TetrahedronFbx(FbxUnit(100), "");
	CHECK(rejected("; FBX 7.4.0 project file\nFBXHeaderExtension:  {\n FBXVersion: 7400\n}\nObjects:  {\n}\n") == "FBX contains no triangle meshes");
	CHECK_FALSE(rejected("v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n").empty());
	CHECK_FALSE(rejected("").empty());
	CHECK_FALSE(rejected(valid.substr(0, valid.find("PolygonVertexIndex") + 30)).empty());
	CHECK_FALSE(rejected(std::string("Kaydara FBX Binary  \0\x1a\0\xe8\x1c\0\0", 27) + std::string(64, '\x7f')).empty());
}

TEST_CASE("OBJ smoothing groups preserve hard edges and concave faces preserve area") {
	PrimitiveMeshData mesh;
	const std::string points = "v 0 0 0\nv 1 0 0\nv 0 1 0\nv 0 0 1\n";
	REQUIRE(ParseObjMesh(points + "s 1\nf 1 2 3\nf 1 4 2\n", mesh));
	CHECK(mesh.Vertices.size() == 4);
	for (const std::string group : { "s off", "s 0", "s 2" }) {
		REQUIRE(ParseObjMesh(points + "s 1\nf 1 2 3\n" + group + "\nf 1 4 2\n", mesh));
		REQUIRE(mesh.Vertices.size() == 6);
		CHECK(mesh.Vertices[0].Normal[2] == doctest::Approx(1));
		CHECK(mesh.Vertices[3].Normal[1] == doctest::Approx(1));
	}
	REQUIRE(ParseObjMesh("v 0 0 0\nv 3 0 0\nv 3 3 0\nv 2 1 0\nv 0 3 0\nf 1 2 3 4 5\n", mesh));
	REQUIRE(mesh.Indices.size() == 9);
	float area = 0;
	for (int i = 0; i < 9; i += 3) {
		const auto& a = mesh.Vertices.at(mesh.Indices[i]).Position;
		const auto& b = mesh.Vertices.at(mesh.Indices[i + 1]).Position;
		const auto& c = mesh.Vertices.at(mesh.Indices[i + 2]).Position;
		area += .5f * std::abs((b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]));
	}
	CHECK(area == doctest::Approx(6));
}

TEST_CASE("OBJ material runs and named slots survive reordered MTL files") {
	TempDirectory fixture("FunkeObjMaterials_");
	const auto path = Path::ToUtf8(fixture.Root / "model.obj");
	const auto library = Path::ToUtf8(fixture.Root / "model library.mtl");
	const std::string faces = "v 0 0 0\nv 1 0 0\nv 0 1 0\nusemtl Red\nf 1 2 3\nusemtl Blue\nf 1 2 3\nusemtl Red\nf 1 2 3\n";
	std::vector<uint8_t> tga(21, 0);
	tga[2] = 2; tga[12] = tga[14] = 1; tga[16] = 24; tga[20] = 255;
	const std::string red = "newmtl Red\nKd 1 0 0\nd 0.5\nNs 30\nmap_Kd red pixel.tga\n";
	const std::string blue = "newmtl Blue\nKd 0 0 1\nKe 0 0 0.2\n";
	REQUIRE(File::WriteAllText(path, "mtllib model library.mtl\n" + faces));
	MeshAsset asset;
	REQUIRE(MeshLibrary::LoadAssetFromFile(path, asset));
	REQUIRE(asset.Submeshes.size() == 3);
	REQUIRE(asset.Materials.size() == 2);
	CHECK(asset.Data.Indices.size() == 9);
	CHECK(asset.Textures.empty());
	for (const auto& range : asset.Submeshes) {
		const auto& material = asset.Materials.at(range.MaterialIndex);
		CHECK(material.Key == (range.FirstIndex == 3 ? "name:Blue" : "name:Red"));
		CHECK(material.Surface == Material{});
		CHECK(material.Textures[0] == -1);
	}

	// Copy the library and texture separately, without touching the OBJ between reloads.
	constexpr uint64_t guid = 0x1234abc56789ull;
	REQUIRE(MeshLibrary::StoreLoadedAsset(guid, path, std::move(asset)));
	REQUIRE(File::WriteAllText(library, red + blue));
	MeshLibrary::ReloadChangedFromDisk();
	const auto* untextured = MeshLibrary::FindLoaded(guid);
	REQUIRE(untextured);
	REQUIRE(untextured->Materials.size() == 2);
	CHECK(untextured->Textures.empty());
	CHECK(untextured->Materials[0].Textures[0] == -1);
	CHECK(untextured->Materials[0].Surface.BaseColor.g == 0);
	CHECK(untextured->Materials[0].Surface.Surface == MaterialSurface::Transparent);
	CHECK(untextured->Materials[1].Surface.EmissiveColor.b == doctest::Approx(.2));
	REQUIRE(File::WriteAllBytes(Path::ToUtf8(fixture.Root / "red pixel.tga"), tga));
	MeshLibrary::ReloadChangedFromDisk();
	const auto* restored = MeshLibrary::FindLoaded(guid);
	REQUIRE(restored);
	REQUIRE(restored->Textures.size() == 1);
	CHECK(restored->Materials.at(0).Textures[0] == 0);
	MeshLibrary::Invalidate(guid);

	for (const std::string& mtl : {red + blue, blue + red}) {
		REQUIRE(File::WriteAllText(library, mtl));
		REQUIRE(MeshLibrary::LoadAssetFromFile(path, asset));
		REQUIRE(asset.Submeshes.size() == 3);
		REQUIRE(asset.Materials.size() == 2);
		REQUIRE(asset.Textures.size() == 1);
		REQUIRE(asset.Textures.front().Image);
		CHECK(asset.Textures.front().Image->Width == 1);
		for (uint32_t i = 0; i < 3; ++i) {
			const auto& range = asset.Submeshes[i];
			CHECK(range.FirstIndex == i * 3);
			CHECK(range.IndexCount == 3);
			const auto& material = asset.Materials.at(range.MaterialIndex);
			CHECK(material.Key == (i == 1 ? "name:Blue" : "name:Red"));
			if (i != 1) {
				CHECK(material.Surface.Roughness == doctest::Approx(0.25));
				CHECK(material.Surface.Surface == MaterialSurface::Transparent);
			}
		}
	}
	REQUIRE(File::WriteAllText(library, red + "Pr 0.6\nPm 0.4\nnorm red pixel.tga\nmap_Ke red pixel.tga\nmap_AO red pixel.tga\n" + blue));
	REQUIRE(MeshLibrary::LoadAssetFromFile(path, asset));
	REQUIRE(asset.Textures.size() == 1);
	const auto& material = asset.Materials.at(0);
	CHECK(material.Surface.Metallic == doctest::Approx(.4));
	CHECK(material.Surface.Roughness == doctest::Approx(.6));
	for (int slot : { 0, 1, 3, 4 }) CHECK(material.Textures[slot] == 0);
	REQUIRE(File::WriteAllText(path, "mtllib \"model library.mtl\"\tmissing.mtl blue.mtl\n" + faces));
	REQUIRE(File::WriteAllText(library, red));
	REQUIRE(File::WriteAllText(Path::ToUtf8(fixture.Root / "blue.mtl"), blue));
	REQUIRE(MeshLibrary::LoadAssetFromFile(path, asset));
	CHECK(asset.Materials.at(1).Surface.EmissiveColor.b == doctest::Approx(.2));
	REQUIRE(File::WriteAllText(path, "mtllib model library.mtl\n" + faces));
	REQUIRE(File::WriteAllText(library, red + "map_Kd ../outside.png\n" + blue));
	CHECK_FALSE(MeshLibrary::LoadAssetFromFile(path, asset));
	REQUIRE(File::WriteAllText(path, "mtllib ../outside.mtl\n" + faces));
	CHECK_FALSE(MeshLibrary::LoadAssetFromFile(path, asset));
}

TEST_CASE("OBJ parser triangulates polygons, shares corners and flips V") {
	const char* obj = R"(# quad in XY facing +Z
o Quad
v -1 -1 0
v  1 -1 0
v  1  1 0
v -1  1 0
vt 0 0
vt 1 0
vt 1 1
vt 0 1
vn 0 0 1
usemtl Whatever
f 1/1/1 2/2/1 3/3/1 4/4/1
f -4/-4/-1 -2/-2/-1 -1/-1/-1
)";
	PrimitiveMeshData mesh;
	std::string error;
	REQUIRE(ParseObjMesh(obj, mesh, &error));
	CHECK(error.empty());
	// The second face only reuses corners of the first.
	CHECK(mesh.Vertices.size() == 4);
	REQUIRE(mesh.Indices.size() == 9);
	CHECK(mesh.Indices[0] == 0);
	CHECK(mesh.Indices[1] == 1);
	CHECK(mesh.Indices[2] == 2);
	CHECK(mesh.Indices[3] == 0);
	CHECK(mesh.Indices[4] == 2);
	CHECK(mesh.Indices[5] == 3);
	CHECK(mesh.Vertices[0].UV[1] == doctest::Approx(1.0f));
	CHECK(mesh.Vertices[2].UV[1] == doctest::Approx(0.0f));
	CHECK(mesh.Vertices[3].Normal[2] == doctest::Approx(1.0f));
}

TEST_CASE("OBJ parser generates smooth normals and reports bad files") {
	PrimitiveMeshData mesh;
	std::string error;
	// Counter-clockwise seen from +Y, positions only.
	REQUIRE(ParseObjMesh("v 0 0 0\nv 0 0 -1\nv 1 0 0\nf 1 3 2\n", mesh, &error));
	REQUIRE(mesh.Vertices.size() == 3);
	for (const MeshVertex& v : mesh.Vertices) {
		CHECK(v.Normal[1] == doctest::Approx(1.0f));
		CHECK(v.UV[0] == doctest::Approx(0.0f));
	}

	CHECK_FALSE(ParseObjMesh("v 0 0 0\nv 1 0 0\nf 1 2 3\n", mesh, &error));
	CHECK(error.find("line 3") != std::string::npos);
	CHECK(mesh.Vertices.empty());
	CHECK_FALSE(ParseObjMesh("v 0 0 0\nv 1 0 0\nv 0 1 0\n", mesh, &error));
	CHECK_FALSE(ParseObjMesh("v 0 zero 0\n", mesh, &error));
	CHECK_FALSE(ParseObjMesh("v 0 0 0\nv 1 0 0\nf 1 2\n", mesh, &error));
}

TEST_CASE("MeshLibrary loads .obj files from disk") {
	TempDirectory dir("FunkeMeshRT_");
	const std::string path = (dir.Root / "Assets" / "Tri.obj").string();
	REQUIRE(File::WriteAllText(path, "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n"));
	PrimitiveMeshData mesh;
	REQUIRE(MeshLibrary::LoadFromFile(path, mesh));
	CHECK(mesh.Indices.size() == 3);

	REQUIRE(File::WriteAllText(path, "nothing here"));
	CHECK_FALSE(MeshLibrary::LoadFromFile(path, mesh));
	CHECK_FALSE(MeshLibrary::LoadFromFile((dir.Root / "Missing.obj").string(), mesh));
	CHECK(MeshLibrary::Get(0) == nullptr);
}

TEST_CASE("Runtime meshes start empty, take new geometry with a new revision and survive Clear") {
	const uint64_t guid = MeshLibrary::CreateRuntime();
	CHECK(IsRuntimeMeshGuid(guid));
	CHECK(MeshLibrary::IsLiveRuntime(guid));
	CHECK(MeshLibrary::Get(guid) == nullptr);

	PrimitiveMeshData tri;
	tri.Vertices = { MeshVertex{ { 0, 0, 0 }, {}, {} }, MeshVertex{ { 1, 0, 0 }, {}, {} }, MeshVertex{ { 0, 2, 0 }, {}, {} } };
	tri.Indices = { 0, 1, 2 };
	REQUIRE(MeshLibrary::SetRuntimeData(guid, PrimitiveMeshData(tri)));
	const MeshAsset* first = MeshLibrary::Get(guid);
	REQUIRE(first != nullptr);
	const uint32_t firstRevision = first->Revision;
	CHECK(first->BoundsMax.y == doctest::Approx(2.0f));

	REQUIRE(MeshLibrary::SetRuntimeData(guid, PrimitiveMeshData(tri)));
	CHECK(MeshLibrary::Get(guid)->Revision != firstRevision);

	PrimitiveMeshData broken = tri;
	broken.Indices = { 0, 1, 3 };
	CHECK_FALSE(MeshLibrary::SetRuntimeData(guid, std::move(broken)));
	CHECK(MeshLibrary::Get(guid)->Data.Indices.size() == 3);

	// Neither project reloads nor asset invalidation may drop geometry a script still owns.
	MeshLibrary::Clear();
	MeshLibrary::Invalidate(guid);
	CHECK(MeshLibrary::Get(guid) != nullptr);

	CHECK(MeshLibrary::DestroyRuntime(guid));
	CHECK_FALSE(MeshLibrary::IsLiveRuntime(guid));
	CHECK(MeshLibrary::Get(guid) == nullptr);
	CHECK_FALSE(MeshLibrary::SetRuntimeData(guid, PrimitiveMeshData(tri)));
	CHECK_FALSE(MeshLibrary::DestroyRuntime(guid));
}

TEST_CASE("RecalculateNormals averages adjacent faces") {
	PrimitiveMeshData mesh;
	// Two triangles folded 90 degrees along the X axis: one facing +Y, one facing +Z.
	mesh.Vertices = { MeshVertex{ { 0, 0, 0 }, {}, {} }, MeshVertex{ { 1, 0, 0 }, {}, {} },
		MeshVertex{ { 0, 0, -1 }, {}, {} }, MeshVertex{ { 0, 1, 0 }, {}, {} }, MeshVertex{ { 5, 5, 5 }, {}, {} } };
	mesh.Indices = { 0, 1, 2, 0, 1, 3 };
	RecalculateNormals(mesh);
	const float diagonal = std::sqrt(0.5f);
	CHECK(mesh.Vertices[0].Normal[1] == doctest::Approx(diagonal));
	CHECK(mesh.Vertices[0].Normal[2] == doctest::Approx(diagonal));
	CHECK(mesh.Vertices[2].Normal[1] == doctest::Approx(1.0f));
	CHECK(mesh.Vertices[3].Normal[2] == doctest::Approx(1.0f));
	CHECK(mesh.Vertices[4].Normal[1] == doctest::Approx(1.0f));
}

TEST_CASE("Mesh_SetData binding builds a runtime mesh from flat arrays and rejects asset GUIDs") {
	NativeBindings bindings{};
	ScriptBindings::PopulateNativeBindings(bindings);
	REQUIRE(bindings.Mesh_CreateRuntime != nullptr);
	REQUIRE(bindings.Mesh_SetData != nullptr);
	REQUIRE(bindings.Mesh_DestroyRuntime != nullptr);
	REQUIRE(bindings.Mesh_IsRuntime != nullptr);

	const uint64_t guid = bindings.Mesh_CreateRuntime();
	CHECK(bindings.Mesh_IsRuntime(guid) == 1);
	const float positions[] = { 0, 0, 0, 0, 0, -1, 1, 0, 0 };
	const float uvs[] = { 0, 0, 1, 0, 0, 1 };
	const uint32_t indices[] = { 0, 2, 1 };
	REQUIRE(bindings.Mesh_SetData(guid, positions, nullptr, uvs, 3, indices, 3) == 1);
	const MeshAsset* asset = MeshLibrary::Get(guid);
	REQUIRE(asset != nullptr);
	CHECK(asset->Data.Vertices[1].Position[2] == doctest::Approx(-1.0f));
	CHECK(asset->Data.Vertices[1].UV[0] == doctest::Approx(1.0f));
	// No normals passed: recalculated from the counter-clockwise triangle seen from +Y.
	CHECK(asset->Data.Vertices[0].Normal[1] == doctest::Approx(1.0f));

	const uint32_t outOfRange[] = { 0, 1, 7 };
	CHECK(bindings.Mesh_SetData(guid, positions, nullptr, nullptr, 3, outOfRange, 3) == 0);
	CHECK(bindings.Mesh_SetData(guid, nullptr, nullptr, nullptr, 3, indices, 3) == 0);
	CHECK(bindings.Mesh_SetData(12345, positions, nullptr, nullptr, 3, indices, 3) == 0);
	CHECK(bindings.Mesh_IsRuntime(12345) == 0);

	CHECK(bindings.Mesh_DestroyRuntime(guid) == 1);
	CHECK(bindings.Mesh_IsRuntime(guid) == 0);
}

TEST_CASE("MeshLibrary::WriteRuntimeData rewrites a runtime mesh in place") {
	const uint64_t guid = MeshLibrary::CreateRuntime();
	std::vector<float> positions, normals;
	std::vector<uint32_t> indices;
	for (uint32_t q = 0; q < 64; ++q) {
		const float x = static_cast<float>(q);
		const float quad[] = { x, 0, 0, x + 1, 0, 0, x + 1, 0, -1, x, 0, -1 };
		positions.insert(positions.end(), std::begin(quad), std::end(quad));
		for (int k = 0; k < 4; ++k) normals.insert(normals.end(), { 0.0f, 1.0f, 0.0f });
		const uint32_t v = q * 4;
		indices.insert(indices.end(), { v, v + 1, v + 2, v, v + 2, v + 3 });
	}
	REQUIRE(MeshLibrary::WriteRuntimeData(guid, positions.data(), normals.data(), nullptr, 256, indices.data(), indices.size()));
	const MeshAsset* asset = MeshLibrary::Get(guid);
	REQUIRE(asset != nullptr);
	const uint32_t firstRevision = asset->Revision;
	const MeshVertex* storage = asset->Data.Vertices.data();
	CHECK(asset->BoundsMax.x == doctest::Approx(64.0f));
	CHECK(asset->BoundsMin.z == doctest::Approx(-1.0f));
	CHECK(asset->Data.Vertices[5].Normal[1] == doctest::Approx(1.0f));

	// A smaller rewrite reuses the storage, moves the bounds and bumps the revision.
	REQUIRE(MeshLibrary::WriteRuntimeData(guid, positions.data(), normals.data(), nullptr, 8, indices.data(), 12));
	asset = MeshLibrary::Get(guid);
	REQUIRE(asset != nullptr);
	CHECK(asset->Data.Vertices.data() == storage);
	CHECK(asset->Data.Vertices.size() == 8);
	CHECK(asset->Data.Indices.size() == 12);
	CHECK(asset->BoundsMax.x == doctest::Approx(2.0f));
	CHECK(asset->Revision != firstRevision);

	// A rejected write (index past the vertices) leaves the mesh as it was.
	const uint32_t bad[] = { 0, 1, 9 };
	CHECK_FALSE(MeshLibrary::WriteRuntimeData(guid, positions.data(), nullptr, nullptr, 8, bad, 3));
	CHECK(MeshLibrary::Get(guid)->Data.Vertices.size() == 8);
	CHECK(MeshLibrary::Get(guid)->BoundsMax.x == doctest::Approx(2.0f));
	CHECK(MeshLibrary::DestroyRuntime(guid));
}

TEST_CASE("MaterialLibrary saves and reloads .material files") {
	TempDirectory dir("FunkeMaterialRT_");
	const std::string path = (dir.Root / "Assets" / "Red.material").string();
	Material material;
	material.BaseColor = Color(1.0f, 0.0f, 0.0f, 1.0f);
	material.Roughness = 0.9f;
	REQUIRE(MaterialLibrary::SaveToFile(path, material));

	Material loaded;
	REQUIRE(MaterialLibrary::LoadFromFile(path, loaded));
	CHECK(loaded == material);

	REQUIRE(File::WriteAllText(path, "{ not json"));
	CHECK_FALSE(MaterialLibrary::LoadFromFile(path, loaded));
	CHECK_FALSE(MaterialLibrary::LoadFromFile((dir.Root / "Missing.material").string(), loaded));
	CHECK(MaterialLibrary::Get(0) == nullptr);
}

TEST_CASE("Point light falloff is 1 at the light, 0 at its range and decreasing in between") {
	CHECK(Lighting3D::PointAttenuation(0.0f, 10.0f) == doctest::Approx(1.0f));
	CHECK(Lighting3D::PointAttenuation(10.0f, 10.0f) == doctest::Approx(0.0f));
	CHECK(Lighting3D::PointAttenuation(12.0f, 10.0f) == doctest::Approx(0.0f));
	CHECK(Lighting3D::PointAttenuation(1.0f, 0.0f) == doctest::Approx(0.0f));
	float previous = 2.0f;
	for (float d = 0.0f; d <= 10.0f; d += 0.5f) {
		const float value = Lighting3D::PointAttenuation(d, 10.0f);
		CHECK(value <= previous);
		previous = value;
	}
	// Far from the range edge it is plain inverse-square.
	CHECK(Lighting3D::PointAttenuation(3.0f, 1000.0f) == doctest::Approx(1.0f / 10.0f).epsilon(1e-3));
}

TEST_CASE("Spot cone is full inside the inner angle and zero outside the outer angle") {
	float cosInner = 0.0f, cosOuter = 0.0f;
	Lighting3D::SpotAnglesToCosines(20.0f, 30.0f, cosInner, cosOuter);
	CHECK(Lighting3D::SpotConeFactor(std::cos(glm::radians(10.0f)), cosInner, cosOuter) == doctest::Approx(1.0f));
	CHECK(Lighting3D::SpotConeFactor(std::cos(glm::radians(35.0f)), cosInner, cosOuter) == doctest::Approx(0.0f));
	const float edge = Lighting3D::SpotConeFactor(std::cos(glm::radians(25.0f)), cosInner, cosOuter);
	CHECK(edge > 0.0f);
	CHECK(edge < 1.0f);

	// Inner wider than outer is clamped to the outer angle instead of inverting the cone.
	Lighting3D::SpotAnglesToCosines(50.0f, 30.0f, cosInner, cosOuter);
	CHECK(cosInner == doctest::Approx(cosOuter));
}

TEST_CASE("Light selection keeps directional lights first and the nearest local lights up to the limit") {
	std::vector<Lighting3D::LightCandidate> candidates;
	candidates.push_back(MakePoint({ 100.0f, 0.0f, 0.0f }, 5.0f));   // far
	Lighting3D::LightCandidate sun;
	sun.Type = Lighting3D::LightType::Directional;
	candidates.push_back(sun);
	candidates.push_back(MakePoint({ 2.0f, 0.0f, 0.0f }, 5.0f));     // camera inside its range
	candidates.push_back(MakePoint({ 20.0f, 0.0f, 0.0f }, 5.0f));
	Lighting3D::LightCandidate dark = MakePoint({ 0.0f, 0.0f, 0.0f }, 5.0f);
	dark.Radiance = glm::vec3(0.0f);
	candidates.push_back(dark);

	const auto selected = Lighting3D::SelectLights(candidates, glm::vec3(0.0f), 3);
	REQUIRE(selected.size() == 3);
	CHECK(selected[0].Type == Lighting3D::LightType::Directional);
	CHECK(selected[1].Position.x == doctest::Approx(2.0f));
	CHECK(selected[2].Position.x == doctest::Approx(20.0f));

	CHECK(Lighting3D::SelectLights(candidates, glm::vec3(0.0f), 0).empty());
	CHECK(Lighting3D::SelectLights(candidates, glm::vec3(0.0f), 1000).size() == 4);

	std::vector<Lighting3D::LightCandidate> many(Lighting3D::k_MaxLights + 10, MakePoint({ 0.0f, 0.0f, 0.0f }, 1.0f));
	CHECK(Lighting3D::SelectLights(many, glm::vec3(0.0f), 1000).size() == static_cast<size_t>(Lighting3D::k_MaxLights));
}

TEST_CASE("Light selection matches a stable full sort when the light budget overflows") {
	std::vector<Lighting3D::LightCandidate> candidates;
	for (int i = 0; i < 513; ++i) {
		auto light = MakePoint(glm::vec3(static_cast<float>((i * 37) % 101 - 50), 0.0f, 0.0f), static_cast<float>(i % 7));
		light.Type = i % 17 == 0 ? Lighting3D::LightType::Directional
			: i % 2 == 0 ? Lighting3D::LightType::Spot : Lighting3D::LightType::Point;
		light.Radiance = i % 13 == 0 ? glm::vec3(0.0f) : glm::vec3(static_cast<float>(i + 1));
		candidates.push_back(light);
	}
	for (const glm::vec3 camera : { glm::vec3(0.0f), glm::vec3(7.0f, -3.0f, 2.0f) }) {
		std::vector<Lighting3D::LightCandidate> expected;
		for (const auto& light : candidates) {
			if (light.Radiance.x > 0.0f && (light.Type == Lighting3D::LightType::Directional || light.Range > 0.0f)) {
				expected.push_back(light);
			}
		}
		std::stable_sort(expected.begin(), expected.end(), [&](const auto& a, const auto& b) {
			const bool directionalA = a.Type == Lighting3D::LightType::Directional;
			const bool directionalB = b.Type == Lighting3D::LightType::Directional;
			if (directionalA != directionalB) return directionalA;
			if (directionalA) return false;
			return glm::length(a.Position - camera) - a.Range < glm::length(b.Position - camera) - b.Range;
		});
		for (const int limit : { -1, 0, 1, 16, 32, 63, 64, 1000 }) {
			const auto selected = Lighting3D::SelectLights(candidates, camera, limit);
			const size_t count = std::min(expected.size(), static_cast<size_t>(std::clamp(limit, 0, Lighting3D::k_MaxLights)));
			REQUIRE(selected.size() == count);
			for (size_t i = 0; i < count; ++i) CHECK(selected[i].Radiance.x == expected[i].Radiance.x);
		}
	}
}

TEST_CASE("Light selection preserves source order for equal sphere distances at the budget boundary") {
	std::vector<Lighting3D::LightCandidate> candidates;
	for (int i = 0; i < 256; ++i) {
		auto light = MakePoint(glm::vec3(static_cast<float>(i % 8 + 1), 0.0f, 0.0f), static_cast<float>(i % 8 + 2));
		light.Radiance.x = static_cast<float>(i + 1);
		candidates.push_back(light);
	}
	const auto selected = Lighting3D::SelectLights(candidates, glm::vec3(0.0f), Lighting3D::k_MaxLights);
	REQUIRE(selected.size() == static_cast<size_t>(Lighting3D::k_MaxLights));
	for (size_t i = 0; i < selected.size(); ++i) CHECK(selected[i].Radiance.x == candidates[i].Radiance.x);
}

TEST_CASE("Directional shadow matrix covers the camera frustum slice up to the shadow distance") {
	Camera3DComponent camera;
	glm::mat4 cameraWorld(1.0f);
	cameraWorld[3] = glm::vec4(3.0f, 2.0f, 8.0f, 1.0f);
	const glm::mat4 view = Camera3DComponent::ViewFromWorld(cameraWorld);
	const glm::mat4 projection = camera.GetProjectionMatrix(16.0f / 9.0f);
	const glm::vec3 lightDirection = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.3f));

	float texel = 0.0f, depthRange = 0.0f;
	const glm::mat4 shadow = Lighting3D::ComputeDirectionalShadowMatrix(view, projection, lightDirection, 30.0f, 2048, &texel, &depthRange);
	CHECK(texel > 0.0f);
	CHECK(depthRange > 0.0f);

	auto inside = [&](const glm::vec3& world) {
		const glm::vec4 clip = shadow * glm::vec4(world, 1.0f);
		const glm::vec3 ndc = glm::vec3(clip) / clip.w;
		return ndc.x >= -1.0f && ndc.x <= 1.0f && ndc.y >= -1.0f && ndc.y <= 1.0f && ndc.z >= 0.0f && ndc.z <= 1.0f;
	};
	CHECK(inside(glm::vec3(cameraWorld[3])));
	CHECK(inside(glm::vec3(3.0f, 2.0f, 8.0f - 25.0f)));   // straight ahead inside the slice
	CHECK_FALSE(inside(glm::vec3(3.0f, 2.0f, 8.0f - 200.0f)));

	// A caster above the slice, towards the light, still lands in front of the receiver in depth.
	const glm::vec3 receiver(3.0f, 0.0f, 0.0f);
	const glm::vec3 caster = receiver - lightDirection * 5.0f;
	const glm::vec4 receiverClip = shadow * glm::vec4(receiver, 1.0f);
	const glm::vec4 casterClip = shadow * glm::vec4(caster, 1.0f);
	CHECK(casterClip.z / casterClip.w < receiverClip.z / receiverClip.w);
}

TEST_CASE("Shadow cascades split the shadow distance by fixed shares and one cascade is the single map") {
	using Fractions = std::array<float, Lighting3D::k_MaxShadowCascades>;
	CHECK(Lighting3D::GetCascadeSplitFractions(1) == Fractions{ 1.0f, 1.0f, 1.0f, 1.0f });
	CHECK(Lighting3D::GetCascadeSplitFractions(2) == Fractions{ 0.25f, 1.0f, 1.0f, 1.0f });
	CHECK(Lighting3D::GetCascadeSplitFractions(3) == Fractions{ 0.1f, 0.3f, 1.0f, 1.0f });
	CHECK(Lighting3D::GetCascadeSplitFractions(4) == Fractions{ 0.067f, 0.2f, 0.467f, 1.0f });
	CHECK(Lighting3D::GetCascadeSplitFractions(0) == Lighting3D::GetCascadeSplitFractions(1));
	CHECK(Lighting3D::GetCascadeSplitFractions(9) == Lighting3D::GetCascadeSplitFractions(4));

	Camera3DComponent camera;
	glm::mat4 cameraWorld(1.0f);
	cameraWorld[3] = glm::vec4(3.0f, 2.0f, 8.0f, 1.0f);
	const glm::mat4 view = Camera3DComponent::ViewFromWorld(cameraWorld);
	const glm::mat4 projection = camera.GetProjectionMatrix(16.0f / 9.0f);
	const glm::vec3 light = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.3f));

	float texel = 0.0f, depthRange = 0.0f;
	const glm::mat4 single = Lighting3D::ComputeDirectionalShadowMatrix(view, projection, light, 30.0f, 2048, &texel, &depthRange);
	const Lighting3D::ShadowCascadeSet one = Lighting3D::ComputeShadowCascades(view, projection, light, 30.0f, 1, 2048);
	REQUIRE(one.Count == 1);
	CHECK(one.Cascades[0].ViewProjection == single);
	CHECK(one.Cascades[0].TexelWorldSize == texel);
	CHECK(one.Cascades[0].DepthRange == depthRange);
	CHECK(one.Cascades[0].FarDistance == doctest::Approx(30.0f));

	const Lighting3D::ShadowCascadeSet four = Lighting3D::ComputeShadowCascades(view, projection, light, 200.0f, 4, 1024);
	REQUIRE(four.Count == 4);
	CHECK(four.Cascades[0].FarDistance == doctest::Approx(13.4f));
	CHECK(four.Cascades[1].FarDistance == doctest::Approx(40.0f));
	CHECK(four.Cascades[2].FarDistance == doctest::Approx(93.4f));
	CHECK(four.Cascades[3].FarDistance == doctest::Approx(200.0f));
	// Nearer cascades spend the same map on less ground.
	for (int i = 1; i < 4; ++i) CHECK(four.Cascades[i - 1].TexelWorldSize < four.Cascades[i].TexelWorldSize);
	CHECK(Lighting3D::ComputeShadowCascades(view, projection, light, 200.0f, 9, 1024).Count == 4);
	CHECK(Lighting3D::ComputeShadowCascades(view, projection, light, 200.0f, 0, 1024).Count == 1);
}

TEST_CASE("Shadow caster regions keep every caster whose shadow the view can show") {
	std::mt19937 random(7);
	auto pick = [&](float low, float high) { return std::uniform_real_distribution<float>(low, high)(random); };
	int missed = 0, rejected = 0;
	for (int view = 0; view < 60; ++view) {
		const glm::vec3 eye(pick(-20.0f, 20.0f), pick(0.0f, 20.0f), pick(-20.0f, 20.0f));
		const glm::mat4 cameraView = glm::lookAt(eye, eye + glm::vec3(pick(-1.0f, 1.0f), pick(-0.9f, 0.9f), pick(0.1f, 1.0f)), glm::vec3(0, 1, 0));
		Camera3DComponent camera;
		const glm::mat4 projection = camera.GetProjectionMatrix(16.0f / 9.0f);
		const glm::vec3 light = view == 0 ? glm::vec3(0, -1, 0) : glm::normalize(glm::vec3(pick(-1.0f, 1.0f), pick(-1.0f, -0.1f), pick(-1.0f, 1.0f)));
		const glm::vec3 side = glm::normalize(glm::cross(light, std::abs(light.y) > 0.9f ? glm::vec3(1, 0, 0) : glm::vec3(0, 1, 0)));
		const glm::vec3 up = glm::cross(side, light);
		const Lighting3D::ShadowCascadeSet cascades = Lighting3D::ComputeShadowCascades(cameraView, projection, light, 80.0f, 3, 1024);
		const glm::mat4 toWorld = glm::inverse(projection * cameraView);
		const float filter = pick(0.0f, 1.5f);
		for (int cascade = 0; cascade < cascades.Count; ++cascade) {
			const Lighting3D::ShadowCasterRegion region = Lighting3D::ComputeShadowCasterRegion(cameraView, projection, light, cascades, cascade, filter);
			REQUIRE(region.Count > 0);
			for (int i = 0; i < 200; ++i) {
				// A visible point of this cascade, then a caster anywhere on the way to the light, within the filter's reach.
				const glm::vec2 ndc(pick(-1.0f, 1.0f), pick(-1.0f, 1.0f));
				glm::vec4 nearPoint = toWorld * glm::vec4(ndc, 0.0f, 1.0f), farPoint = toWorld * glm::vec4(ndc, 1.0f, 1.0f);
				const glm::vec3 from = glm::vec3(nearPoint) / nearPoint.w;
				const glm::vec3 ray = glm::normalize(glm::vec3(farPoint) / farPoint.w - from);
				const glm::vec3 shaded = from + ray * pick(0.0f, std::max(cascades.Cascades[cascade].FarDistance - glm::length(from - eye), 0.0f));
				const float turn = pick(0.0f, 6.2831853f);
				const glm::vec3 caster = shaded - light * pick(0.0f, 60.0f) + (side * std::cos(turn) + up * std::sin(turn)) * pick(0.0f, filter);
				const glm::vec3 extent(pick(0.0f, 2.0f), pick(0.0f, 2.0f), pick(0.0f, 2.0f));
				const glm::vec3 center = caster + extent * glm::vec3(pick(-1.0f, 1.0f), pick(-1.0f, 1.0f), pick(-1.0f, 1.0f));
				// Float rounding only.
				missed += !region.Contains(center, extent + glm::vec3(1e-3f));
				// Behind everything visible, seen from the light.
				rejected += !region.Contains(shaded + light * 400.0f, extent);
			}
		}
	}
	CHECK(missed == 0);
	CHECK(rejected == 60 * 3 * 200);

	// Without a light or cascade nothing is left out.
	CHECK(Lighting3D::ComputeShadowCasterRegion(glm::mat4(1.0f), glm::mat4(1.0f), glm::vec3(0.0f), {}, 0, 0.0f).Contains(glm::vec3(1e6f), glm::vec3(0.0f)));
}

TEST_CASE("Shadow cascade selection blends the last tenth of a cascade into the next") {
	const std::array<float, Lighting3D::k_MaxShadowCascades> ends{ 10.0f, 30.0f, 100.0f, 100.0f };
	auto select = [&](float distance, int count = 3) { return Lighting3D::SelectShadowCascade(distance, ends, count); };
	CHECK(select(0.0f).Cascade == 0);
	CHECK(select(8.9f).Next == -1);
	CHECK(select(9.5f).Cascade == 0);
	CHECK(select(9.5f).Next == 1);
	CHECK(select(9.5f).Blend == doctest::Approx(0.5f));
	// The weight of the next cascade reaches 1 exactly where it takes over, so the result is continuous.
	CHECK(select(9.999f).Blend == doctest::Approx(1.0f).epsilon(0.01));
	CHECK(select(10.0f).Cascade == 1);
	CHECK(select(10.0f).Next == -1);
	CHECK(select(28.5f).Cascade == 1);
	CHECK(select(28.5f).Next == 2);
	CHECK(select(28.5f).Blend == doctest::Approx(0.5f));
	// The last cascade has nothing to blend into; the shader fades it out at the shadow distance.
	CHECK(select(99.0f).Cascade == 2);
	CHECK(select(99.0f).Next == -1);
	CHECK(select(500.0f).Cascade == 2);
	CHECK(select(9.5f, 1).Cascade == 0);
	CHECK(select(9.5f, 1).Next == -1);
}

TEST_CASE("Every shadow cascade contains the visible points its distance selects") {
	Camera3DComponent camera;
	const glm::mat4 projection = camera.GetProjectionMatrix(16.0f / 9.0f);
	const glm::mat4 inverseProjection = glm::inverse(projection);
	const glm::vec3 lights[] = { glm::normalize(glm::vec3(-0.4f, -1.0f, -0.3f)), { 0.0f, -1.0f, 0.0f }, glm::normalize(glm::vec3(1.0f, -0.15f, 0.2f)) };
	const glm::vec3 eyes[] = { { 3.0f, 2.0f, 8.0f }, { -410.25f, 37.5f, 912.0f } };
	const glm::vec3 targets[] = { { 0.0f, 0.0f, 0.0f }, { -400.0f, 80.0f, 900.0f } };
	const float shadowDistance = 150.0f;
	int checked = 0;
	for (const glm::vec3& light : lights) {
		for (int pose = 0; pose < 2; ++pose) {
			const glm::mat4 view = glm::lookAtRH(eyes[pose], targets[pose], glm::vec3(0, 1, 0));
			const glm::mat4 inverseView = glm::inverse(view);
			for (int count = 1; count <= Lighting3D::k_MaxShadowCascades; ++count) {
				const Lighting3D::ShadowCascadeSet set = Lighting3D::ComputeShadowCascades(view, projection, light, shadowDistance, count, 1024);
				std::array<float, Lighting3D::k_MaxShadowCascades> ends{};
				for (int i = 0; i < Lighting3D::k_MaxShadowCascades; ++i) ends[i] = set.Cascades[i].FarDistance;
				auto inside = [&](int cascade, const glm::vec3& world) {
					const glm::vec4 clip = set.Cascades[cascade].ViewProjection * glm::vec4(world, 1.0f);
					const float slack = 1e-3f;
					return std::abs(clip.x) <= 1.0f + slack && std::abs(clip.y) <= 1.0f + slack && clip.z >= -slack && clip.z <= 1.0f + slack;
				};
				bool contained = true;
				for (float y = -1.0f; y <= 1.0f; y += 0.5f) {
					for (float x = -1.0f; x <= 1.0f; x += 0.5f) {
						glm::vec4 farPoint = inverseProjection * glm::vec4(x, y, 1.0f, 1.0f);
						const glm::vec3 direction = glm::normalize(glm::vec3(farPoint) / farPoint.w);
						for (float distance = 0.2f; distance < shadowDistance; distance *= 1.13f) {
							const glm::vec3 world = glm::vec3(inverseView * glm::vec4(direction * distance, 1.0f));
							const Lighting3D::ShadowCascadeSelection selection = Lighting3D::SelectShadowCascade(distance, ends, count);
							contained &= inside(selection.Cascade, world);
							if (selection.Next >= 0) contained &= inside(selection.Next, world);
							++checked;
						}
					}
				}
				CHECK(contained);
			}
		}
	}
	CHECK(checked > 10000);
}

TEST_CASE("Shadow cascades keep their texel grid in place through a camera drive at large coordinates") {
	Camera3DComponent camera;
	const glm::mat4 projection = camera.GetProjectionMatrix(16.0f / 9.0f);
	const glm::vec3 light = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.3f));
	constexpr uint32_t k_Tile = 1024;
	// A static point of the world; the camera starts next to it, 1500 km from the origin.
	const glm::dvec3 start(1500000.0, 40.0, -900000.0);
	const glm::dvec3 probe = start + glm::dvec3(3.0, -1.5, -6.0);

	std::array<glm::dvec2, Lighting3D::k_MaxShadowCascades> reference{};
	std::array<float, Lighting3D::k_MaxShadowCascades> texels{};
	double worst = 0.0;
	int originChanges = 0;
	glm::dvec3 lastOrigin(0.0);
	for (int step = 0; step < 400; ++step) {
		// Forward, sideways and vertical travel with a turning and nodding camera: 110 m in total.
		const glm::dvec3 position = start + glm::dvec3(0.137 * step, 0.021 * std::sin(step * 0.3), -0.211 * step);
		const float yaw = glm::radians(1.7f * step);
		const float pitch = glm::radians(20.0f * std::sin(step * 0.11f));
		const glm::vec3 forward(std::sin(yaw) * std::cos(pitch), std::sin(pitch), -std::cos(yaw) * std::cos(pitch));
		// The renderer's camera-relative origin (Camera3DView::RenderOrigin).
		const glm::dvec3 origin = glm::floor(position / 16.0) * 16.0;
		if (step > 0 && origin != lastOrigin) ++originChanges;
		lastOrigin = origin;
		const glm::vec3 relativeEye = glm::vec3(position - origin);
		const glm::mat4 view = glm::lookAtRH(relativeEye, relativeEye + forward, glm::vec3(0, 1, 0));
		const Lighting3D::ShadowCascadeSet set = Lighting3D::ComputeShadowCascades(view, projection, light, 120.0f, 4, k_Tile, origin);
		for (int i = 0; i < set.Count; ++i) {
			const Lighting3D::ShadowCascade& cascade = set.Cascades[i];
			const glm::vec4 clip = cascade.ViewProjection * glm::vec4(glm::vec3(probe - origin), 1.0f);
			// Position of the static point inside its shadow texel.
			glm::dvec2 texel = (glm::dvec2(clip.x, clip.y) * 0.5 + 0.5) * static_cast<double>(k_Tile);
			texel -= glm::floor(texel);
			if (step == 0) {
				reference[i] = texel;
				texels[i] = cascade.TexelWorldSize;
				continue;
			}
			CHECK(cascade.TexelWorldSize == texels[i]);
			glm::dvec2 drift = glm::abs(texel - reference[i]);
			drift = glm::min(drift, 1.0 - drift);
			worst = std::max(worst, std::max(drift.x, drift.y));
		}
	}
	// The render origin moved under the camera several times and the grid did not follow it.
	CHECK(originChanges >= 5);
	MESSAGE("largest drift of a static point inside its shadow texel over the drive: " << worst << " texels");
	CHECK(worst < 0.02);
}

TEST_CASE("Shadow cascades start at one plane towards the light and share one atlas") {
	Camera3DComponent camera;
	const glm::vec3 eye(3.0f, 2.0f, 8.0f);
	const glm::mat4 view = glm::lookAtRH(eye, glm::vec3(0.0f), glm::vec3(0, 1, 0));
	const glm::mat4 projection = camera.GetProjectionMatrix(16.0f / 9.0f);
	const glm::vec3 light = glm::normalize(glm::vec3(-0.4f, -1.0f, -0.3f));
	const Lighting3D::ShadowCascadeSet set = Lighting3D::ComputeShadowCascades(view, projection, light, 300.0f, 4, 1024);
	// A caster far towards the light that the farthest cascade still captures reaches the nearest one too.
	const float farRadius = set.Cascades[3].TexelWorldSize * 512.0f;
	const glm::vec3 caster = eye - light * (farRadius * 1.5f);
	for (int i = 0; i < 4; ++i) {
		const glm::vec4 clip = set.Cascades[i].ViewProjection * glm::vec4(caster, 1.0f);
		CHECK(clip.z >= 0.0f);
		CHECK(clip.z <= 1.0f);
	}

	const Lighting3D::ShadowAtlasLayout single = Lighting3D::GetShadowAtlasLayout(4096, 1);
	CHECK(single.Width == 4096u);
	CHECK(single.Height == 4096u);
	CHECK(single.TileSize == 4096u);
	const Lighting3D::ShadowAtlasLayout two = Lighting3D::GetShadowAtlasLayout(4096, 2);
	CHECK(two.Width == 4096u);
	CHECK(two.Height == 2048u);
	CHECK(two.TileSize == 2048u);
	for (int count : { 3, 4 }) {
		const Lighting3D::ShadowAtlasLayout grid = Lighting3D::GetShadowAtlasLayout(4096, count);
		CHECK(grid.Width == 4096u);
		CHECK(grid.Height == 4096u);
		CHECK(grid.TileSize == 2048u);
	}
	const Lighting3D::ShadowAtlasLayout atlas = Lighting3D::GetShadowAtlasLayout(2048, 4);
	CHECK(Lighting3D::GetShadowAtlasTileOrigin(atlas, 0) == glm::uvec2(0, 0));
	CHECK(Lighting3D::GetShadowAtlasTileOrigin(atlas, 1) == glm::uvec2(1024, 0));
	CHECK(Lighting3D::GetShadowAtlasTileOrigin(atlas, 2) == glm::uvec2(0, 1024));
	CHECK(Lighting3D::GetShadowAtlasTileOrigin(atlas, 3) == glm::uvec2(1024, 1024));
	for (int i = 0; i < 4; ++i) {
		const glm::vec2 origin = glm::vec2(Lighting3D::GetShadowAtlasTileOrigin(atlas, i)) / 2048.0f;
		const glm::mat4 matrix = Lighting3D::ToShadowAtlasMatrix(glm::mat4(1.0f), atlas, i);
		auto uv = [&](float x, float y) {
			const glm::vec4 clip = matrix * glm::vec4(x, y, 0.5f, 1.0f);
			return glm::vec2(clip.x * 0.5f + 0.5f, 0.5f - clip.y * 0.5f);
		};
		// Clip (-1, 1) is the top-left corner of the cascade's own map.
		CHECK(uv(-1.0f, 1.0f).x == doctest::Approx(origin.x));
		CHECK(uv(-1.0f, 1.0f).y == doctest::Approx(origin.y));
		CHECK(uv(1.0f, -1.0f).x == doctest::Approx(origin.x + 0.5f));
		CHECK(uv(1.0f, -1.0f).y == doctest::Approx(origin.y + 0.5f));
		const glm::vec4 rect = Lighting3D::GetShadowAtlasTileRect(atlas, i);
		CHECK(rect.x == doctest::Approx(origin.x + 0.5f / 2048.0f));
		CHECK(rect.y == doctest::Approx(origin.y + 0.5f / 2048.0f));
		CHECK(rect.z == doctest::Approx(origin.x + 0.5f - 0.5f / 2048.0f));
		CHECK(rect.w == doctest::Approx(origin.y + 0.5f - 0.5f / 2048.0f));
	}
	// One cascade: the atlas matrix is the light matrix.
	CHECK(Lighting3D::ToShadowAtlasMatrix(set.Cascades[0].ViewProjection, single, 0) == set.Cascades[0].ViewProjection);
}

TEST_CASE("Local shadow budget gives nearest point/spot lights their tiles in order and drops the rest") {
	auto make = [](Lighting3D::LightType type, bool shadows) {
		Lighting3D::LightCandidate light;
		light.Type = type;
		light.CastsShadows = shadows;
		return light;
	};
	using Lighting3D::LightType;
	// Selected order: directional first, then nearest first.
	const std::vector<Lighting3D::LightCandidate> lights = {
		make(LightType::Directional, true), make(LightType::Spot, true), make(LightType::Point, false),
		make(LightType::Point, true), make(LightType::Point, true), make(LightType::Spot, true), make(LightType::Spot, true),
	};
	const Lighting3D::LocalShadowBudget budget = Lighting3D::AllocateLocalShadows(lights);
	CHECK(budget.Requested == 5);
	REQUIRE(budget.Assigned.size() == 3);
	CHECK(budget.Assigned[0].Light == 1);
	CHECK(budget.Assigned[0].FirstTile == 0);
	CHECK(budget.Assigned[0].TileCount == 1);
	CHECK(budget.Assigned[1].Light == 3);
	CHECK(budget.Assigned[1].FirstTile == 1);
	CHECK(budget.Assigned[1].TileCount == 6);
	// The second point light does not fit, the next spot takes the last tile, the one after it is dropped too.
	CHECK(budget.Assigned[2].Light == 5);
	CHECK(budget.Assigned[2].FirstTile == 7);
	CHECK(budget.TilesUsed == Lighting3D::k_LocalShadowTileBudget);
	CHECK(budget.Dropped == 2);
	// Deterministic: the same input gives the same tiles.
	const Lighting3D::LocalShadowBudget again = Lighting3D::AllocateLocalShadows(lights);
	REQUIRE(again.Assigned.size() == budget.Assigned.size());
	for (size_t i = 0; i < again.Assigned.size(); ++i) {
		CHECK(again.Assigned[i].Light == budget.Assigned[i].Light);
		CHECK(again.Assigned[i].FirstTile == budget.Assigned[i].FirstTile);
	}
	CHECK(Lighting3D::AllocateLocalShadows(lights, 0).Dropped == 5);
	CHECK(Lighting3D::AllocateLocalShadows({ make(LightType::Point, false), make(LightType::Spot, false) }).Requested == 0);
}

TEST_CASE("Local shadow atlas tiles follow the shadow quality and fit the device limit") {
	const Lighting3D::ShadowAtlasLayout medium = Lighting3D::GetLocalShadowAtlasLayout(2048, 8192);
	CHECK(medium.TileSize == 512u);
	CHECK(medium.Columns * medium.Rows >= Lighting3D::k_LocalShadowTileBudget);
	CHECK(medium.Width == 2048u);
	CHECK(medium.Height == 1024u);
	CHECK(Lighting3D::GetLocalShadowAtlasLayout(1024, 8192).TileSize == 256u);
	CHECK(Lighting3D::GetLocalShadowAtlasLayout(4096, 8192).TileSize == 1024u);
	// A 2048 texture limit halves High's tiles instead of failing.
	const Lighting3D::ShadowAtlasLayout limited = Lighting3D::GetLocalShadowAtlasLayout(4096, 2048);
	CHECK(limited.TileSize == 512u);
	CHECK(limited.Width <= 2048u);
	CHECK(Lighting3D::GetLocalShadowAtlasLayout(0, 8192).TileSize == 0u);
}

TEST_CASE("Point and spot shadow views cover their light and pick cube faces like the shader") {
	const glm::vec3 light(2.0f, 5.0f, -1.0f);
	const float range = 12.0f;
	// Every direction lands inside the face SelectPointShadowFace picks, with depth inside [0, 1].
	const glm::vec3 directions[] = { { 1, 0.2f, -0.3f }, { -1, 0.9f, 0.9f }, { 0.1f, 1, 0 }, { 0.5f, -1, 0.4f },
		{ 0, 0, 1 }, { -0.7f, 0.2f, -0.71f }, { 0.99f, 0.99f, 0.98f } };
	for (const glm::vec3& direction : directions) {
		const glm::vec3 point = light + glm::normalize(direction) * 6.0f;
		const int face = Lighting3D::SelectPointShadowFace(point - light);
		const Lighting3D::LocalShadowView view = Lighting3D::ComputePointShadowView(light, face, 0.1f, range, 512);
		const glm::vec4 clip = view.ViewProjection * glm::vec4(point, 1.0f);
		REQUIRE(clip.w > 0.0f);
		const glm::vec3 ndc = glm::vec3(clip) / clip.w;
		// The two-texel border keeps 3x3 filter taps inside the face.
		CHECK(std::abs(ndc.x) <= 1.0f - 2.0f * 2.0f / 512.0f + 1e-4f);
		CHECK(std::abs(ndc.y) <= 1.0f - 2.0f * 2.0f / 512.0f + 1e-4f);
		CHECK(ndc.z >= 0.0f);
		CHECK(ndc.z <= 1.0f);
	}
	CHECK(Lighting3D::SelectPointShadowFace({ 3, 1, -2 }) == 0);
	CHECK(Lighting3D::SelectPointShadowFace({ -3, 1, -2 }) == 1);
	CHECK(Lighting3D::SelectPointShadowFace({ 0, 2, 1 }) == 2);
	CHECK(Lighting3D::SelectPointShadowFace({ 0, -2, 1 }) == 3);
	CHECK(Lighting3D::SelectPointShadowFace({ 0, 1, 2 }) == 4);
	CHECK(Lighting3D::SelectPointShadowFace({ 0, 1, -2 }) == 5);

	// A spot map covers the outer cone and nothing past the range.
	float cosInner = 0.0f, cosOuter = 0.0f;
	Lighting3D::SpotAnglesToCosines(20.0f, 35.0f, cosInner, cosOuter);
	const glm::vec3 direction = glm::normalize(glm::vec3(0.3f, -1.0f, 0.2f));
	const Lighting3D::LocalShadowView spot = Lighting3D::ComputeSpotShadowView(light, direction, cosOuter, 0.2f, range, 512);
	const glm::vec3 side = glm::normalize(glm::cross(direction, glm::vec3(1, 0, 0)));
	const glm::vec3 edge = glm::normalize(direction * std::cos(glm::radians(34.0f)) + side * std::sin(glm::radians(34.0f)));
	const glm::vec4 inside = spot.ViewProjection * glm::vec4(light + edge * 8.0f, 1.0f);
	CHECK(std::abs(inside.x / inside.w) < 1.0f);
	CHECK(std::abs(inside.y / inside.w) < 1.0f);
	CHECK(inside.z / inside.w <= 1.0f);
	const glm::vec4 beyond = spot.ViewProjection * glm::vec4(light + direction * (range + 1.0f), 1.0f);
	CHECK(beyond.z / beyond.w > 1.0f);
	const glm::vec4 close = spot.ViewProjection * glm::vec4(light + direction * 0.1f, 1.0f);
	CHECK(close.z / close.w < 0.0f);
	// Texel size per distance: the map width at one unit from the light over its texels.
	CHECK(spot.TexelSizePerDistance == doctest::Approx(2.0f * std::tan(glm::radians(35.0f)) / 508.0f).epsilon(0.01));
	CHECK(Lighting3D::ClampShadowNearPlane(5.0f, 4.0f) == doctest::Approx(2.0f));
	CHECK(Lighting3D::ClampShadowNearPlane(0.0f, 4.0f) == doctest::Approx(0.01f));
}

TEST_CASE("Mesh visibility records the shadow cascades a caster reaches") {
	const FrustumPlanes camera = ExtractFrustum(glm::orthoRH_ZO(-1.0f, 1.0f, -1.0f, 1.0f, 1.0f, 20.0f));
	const FrustumPlanes cascades[] = {
		ExtractFrustum(glm::orthoRH_ZO(-2.0f, 2.0f, -2.0f, 2.0f, 1.0f, 20.0f)),
		ExtractFrustum(glm::orthoRH_ZO(-10.0f, 10.0f, -10.0f, 10.0f, 1.0f, 20.0f)),
	};
	const glm::vec3 extent(0.25f);
	CHECK(ClassifyMeshVisibility(camera, cascades, 2, { 0, 0, -5 }, extent, true, true).Cascades == 0b11);
	const MeshVisibility outer = ClassifyMeshVisibility(camera, cascades, 2, { 5, 0, -5 }, extent, true, true);
	CHECK_FALSE(outer.Visible);
	CHECK(outer.CastsShadow);
	CHECK(outer.Cascades == 0b10);
	CHECK_FALSE(ClassifyMeshVisibility(camera, cascades, 2, { 20, 0, -5 }, extent, true, true).IsNeeded());
	CHECK(ClassifyMeshVisibility(camera, cascades, 2, { 20, 0, -5 }, extent, false, true).Cascades == 0b11);
	CHECK(ClassifyMeshVisibility(camera, cascades, 2, { 0, 0, -5 }, extent, true, false).Cascades == 0);
	CHECK(ClassifyMeshVisibility(camera, nullptr, 2, { 0, 0, -5 }, extent, true, true).Cascades == 0);
}

TEST_CASE("Graphics settings clamp the 3D values") {
	GraphicsSettings settings;
	settings.ShadowQuality = static_cast<ShadowQualityLevel>(42);
	settings.ShadowDistance = -5.0f;
	settings.ShadowCascades = 9;
	settings.MaxLights = 1000;
	settings.Exposure = std::nanf("");
	settings.ToneMapping = static_cast<ToneMappingMode>(9);
	const GraphicsSettings clamped = ClampGraphicsSettings(settings);
	CHECK(clamped.ShadowQuality == ShadowQualityLevel::High);
	CHECK(clamped.ShadowDistance == doctest::Approx(GraphicsSettings::MinShadowDistance));
	CHECK(clamped.ShadowCascades == GraphicsSettings::MaxShadowCascades);
	settings.ShadowCascades = 0;
	CHECK(ClampGraphicsSettings(settings).ShadowCascades == 1);
	CHECK(GraphicsSettings{}.ShadowCascades == 1);
	CHECK(GraphicsSettings::MaxShadowCascades == Lighting3D::k_MaxShadowCascades);
	CHECK(clamped.MaxLights == GraphicsSettings::MaxMaxLights);
	CHECK(clamped.Exposure == doctest::Approx(1.0f));
	CHECK(clamped.ToneMapping == ToneMappingMode::ACES);
	CHECK(GraphicsSettings::MaxMaxLights == Lighting3D::k_MaxLights);
	CHECK(Renderer3D::GetShadowMapResolution(ShadowQualityLevel::Off) == 0u);
	CHECK(Renderer3D::GetShadowMapResolution(ShadowQualityLevel::High) == 4096u);
}

TEST_CASE("Graphics settings keep ambient occlusion off by default and clamp its values") {
	CHECK(GraphicsSettings{}.AmbientOcclusion == AmbientOcclusionQualityLevel::Off);
	CHECK(GraphicsSettings{}.AmbientOcclusionRadius == doctest::Approx(1.0f));
	CHECK(GraphicsSettings{}.AmbientOcclusionIntensity == doctest::Approx(1.0f));
	GraphicsSettings settings;
	settings.AmbientOcclusion = static_cast<AmbientOcclusionQualityLevel>(7);
	settings.AmbientOcclusionRadius = 500.0f;
	settings.AmbientOcclusionIntensity = -1.0f;
	GraphicsSettings clamped = ClampGraphicsSettings(settings);
	CHECK(clamped.AmbientOcclusion == AmbientOcclusionQualityLevel::High);
	CHECK(clamped.AmbientOcclusionRadius == doctest::Approx(GraphicsSettings::MaxAmbientOcclusionRadius));
	CHECK(clamped.AmbientOcclusionIntensity == doctest::Approx(GraphicsSettings::MinAmbientOcclusionIntensity));
	settings.AmbientOcclusionRadius = std::nanf("");
	settings.AmbientOcclusionIntensity = std::nanf("");
	clamped = ClampGraphicsSettings(settings);
	CHECK(clamped.AmbientOcclusionRadius == doctest::Approx(1.0f));
	CHECK(clamped.AmbientOcclusionIntensity == doctest::Approx(1.0f));
}

TEST_CASE("Graphics settings keep indirect diffuse light off by default and clamp its values") {
	CHECK(GraphicsSettings{}.IndirectDiffuse == IndirectDiffuseQualityLevel::Off);
	CHECK(GraphicsSettings{}.IndirectDiffuseIntensity == doctest::Approx(1.0f));
	CHECK(GraphicsSettings{}.IndirectDiffuseRadius == doctest::Approx(5.0f));
	GraphicsSettings settings;
	settings.IndirectDiffuse = static_cast<IndirectDiffuseQualityLevel>(9);
	settings.IndirectDiffuseIntensity = 10.0f;
	settings.IndirectDiffuseRadius = 0.0f;
	GraphicsSettings clamped = ClampGraphicsSettings(settings);
	CHECK(clamped.IndirectDiffuse == IndirectDiffuseQualityLevel::High);
	CHECK(clamped.IndirectDiffuseIntensity == doctest::Approx(GraphicsSettings::MaxIndirectDiffuseIntensity));
	CHECK(clamped.IndirectDiffuseRadius == doctest::Approx(GraphicsSettings::MinIndirectDiffuseRadius));
	settings.IndirectDiffuseIntensity = std::nanf("");
	settings.IndirectDiffuseRadius = std::nanf("");
	clamped = ClampGraphicsSettings(settings);
	CHECK(clamped.IndirectDiffuseIntensity == doctest::Approx(1.0f));
	CHECK(clamped.IndirectDiffuseRadius == doctest::Approx(5.0f));
}

TEST_CASE("FunkeProject round-trips the 3D graphics settings through project.json") {
	TempDirectory dir("FunkeGraphics3DRT_");
	FunkeProject project;
	project.Name = "Graphics3D RT";
	project.RootDirectory = dir.Root.string();
	project.ProjectFilePath = Path::Combine(dir.Root.string(), "project.json");
	project.Graphics.ShadowQuality = ShadowQualityLevel::High;
	project.Graphics.ShadowDistance = 75.5f;
	project.Graphics.ShadowCascades = 3;
	project.Graphics.MaxLights = 8;
	project.Graphics.Exposure = 1.75f;
	project.Graphics.ToneMapping = ToneMappingMode::Reinhard;
	project.Graphics.AmbientOcclusion = AmbientOcclusionQualityLevel::Low;
	project.Graphics.AmbientOcclusionRadius = 0.75f;
	project.Graphics.AmbientOcclusionIntensity = 1.5f;
	project.Graphics.IndirectDiffuse = IndirectDiffuseQualityLevel::High;
	project.Graphics.IndirectDiffuseIntensity = 2.5f;
	project.Graphics.IndirectDiffuseRadius = 12.0f;
	REQUIRE(project.Save());
	CHECK(File::ReadAllText(project.ProjectFilePath).find("\"indirectDiffuse\": \"High\"") != std::string::npos);
	CHECK(File::ReadAllText(project.ProjectFilePath).find("\"ambientOcclusion\": \"Low\"") != std::string::npos);

	const FunkeProject loaded = FunkeProject::Load(dir.Root.string());
	CHECK(loaded.Graphics.ShadowQuality == ShadowQualityLevel::High);
	CHECK(loaded.Graphics.ShadowDistance == doctest::Approx(75.5f));
	CHECK(loaded.Graphics.ShadowCascades == 3);
	CHECK(loaded.Graphics.MaxLights == 8);
	CHECK(loaded.Graphics.Exposure == doctest::Approx(1.75f));
	CHECK(loaded.Graphics.ToneMapping == ToneMappingMode::Reinhard);
	CHECK(loaded.Graphics.AmbientOcclusion == AmbientOcclusionQualityLevel::Low);
	CHECK(loaded.Graphics.AmbientOcclusionRadius == doctest::Approx(0.75f));
	CHECK(loaded.Graphics.AmbientOcclusionIntensity == doctest::Approx(1.5f));
	CHECK(loaded.Graphics.IndirectDiffuse == IndirectDiffuseQualityLevel::High);
	CHECK(loaded.Graphics.IndirectDiffuseIntensity == doctest::Approx(2.5f));
	CHECK(loaded.Graphics.IndirectDiffuseRadius == doctest::Approx(12.0f));

	// Older project.json files without the 3D keys load the defaults.
	REQUIRE(File::WriteAllText(project.ProjectFilePath,
		R"({"name":"Graphics3D RT","graphics":{"renderScale":0.5}})"));
	const FunkeProject legacy = FunkeProject::Load(dir.Root.string());
	CHECK(legacy.Graphics.RenderScale == doctest::Approx(0.5f));
	CHECK(legacy.Graphics.ShadowQuality == GraphicsSettings{}.ShadowQuality);
	CHECK(legacy.Graphics.ShadowCascades == 1);
	CHECK(legacy.Graphics.MaxLights == GraphicsSettings{}.MaxLights);
	CHECK(legacy.Graphics.AmbientOcclusion == AmbientOcclusionQualityLevel::Off);
	CHECK(legacy.Graphics.IndirectDiffuse == IndirectDiffuseQualityLevel::Off);
}

TEST_CASE("3D light, material and sky fields round-trip through the component registry") {
	ComponentRegistry registry;
	RegisterBuiltInComponents(registry);
	auto scene = Scene::CreateDetachedScene("ThreeDSerialization");

	SUBCASE("MeshRenderer keeps its material GUID and shadow flag") {
		const ComponentInfo* info = registry.FindBySerializedName("MeshRenderer");
		REQUIRE(info);
		Entity source = scene->CreateEmptyEntity();
		auto& renderer = source.AddComponent<MeshRendererComponent>();
		renderer.Mesh = PrimitiveMeshType::Sphere;
		renderer.CustomMesh = 18446744073709551533ull;
		renderer.FarMesh = 9734502394857263985ull;
		renderer.LodDistance = 12;
		renderer.LodHysteresis = 1;
		renderer.DebugLod = true;
		renderer.Material = 9223372036854775901ull;
		renderer.CastShadows = false;
		Entity target = scene->CreateEmptyEntity();
		target.AddComponent<MeshRendererComponent>();
		const Json::Value json = RoundTrip(*info, source, target);
		CHECK(json.FindMember("material")->IsString());
		CHECK(json.FindMember("customMesh")->IsString());
		const auto& loaded = target.GetComponent<MeshRendererComponent>();
		CHECK(loaded.Mesh == PrimitiveMeshType::Sphere);
		CHECK(loaded.CustomMesh == renderer.CustomMesh);
		CHECK(loaded.FarMesh == renderer.FarMesh);
		CHECK(loaded.LodDistance == 12);
		CHECK(loaded.LodHysteresis == 1);
		CHECK(loaded.DebugLod);
		CHECK(loaded.Material == renderer.Material);
		CHECK_FALSE(loaded.CastShadows);

		// Scenes from before materials existed: {"mesh","color","lit"} only.
		info->deserialize(target, Json::Parse(R"({"mesh":2,"color":{"r":1,"g":0,"b":0,"a":1},"lit":false})"));
		CHECK(loaded.Mesh == PrimitiveMeshType::Plane);
		CHECK(loaded.Material == 0);
		CHECK(loaded.CustomMesh == 0);
		CHECK(loaded.FarMesh == 0);
		CHECK_FALSE(loaded.DebugLod);
		CHECK_FALSE(loaded.Lit);
		CHECK(loaded.CastShadows);
		CHECK(loaded.Color.g == doctest::Approx(0.0f));
	}

	SUBCASE("Point and spot lights") {
		const ComponentInfo* pointInfo = registry.FindBySerializedName("PointLight");
		const ComponentInfo* spotInfo = registry.FindBySerializedName("SpotLight");
		REQUIRE(pointInfo);
		REQUIRE(spotInfo);
		CHECK(registry.TypesConflict(pointInfo->typeId, spotInfo->typeId));

		Entity source = scene->CreateEmptyEntity();
		auto& point = source.AddComponent<PointLightComponent>();
		point.Intensity = 12.0f;
		point.Range = 3.5f;
		auto& spot = scene->CreateEmptyEntity().AddComponent<SpotLightComponent>();
		(void)spot;
		Entity spotSource = scene->CreateEmptyEntity();
		auto& spotValue = spotSource.AddComponent<SpotLightComponent>();
		spotValue.InnerAngle = 5.0f;
		spotValue.OuterAngle = 40.0f;
		spotValue.Color = Color(0.1f, 0.2f, 0.3f, 1.0f);

		Entity target = scene->CreateEmptyEntity();
		target.AddComponent<PointLightComponent>();
		Entity spotTarget = scene->CreateEmptyEntity();
		spotTarget.AddComponent<SpotLightComponent>();
		RoundTrip(*pointInfo, source, target);
		RoundTrip(*spotInfo, spotSource, spotTarget);
		CHECK(target.GetComponent<PointLightComponent>().Intensity == doctest::Approx(12.0f));
		CHECK(target.GetComponent<PointLightComponent>().Range == doctest::Approx(3.5f));
		CHECK(spotTarget.GetComponent<SpotLightComponent>().InnerAngle == doctest::Approx(5.0f));
		CHECK(spotTarget.GetComponent<SpotLightComponent>().OuterAngle == doctest::Approx(40.0f));
		CHECK(spotTarget.GetComponent<SpotLightComponent>().Color.b == doctest::Approx(0.3f));

		pointInfo->deserialize(target, Json::Parse("{}"));
		CHECK(target.GetComponent<PointLightComponent>().Range == doctest::Approx(PointLightComponent{}.Range));
	}

	SUBCASE("Camera3D sky settings and the legacy solid-color migration") {
		const ComponentInfo* info = registry.FindBySerializedName("Camera3D");
		REQUIRE(info);
		Entity source = scene->CreateEmptyEntity();
		auto& camera = source.AddComponent<Camera3DComponent>();
		CHECK(camera.Background == CameraBackground::Skybox);
		camera.SkyTopColor = Color(0.0f, 0.1f, 0.9f, 1.0f);
		camera.SunSize = 4.0f;
		camera.SkyAmbient = 0.25f;
		Entity target = scene->CreateEmptyEntity();
		target.AddComponent<Camera3DComponent>();
		RoundTrip(*info, source, target);
		const auto& loaded = target.GetComponent<Camera3DComponent>();
		CHECK(loaded.Background == CameraBackground::Skybox);
		CHECK(loaded.SkyTopColor.b == doctest::Approx(0.9f));
		CHECK(loaded.SunSize == doctest::Approx(4.0f));
		CHECK(loaded.SkyAmbient == doctest::Approx(0.25f));

		// Saved before the sky existed: a clear color but no background key keeps the solid color.
		info->deserialize(target, Json::Parse(R"({"fov":60,"clearColor":{"r":0.1,"g":0.2,"b":0.3,"a":1}})"));
		CHECK(loaded.Background == CameraBackground::SolidColor);
		// Reset Component passes an empty object and gets the new-camera default.
		info->deserialize(target, Json::Parse("{}"));
		CHECK(loaded.Background == CameraBackground::Skybox);
	}

	SUBCASE("DirectionalLight shadow flag defaults on for old scenes") {
		const ComponentInfo* info = registry.FindBySerializedName("DirectionalLight");
		REQUIRE(info);
		Entity entity = scene->CreateEmptyEntity();
		auto& light = entity.AddComponent<DirectionalLightComponent>();
		info->deserialize(entity, Json::Parse(R"({"intensity":2})"));
		CHECK(light.CastShadows);
		info->deserialize(entity, Json::Parse(R"({"castShadows":false})"));
		CHECK_FALSE(light.CastShadows);
	}
}

TEST_CASE("Camera3DEnvironment copies the camera background and sky") {
	Camera3DComponent camera;
	camera.Background = CameraBackground::SolidColor;
	camera.SkyHorizonColor = Color(0.5f, 0.25f, 0.125f, 1.0f);
	camera.SkyAmbient = 2.0f;
	glm::mat4 world(1.0f);
	const Camera3DView view = Renderer3D::MakeView(world, camera, 1.0f);
	CHECK(view.Environment.Background == CameraBackground::SolidColor);
	CHECK(view.Environment.SkyHorizon.g == doctest::Approx(0.25f));
	CHECK(view.Environment.SkyAmbient == doctest::Approx(2.0f));
}

TEST_CASE("Camera3D fog reaches the render environment, round-trips and is scriptable") {
	Camera3DComponent camera;
	camera.FogEnabled = true;
	camera.FogColor = Color(0.6f, 0.7f, 0.8f, 1.0f);
	camera.FogStart = 25.0f;
	camera.FogEnd = 90.0f;
	const Camera3DEnvironment environment = Camera3DEnvironment::FromCamera(camera);
	CHECK(environment.FogEnabled);
	CHECK(environment.FogColor.g == doctest::Approx(0.7f));
	CHECK(environment.FogStart == doctest::Approx(25.0f));
	CHECK(environment.FogEnd == doctest::Approx(90.0f));
	CHECK_FALSE(Camera3DEnvironment::FromCamera(Camera3DComponent{}).FogEnabled);

	Application app;
	ComponentRegistry registry;
	RegisterBuiltInComponents(registry);
	const ComponentInfo* info = registry.FindBySerializedName("Camera3D");
	REQUIRE(info);
	auto scene = Scene::CreateDetachedScene("Fog");
	Entity src = scene->CreateEntity("Src");
	src.AddComponent<Camera3DComponent>() = camera;
	Entity dst = scene->CreateEntity("Dst");
	dst.AddComponent<Camera3DComponent>();
	info->deserialize(dst, info->serialize(src));
	const Camera3DComponent& loaded = dst.GetComponent<Camera3DComponent>();
	CHECK(loaded.FogEnabled);
	CHECK(loaded.FogColor.b == doctest::Approx(0.8f));
	CHECK(loaded.FogEnd == doctest::Approx(90.0f));

	// Script access through the packed sky array (fog sits at 16..22).
	const uint64_t id = scene->GetEntityPersistentID(dst.GetHandle());
	ScriptEngine::SetScene(scene.get());
	NativeBindings b{};
	ScriptBindings::PopulateNativeBindings(b);
	float values[23] = {};
	b.Camera3D_GetSky(id, values, 23);
	CHECK(values[16] == doctest::Approx(1.0f));
	CHECK(values[21] == doctest::Approx(25.0f));
	values[16] = 0.0f;
	values[22] = 120.0f;
	b.Camera3D_SetSky(id, values, 23);
	CHECK_FALSE(dst.GetComponent<Camera3DComponent>().FogEnabled);
	CHECK(dst.GetComponent<Camera3DComponent>().FogEnd == doctest::Approx(120.0f));
	ScriptEngine::SetScene(nullptr);
}

TEST_CASE("Camera3D skybox material binding reads and writes the material GUID") {
	Application app;
	auto scene = Scene::CreateDetachedScene("Skybox Binding");
	Entity camera = scene->CreateEntity("Camera");
	camera.AddComponent<Camera3DComponent>();
	Entity bare = scene->CreateEntity("No Camera");
	const uint64_t cameraId = scene->GetEntityPersistentID(camera.GetHandle());
	const uint64_t bareId = scene->GetEntityPersistentID(bare.GetHandle());
	ScriptEngine::SetScene(scene.get());

	NativeBindings b{};
	ScriptBindings::PopulateNativeBindings(b);
	REQUIRE(b.Camera3D_GetSkyboxMaterial != nullptr);
	REQUIRE(b.Camera3D_SetSkyboxMaterial != nullptr);

	CHECK(b.Camera3D_GetSkyboxMaterial(cameraId) == 0);
	const uint64_t material = 0x8000'0000'0000'1234ull;
	b.Camera3D_SetSkyboxMaterial(cameraId, material);
	CHECK(camera.GetComponent<Camera3DComponent>().SkyboxMaterial == material);
	CHECK(b.Camera3D_GetSkyboxMaterial(cameraId) == material);
	b.Camera3D_SetSkyboxMaterial(cameraId, 0);
	CHECK(camera.GetComponent<Camera3DComponent>().SkyboxMaterial == 0);

	b.Camera3D_SetSkyboxMaterial(bareId, material);
	CHECK(b.Camera3D_GetSkyboxMaterial(bareId) == 0);
	ScriptEngine::SetScene(nullptr);
}

TEST_CASE("Sky ambient bands of an equirect panorama follow zenith, horizon and ground") {
	// 8x10 panorama: blue sky rows, a white horizon band, brown ground rows.
	std::vector<unsigned char> pixels(8 * 10 * 4, 255);
	for (int y = 0; y < 10; ++y) {
		const unsigned char rgb[3] = { static_cast<unsigned char>(y < 4 ? 0 : y < 6 ? 255 : 128), static_cast<unsigned char>(y < 4 ? 0 : y < 6 ? 255 : 64), static_cast<unsigned char>(y < 4 ? 255 : y < 6 ? 255 : 0) };
		for (int x = 0; x < 8; ++x) {
			std::copy(rgb, rgb + 3, pixels.begin() + (y * 8 + x) * 4);
		}
	}
	ImageData image(8, 10, std::move(pixels));
	const SkyAmbient::Colors colors = SkyAmbient::FromEquirect(image);
	CHECK(colors.Top.b == doctest::Approx(1.0f).epsilon(0.01));
	CHECK(colors.Top.r == doctest::Approx(0.0f).epsilon(0.01));
	CHECK(colors.Horizon.g == doctest::Approx(1.0f).epsilon(0.01));
	CHECK(colors.Ground.r == doctest::Approx(128.0f / 255.0f).epsilon(0.01));
	CHECK(colors.Ground.b == doctest::Approx(0.0f).epsilon(0.01));
}

TEST_CASE("Ambient From Skybox keeps the camera colors when the material gives nothing and round-trips") {
	Camera3DComponent camera;
	camera.SkyTopColor = Color(0.1f, 0.2f, 0.3f, 1.0f);
	camera.SkyboxMaterial = 0x7000'0000'0000'0042ull;   // unknown GUID
	camera.AmbientFromSkybox = true;
	CHECK(Camera3DEnvironment::FromCamera(camera).SkyTop.g == doctest::Approx(0.2f));

	ComponentRegistry registry;
	RegisterBuiltInComponents(registry);
	const ComponentInfo* info = registry.FindBySerializedName("Camera3D");
	REQUIRE(info);
	auto scene = Scene::CreateDetachedScene("AmbientFromSkybox");
	Entity src = scene->CreateEmptyEntity();
	src.AddComponent<NameComponent>("Src");
	src.AddComponent<Camera3DComponent>() = camera;
	const Json::Value json = info->serialize(src);
	CHECK(json.FindMember("ambientFromSkybox"));
	Entity dst = scene->CreateEmptyEntity();
	dst.AddComponent<NameComponent>("Dst");
	dst.AddComponent<Camera3DComponent>();
	info->deserialize(dst, json);
	CHECK(dst.GetComponent<Camera3DComponent>().AmbientFromSkybox);
	info->deserialize(dst, Json::Parse("{}"));
	CHECK_FALSE(dst.GetComponent<Camera3DComponent>().AmbientFromSkybox);
}

TEST_CASE("Camera3D screen points and world points convert both ways") {
	using namespace Funke;
	Camera3DComponent camera;
	camera.FieldOfView = 60.0f;
	const glm::vec2 screen(800.0f, 600.0f);
	// Camera at (0, 2, 10) looking down -Z.
	const glm::mat4 world = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 2.0f, 10.0f));

	const Camera3DRay center = Camera3DComponent::ScreenPointToRay(world, camera, screen * 0.5f, screen);
	CHECK(center.Direction.x == doctest::Approx(0.0f).epsilon(1e-4));
	CHECK(center.Direction.y == doctest::Approx(0.0f).epsilon(1e-4));
	CHECK(center.Direction.z == doctest::Approx(-1.0f).epsilon(1e-4));
	CHECK(center.Origin.z == doctest::Approx(10.0f - camera.NearClip).epsilon(1e-3));

	// A point to the upper left of the view projects into the upper left quarter, and its ray passes through it.
	const glm::vec3 point(-3.0f, 4.0f, -5.0f);
	glm::vec3 projected(0.0f);
	REQUIRE(Camera3DComponent::WorldToScreenPoint(world, camera, point, screen, projected));
	CHECK(projected.x < screen.x * 0.5f);
	CHECK(projected.y < screen.y * 0.5f);
	CHECK(projected.z == doctest::Approx(15.0f).epsilon(1e-3));
	const Camera3DRay ray = Camera3DComponent::ScreenPointToRay(world, camera, glm::vec2(projected), screen);
	const float along = glm::dot(point - ray.Origin, ray.Direction);
	CHECK(glm::length(ray.Origin + ray.Direction * along - point) == doctest::Approx(0.0f).epsilon(1e-3));

	glm::vec3 behind(0.0f);
	CHECK_FALSE(Camera3DComponent::WorldToScreenPoint(world, camera, glm::vec3(0.0f, 2.0f, 20.0f), screen, behind));

	// Orthographic: every ray runs parallel to the view direction.
	camera.Projection = CameraProjection::Orthographic;
	const Camera3DRay corner = Camera3DComponent::ScreenPointToRay(world, camera, glm::vec2(0.0f, 0.0f), screen);
	CHECK(corner.Direction.z == doctest::Approx(-1.0f).epsilon(1e-4));
	CHECK(corner.Origin.y == doctest::Approx(2.0f + camera.OrthographicSize).epsilon(1e-3));
}
