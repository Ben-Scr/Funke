#include <doctest/doctest.h>
#include "GpuTestEvidence.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Core/Application.hpp"
#include "Core/UUID.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Graphics/ComputeShader.hpp"
#include "Graphics/CustomShader.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <string>

using namespace Funke;

namespace {
	// Writes value = scale * (2x - 3) into a 4x1 texture: -3, -1, 1, 3 at scale 1.
	constexpr const char* k_OffsetCompute = R"WGSL(// @name Offsets
// @target Compute
// @property float scale = 1
// @property storageTexture offsets r32float
// @property buffer lift vec4<f32>

@compute @workgroup_size(8, 1, 1)
fn writeOffsets(@builtin(global_invocation_id) id: vec3<u32>) {
	let size = textureDimensions(offsets);
	if (id.x >= size.x) { return; }
	textureStore(offsets, vec2<i32>(i32(id.x), 0), vec4<f32>(params.scale * (f32(id.x) * 2.0 - 3.0), 0.0, 0.0, 1.0));
}

@compute @workgroup_size(1)
fn writeLift(@builtin(global_invocation_id) id: vec3<u32>) {
	lift[0] = vec4<f32>(params.scale * 2.0, 0.0, 0.0, 0.0);
}
)WGSL";

	// Moves the mesh along x by the texel in column `column` (nearest sampling of r32float).
	constexpr const char* k_DisplacedMesh = R"WGSL(// @target Mesh3D
// @property float column = 0
// @property storageTexture offsets r32float
// @displacement 8
fn vertex(v: VertexData) -> VertexData {
	var o = v;
	o.positionOffset.x = textureSampleLevel(offsets, offsetsSampler, vec2<f32>((material.column + 0.5) / 4.0, 0.5), 0.0).r;
	return o;
}
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	out.baseColor = vec3<f32>(1.0);
	out.unlit = true;
	return out;
}
)WGSL";

	// Moves the mesh up by lift[0].x.
	constexpr const char* k_LiftedMesh = R"WGSL(// @target Mesh3D
// @property buffer lift vec4<f32>
// @displacement 8
fn vertex(v: VertexData) -> VertexData {
	var o = v;
	o.positionOffset.y = lift[0].x;
	return o;
}
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	out.baseColor = vec3<f32>(1.0);
	out.unlit = true;
	return out;
}
)WGSL";

	// k_LiftedMesh with all eight storage buffers a shader may declare, every one read in the lit fragment stage.
	std::string CrowdedLiftedMesh() {
		std::string source = k_LiftedMesh, properties, sum = "lift[0].y";
		for (int i = 1; i < 8; ++i) {
			properties += "// @property buffer extra" + std::to_string(i) + " vec4<f32>\n";
			sum += " + extra" + std::to_string(i) + "[0].x";
		}
		source.insert(source.find("// @displacement"), properties);
		const std::string white = "vec3<f32>(1.0)";
		source.replace(source.find(white), white.size(), "vec3<f32>(1.0 + " + sum + ")");
		return source;
	}

	bool HasError(const ShaderParseResult& result, int line) {
		return std::any_of(result.Diagnostics.begin(), result.Diagnostics.end(),
			[line](const ShaderDiagnostic& d) { return d.IsError && d.Line == line; });
	}

	struct TempFiles {
		std::filesystem::path Root;
		explicit TempFiles(const char* prefix) {
			const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
			Root = std::filesystem::temp_directory_path() / (std::string(prefix) + std::to_string(suffix));
			std::filesystem::create_directories(Root);
		}
		~TempFiles() {
			std::error_code ec;
			std::filesystem::remove_all(Root, ec);
		}
		std::string Write(const std::string& name, const std::string& text) const {
			const std::string path = Path::ToUtf8(Root / name);
			REQUIRE(File::WriteAllText(path, text));
			return path;
		}
	};
}

