#include <doctest/doctest.h>
#include "GpuTestEvidence.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/PlanarReflectionComponent.hpp"
#include "Components/Graphics/ReflectionProbeComponent.hpp"
#include "Components/Graphics/LightProbeVolumeComponent.hpp"
#include "Core/Application.hpp"
#include "Core/GraphicsSettings.hpp"
#include "Core/UUID.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Graphics/CustomShader.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/PrimitiveMesh.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SceneSerializer.hpp"
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>

using namespace Funke;

namespace {
	Camera3DView MakeLookView(const glm::vec3& position, const glm::vec3& target) {
		Camera3DView view;
		view.Position = position;
		view.View = glm::lookAtRH(position, target, glm::vec3(0, 1, 0));
		view.Projection = glm::perspectiveRH_ZO(glm::radians(55.0f), 1.0f, 0.1f, 100.0f);
		return view;
	}

	glm::vec4 Clip(const Camera3DView& view, const glm::vec3& world) {
		return view.Projection * view.View * glm::vec4(world, 1.0f);
	}
}

TEST_CASE("Planar reflection view sees a point where the main view sees its mirror image, flipped left-right") {
	const Camera3DView view = MakeLookView({ 1.0f, 3.0f, 6.0f }, { 0.0f, 0.0f, -2.0f });
	Camera3DView mirror;
	REQUIRE(Renderer3D::MakePlanarReflectionView(view, glm::dvec3(0.0), glm::vec3(0, 1, 0), 0.0f, mirror));
	CHECK(mirror.Position.y == doctest::Approx(-3.0f));
	for (const glm::vec3 point : { glm::vec3(0.5f, 1.0f, -2.0f), glm::vec3(-2.0f, 0.3f, 1.0f), glm::vec3(3.0f, 2.0f, -6.0f) }) {
		const glm::vec4 seen = Clip(mirror, point);
		const glm::vec4 image = Clip(view, glm::vec3(point.x, -point.y, point.z));
		REQUIRE(seen.w > 0.0f);
		CHECK(seen.x / seen.w == doctest::Approx(-image.x / image.w).epsilon(1e-3));
		CHECK(seen.y / seen.w == doctest::Approx(image.y / image.w).epsilon(1e-3));
		// Above the plane: in front of the oblique near plane.
		CHECK(seen.z / seen.w >= 0.0f);
	}
	// Under the plane (below the clip offset): clipped by the oblique near plane.
	const glm::vec4 below = Clip(mirror, { 0.0f, -0.5f, -2.0f });
	CHECK(below.z < 0.0f);
	Camera3DView offset;
	REQUIRE(Renderer3D::MakePlanarReflectionView(view, glm::dvec3(0.0), glm::vec3(0, 1, 0), 1.0f, offset));
	CHECK(Clip(offset, { 0.0f, -0.5f, -2.0f }).z >= 0.0f);
	// The mirrored view keeps its triangle winding: its rotation is proper.
	CHECK(glm::determinant(glm::mat3(mirror.View)) == doctest::Approx(1.0f));
}

TEST_CASE("Planar reflection view is refused for a camera on or under the plane") {
	Camera3DView mirror;
	CHECK_FALSE(Renderer3D::MakePlanarReflectionView(MakeLookView({ 0, -1, 5 }, { 0, 0, 0 }), glm::dvec3(0.0), glm::vec3(0, 1, 0), 0.05f, mirror));
	CHECK_FALSE(Renderer3D::MakePlanarReflectionView(MakeLookView({ 0, 0, 5 }, { 0, 0, 0 }), glm::dvec3(0.0), glm::vec3(0, 1, 0), 0.05f, mirror));
	CHECK(Renderer3D::MakePlanarReflectionView(MakeLookView({ 0, 4, 5 }, { 0, 0, 0 }), glm::dvec3(0, 3, 0), glm::vec3(0, 1, 0), 0.05f, mirror));
	CHECK_FALSE(Renderer3D::MakePlanarReflectionView(MakeLookView({ 0, 4, 5 }, { 0, 0, 0 }), glm::dvec3(0, 3, 0), glm::vec3(0, 0, 0), 0.05f, mirror));
}

TEST_CASE("@reflection is parsed for Mesh3D shaders and required by sampleReflection") {
	const auto parsed = ParseCustomShader("// @target Mesh3D\n// @reflection\nfn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n");
	CHECK_FALSE(parsed.HasErrors());
	CHECK(parsed.Description.ReadsReflection);
	const auto opaque = ParseCustomShader("// @target Mesh3D\n// @reflection false\n");
	CHECK_FALSE(opaque.Description.ReadsReflection);
	CHECK(ParseCustomShader("// @target PostProcess\n// @reflection\n").HasErrors());
	const auto missing = ParseCustomShader("// @target Mesh3D\nfn surface(in: SurfaceInput) -> SurfaceOutput {\n var o = defaultSurface(in);\n"
		" o.emissive = sampleReflection(in.screenUV);\n return o;\n}\n");
	CHECK(missing.HasErrors());
	const ComposedShader composed = ComposeCustomShader(parsed.Description, "fn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n");
	CHECK(composed.Wgsl.find("fn sampleReflection(") != std::string::npos);
	CHECK(composed.Wgsl.find("@group(3) @binding(0)") != std::string::npos);
}

TEST_CASE("Planar Reflection round-trips through the component registry and resets to its defaults") {
	auto scene = Scene::CreateDetachedScene("PlanarReflection");
	Entity entity = scene->CreateEmptyEntity();
	entity.AddComponent<Transform3DComponent>();
	auto& reflection = entity.AddComponent<PlanarReflectionComponent>();
	reflection.ResolutionScale = 0.25f;
	reflection.ClipOffset = 0.4f;
	reflection.LayerMask = 0x5;
	reflection.IncludeParticles = false;
	const auto value = SceneSerializer::SerializeComponent(*scene, entity.GetHandle(), "PlanarReflection");
	reflection = {};
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, entity.GetHandle(), "PlanarReflection", value));
	CHECK(reflection.ResolutionScale == doctest::Approx(0.25f));
	CHECK(reflection.ClipOffset == doctest::Approx(0.4f));
	CHECK(reflection.LayerMask == 0x5u);
	CHECK_FALSE(reflection.IncludeParticles);
	const auto clone = SceneSerializer::DeserializeEntityFromValue(*scene, SceneSerializer::SerializeEntityFull(*scene, entity.GetHandle()));
	REQUIRE(clone != entt::null);
	CHECK(scene->GetComponent<PlanarReflectionComponent>(clone).LayerMask == 0x5u);
	REQUIRE(SceneSerializer::ResetComponent(*scene, entity.GetHandle(), "PlanarReflection"));
	CHECK(reflection.ResolutionScale == doctest::Approx(PlanarReflectionComponent{}.ResolutionScale));
	CHECK(reflection.LayerMask == PlanarReflectionComponent{}.LayerMask);
	CHECK(reflection.IncludeParticles);
}

