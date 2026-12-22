#include <doctest/doctest.h>

#include "Components/Graphics/ImageComponent.hpp"
#include "Components/Graphics/MaterialInstanceValuesComponent.hpp"
#include "Graphics/CustomShader.hpp"
#include "Graphics/Material.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Scripting/ScriptGlue.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scene/SceneExecutionContext.hpp"

#if FUNKE_WITH_3D
#include "Assets/AssetRegistry.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Core/Application.hpp"
#include "Core/UUID.hpp"
#include "Core/Window.hpp"
#include "DevTools/RunAutomation.hpp"
#include "GpuTestEvidence.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Gui/GuiRenderer.hpp"
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>

using namespace Funke;

namespace {
	std::string Source(const char* target, const char* properties, const char* body = "") {
		return std::string("// @target ") + target + "\n" + properties + body + "fn surface(in: SurfaceInput) -> SurfaceOutput {\n\treturn defaultSurface(in);\n}\n";
	}
	bool ErrorOn(const ShaderParseResult& result, int line) {
		return std::any_of(result.Diagnostics.begin(), result.Diagnostics.end(), [&](const auto& d) { return d.IsError && d.Line == line; });
	}
}

TEST_CASE("Instance properties share four floats and belong to Mesh3D and UI shaders") {
	const auto parsed = ParseCustomShader(Source("UI", "// @property instance float fill = 0.5 range(0, 1)\n// @property color shared = #FFFFFFFF\n// @property instance vec3 tint = (1, 2, 3)\n"));
	REQUIRE_FALSE(parsed.HasErrors());
	const auto& description = parsed.Description;
	CHECK(description.InstanceFloats == 4);
	CHECK(description.FindProperty("fill")->PerInstance);
	CHECK(description.FindProperty("tint")->InstanceOffset == 1);
	CHECK_FALSE(description.FindProperty("shared")->PerInstance);
	CHECK(ErrorOn(ParseCustomShader(Source("Mesh3D", "// @property instance color a\n// @property instance float b\n")), 3));
	CHECK(ErrorOn(ParseCustomShader(Source("Mesh3D", "// @property instance texture a\n")), 2));
	for (const char* target : { "Sprite2D", "PostProcess", "Skybox" }) {
		CAPTURE(target);
		CHECK(ErrorOn(ParseCustomShader(Source(target, "// @property instance float a\n")), 2));
	}
}

TEST_CASE("Shaders without instance properties compose without instance code") {
	for (const char* target : { "Mesh3D", "UI", "Sprite2D" }) {
		CAPTURE(target);
		const std::string plain = Source(target, "// @property float fill = 1\n");
		const std::string wgsl = ComposeCustomShader(ParseCustomShader(plain).Description, plain).Wgsl;
		CHECK(wgsl.find("fnk_instance") == std::string::npos);
		CHECK(wgsl.find("InstanceProperties") == std::string::npos);
	}
	for (const char* target : { "Mesh3D", "UI" }) {
		CAPTURE(target);
		const std::string own = Source(target, "// @property instance float fill = 1\n", "fn vertex(v: VertexData) -> VertexData { return v; }\n");
		const ShaderDescription description = ParseCustomShader(own).Description;
		const std::string wgsl = ComposeCustomShader(description, own).Wgsl;
		CHECK(wgsl.find("instance.fill = v.x;") != std::string::npos);
		CHECK(wgsl.find("fnk_setInstance(in.fnk_instance);\n\tv = vertex(v);") != std::string::npos);
		// The material keeps its value under the same name.
		CHECK(wgsl.find("struct MaterialProperties {\n\tfill: f32,") != std::string::npos);
	}
}

TEST_CASE("Instance values fall back to the material, clamp to the range and never change it") {
	const auto description = ParseCustomShader(Source("UI", "// @property instance float fill = 0.5 range(0, 1)\n// @property instance vec2 offset = (3, 4)\n")).Description;
	Material material;
	CHECK(PackInstanceValues(material, description) == glm::vec4(0.5f, 3, 4, 0));
	MaterialPropertyValue fill;
	fill.Type = ShaderPropertyType::Float;
	fill.Value.x = 0.25f;
	material.Properties["fill"] = fill;
	const Material before = material;
	glm::vec4 packed = PackInstanceValues(material, description);
	CHECK(packed == glm::vec4(0.25f, 3, 4, 0));
	MaterialInstanceValuesComponent values;
	values.Set("fill", glm::vec4(7, 9, 9, 9));
	values.Set("unknown", glm::vec4(1));
	ApplyInstanceValues(description, values, packed);
	CHECK(packed == glm::vec4(1, 3, 4, 0));
	values.Reset("fill");
	values.Set("offset", glm::vec4(-1, -2, 5, 5));
	packed = PackInstanceValues(material, description);
	ApplyInstanceValues(description, values, packed);
	CHECK(packed == glm::vec4(0.25f, -1, -2, 0));
	CHECK(material == before);
}