TEST_CASE("Compute shaders parse kernels, storage declarations and compose group 0 bindings") {
	const ShaderParseResult parsed = ParseCustomShader(k_OffsetCompute);
	REQUIRE_FALSE(parsed.HasErrors());
	const ShaderDescription& description = parsed.Description;
	CHECK(description.Target == ShaderTarget::Compute);
	REQUIRE(description.Kernels.size() == 2);
	CHECK(description.Kernels[0].Name == "writeOffsets");
	CHECK(description.Kernels[0].WorkgroupSize[0] == 8);
	CHECK(description.Kernels[0].WorkgroupSize[1] == 1);
	CHECK(description.Kernels[1].Name == "writeLift");
	CHECK(description.FindKernel("")->Name == "writeOffsets");
	CHECK(description.FindKernel("missing") == nullptr);
	CHECK(description.StorageTextureCount == 1);
	CHECK(description.StorageBufferCount == 1);

	const ShaderProperty* offsets = description.FindProperty("offsets");
	REQUIRE(offsets);
	CHECK(offsets->Type == ShaderPropertyType::StorageTexture);
	CHECK(offsets->StorageFormat == StorageTextureFormat::R32Float);
	CHECK(offsets->Access == StorageAccess::Write);
	const ShaderProperty* lift = description.FindProperty("lift");
	REQUIRE(lift);
	CHECK(lift->Access == StorageAccess::ReadWrite);
	CHECK(lift->ElementType == "vec4<f32>");
	CHECK(lift->ElementSize == 16);
	CHECK(description.GetLayoutKey() != description.TextureCount);

	const ComposedShader composed = ComposeCustomShader(description, k_OffsetCompute);
	CHECK(composed.Wgsl.find("@group(0) @binding(1) var<uniform> params: ComputeParams;") != std::string::npos);
	CHECK(composed.Wgsl.find("var offsets: texture_storage_2d<r32float, write>;") != std::string::npos);
	CHECK(composed.Wgsl.find("var<storage, read_write> lift: array<vec4<f32>>;") != std::string::npos);
	CHECK(composed.Wgsl.find("@group(1)") == std::string::npos);
	// Line 1 of the user file maps back from the composed module.
	CHECK(composed.ToUserLine(composed.UserLineOffset + 1) == 1);
}

TEST_CASE("Mesh3D storage properties are sampled read-only and change the layout key only when declared") {
	const ShaderParseResult parsed = ParseCustomShader(k_DisplacedMesh);
	REQUIRE_FALSE(parsed.HasErrors());
	const ShaderProperty* offsets = parsed.Description.FindProperty("offsets");
	REQUIRE(offsets);
	CHECK(offsets->Access == StorageAccess::Read);
	const ComposedShader composed = ComposeCustomShader(parsed.Description, k_DisplacedMesh);
	CHECK(composed.Wgsl.find("@group(1) @binding(32) var offsets: texture_2d<f32>;") != std::string::npos);
	CHECK(composed.Wgsl.find("@group(1) @binding(33) var offsetsSampler: sampler;") != std::string::npos);

	const ShaderParseResult buffer = ParseCustomShader(k_LiftedMesh);
	REQUIRE_FALSE(buffer.HasErrors());
	CHECK(ComposeCustomShader(buffer.Description, k_LiftedMesh).Wgsl.find("var<storage, read> lift: array<vec4<f32>>;") != std::string::npos);
	CHECK(buffer.Description.GetLayoutKey() != parsed.Description.GetLayoutKey());

	// Shaders without storage keep their existing layout key (the texture count).
	const ShaderParseResult plain = ParseCustomShader("// @property texture a\n// @property texture b\nfn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n");
	REQUIRE_FALSE(plain.HasErrors());
	CHECK(plain.Description.GetLayoutKey() == 2);
}