namespace {
	struct ReflectionTempDirectory {
		std::filesystem::path Root;
		explicit ReflectionTempDirectory(const char* prefix) {
			Root = std::filesystem::temp_directory_path()
				/ (std::string(prefix) + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			std::filesystem::create_directories(Root);
		}
		~ReflectionTempDirectory() {
			std::error_code ec;
			std::filesystem::remove_all(Root, ec);
		}
	};

	uint64_t RegisterMaterial(const ReflectionTempDirectory& files, const char* name, const std::string& json, const char* wgsl = nullptr) {
		const uint64_t materialId = Funke::UUID();
		std::string body = json;
		if (wgsl) {
			const uint64_t shaderId = Funke::UUID();
			const std::string shader = Path::ToUtf8(files.Root / (std::string(name) + ".wgsl"));
			REQUIRE(File::WriteAllText(shader, wgsl));
			AssetRegistry::RegisterBuiltInAsset(shader, shaderId, AssetKind::Shader);
			body = "{\"shader\":\"" + std::to_string(shaderId) + "\"}";
		}
		const std::string material = Path::ToUtf8(files.Root / (std::string(name) + ".material"));
		REQUIRE(File::WriteAllText(material, body));
		AssetRegistry::RegisterBuiltInAsset(material, materialId, AssetKind::Material);
		return materialId;
	}

	int MaxDifference(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
		if (a.size() != b.size() || a.empty()) return 255;
		int result = 0;
		for (size_t i = 0; i < a.size(); ++i) result = std::max(result, std::abs(int(a[i]) - int(b[i])));
		return result;
	}

	class ReflectionApplication final : public Application {
	public:
		uint64_t Water = 0, PlainWater = 0, Grey = 0, Red = 0, Mirror = 0;
		bool AdapterValid = false, Completed = false;
		glm::ivec3 ImageWithout{ 0 }, ImageWith{ 0 }, FloorOff{ 0 }, FloorSsr{ 0 };
		int UnusedPlaneDifference = 255, BelowDifference = 255, SsrOffRepeat = 255, SsrOpenDifference = 255;
		uint32_t DrawsWithout = 0, DrawsWith = 0;

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke reflections", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("reflections");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup { Renderer3D& Value; ~RendererCleanup() { Value.Shutdown(); } } rendererCleanup{ renderer };
			constexpr int k_Size = 160;
			Framebuffer target(k_Size, k_Size);
			if (!renderer.Initialize() || !target.IsValid()) return;

			auto build = [&](uint64_t water, bool withPlane) {
				auto scene = Scene::CreateDetachedScene("Reflections");
				auto add = [&](PrimitiveMeshType mesh, const glm::vec3& position, const glm::vec3& scale, uint64_t material) {
					Entity entity = scene->CreateEmptyEntity();
					auto& transform = entity.AddComponent<Transform3DComponent>();
					transform.Position = { position.x, position.y, position.z };
					transform.Scale = { scale.x, scale.y, scale.z };
					auto& renderer = entity.AddComponent<MeshRendererComponent>();
					renderer.Mesh = mesh;
					renderer.Material = material;
				};
				add(PrimitiveMeshType::Cube, { 0, -1.5f, 0 }, { 30, 1, 30 }, Grey);
				add(PrimitiveMeshType::Cube, { 0, 0.75f, -1.5f }, { 1, 1, 1 }, Red);
				add(PrimitiveMeshType::Plane, { 0, 0, 0 }, { 30, 1, 30 }, water);
				Entity light = scene->CreateEmptyEntity();
				light.AddComponent<Transform3DComponent>().Rotation = { -50.0f, 30.0f, 0.0f };
				light.AddComponent<DirectionalLightComponent>().CastShadows = true;
				if (withPlane) {
					Entity plane = scene->CreateEmptyEntity();
					plane.AddComponent<Transform3DComponent>();
					plane.AddComponent<PlanarReflectionComponent>();
				}
				return scene;
			};
			auto render = [&](Scene& scene, const Camera3DView& view, ScreenSpaceReflectionsQualityLevel ssr, std::vector<uint8_t>& pixels) {
				GraphicsSettings settings;
				settings.ShadowQuality = ShadowQualityLevel::Medium;
				settings.ScreenSpaceReflections = ssr;
				renderer.SetGraphicsSettings(settings);
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Size, k_Size);
				RenderApi::SetClearColor(Color(0, 0, 0, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.ResetViewFrame(true);
				renderer.RenderScene(scene, view);
				return target.ReadPixelsRGBA8(pixels);
			};
			const Camera3DView view = MakeLookView({ 0, 2.0f, 4.0f }, { 0, 0, -1.5f });
			auto texel = [&](const std::vector<uint8_t>& pixels, const glm::vec3& world) {
				const glm::vec4 clip = Clip(view, world);
				const glm::ivec2 p(static_cast<int>((clip.x / clip.w * 0.5f + 0.5f) * k_Size), static_cast<int>((0.5f - clip.y / clip.w * 0.5f) * k_Size));
				const uint8_t* t = &pixels[(static_cast<size_t>(p.y) * k_Size + p.x) * 4];
				return glm::ivec3(t[0], t[1], t[2]);
			};

			std::vector<uint8_t> a, b;
			// The water shows the mirror image of the red cube once the scene has a Planar Reflection.
			auto without = build(Water, false), with = build(Water, true);
			if (!render(*without, view, ScreenSpaceReflectionsQualityLevel::Off, a)) return;
			DrawsWithout = renderer.GetDrawCallsCount();
			if (!render(*with, view, ScreenSpaceReflectionsQualityLevel::Off, b)) return;
			DrawsWith = renderer.GetDrawCallsCount();
			const glm::vec3 mirrorImage(0.0f, -0.75f, -1.5f);
			ImageWithout = texel(a, mirrorImage);
			ImageWith = texel(b, mirrorImage);

			// Nothing reads it: the main image is unchanged, shadows included (the mirrored pass draws the shadow maps).
			auto plain = build(PlainWater, false), plainWithPlane = build(PlainWater, true);
			if (!render(*plain, view, ScreenSpaceReflectionsQualityLevel::Off, a) || !render(*plainWithPlane, view, ScreenSpaceReflectionsQualityLevel::Off, b)) return;
			UnusedPlaneDifference = MaxDifference(a, b);

			// A camera under the plane gets no reflection, and the image is the one without the component.
			const Camera3DView below = MakeLookView({ 0, -0.5f, 4.0f }, { 0, -1.0f, -1.5f });
			if (!render(*without, below, ScreenSpaceReflectionsQualityLevel::Off, a) || !render(*with, below, ScreenSpaceReflectionsQualityLevel::Off, b)) return;
			BelowDifference = MaxDifference(a, b);

			// Screen-space reflections: the chrome floor picks up the red cube above it.
			auto floor = build(Mirror, false);
			std::vector<uint8_t> off, ssr, offAgain;
			if (!render(*floor, view, ScreenSpaceReflectionsQualityLevel::Off, off) || !render(*floor, view, ScreenSpaceReflectionsQualityLevel::High, ssr)
				|| !render(*floor, view, ScreenSpaceReflectionsQualityLevel::Off, offAgain)) return;
			FloorOff = texel(off, mirrorImage);
			FloorSsr = texel(ssr, mirrorImage);
			SsrOffRepeat = MaxDifference(off, offAgain);
			// Floor far to the side of the cube: its rays only see the sky, so nothing changes there.
			const glm::ivec3 openOff = texel(off, { -2.2f, 0.0f, 1.5f }), openSsr = texel(ssr, { -2.2f, 0.0f, 1.5f });
			SsrOpenDifference = std::max({ std::abs(openOff.x - openSsr.x), std::abs(openOff.y - openSsr.y), std::abs(openOff.z - openSsr.z) });
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}
	};