TEST_CASE("Instance value bindings store per entity and reset") {
	NativeBindings bindings{};
	ScriptBindings::PopulateNativeBindings(bindings);
	auto scene = Scene::CreateDetachedScene("Instance values");
	SceneExecutionScope scope(*scene);
	const uint64_t a = scene->GetEntityPersistentID(scene->CreateEntity().GetHandle()), b = scene->GetEntityPersistentID(scene->CreateEntity().GetHandle());
	const uint64_t fill = HashShaderPropertyName("fill"), tint = HashShaderPropertyName("tint");
	// The same constant is checked on the C# side.
	CHECK(fill == 0xAAD01878F02A7608ull);
	const float value[4] = { 0.25f, 1, 2, 3 }, broken[4] = { NAN, 0, 0, 0 };
	float out[4] = {};
	CHECK(bindings.MaterialInstance_Get(a, fill, out) == 0);
	bindings.MaterialInstance_Set(a, fill, value);
	bindings.MaterialInstance_Set(a, tint, value);
	bindings.MaterialInstance_Set(a, fill, broken);
	REQUIRE(bindings.MaterialInstance_Get(a, fill, out) == 1);
	CHECK(out[0] == 0.25f);
	CHECK(out[3] == 3.0f);
	CHECK(bindings.MaterialInstance_Get(b, fill, out) == 0);
	bindings.MaterialInstance_Reset(a, fill);
	CHECK(bindings.MaterialInstance_Get(a, fill, out) == 0);
	CHECK(bindings.MaterialInstance_Get(a, tint, out) == 1);
	bindings.MaterialInstance_Reset(a, 0);
	CHECK(bindings.MaterialInstance_Get(a, tint, out) == 0);
	bindings.MaterialInstance_Set(0xDEAD, fill, value);
}

#if FUNKE_WITH_3D
namespace {
	struct TempDirectory {
		std::filesystem::path Root;
		explicit TempDirectory(const char* prefix)
			: Root(std::filesystem::temp_directory_path() / (std::string(prefix) + std::to_string(static_cast<uint64_t>(Funke::UUID())))) {
			std::filesystem::create_directories(Root);
		}
		~TempDirectory() { std::error_code error; std::filesystem::remove_all(Root, error); }
	};
	struct MaterialFile { uint64_t Id; std::string Path; };

	MaterialFile AddMaterial(const TempDirectory& files, const std::string& name, const char* wgsl, const std::string& properties = "{}") {
		const uint64_t shader = Funke::UUID(), material = Funke::UUID();
		const std::string shaderPath = Path::ToUtf8(files.Root / (name + ".wgsl")), materialPath = Path::ToUtf8(files.Root / (name + ".material"));
		REQUIRE(File::WriteAllText(shaderPath, wgsl));
		REQUIRE(File::WriteAllText(materialPath, "{\"shader\":\"" + std::to_string(shader) + "\",\"properties\":" + properties + "}"));
		AssetRegistry::RegisterBuiltInAsset(shaderPath, shader, AssetKind::Shader);
		AssetRegistry::RegisterBuiltInAsset(materialPath, material, AssetKind::Material);
		return { material, materialPath };
	}

	constexpr const char* k_BarShader = R"WGSL(// @target UI
// @property instance float fill = 1 range(0, 1)
// @property color bar = (0, 1, 0, 1)
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out: SurfaceOutput;
	out.color = select(vec4<f32>(1.0, 0.0, 0.0, 1.0), material.bar, in.quadUV.x < instance.fill);
	return out;
}
)WGSL";

	constexpr const char* k_MeshShader = R"WGSL(// @target Mesh3D
// @property instance vec3 glow = (0, 0, 1)
// @property instance float lift = 0
fn vertex(v: VertexData) -> VertexData {
	var o = v;
	o.worldPosition.y += instance.lift;
	return o;
}
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	out.baseColor = vec3<f32>(0.0);
	out.emissive = instance.glow;
	return out;
}
)WGSL";
	constexpr const char* k_PlainMeshShader = R"WGSL(// @target Mesh3D