TEST_CASE("Compute and storage declarations report wrong bindings, formats and limits on their line") {
	CHECK(HasError(ParseCustomShader("// @target Compute\n// @property storageTexture t rgba8unorm\n@compute @workgroup_size(1) fn main() {}\n"), 2));
	CHECK(HasError(ParseCustomShader("// @target Compute\n// @property storageTexture t rgba16float read_write\n@compute @workgroup_size(1) fn main() {}\n"), 2));
	// r32float may be read and written in one pass.
	CHECK_FALSE(ParseCustomShader("// @target Compute\n// @property storageTexture t r32float read_write\n@compute @workgroup_size(1) fn main() {}\n").HasErrors());
	CHECK(HasError(ParseCustomShader("// @target Compute\n// @property buffer b vec4<f32> write\n@compute @workgroup_size(1) fn main() {}\n"), 2));
	CHECK(HasError(ParseCustomShader("// @target Compute\n// @property buffer b\n@compute @workgroup_size(1) fn main() {}\n"), 2));
	CHECK(HasError(ParseCustomShader("// @target Sprite2D\n// @property storageTexture t rgba16float\nfn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n"), 2));
	CHECK(HasError(ParseCustomShader("// @target Mesh3D\n// @property storageTexture t rgba16float write\nfn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n"), 2));
	// Portable limits: 256 invocations, z <= 64.
	CHECK(HasError(ParseCustomShader("// @target Compute\n\n@compute @workgroup_size(32, 32) fn main() {}\n"), 3));
	CHECK(HasError(ParseCustomShader("// @target Compute\n\n@compute @workgroup_size(1, 1, 128) fn main() {}\n"), 3));
	CHECK(HasError(ParseCustomShader("// @target Compute\n\n@compute fn main() {}\n"), 3));
	CHECK(HasError(ParseCustomShader("// @target Compute\nconst N = 8u;\n@compute @workgroup_size(N) fn main() {}\n"), 3));
	CHECK(HasError(ParseCustomShader("// @target Compute\nfn helper() {}\n"), 0));
	CHECK(HasError(ParseCustomShader("// @target Compute\n@group(0) @binding(9) var<storage> x: array<f32>;\n@compute @workgroup_size(1) fn main() {}\n"), 2));
	CHECK(HasError(ParseCustomShader("// @target Compute\n// @property float params\n@compute @workgroup_size(1) fn main() {}\n"), 2));

	// Five storage textures exceed the portable four per stage.
	std::string many = "// @target Compute\n";
	for (int i = 0; i < 5; ++i) many += "// @property storageTexture t" + std::to_string(i) + " r32float\n";
	many += "@compute @workgroup_size(1) fn main() {}\n";
	CHECK(HasError(ParseCustomShader(many), 6));

	// Attribute order does not matter; u-suffixed literals are fine.
	const ShaderParseResult reordered = ParseCustomShader("// @target Compute\n@workgroup_size(64u) @compute\nfn simulate(@builtin(global_invocation_id) id: vec3<u32>) {}\n");
	REQUIRE_FALSE(reordered.HasErrors());
	REQUIRE(reordered.Description.Kernels.size() == 1);
	CHECK(reordered.Description.Kernels[0].Name == "simulate");
	CHECK(reordered.Description.Kernels[0].WorkgroupSize[0] == 64);
}

TEST_CASE("Runtime storage properties are never written to the material file") {
	Material material;
	material.Shader = 42;
	MaterialPropertyValue texture;
	texture.Type = ShaderPropertyType::StorageTexture;
	texture.Texture = 7;
	MaterialPropertyValue speed;
	speed.Type = ShaderPropertyType::Float;
	speed.Value.x = 2.0f;
	material.Properties["offsets"] = texture;
	material.Properties["speed"] = speed;
	const Json::Value json = MaterialToJson(material);
	const Json::Value* properties = json.FindMember("properties");
	REQUIRE(properties);
	CHECK(properties->FindMember("speed"));
	CHECK_FALSE(properties->FindMember("offsets"));
	CHECK(MaterialFromJson(json).Properties.count("offsets") == 0);
}