	template <typename TApplication>
	int RunReflectionApplication(TApplication& application, char* name) {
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

TEST_CASE("GPU planar reflection mirrors the scene into @reflection water, leaves other images unchanged, and SSR reflects on a glossy floor"
	* doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	ReflectionTempDirectory files("FunkeReflections_");
	ReflectionApplication application;
	application.Water = RegisterMaterial(files, "water", "", R"WGSL(// @target Mesh3D
// @reflection
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out = defaultSurface(in);
 out.baseColor = vec3<f32>(0.0);
 out.emissive = select(vec3<f32>(0.0, 0.0, 0.3), srgbToLinear(sampleReflection(in.screenUV)), hasReflection());
 out.unlit = true;
 return out;
}
)WGSL");
	application.PlainWater = RegisterMaterial(files, "plain", R"({"baseColor":{"r":0.1,"g":0.2,"b":0.4,"a":1},"roughness":0.2})");
	application.Grey = RegisterMaterial(files, "grey", R"({"baseColor":{"r":0.5,"g":0.5,"b":0.5,"a":1}})");
	application.Red = RegisterMaterial(files, "red", R"({"baseColor":{"r":0.9,"g":0.05,"b":0.05,"a":1},"roughness":0.6})");
	application.Mirror = RegisterMaterial(files, "mirror", R"({"baseColor":{"r":0.8,"g":0.8,"b":0.8,"a":1},"metallic":1,"roughness":0.05})");
	char name[] = "Funke-Reflections-Test";
	CHECK(RunReflectionApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	MESSAGE("mirror image of the cube in the water: without " << application.ImageWithout.x << "," << application.ImageWithout.y << ","
		<< application.ImageWithout.z << " with " << application.ImageWith.x << "," << application.ImageWith.y << "," << application.ImageWith.z
		<< "; draw calls " << application.DrawsWithout << " -> " << application.DrawsWith
		<< "; SSR floor under the cube off " << application.FloorOff.x << "," << application.FloorOff.y << "," << application.FloorOff.z
		<< " high " << application.FloorSsr.x << "," << application.FloorSsr.y << "," << application.FloorSsr.z);
	CHECK(application.ImageWithout.z > application.ImageWithout.x);
	CHECK(application.ImageWith.x > 2 * application.ImageWith.y);
	CHECK(application.ImageWith.x > application.ImageWith.z);
	CHECK(application.DrawsWith > application.DrawsWithout);
	CHECK(application.UnusedPlaneDifference == 0);
	CHECK(application.BelowDifference == 0);
	CHECK(application.SsrOffRepeat == 0);
	CHECK(application.FloorSsr.x > application.FloorOff.x + 20);
	CHECK(application.FloorSsr.x > application.FloorSsr.z);
	CHECK(application.SsrOpenDifference <= 2);
}

namespace {
	// Two scenes of one view, each with its own water height and box on its half of the image.
	class TwoMirrorsApplication final : public Application {
	public:
		uint64_t Water = 0;
		std::array<uint64_t, 2> Boxes{};
		bool AdapterValid = false, Completed = false;
		std::array<int, 2> Reflected{};
		int Differences[2][2] = { { 255, 255 }, { 255, 255 } };

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke two mirrors", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("two-mirrors");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup { Renderer3D& Value; ~RendererCleanup() { Value.Shutdown(); } } rendererCleanup{ renderer };
			constexpr int k_Size = 160;
			Framebuffer target(k_Size, k_Size);
			if (!renderer.Initialize() || !target.IsValid()) return;
			auto build = [&](int half, bool withPlane) {
				auto scene = Scene::CreateDetachedScene("Mirror");
				const float x = half == 0 ? -1.6f : 1.6f, height = half == 0 ? 0.0f : 0.6f;
				auto add = [&](const Vec3& position, const Vec3& scale) {
					Entity entity = scene->CreateEmptyEntity();
					auto& transform = entity.AddComponent<Transform3DComponent>();
					transform.Position = position;
					transform.Scale = scale;
					return entity;
				};
				auto& box = add({ x, height + 0.8f, -1.0f }, { 0.8f, 0.8f, 0.8f }).AddComponent<MeshRendererComponent>();
				box.Mesh = PrimitiveMeshType::Cube;
				box.Material = Boxes[static_cast<size_t>(half)];
				auto& water = add({ x, height, 0 }, { 2.4f, 1, 5 }).AddComponent<MeshRendererComponent>();
				water.Mesh = PrimitiveMeshType::Plane;
				water.Material = Water;
				if (withPlane) add({ 0, height, 0 }, { 1, 1, 1 }).AddComponent<PlanarReflectionComponent>();
				return scene;
			};
			const Camera3DView view = MakeLookView({ 0, 2.5f, 6.0f }, { 0, 0, -1.0f });
			auto render = [&](const std::vector<Scene*>& scenes, std::vector<uint8_t>& pixels) {
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Size, k_Size);
				RenderApi::SetClearColor(Color(0, 0, 0, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.ResetViewFrame(true);
				renderer.BeginView([&](const std::function<void(Scene&)>& draw) { for (Scene* scene : scenes) draw(*scene); }, scenes.front());
				renderer.RenderScenes(view);
				renderer.EndView();
				return target.ReadPixelsRGBA8(pixels);
			};
			auto difference = [&](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, int half) {
				int result = 0;
				for (int y = 0; y < k_Size; ++y) for (int x = half * k_Size / 2; x < (half + 1) * k_Size / 2; ++x) for (int c = 0; c < 3; ++c) {
					const size_t at = (static_cast<size_t>(y) * k_Size + x) * 4 + c;
					result = std::max(result, std::abs(int(a[at]) - int(b[at])));
				}
				return result;
			};
			auto left = build(0, true), right = build(1, true);
			std::vector<uint8_t> together, swapped, alone, without;
			if (!render({ left.get(), right.get() }, together) || !render({ right.get(), left.get() }, swapped)) return;
			for (int half = 0; half < 2; ++half) {
				if (!render({ (half == 0 ? left : right).get() }, alone) || !render({ build(half, false).get() }, without)) return;
				Reflected[static_cast<size_t>(half)] = difference(alone, without, half);
				Differences[half][0] = difference(alone, together, half);
				Differences[half][1] = difference(alone, swapped, half);
			}
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}
	};
}

TEST_CASE("GPU planar reflections of two scenes in one view each show their own scene" * doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	ReflectionTempDirectory files("FunkeTwoMirrors_");
	TwoMirrorsApplication application;
	application.Water = RegisterMaterial(files, "water", "", R"WGSL(// @target Mesh3D
// @reflection
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out = defaultSurface(in);
 out.baseColor = vec3<f32>(0.0);
 out.emissive = select(vec3<f32>(0.0, 0.0, 0.3), srgbToLinear(sampleReflection(in.screenUV)), hasReflection());
 out.unlit = true;
 return out;
}
)WGSL");
	const char* colors[] = { "0.9, 0.05, 0.05", "0.05, 0.9, 0.05" };
	for (size_t i = 0; i < 2; ++i) {
		const std::string shader = std::string("// @target Mesh3D\nfn surface(in: SurfaceInput) -> SurfaceOutput {\n var out = defaultSurface(in);\n"
			" out.baseColor = vec3<f32>(0.0);\n out.emissive = vec3<f32>(") + colors[i] + ");\n out.unlit = true;\n return out;\n}\n";
		application.Boxes[i] = RegisterMaterial(files, i == 0 ? "red" : "green", "", shader.c_str());
	}
	char name[] = "Funke-Two-Mirrors-Test";
	CHECK(RunReflectionApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	for (size_t half = 0; half < 2; ++half) {
		CAPTURE(half);
		CHECK(application.Reflected[half] > 50);
		CHECK(application.Differences[half][0] <= 1);
		CHECK(application.Differences[half][1] <= 1);
	}
}

namespace {
	// Screen-space reflections against the exact answer: the same unlit boxes mirrored under the floor, without the floor.
	class SsrQualityApplication final : public Application {
	public:
		struct Quality {
			double Missing = 0; // share of the reflection's pixels that show nothing
			double Error = 0;   // mean colour difference where it shows something
			double Grain = 0;   // mean difference from the median of the neighbours, beyond the exact image's own
			double Flicker = 0; // mean change of the error from frame to frame under a moving camera
			double False = 0;   // share of the open floor that shows a reflection it should not
		};
		std::vector<uint64_t> Colors;
		uint64_t Floor = 0;
		Quality Low, High;
		int OffDifference = 255;
		bool AdapterValid = false, Completed = false;

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke SSR quality", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		static double Luma(const std::vector<uint8_t>& image, size_t pixel) {
			return 0.3 * image[pixel * 4] + 0.59 * image[pixel * 4 + 1] + 0.11 * image[pixel * 4 + 2];
		}

		static void Save(const std::vector<uint8_t>& image, int size, const std::string& name) {
			const std::string directory = GpuTestEvidence::Environment("FUNKE_TEST_SSR_IMAGES");
			if (directory.empty()) return;
			std::string ppm = "P6\n" + std::to_string(size) + " " + std::to_string(size) + "\n255\n";
			for (size_t i = 0; i < image.size(); i += 4) ppm.append(reinterpret_cast<const char*>(&image[i]), 3);
			std::ofstream(directory + "/" + name + ".ppm", std::ios::binary) << ppm;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("ssr quality");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct RendererCleanup { Renderer3D& Value; ~RendererCleanup() { Value.Shutdown(); } } rendererCleanup{ renderer };
			constexpr int k_Size = 512;
			Framebuffer target(k_Size, k_Size);
			if (!renderer.Initialize() || !target.IsValid()) return;

			auto build = [&](bool mirrored, bool withFloor) {
				auto scene = Scene::CreateDetachedScene("SsrQuality");
				auto add = [&](const glm::vec3& position, const glm::vec3& scale, float turn, uint64_t material) {
					for (int side = 0; side < (mirrored ? 2 : 1); ++side) {
						Entity entity = scene->CreateEmptyEntity();
						auto& transform = entity.AddComponent<Transform3DComponent>();
						transform.Position = { position.x, side ? -position.y : position.y, position.z };
						transform.Scale = { scale.x, scale.y, scale.z };
						transform.Rotation = { 0.0f, turn, 0.0f };
						auto& mesh = entity.AddComponent<MeshRendererComponent>();
						mesh.Mesh = PrimitiveMeshType::Cube;
						mesh.Material = material;
					}
				};
				// A low body on feet with fins under its edge, and posts behind it: close contact, thin parts, open gaps.
				add({ 0, 0.55f, 0 }, { 2.0f, 0.4f, 1.0f }, 20.0f, Colors[0]);
				add({ 0.1f, 0.9f, -0.1f }, { 1.0f, 0.3f, 0.7f }, 20.0f, Colors[1]);
				for (int i = 0; i < 5; ++i) add({ -0.6f + 0.3f * i, 0.28f, 0.62f - 0.11f * i }, { 0.04f, 0.2f, 0.12f }, 20.0f, Colors[2]);
				for (int i = 0; i < 4; ++i) add({ -2.4f + 1.6f * i, 0.8f, -2.5f }, { 0.12f, 1.6f, 0.12f }, 0.0f, Colors[size_t(i % 3)]);
				add({ 1.6f, 0.2f, 0.6f }, { 0.4f, 0.4f, 0.4f }, 35.0f, Colors[1]);
				if (withFloor) {
					Entity floor = scene->CreateEmptyEntity();
					floor.AddComponent<Transform3DComponent>().Scale = { 60.0f, 1.0f, 60.0f };
					auto& mesh = floor.AddComponent<MeshRendererComponent>();
					mesh.Mesh = PrimitiveMeshType::Plane;
					mesh.Material = Floor;
				}
				return scene;
			};
			auto render = [&](Scene& scene, const Camera3DView& view, ScreenSpaceReflectionsQualityLevel ssr, std::vector<uint8_t>& pixels) {
				GraphicsSettings settings;
				settings.ScreenSpaceReflections = ssr;
				renderer.SetGraphicsSettings(settings);
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Size, k_Size);
				RenderApi::SetClearColor(Color(0, 0, 0, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.ResetViewFrame(true);
				renderer.RenderScene(scene, view);
				return target.ReadPixelsRGBA8(pixels);
			};
			auto scene = build(false, true), exact = build(true, false), objects = build(false, false);
			constexpr int k_Frames = 8;
			for (const auto level : { ScreenSpaceReflectionsQualityLevel::Low, ScreenSpaceReflectionsQualityLevel::High }) {
				Quality& quality = level == ScreenSpaceReflectionsQualityLevel::Low ? Low : High;
				const std::string name = level == ScreenSpaceReflectionsQualityLevel::Low ? "low" : "high";
				double reflected = 0, missing = 0, error = 0, shown = 0, grain = 0, inner = 0, open = 0, wrong = 0, flicker = 0, tracked = 0;
				std::vector<double> before;
				for (int frame = 0; frame < k_Frames; ++frame) {
					const Camera3DView view = MakeLookView({ 0.8f + 0.03f * frame, 1.1f, 3.4f - 0.02f * frame }, { 0.1f, 0.1f, -0.4f });
					std::vector<uint8_t> off, on, truth, direct, again;
					if (!render(*scene, view, ScreenSpaceReflectionsQualityLevel::Off, off) || !render(*scene, view, level, on) || !render(*exact, view, ScreenSpaceReflectionsQualityLevel::Off, truth)
						|| !render(*objects, view, ScreenSpaceReflectionsQualityLevel::Off, direct) || !render(*scene, view, ScreenSpaceReflectionsQualityLevel::Off, again)) return;
					OffDifference = MaxDifference(off, again);
					if (frame == 0) { Save(on, k_Size, name); Save(truth, k_Size, "exact"); }
					std::vector<double> errors(size_t(k_Size) * k_Size, -1.0);
					auto median = [&](const std::vector<uint8_t>& image, int x, int y) {
						std::array<double, 9> values;
						for (int i = 0; i < 9; ++i) values[size_t(i)] = Luma(image, size_t(y + i / 3 - 1) * k_Size + size_t(x + i % 3 - 1));
						std::nth_element(values.begin(), values.begin() + 4, values.end());
						return values[4];
					};
					for (int y = 1; y < k_Size - 1; ++y) for (int x = 1; x < k_Size - 1; ++x) {
						const size_t i = size_t(y) * k_Size + x;
						const double shownColor = Luma(on, i), exactColor = Luma(truth, i);
						if (Luma(direct, i) > 20) continue;
						const bool changed = std::abs(int(on[i * 4]) - int(off[i * 4])) + std::abs(int(on[i * 4 + 1]) - int(off[i * 4 + 1]))
							+ std::abs(int(on[i * 4 + 2]) - int(off[i * 4 + 2])) > 24;
						if (exactColor < 20) { ++open; wrong += changed; continue; }
						++reflected;
						errors[i] = std::abs(shownColor - exactColor);
						if (!changed) ++missing;
						else { ++shown; error += errors[i]; }
						++inner;
						grain += std::max(0.0, std::abs(shownColor - median(on, x, y)) - std::abs(exactColor - median(truth, x, y)));
						if (!before.empty() && before[i] >= 0) { ++tracked; flicker += std::abs(errors[i] - before[i]); }
					}
					before = std::move(errors);
				}
				if (reflected == 0 || shown == 0 || open == 0 || tracked == 0) return;
				quality = { missing / reflected, error / shown, grain / inner, flicker / tracked, wrong / open };
			}
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}
	};
}

TEST_CASE("GPU screen-space reflections stay close to the exact mirror image, without grain or false hits" * doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	ReflectionTempDirectory files("FunkeSsrQuality_");
	SsrQualityApplication application;
	application.Floor = RegisterMaterial(files, "floor", R"({"baseColor":{"r":1,"g":1,"b":1,"a":1},"metallic":1,"roughness":0.16})");
	const char* colors[] = { "0.9, 0.35, 0.3", "0.35, 0.8, 0.9", "0.9, 0.85, 0.3" };
	for (int i = 0; i < 3; ++i) {
		const std::string shader = std::string("// @target Mesh3D\nfn surface(in: SurfaceInput) -> SurfaceOutput {\n var out = defaultSurface(in);\n"
			" out.baseColor = vec3<f32>(") + colors[i] + ");\n out.unlit = true;\n return out;\n}\n";
		application.Colors.push_back(RegisterMaterial(files, ("color" + std::to_string(i)).c_str(), "", shader.c_str()));
	}
	char name[] = "Funke-SSR-Quality-Test";
	CHECK(RunReflectionApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	for (const auto& [level, q] : { std::pair{ "low", application.Low }, std::pair{ "high", application.High } })
		MESSAGE(std::string(level) << ": missing " << q.Missing << " error " << q.Error << " grain " << q.Grain << " flicker " << q.Flicker << " false " << q.False);
	CHECK(application.OffDifference == 0);
	// Before the refined march both levels had grain 3.4, flicker 1.9 and 0.5 % false hits.
	CHECK(application.Low.Grain < 1.9);
	CHECK(application.High.Grain < 1.3);
	for (const auto& q : { application.Low, application.High }) {
		CHECK(q.Error < 9.0);
		CHECK(q.Flicker < 1.6);
		CHECK(q.False < 0.0015);
		// Undersides and parts behind other objects are not on screen and stay unreflected.
		CHECK(q.Missing < 0.42);
	}
}

TEST_CASE("Reflection Probe round-trips through the component registry without its capture request") {
	auto scene = Scene::CreateDetachedScene("ReflectionProbe");
	Entity entity = scene->CreateEmptyEntity();
	entity.AddComponent<Transform3DComponent>();
	auto& probe = entity.AddComponent<ReflectionProbeComponent>();
	probe.BoxSize = { 12.0f, 4.0f, 8.0f };
	probe.BoxOffset = { 1.0f, 2.0f, -3.0f };
	probe.BlendDistance = 0.5f;
	probe.Intensity = 0.75f;
	probe.Priority = -3;
	probe.RefreshInterval = 2.0f;
	probe.BoxProjection = false;
	probe.LayerMask = 0x9;
	probe.CaptureRequest = 7;
	const auto value = SceneSerializer::SerializeComponent(*scene, entity.GetHandle(), "ReflectionProbe");
	probe = {};
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, entity.GetHandle(), "ReflectionProbe", value));
	CHECK((probe.BoxSize == glm::vec3(12.0f, 4.0f, 8.0f)));
	CHECK((probe.BoxOffset == glm::vec3(1.0f, 2.0f, -3.0f)));
	CHECK(probe.BlendDistance == doctest::Approx(0.5f));
	CHECK(probe.Intensity == doctest::Approx(0.75f));
	CHECK(probe.Priority == -3);
	CHECK(probe.RefreshInterval == doctest::Approx(2.0f));
	CHECK_FALSE(probe.BoxProjection);
	CHECK(probe.LayerMask == 0x9u);
	CHECK(probe.CaptureRequest == 0u);
	REQUIRE(SceneSerializer::ResetComponent(*scene, entity.GetHandle(), "ReflectionProbe"));
	CHECK((probe.BoxSize == ReflectionProbeComponent{}.BoxSize));
	CHECK(probe.BoxProjection);
}

namespace {
	// A mirror cube in a closed room with one magenta block on the wall behind the camera, seen along all six axes.
	class ProbeApplication final : public Application {
	public:
		uint64_t Wall = 0, Marker = 0, Mirror = 0;
		bool AdapterValid = false, Completed = false;
		std::array<glm::ivec3, 6> Seen{}, Opposite{};
		glm::ivec3 Without{ 0 }, SsrAndProbe{ 0 }, AfterRequest{ 255 }, BeforeRequest{ 0 }, OffsetSeen{ 0 }, OffsetOpposite{ 255 };
		int TurnedDifference = 255, OutsideDifference = 255;

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke reflection probes", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		std::unique_ptr<Renderer3D> Renderer;
		std::unique_ptr<Framebuffer> Target;
		std::shared_ptr<Scene> Kept;
		int Frame = 0;
		static constexpr int k_Size = 160;
		// Off the origin, so the camera-relative box matrices are exercised.
		const glm::vec3 Center{ 103.0f, 21.0f, -37.0f };

