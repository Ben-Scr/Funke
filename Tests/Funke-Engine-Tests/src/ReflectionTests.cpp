#include <doctest/doctest.h>
#include "GpuTestEvidence.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/PlanarReflectionComponent.hpp"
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
#include <chrono>
#include <filesystem>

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