TEST_CASE("funke validate compiles Compute shaders and creates their pipelines") {
	TempFiles files("FunkeComputeValidate_");
	std::vector<ShaderDiagnostic> diagnostics;
	const bool valid = CustomShaderLibrary::ValidateFile(files.Write("valid.wgsl", k_OffsetCompute), diagnostics);
	const bool checked = std::none_of(diagnostics.begin(), diagnostics.end(),
		[](const ShaderDiagnostic& d) { return d.Message.find("no WebGPU adapter") != std::string::npos; });
	CHECK(valid);
	if (!checked) return;
	// Mesh3D shaders reading storage resources compile too (sampled texture, read-only buffer, no uniform member).
	diagnostics.clear();
	CHECK(CustomShaderLibrary::ValidateFile(files.Write("displaced.wgsl", k_DisplacedMesh), diagnostics));
	CHECK(CustomShaderLibrary::ValidateFile(files.Write("lifted.wgsl", k_LiftedMesh), diagnostics));
	CHECK(CustomShaderLibrary::ValidateFile(files.Write("crowded.wgsl", CrowdedLiftedMesh()), diagnostics));
	CHECK(std::none_of(diagnostics.begin(), diagnostics.end(), [](const ShaderDiagnostic& d) { return d.IsError; }));

	// Writing a read-only storage texture is a WGSL error on the user's line.
	diagnostics.clear();
	CHECK_FALSE(CustomShaderLibrary::ValidateFile(files.Write("readonly.wgsl", R"WGSL(// @target Compute
// @property storageTexture source rgba16float read
@compute @workgroup_size(8, 8)
fn main(@builtin(global_invocation_id) id: vec3<u32>) {
	textureStore(source, vec2<i32>(id.xy), vec4<f32>(1.0));
}
)WGSL"), diagnostics));
	CHECK(std::any_of(diagnostics.begin(), diagnostics.end(), [](const ShaderDiagnostic& d) { return d.IsError && d.Line == 5; }));

	// The element type of a buffer must be a WGSL type.
	diagnostics.clear();
	CHECK_FALSE(CustomShaderLibrary::ValidateFile(files.Write("badtype.wgsl", "// @target Compute\n// @property buffer b Particle\n@compute @workgroup_size(1) fn main() { b[0]; }\n"), diagnostics));
	CHECK_FALSE(diagnostics.empty());

	// Too much workgroup memory is a pipeline (not WGSL) error.
	diagnostics.clear();
	CHECK_FALSE(CustomShaderLibrary::ValidateFile(files.Write("shared.wgsl", R"WGSL(// @target Compute
var<workgroup> tile: array<vec4<f32>, 4096>;
@compute @workgroup_size(64)
fn main(@builtin(local_invocation_index) i: u32) {
	tile[i] = vec4<f32>(1.0);
}
)WGSL"), diagnostics));
	CHECK_FALSE(diagnostics.empty());
}

namespace {
	class ComputeDisplacementApplication final : public Application {
	public:
		struct Assets { uint64_t Compute = 0, ColumnA = 0, ColumnB = 0, Lifted = 0; };
		explicit ComputeDisplacementApplication(Assets assets) : m_Assets(assets) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke compute displacement", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		void Update() override {
			Application::Quit();
			AdapterValid = GpuTestEvidence::Adapter("compute-displacement");
			if (!AdapterValid) return;
			Renderer3D renderer;
			struct Cleanup {
				Renderer3D& Value;
				~Cleanup() { ComputeShaders::DestroyAllRuntime(); Value.Shutdown(); }
			} cleanup{ renderer };
			constexpr int k_Size = 256;
			Framebuffer target(k_Size, k_Size);
			if (!renderer.Initialize() || !target.IsValid()) return;

			const uint64_t offsets = ComputeShaders::CreateStorageTexture(4, 1, StorageTextureFormat::R32Float);
			const uint64_t lift = ComputeShaders::CreateStorageBuffer(4, 16);
			const uint64_t compute = ComputeShaders::CreateInstance(m_Assets.Compute);
			if (!offsets || !lift || !compute) return;
			// A buffer of the wrong stride is refused, naming the declaration.
			const uint64_t wrongStride = ComputeShaders::CreateStorageBuffer(4, 12);
			StrideRejected = !ComputeShaders::SetProperty(compute, "lift", ShaderPropertyType::StorageBuffer, nullptr, wrongStride);
			ComputeShaders::SetProperty(compute, "offsets", ShaderPropertyType::StorageTexture, nullptr, offsets);
			ComputeShaders::SetProperty(compute, "lift", ShaderPropertyType::StorageBuffer, nullptr, lift);
			MaterialPropertyValue texture;
			texture.Type = ShaderPropertyType::StorageTexture;
			texture.Texture = offsets;
			MaterialLibrary::SetProperty(m_Assets.ColumnA, "offsets", texture);
			MaterialLibrary::SetProperty(m_Assets.ColumnB, "offsets", texture);
			MaterialPropertyValue buffer;
			buffer.Type = ShaderPropertyType::StorageBuffer;
			buffer.Texture = lift;
			MaterialLibrary::SetProperty(m_Assets.Lifted, "lift", buffer);

			auto scene = Scene::CreateDetachedScene("ComputeDisplacement");
			auto cube = [&](uint64_t material) {
				Entity entity = scene->CreateEmptyEntity();
				entity.AddComponent<Transform3DComponent>();
				entity.AddComponent<MeshRendererComponent>().Material = material;
			};
			cube(m_Assets.ColumnA);
			cube(m_Assets.ColumnB);
			cube(m_Assets.Lifted);

			Camera3DView view;
			view.Position = { 0, 0, 12 };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0), glm::vec3(0, 1, 0));
			view.Projection = glm::perspectiveRH_ZO(glm::radians(50.0f), 1.0f, 0.1f, 100.0f);
			const glm::mat4 viewProjection = view.Projection * view.View;
			auto brightness = [&](const std::vector<uint8_t>& pixels, const glm::vec3& world) {
				const glm::vec4 clip = viewProjection * glm::vec4(world, 1.0f);
				const int x = std::clamp(static_cast<int>((clip.x / clip.w * 0.5f + 0.5f) * k_Size), 0, k_Size - 1);
				const int y = std::clamp(static_cast<int>((0.5f - clip.y / clip.w * 0.5f) * k_Size), 0, k_Size - 1);
				return pixels[(static_cast<size_t>(y) * k_Size + x) * 4] / 255.0f;
			};
			// Each frame: dispatch with this frame's scale, flush (the engine's spot before cameras), draw, read back.
			auto frame = [&](float scale, std::vector<uint8_t>& pixels) {
				const float values[4] = { scale, 0.0f, 0.0f, 0.0f };
				ComputeShaders::SetProperty(compute, "scale", ShaderPropertyType::Float, values, 0);
				if (!ComputeShaders::Dispatch(compute, "writeOffsets", 1, 1, 1) || !ComputeShaders::Dispatch(compute, "writeLift", 1, 1, 1)) return false;
				ComputeShaders::FlushPendingDispatches();
				if (ComputeShaders::GetLastFlushCount() != 2) return false;
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Size, k_Size);
				RenderApi::SetClearColor(Color(0, 0, 0, 1));
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.RenderScene(*scene, view);
				return target.ReadPixelsRGBA8(pixels) && pixels.size() == static_cast<size_t>(k_Size) * k_Size * 4;
			};
			std::vector<uint8_t> pixels;
			if (!frame(1.0f, pixels)) return;
			// Column 0 -> x = -3, column 3 -> x = +3, the buffer lifts the third cube to y = 2; nothing stays at the origin.
			FirstFrame = brightness(pixels, { -3, 0, 0.5f }) > 0.9f && brightness(pixels, { 3, 0, 0.5f }) > 0.9f
				&& brightness(pixels, { 0, 2, 0.5f }) > 0.9f && brightness(pixels, { 0, 0, 0.5f }) < 0.1f;
			if (!frame(0.5f, pixels)) return;
			// Same frame again with half the scale: the draws see this frame's dispatch, not the last one.
			SecondFrame = brightness(pixels, { -1.5f, 0, 0.5f }) > 0.9f && brightness(pixels, { 1.5f, 0, 0.5f }) > 0.9f
				&& brightness(pixels, { 0, 1, 0.5f }) > 0.9f && brightness(pixels, { -3, 0, 0.5f }) < 0.1f
				&& brightness(pixels, { 3, 0, 0.5f }) < 0.1f && brightness(pixels, { 0, 2.5f, 0.5f }) < 0.1f;
			// An unset storage texture is refused before anything reaches the GPU.
			const uint64_t empty = ComputeShaders::CreateInstance(m_Assets.Compute);
			UnsetRefused = !ComputeShaders::Dispatch(empty, "", 1, 1, 1) && ComputeShaders::GetPendingCount() == 0;
			RenderApi::BindDefaultFramebuffer();
			Completed = true;
		}

		bool AdapterValid = false;
		bool Completed = false;
		bool FirstFrame = false;
		bool SecondFrame = false;
		bool StrideRejected = false;
		bool UnsetRefused = false;
	private:
		Assets m_Assets;
	};
}