		static glm::vec3 Turn(int face, const glm::vec3& v) {
			switch (face) {
				case 0: return { v.z, v.y, -v.x };
				case 1: return { -v.z, v.y, v.x };
				case 2: return { v.x, v.z, -v.y };
				case 3: return { v.x, -v.z, v.y };
				case 4: return v;
				default: return { -v.x, v.y, -v.z };
			}
		}
		Camera3DView View(int face) const {
			Camera3DView view;
			view.Position = Center + Turn(face, { 0, 0, 4.5f });
			view.View = glm::lookAtRH(view.Position, Center, Turn(face, { 0, 1, 0 }));
			view.Projection = glm::perspectiveRH_ZO(glm::radians(55.0f), 1.0f, 0.1f, 100.0f);
			return view;
		}
		std::shared_ptr<Scene> Build(int face, int probe) {
			std::shared_ptr<Scene> scene = Scene::CreateDetachedScene("Probes");
			auto add = [&](const glm::vec3& position, const glm::vec3& scale, uint64_t material) {
				Entity entity = scene->CreateEmptyEntity();
				auto& transform = entity.AddComponent<Transform3DComponent>();
				const glm::vec3 world = Center + position;
				transform.Position = { world.x, world.y, world.z };
				transform.Scale = { scale.x, scale.y, scale.z };
				auto& renderer = entity.AddComponent<MeshRendererComponent>();
				renderer.Mesh = PrimitiveMeshType::Cube;
				renderer.Material = material;
			};
			for (int axis = 0; axis < 3; ++axis) {
				for (float side : { -5.5f, 5.5f }) {
					glm::vec3 position(0.0f), scale(12.0f);
					position[axis] = side;
					scale[axis] = 1.0f;
					add(position, scale, Wall);
				}
			}
			add(glm::vec3(0.0f), glm::vec3(3.0f), Mirror);
			add(Turn(face, { 2.0f, 1.0f, 5.0f }), glm::vec3(0.8f), Marker);
			if (probe > 0) {
				Entity entity = scene->CreateEmptyEntity();
				auto& transform = entity.AddComponent<Transform3DComponent>();
				const glm::vec3 position = Center + (probe == 3 ? glm::vec3(400.0f, 0.0f, 0.0f) : glm::vec3(0.0f));
				transform.Position = { position.x, position.y, position.z };
				if (probe == 2) transform.Rotation = { 0.0f, 90.0f, 0.0f };
				auto& settings = entity.AddComponent<ReflectionProbeComponent>();
				if (probe == 4) {
					// Captured from beside the mirror, the box still being the room.
					settings.BoxOffset = { 1.0f, 1.0f, -2.5f };
					transform.Position = { position.x - 1.0f, position.y - 1.0f, position.z + 2.5f };
				}
			}
			return scene;
		}
		bool Render(Scene& scene, const Camera3DView& view, std::vector<uint8_t>& pixels,
			ScreenSpaceReflectionsQualityLevel ssr = ScreenSpaceReflectionsQualityLevel::Off) {
			GraphicsSettings settings;
			settings.ToneMapping = ToneMappingMode::None;
			settings.ScreenSpaceReflections = ssr;
			Renderer->SetGraphicsSettings(settings);
			RenderApi::BindFramebuffer(*Target);
			RenderApi::SetViewport(0, 0, k_Size, k_Size);
			RenderApi::SetClearColor(Color(0, 0, 0, 1));
			RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
			Renderer->ResetViewFrame(true);
			Renderer->RenderScene(scene, view);
			const bool read = Target->ReadPixelsRGBA8(pixels);
			RenderApi::BindDefaultFramebuffer();
			return read;
		}
		// The mirrored image of a point on the wall behind the camera; the mirror's face is 1.5 from the centre.
		glm::ivec3 Image(const std::vector<uint8_t>& pixels, int face, float x, float y) const {
			const glm::vec4 clip = Clip(View(face), Center + Turn(face, { x, y, 3.0f - 4.6f }));
			const glm::ivec2 p(static_cast<int>((clip.x / clip.w * 0.5f + 0.5f) * k_Size), static_cast<int>((0.5f - clip.y / clip.w * 0.5f) * k_Size));
			const uint8_t* t = &pixels[(static_cast<size_t>(p.y) * k_Size + p.x) * 4];
			return { t[0], t[1], t[2] };
		}