// @property vec3 glow = (0, 0, 1)
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	out.baseColor = vec3<f32>(0.0);
	out.emissive = material.glow;
	return out;
}
)WGSL";

	class InstanceApplication final : public Application {
	public:
		TempDirectory Files{ "FunkeMaterialInstance_" };
		bool Measure = false, Ran = false;

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Instance values", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}
		void Update() override {
			Application::Quit();
			if (!GpuTestEvidence::Adapter("material-instances")) return;
			Ran = true;
			if (Measure) Meshes(true);
			else { Bars(); Meshes(false); }
			RenderApi::BindDefaultFramebuffer();
		}

	private:
		static std::array<int, 3> Pixel(const std::vector<uint8_t>& pixels, int width, int x, int y) {
			const size_t i = (size_t(y) * width + x) * 4;
			return { pixels[i], pixels[i + 1], pixels[i + 2] };
		}
		static void Begin(Framebuffer& target, int width, int height) {
			RenderApi::BindFramebuffer(target);
			RenderApi::SetViewport(0, 0, width, height);
			RenderApi::SetClearColor(Color(0, 0, 0, 1));
			RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
		}

		void Bars() {
			Framebuffer target(128, 64);
			Window::SetUIRegion(0, 0, 128, 64);
			GuiRenderer gui;
			gui.Initialize();
			struct Cleanup { GuiRenderer& Value; ~Cleanup() { Value.Shutdown(); Window::ClearUIRegion(); } } cleanup{ gui };
			const uint8_t white[] = { 255, 255, 255, 255 };
			const uint64_t texture = TextureManager::CreateRuntimeTexture(1, 1, white, Filter::Point);
			const auto bar = AddMaterial(Files, "bar", k_BarShader, R"({"fill":0.5})");
			auto scene = Scene::CreateDetachedScene("Bars");
			std::vector<Entity> bars;
			for (int i = 0; i < 3; ++i) {
				auto entity = scene->CreateEmptyEntity();
				auto& rect = entity.AddComponent<RectTransform2DComponent>();
				rect.SizeDelta = { 100, 12 };
				rect.AnchoredPosition = { 0, 20.0f - 20.0f * float(i) };
				auto& image = entity.AddComponent<ImageComponent>();
				image.TextureHandle = TextureManager::LoadTextureByUUID(texture);
				image.Material = bar.Id;
				bars.push_back(entity);
			}
			bars[0].AddComponent<MaterialInstanceValuesComponent>().Set("fill", glm::vec4(0.2f));
			bars[1].AddComponent<MaterialInstanceValuesComponent>().Set("fill", glm::vec4(0.8f));
			std::vector<uint8_t> pixels;
			auto widths = [&] {
				Begin(target, 128, 64);
				gui.RenderScene(*scene, false);
				target.ReadPixelsRGBA8(pixels);
				std::array<int, 3> green{};
				for (int row = 0; row < 3; ++row) for (int x = 14; x < 114; ++x) {
					const auto p = Pixel(pixels, 128, x, 12 + row * 20);
					CHECK((p[0] > 200) != (p[1] > 200));
					green[row] += p[1] > 200;
				}
				return green;
			};
			const Material shared = *MaterialLibrary::Get(bar.Id);
			const std::string file = File::ReadAllText(bar.Path);
			auto green = widths();
			CHECK(green == std::array<int, 3>{ 20, 80, 50 });
			bars[0].GetComponent<MaterialInstanceValuesComponent>().Set("fill", glm::vec4(0.6f));
			bars[1].GetComponent<MaterialInstanceValuesComponent>().Reset("fill");
			green = widths();
			CHECK(green == std::array<int, 3>{ 60, 50, 50 });
			CHECK(*MaterialLibrary::Get(bar.Id) == shared);
			CHECK(File::ReadAllText(bar.Path) == file);
			GpuTestEvidence::Compare("ui-instance-values", 128, 64, pixels, pixels);
			TextureManager::DestroyRuntimeTexture(texture);
		}

		void Meshes(bool measure) {
			const int size = measure ? 256 : 128, side = measure ? 100 : 4;
			Framebuffer target(size, size);
			Renderer3D renderer;
			REQUIRE(renderer.Initialize());
			struct Cleanup { Renderer3D& Value; ~Cleanup() { RenderApi::BindDefaultFramebuffer(); Value.Shutdown(); } } cleanup{ renderer };
			renderer.SetPostProcessingEnabled(false);
			const auto instanced = AddMaterial(Files, "instanced", k_MeshShader);
			std::vector<uint64_t> own;
			if (measure) for (int i = 0; i < 256; ++i) own.push_back(AddMaterial(Files, "own" + std::to_string(i), k_PlainMeshShader).Id);
			const auto plain = AddMaterial(Files, "plain", k_PlainMeshShader);
			auto scene = Scene::CreateDetachedScene("Meshes");
			std::vector<Entity> cubes;
			for (int i = 0; i < side * side; ++i) {
				auto entity = scene->CreateEmptyEntity();
				entity.AddComponent<Transform3DComponent>().Position = { (float(i % side) - (side - 1) * 0.5f) * 8 / side, (float(i / side) - (side - 1) * 0.5f) * 8 / side, 0 };
				entity.GetComponent<Transform3DComponent>().Scale = glm::vec3(4.0f / side);
				entity.AddComponent<MeshRendererComponent>().Material = instanced.Id;
				cubes.push_back(entity);
			}
			Camera3DComponent camera;
			camera.Projection = CameraProjection::Orthographic;
			camera.OrthographicSize = 4;
			glm::mat4 world(1.0f);
			world[3] = glm::vec4(0, 0, 10, 1);
			const auto view = Renderer3D::MakeView(world, camera, 1);
			std::vector<uint8_t> pixels;
			// The renderer's counter runs through the frame; this is one RenderScene.
			uint32_t draws = 0;
			auto draw = [&] {
				Begin(target, size, size);
				const uint32_t before = renderer.GetDrawCallsCount();
				renderer.RenderScene(*scene, view);
				draws = renderer.GetDrawCallsCount() - before;
			};
			if (!measure) {
				draw();
				const uint32_t before = draws;
				cubes[0].AddComponent<MaterialInstanceValuesComponent>().Set("glow", glm::vec4(1, 0, 0, 0));
				cubes[5].AddComponent<MaterialInstanceValuesComponent>().Set("glow", glm::vec4(0, 1, 0, 0));
				cubes[15].AddComponent<MaterialInstanceValuesComponent>().Set("lift", glm::vec4(-0.5f));
				draw();
				CHECK(draws == before);
				target.ReadPixelsRGBA8(pixels);
				auto at = [&](float x, float y) { return Pixel(pixels, size, int((x + 4) / 8 * size), int((4 - y) / 8 * size)); };
				const auto red = at(-3, -3), green = at(-1, -1), blue = at(1, -3), lifted = at(3, 2.1f), gap = at(3, 3.4f);
				CHECK(red[0] > 100); CHECK(red[2] < 40);
				CHECK(green[1] > 100); CHECK(green[2] < 40);
				CHECK(blue[2] > 100); CHECK(blue[0] < 40);
				CHECK(lifted[2] > 100);
				CHECK(gap[2] < 40);
				return;
			}
			auto time = [&](auto&& prepare) {
				prepare();
				draw();
				target.ReadPixelsRGBA8(pixels);
				double best = 1e9;
				for (int i = 0; i < 25; ++i) {
					const auto start = std::chrono::steady_clock::now();
					draw();
					best = std::min(best, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
					RenderApi::BindDefaultFramebuffer();
				}
				return best;
			};
			double shared = 1e9, values = 1e9, many = 1e9;
			uint32_t sharedDraws = 0, valueDraws = 0, manyDraws = 0;
			for (int round = 0; round < 3; ++round) {
				shared = std::min(shared, time([&] { for (auto& cube : cubes) { cube.GetComponent<MeshRendererComponent>().Material = plain.Id; } }));
				sharedDraws = draws;
				values = std::min(values, time([&] {
					for (size_t i = 0; i < cubes.size(); ++i) {
						cubes[i].GetComponent<MeshRendererComponent>().Material = instanced.Id;
						if (!cubes[i].HasComponent<MaterialInstanceValuesComponent>()) cubes[i].AddComponent<MaterialInstanceValuesComponent>();
						cubes[i].GetComponent<MaterialInstanceValuesComponent>().Set("glow", glm::vec4(float(i % 7) / 7, float(i % 5) / 5, 0, 0));
					}
				}));
				valueDraws = draws;
				many = std::min(many, time([&] { for (size_t i = 0; i < cubes.size(); ++i) cubes[i].GetComponent<MeshRendererComponent>().Material = own[i % own.size()]; }));
				manyDraws = draws;
			}
			MESSAGE("10000 cubes, CPU per RenderScene: one shared material ", shared, " ms / ", sharedDraws, " draws, instance values ", values, " ms / ", valueDraws,
				" draws, 256 materials ", many, " ms / ", manyDraws, " draws");
			CHECK(valueDraws == sharedDraws);
		}
	};

	int RunInstances(InstanceApplication& application) {
		struct Cleanup { ~Cleanup() { Application::SetCommandLineArgs(0, nullptr); RunAutomation::Reset(); } } cleanup;
		RunAutomation::Options options;
		options.Background = true;
		RunAutomation::Configure(options);
		char name[] = "Funke-Material-Instance-Test", background[] = "--background";
		char* arguments[] = { name, background };
		Application::SetCommandLineArgs(2, arguments);
		return application.Run();
	}
}

TEST_CASE("GPU instance values: images and meshes sharing one material look different" * doctest::skip(!GpuTestEvidence::Requested())) {
	InstanceApplication application;
	CHECK(RunInstances(application) == 0);
	CHECK(application.Ran);
}

TEST_CASE("GPU instance values: cost for many meshes" * doctest::skip(!GpuTestEvidence::Requested())) {
	InstanceApplication application;
	application.Measure = true;
	CHECK(RunInstances(application) == 0);
	CHECK(application.Ran);
}
#endif