TEST_CASE("GPU compute shader output displaces a Mesh3D shader in the same frame" * doctest::skip(!GpuTestEvidence::Requested())) {
	REQUIRE(GpuTestEvidence::Environment("FUNKE_TEST_RENDER_GPU") == "1");
	TempFiles files("FunkeComputeDisplacement_");
	auto registerShader = [&](const char* name, const char* source) {
		const uint64_t id = Funke::UUID();
		AssetRegistry::RegisterBuiltInAsset(files.Write(name, source), id, AssetKind::Shader);
		return id;
	};
	auto registerMaterial = [&](const char* name, uint64_t shader, const std::string& properties) {
		const uint64_t id = Funke::UUID();
		AssetRegistry::RegisterBuiltInAsset(files.Write(name, "{\"shader\":\"" + std::to_string(shader) + "\"" + properties + "}"), id, AssetKind::Material);
		return id;
	};
	ComputeDisplacementApplication::Assets assets;
	assets.Compute = registerShader("offsets.wgsl", k_OffsetCompute);
	const uint64_t displaced = registerShader("displaced.wgsl", k_DisplacedMesh);
	assets.ColumnA = registerMaterial("a.material", displaced, ",\"properties\":{\"column\":0}");
	assets.ColumnB = registerMaterial("b.material", displaced, ",\"properties\":{\"column\":3}");
	assets.Lifted = registerMaterial("lift.material", registerShader("lifted.wgsl", CrowdedLiftedMesh().c_str()), "");

	struct RunCleanup {
		~RunCleanup() { Application::SetCommandLineArgs(0, nullptr); RunAutomation::Reset(); }
	} cleanup;
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	char executable[] = "Funke-Compute-Test", background[] = "--background";
	char* arguments[] = { executable, background };
	Application::SetCommandLineArgs(2, arguments);
	ComputeDisplacementApplication application(assets);
	CHECK(application.Run() == 0);
	CHECK(application.AdapterValid);
	CHECK(application.Completed);
	CHECK(application.StrideRejected);
	CHECK(application.FirstFrame);
	CHECK(application.SecondFrame);
	CHECK(application.UnsetRefused);
}