		void Finish() {
			Kept.reset();
			if (Renderer) Renderer->Shutdown();
			Renderer.reset();
			Target.reset();
			Application::Quit();
		}

		void Update() override {
			std::vector<uint8_t> a, b;
			if (Frame++ == 0) {
				AdapterValid = GpuTestEvidence::Adapter("reflection-probes");
				Renderer = std::make_unique<Renderer3D>();
				Target = std::make_unique<Framebuffer>(k_Size, k_Size);
				if (!AdapterValid || !Renderer->Initialize() || !Target->IsValid()) return Finish();
				for (int face = 0; face < 6; ++face) {
					auto scene = Build(face, 1);
					if (!Render(*scene, View(face), a)) return Finish();
					Seen[face] = Image(a, face, 2.0f, 1.0f);
					Opposite[face] = Image(a, face, -2.0f, 1.0f);
				}
				auto plain = Build(4, 0), centred = Build(4, 1), turned = Build(4, 2), outside = Build(4, 3), offset = Build(4, 4);
				if (!Render(*plain, View(4), a) || !Render(*outside, View(4), b)) return Finish();
				Without = Image(a, 4, 2.0f, 1.0f);
				OutsideDifference = MaxDifference(a, b);
				if (!Render(*centred, View(4), a) || !Render(*turned, View(4), b)) return Finish();
				TurnedDifference = MaxDifference(a, b);
				if (!Render(*offset, View(4), b)) return Finish();
				OffsetSeen = Image(b, 4, 2.0f, 1.0f);
				OffsetOpposite = Image(b, 4, -2.0f, 1.0f);
				if (!Render(*centred, View(4), a, ScreenSpaceReflectionsQualityLevel::High)) return Finish();
				SsrAndProbe = Image(a, 4, 2.0f, 1.0f);
				// Hide the marker: the image stays until a capture is asked for.
				Kept = centred;
				auto& registry = Kept->GetRegistry();
				for (EntityHandle entity : registry.view<MeshRendererComponent>()) {
					if (registry.get<MeshRendererComponent>(entity).Material == Marker) registry.get<MeshRendererComponent>(entity).Material = Wall;
				}
				if (!Render(*Kept, View(4), a)) return Finish();
				BeforeRequest = Image(a, 4, 2.0f, 1.0f);
				for (EntityHandle entity : registry.view<ReflectionProbeComponent>()) ++registry.get<ReflectionProbeComponent>(entity).CaptureRequest;
				return;
			}
			if (!Render(*Kept, View(4), a)) return Finish();
			if (Frame < 10) return;
			AfterRequest = Image(a, 4, 2.0f, 1.0f);
			Completed = true;
			Finish();
		}
	};
}

TEST_CASE("GPU reflection probe shows what is behind the camera in a mirror, in place on all six faces"
	* doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	ReflectionTempDirectory files("FunkeProbes_");
	ProbeApplication application;
	application.Wall = RegisterMaterial(files, "wall", "", R"WGSL(// @target Mesh3D
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out = defaultSurface(in);
 out.baseColor = vec3<f32>(0.0);
 out.emissive = vec3<f32>(0.0, 0.3, 0.0);
 out.unlit = true;
 return out;
}
)WGSL");
	application.Marker = RegisterMaterial(files, "marker", "", R"WGSL(// @target Mesh3D
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out = defaultSurface(in);
 out.baseColor = vec3<f32>(0.0);
 out.emissive = vec3<f32>(1.0, 0.0, 1.0);
 out.unlit = true;
 return out;
}
)WGSL");
	application.Mirror = RegisterMaterial(files, "mirror", R"({"baseColor":{"r":1,"g":1,"b":1,"a":1},"metallic":1,"roughness":0.05})");
	char name[] = "Funke-Probes-Test";
	CHECK(RunReflectionApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	auto text = [](const glm::ivec3& c) { return std::to_string(c.x) + "," + std::to_string(c.y) + "," + std::to_string(c.z); };
	for (int face = 0; face < 6; ++face) {
		CAPTURE(face);
		CAPTURE(text(application.Seen[face]));
		CAPTURE(text(application.Opposite[face]));
		CHECK(application.Seen[face].x > 180);
		CHECK(application.Seen[face].y < 90);
		CHECK(application.Opposite[face].x < 90);
		CHECK(application.Opposite[face].y > 100);
	}
	CAPTURE(text(application.Without));
	CHECK(application.Without.x < 130);
	CHECK(application.OutsideDifference == 0);
	CHECK(application.TurnedDifference <= 2);
	CAPTURE(text(application.OffsetSeen));
	CHECK(application.OffsetSeen.x > 180);
	CHECK(application.OffsetOpposite.x < 90);
	CHECK(application.SsrAndProbe.x > 180);
	CHECK(application.BeforeRequest.x > 180);
	CAPTURE(text(application.AfterRequest));
	CHECK(application.AfterRequest.x < 90);
}

TEST_CASE("Light Probe Volume round-trips through the component registry without its capture request") {
	auto scene = Scene::CreateDetachedScene("LightProbeVolume");
	Entity entity = scene->CreateEmptyEntity();
	entity.AddComponent<Transform3DComponent>();
	auto& volume = entity.AddComponent<LightProbeVolumeComponent>();
	volume.BoxSize = { 12.0f, 4.0f, 8.0f };
	volume.ProbeSpacing = 1.5f;
	volume.BlendDistance = 0.5f;
	volume.Intensity = 0.75f;
	volume.CaptureDistance = 80.0f;
	volume.RefreshInterval = 2.0f;
	volume.ProbesPerFrame = 7;
	volume.Priority = -3;
	volume.LayerMask = 0x9;
	volume.CaptureRequest = 7;
	const auto value = SceneSerializer::SerializeComponent(*scene, entity.GetHandle(), "LightProbeVolume");
	volume = {};
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, entity.GetHandle(), "LightProbeVolume", value));
	CHECK((volume.BoxSize == glm::vec3(12.0f, 4.0f, 8.0f)));
	CHECK(volume.ProbeSpacing == doctest::Approx(1.5f));
	CHECK(volume.BlendDistance == doctest::Approx(0.5f));
	CHECK(volume.Intensity == doctest::Approx(0.75f));
	CHECK(volume.CaptureDistance == doctest::Approx(80.0f));
	CHECK(volume.RefreshInterval == doctest::Approx(2.0f));
	CHECK(volume.ProbesPerFrame == 7);
	CHECK(volume.Priority == -3);
	CHECK(volume.LayerMask == 0x9u);
	CHECK(volume.CaptureRequest == 0u);
	REQUIRE(SceneSerializer::ResetComponent(*scene, entity.GetHandle(), "LightProbeVolume"));
	CHECK((volume.BoxSize == LightProbeVolumeComponent{}.BoxSize));
}

namespace {
	// A white floor under a gradient sky: a vault open to one side, a closed cell with a thin wall beside a glowing
	// block, and open ground. The camera sits below the roofs, one view per spot.
	class LightVolumeApplication final : public Application {
	public:
		uint64_t White = 0, WhiteCustom = 0, Glow = 0;
		bool AdapterValid = false, Completed = false;
		glm::ivec3 Open{ 0 }, Vault{ 0 }, Cell{ 0 }, Beside{ 0 }, VaultWithout{ 0 }, OpenWithout{ 0 }, BesideCustom{ 0 }, VaultCustom{ 0 };
		glm::ivec3 GlowOff{ 255 };
		int OutsideDifference = 255;

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke light probe volumes", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		std::unique_ptr<Renderer3D> Renderer;
		std::unique_ptr<Framebuffer> Target;
		std::shared_ptr<Scene> Standard, Custom, Plain, Far;
		int Frame = 0;
		static constexpr int k_Size = 96;
		const glm::vec3 Origin{ 203.0f, 11.0f, -57.0f };

		std::shared_ptr<Scene> Build(uint64_t material, float volumeAt) {
			std::shared_ptr<Scene> scene = Scene::CreateDetachedScene("LightVolumes");
			auto place = [&](const glm::vec3& position) {
				Entity entity = scene->CreateEmptyEntity();
				auto& transform = entity.AddComponent<Transform3DComponent>();
				const glm::vec3 world = Origin + position;
				transform.Position = { world.x, world.y, world.z };
				return entity;
			};
			auto add = [&](const glm::vec3& position, const glm::vec3& scale, uint64_t used) {
				Entity entity = place(position);
				entity.GetComponent<Transform3DComponent>().Scale = { scale.x, scale.y, scale.z };
				auto& renderer = entity.AddComponent<MeshRendererComponent>();
				renderer.Mesh = PrimitiveMeshType::Cube;
				renderer.Material = used;
			};
			// No sun: only sky and glow.
			auto& sun = place({ 0, 20, 0 }).AddComponent<DirectionalLightComponent>();
			sun.Intensity = 0.0f;
			sun.Ambient = Color(0, 0, 0, 1);
			add({ 0, -0.5f, 0 }, { 40, 1, 24 }, material);
			// Vault: roof and three walls around x = -10, open towards +z.
			add({ -10, 4.2f, 0 }, { 8, 0.4f, 8 }, material);
			add({ -13.8f, 2, 0 }, { 0.4f, 4, 8 }, material);
			add({ -6.2f, 2, 0 }, { 0.4f, 4, 8 }, material);
			add({ -10, 2, -3.8f }, { 8, 4, 0.4f }, material);
			// Cell around x = 8, closed; the glowing block stands right behind its thin wall.
			add({ 8, 4.1f, 0 }, { 6, 0.2f, 6 }, material);
			add({ 5.05f, 2, 0 }, { 0.1f, 4, 6 }, material);
			add({ 10.95f, 2, 0 }, { 0.1f, 4, 6 }, material);
			add({ 8, 2, -2.95f }, { 6, 4, 0.1f }, material);
			add({ 8, 2, 2.95f }, { 6, 4, 0.1f }, material);
			add({ 13.5f, 2, 0 }, { 1, 4, 6 }, Glow);
			if (volumeAt < 1000.0f) {
				auto& volume = place({ volumeAt, 3, 0 }).AddComponent<LightProbeVolumeComponent>();
				volume.BoxSize = { 34, 6.5f, 16 };
				volume.ProbeSpacing = 1.5f;
			}
			return scene;
		}
		// Looks down at the floor from inside; the glowing block is never in view.
		glm::ivec3 Render(Scene& scene, float x, float z, std::vector<uint8_t>& pixels) {
			Camera3DView view;
			view.Position = Origin + glm::vec3(x, 2.5f, z);
			view.View = glm::lookAtRH(view.Position, Origin + glm::vec3(x, 0.0f, z), glm::vec3(0, 0, -1));
			view.Projection = glm::perspectiveRH_ZO(glm::radians(20.0f), 1.0f, 0.1f, 100.0f);
			view.Environment.Background = CameraBackground::Skybox;
			view.Environment.SkyTop = view.Environment.SkyHorizon = view.Environment.SkyGround = Color(0.7f, 0.7f, 0.7f, 1);
			view.Environment.SkyAmbient = 1.0f;
			RenderApi::BindFramebuffer(*Target);
			RenderApi::SetViewport(0, 0, k_Size, k_Size);
			RenderApi::SetClearColor(Color(0, 0, 0, 1));
			RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
			Renderer->ResetViewFrame(true);
			Renderer->RenderScene(scene, view);
			if (!Target->ReadPixelsRGBA8(pixels)) return glm::ivec3(-1);
			RenderApi::BindDefaultFramebuffer();
			const uint8_t* t = &pixels[(static_cast<size_t>(k_Size / 2) * k_Size + k_Size / 2) * 4];
			return { t[0], t[1], t[2] };
		}

		void Finish() {
			Standard.reset(); Custom.reset(); Plain.reset(); Far.reset();
			if (Renderer) Renderer->Shutdown();
			Renderer.reset();
			Target.reset();
			Application::Quit();
		}

		void Update() override {
			std::vector<uint8_t> a, b;
			if (Frame++ == 0) {
				AdapterValid = GpuTestEvidence::Adapter("light-probe-volumes");
				Renderer = std::make_unique<Renderer3D>();
				Target = std::make_unique<Framebuffer>(k_Size, k_Size);
				if (!AdapterValid || !Renderer->Initialize() || !Target->IsValid()) return Finish();
				GraphicsSettings settings;
				settings.ToneMapping = ToneMappingMode::None;
				Renderer->SetGraphicsSettings(settings);
				Standard = Build(White, 0.0f);
				Custom = Build(WhiteCustom, 0.0f);
				Plain = Build(White, 1000.0f);
				Far = Build(White, 500.0f);
				for (auto& scene : { Standard, Custom }) {
					for (EntityHandle entity : scene->GetRegistry().view<LightProbeVolumeComponent>()) {
						auto& volume = scene->GetRegistry().get<LightProbeVolumeComponent>(entity);
						volume.ProbesPerFrame = 32;
						volume.RefreshInterval = 0.001f;
					}
				}
			}
			// First every probe once, then the other bounces a batch per frame and scene.
			std::vector<uint8_t> unused;
			Render(*Standard, 0, 0, unused);
			if (Frame == 320) {
				Open = Render(*Standard, 0, 6, a);
				Vault = Render(*Standard, -10, -2, a);
				Cell = Render(*Standard, 9.5f, 0, a);
				Beside = Render(*Standard, 12.2f, 0, a);
				VaultWithout = Render(*Plain, -10, -2, a);
				OpenWithout = Render(*Plain, 0, 6, b);
				Render(*Far, -10, -2, b);
				Render(*Plain, -10, -2, a);
				OutsideDifference = MaxDifference(a, b);
				Standard = Custom;
			}
			if (Frame < 640) return;
			BesideCustom = Render(*Custom, 12.2f, 0, a);
			VaultCustom = Render(*Custom, -10, -2, a);
			Completed = true;
			Finish();
		}
	};
}

TEST_CASE("GPU light probe volume darkens a vault, keeps bounced light out of view and stops at a thin wall"
	* doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	ReflectionTempDirectory files("FunkeLightVolumes_");
	LightVolumeApplication application;
	application.White = RegisterMaterial(files, "white", R"({"baseColor":{"r":0.8,"g":0.8,"b":0.8,"a":1},"metallic":0,"roughness":1})");
	application.WhiteCustom = RegisterMaterial(files, "whitecustom", "", R"WGSL(// @target Mesh3D
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out = defaultSurface(in);
 out.baseColor = vec3<f32>(0.8);
 out.metallic = 0.0;
 out.roughness = 1.0;
 return out;
}
)WGSL");
	application.Glow = RegisterMaterial(files, "glow", "", R"WGSL(// @target Mesh3D
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out = defaultSurface(in);
 out.baseColor = vec3<f32>(0.0);
 out.emissive = vec3<f32>(4.0, 0.0, 0.0);
 out.unlit = true;
 return out;
}
)WGSL");
	char name[] = "Funke-LightVolumes-Test";
	CHECK(RunReflectionApplication(application, name) == 0);
	CHECK(application.AdapterValid);
	REQUIRE(application.Completed);
	auto text = [](const glm::ivec3& c) { return std::to_string(c.x) + "," + std::to_string(c.y) + "," + std::to_string(c.z); };
	CAPTURE(text(application.Open));
	CAPTURE(text(application.OpenWithout));
	CAPTURE(text(application.Vault));
	CAPTURE(text(application.VaultWithout));
	CAPTURE(text(application.Cell));
	CAPTURE(text(application.Beside));
	CAPTURE(text(application.BesideCustom));
	CAPTURE(text(application.VaultCustom));
	// Without a volume the sky shines through the roof.
	CHECK(std::abs(application.VaultWithout.y - application.OpenWithout.y) <= 1);
	CHECK(application.Vault.y < application.Open.y * 3 / 4);
	CHECK(application.Vault.y > 10);
	CHECK(std::abs(application.Open.y - application.OpenWithout.y) < 25);
	// The glowing block stands outside the image.
	CHECK(application.Beside.x > application.Beside.y + 40);
	CHECK(application.Cell.x < 25);
	CHECK(application.Cell.y < 25);
	CHECK(application.OutsideDifference == 0);
	CHECK(std::abs(application.BesideCustom.x - application.Beside.x) <= 3);
	CHECK(std::abs(application.VaultCustom.y - application.Vault.y) <= 3);
}
