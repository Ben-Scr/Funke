#include <doctest/doctest.h>

#include "Components/Graphics/ImageComponent.hpp"
#include "Components/Graphics/PostProcessing2DComponent.hpp"
#include "Graphics/CustomShader.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/Shaders/MeshFeatures.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/SceneSerializer.hpp"

#if FUNKE_WITH_2D
#include "Components/Graphics/SpriteRendererComponent.hpp"
#endif

#include <cstring>
#include <string>

using namespace Funke;

namespace {
	constexpr const char* k_WaterShader = R"WGSL(// @name Animated Water
// @target Mesh3D
// @blend Alpha
// @cull None
// @property float speed = 1.5 range(0, 4)
// @property color shallow = (0.2, 0.7, 0.9)
// @property color deep = #0A2A5AFF
// @property vec2 scale = (4, 2)
// @property vec3 tint = 1
// @property texture noise = black

fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	out.baseColor = mix(material.deep.rgb, material.shallow.rgb, 0.5 + 0.5 * sin(globals.time * material.speed));
	return out;
}
)WGSL";

	bool HasError(const ShaderParseResult& result, int line) {
		for (const ShaderDiagnostic& d : result.Diagnostics) {
			if (d.IsError && d.Line == line) return true;
		}
		return false;
	}
}

TEST_CASE("Mesh lighting paths use a single override, because Safari 26 rejects defaults that read another one") {
	const std::string wgsl = FUNKE_MESH_FEATURES_WGSL;
	const size_t first = wgsl.find("override ");
	REQUIRE(first != std::string::npos);
	CHECK(wgsl.find("override ", first + 1) == std::string::npos);
	CHECK(wgsl.find("const FNK_HAS_FOG: u32 = " + std::to_string(uint32_t(MeshFeature_Fog)) + "u;") != std::string::npos);
	CHECK(wgsl.find("const FNK_HAS_SUN_SHADOW: u32 = " + std::to_string(uint32_t(MeshFeature_SunShadow)) + "u;") != std::string::npos);
}

TEST_CASE("Mesh3D shaders that discard get shadow and ambient occlusion entry points that run fn surface") {
	const char* body = "fn surface(in: SurfaceInput) -> SurfaceOutput {\n if (in.uv.x > 0.5) { discard; }\n return defaultSurface(in);\n}\n";
	const std::string source = std::string("// @target Mesh3D\n") + body;
	const ShaderParseResult cutout = ParseCustomShader(source);
	REQUIRE_FALSE(cutout.HasErrors());
	CHECK(cutout.Description.CutsOut);
	CHECK(cutout.Description.HasOwnShadowPass());
	const std::string wgsl = ComposeCustomShader(cutout.Description, source).Wgsl;
	CHECK(wgsl.find("fn fs_shadow_cutout(") != std::string::npos);
	CHECK(wgsl.find("fn fs_ao_cutout(") != std::string::npos);

	// The word in a comment or inside another name cuts nothing.
	const ShaderParseResult solid = ParseCustomShader("// @target Mesh3D\n// discard nothing\nfn surface(in: SurfaceInput) -> SurfaceOutput {\n"
		" let discarded = 1.0;\n var o = defaultSurface(in);\n o.alpha = discarded;\n return o;\n}\n");
	REQUIRE_FALSE(solid.HasErrors());
	CHECK_FALSE(solid.Description.CutsOut);
	CHECK_FALSE(solid.Description.HasOwnShadowPass());
	CHECK_FALSE(ParseCustomShader(std::string("// @target Sprite2D\n") + body).Description.CutsOut);
	CHECK_FALSE(ParseCustomShader(std::string("// @target Mesh3D\n// @reflection\n") + body).Description.CutsOut);
}

TEST_CASE("Custom shader header and @property declarations are parsed with defaults, ranges and layout") {
	const ShaderParseResult result = ParseCustomShader(k_WaterShader);
	REQUIRE_FALSE(result.HasErrors());
	const ShaderDescription& d = result.Description;
	CHECK(d.Name == "Animated Water");
	CHECK(d.Target == ShaderTarget::Mesh3D);
	CHECK(d.Blend == ShaderBlend::Alpha);
	CHECK(d.Cull == ShaderCull::None);
	CHECK_FALSE(d.DepthWrite);
	CHECK_FALSE(d.HasVertexFunction);
	REQUIRE(d.Properties.size() == 6);

	const ShaderProperty* speed = d.FindProperty("speed");
	REQUIRE(speed);
	CHECK(speed->Type == ShaderPropertyType::Float);
	CHECK(speed->Default.x == doctest::Approx(1.5f));
	CHECK(speed->HasRange);
	CHECK(speed->Max == doctest::Approx(4.0f));
	CHECK(speed->Line == 5);

	const ShaderProperty* shallow = d.FindProperty("shallow");
	REQUIRE(shallow);
	CHECK(shallow->Default.a == doctest::Approx(1.0f));
	const ShaderProperty* deep = d.FindProperty("deep");
	REQUIRE(deep);
	CHECK(deep->Default.r == doctest::Approx(10.0f / 255.0f));
	CHECK(d.FindProperty("tint")->Default.z == doctest::Approx(1.0f));
	CHECK(d.FindProperty("noise")->DefaultTexture == ShaderDefaultTexture::Black);
	CHECK(d.FindProperty("noise")->TextureSlot == 0);
	CHECK(d.TextureCount == 1);

	// WGSL uniform layout: f32 @0, vec4 @16, vec4 @32, vec2 @48, vec3 @64 → 76 bytes padded to 80.
	CHECK(speed->Offset == 0);
	CHECK(shallow->Offset == 16);
	CHECK(deep->Offset == 32);
	CHECK(d.FindProperty("scale")->Offset == 48);
	CHECK(d.FindProperty("tint")->Offset == 64);
	CHECK(d.UniformSize == 80);
}

TEST_CASE("Custom shader defaults follow the target when the header leaves them out") {
	const ShaderParseResult sprite = ParseCustomShader("// @target Sprite2D\nfn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n");
	REQUIRE_FALSE(sprite.HasErrors());
	CHECK(sprite.Description.Blend == ShaderBlend::Alpha);
	CHECK(sprite.Description.Cull == ShaderCull::None);
	CHECK(sprite.Description.UniformSize == 16);

	const ShaderParseResult mesh = ParseCustomShader("fn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n"
		"fn vertex(v: VertexData) -> VertexData { return v; }\n");
	REQUIRE_FALSE(mesh.HasErrors());
	CHECK(mesh.Description.Target == ShaderTarget::Mesh3D);
	CHECK(mesh.Description.Blend == ShaderBlend::Opaque);
	CHECK(mesh.Description.DepthWrite);
	CHECK(mesh.Description.HasVertexFunction);
}

TEST_CASE("Mesh3D shaders get the environment lighting helpers and bindings") {
	const char* body = "fn surface(in: SurfaceInput) -> SurfaceOutput { var out = defaultSurface(in);"
		" out.emissive = sampleEnvironment(in.worldNormal, 0.5) + environmentIrradiance(in.worldNormal); return out; }\n";
	const ShaderParseResult mesh = ParseCustomShader(body);
	REQUIRE_FALSE(mesh.HasErrors());
	const std::string wgsl = ComposeCustomShader(mesh.Description, body).Wgsl;
	CHECK(wgsl.find("fn sampleEnvironment(direction: vec3<f32>, roughness: f32) -> vec3<f32>") != std::string::npos);
	CHECK(wgsl.find("fn environmentIrradiance(normal: vec3<f32>) -> vec3<f32>") != std::string::npos);
	CHECK(wgsl.find("@group(0) @binding(7) var fnk_environmentSpecularMap: texture_cube<f32>;") != std::string::npos);
	CHECK(wgsl.find("@group(0) @binding(10) var<uniform> fnk_environment") != std::string::npos);
	CHECK(HasError(ParseCustomShader("// @property float sampleEnvironment = 1\n" + std::string(body)), 1));

	const char* sky = "// @target Skybox\nfn surface(in: SurfaceInput) -> SurfaceOutput { var out: SurfaceOutput; out.color = vec3<f32>(1.0); return out; }\n";
	const ShaderParseResult skybox = ParseCustomShader(sky);
	REQUIRE_FALSE(skybox.HasErrors());
	CHECK(ComposeCustomShader(skybox.Description, sky).Wgsl.find("fn sampleEnvironment") == std::string::npos);
}

TEST_CASE("@sceneInputs needs a blended Mesh3D shader, leaves depth writes to @depthWrite and adds the scene helpers") {
	const char* body = "fn surface(in: SurfaceInput) -> SurfaceOutput { var out = defaultSurface(in); out.emissive = sampleSceneColor(in.screenUV); return out; }\n";
	const ShaderParseResult water = ParseCustomShader(std::string("// @blend Alpha\n// @depthWrite true\n// @sceneInputs\n") + body);
	REQUIRE_FALSE(water.HasErrors());
	CHECK(water.Description.ReadsScene);
	CHECK(water.Description.DepthWrite);
	CHECK_FALSE(ParseCustomShader(std::string("// @blend Alpha\n// @sceneInputs\n") + body).Description.DepthWrite);
	const ComposedShader composed = ComposeCustomShader(water.Description, body);
	CHECK(composed.Wgsl.find("fn sampleSceneColor") != std::string::npos);
	CHECK(composed.Wgsl.find("fn sampleSceneDepth") != std::string::npos);
	CHECK(composed.Wgsl.find("fn sceneWorldPosition") != std::string::npos);
	CHECK(composed.Wgsl.find("@group(2)") != std::string::npos);

	const ShaderParseResult opaque = ParseCustomShader(std::string("// @sceneInputs\n") + body);
	CHECK(HasError(opaque, 1));
	CHECK_FALSE(opaque.Description.ReadsScene);
	const ShaderParseResult sprite = ParseCustomShader(std::string("// @target Sprite2D\n// @sceneInputs\n") + body);
	CHECK(HasError(sprite, 2));

	const ShaderParseResult plain = ParseCustomShader(std::string("// @blend Alpha\n") + body);
	CHECK_FALSE(plain.Description.ReadsScene);
	CHECK(ComposeCustomShader(plain.Description, body).Wgsl.find("@group(2)") == std::string::npos);
}

TEST_CASE("Custom shader errors carry the line of the offending directive") {
	const ShaderParseResult result = ParseCustomShader(
		"// @target Hologram\n"
		"// @property float\n"
		"// @property int count = 3\n"
		"// @property float speed = fast\n"
		"// @property float speed = 1\n"
		"// @property float speed = 2\n"
		"// @property color tint = (1, 2)\n"
		"// @property float material = 1\n"
		"// @todo not a directive\n"
		"@group(0) @binding(9) var<uniform> mine: vec4<f32>;\n");
	CHECK(HasError(result, 1));
	CHECK(HasError(result, 2));
	CHECK(HasError(result, 3));
	CHECK(HasError(result, 4));
	CHECK_FALSE(HasError(result, 5));
	CHECK(HasError(result, 6));
	CHECK(HasError(result, 7));
	CHECK(HasError(result, 8));
	CHECK_FALSE(HasError(result, 9));
	CHECK(HasError(result, 10));
	// No fn surface at all.
	CHECK(HasError(result, 0));
}

TEST_CASE("Functions inside comments do not count as the surface function") {
	const ShaderParseResult result = ParseCustomShader("// fn surface(in: SurfaceInput) -> SurfaceOutput\n/* fn surface() */\n");
	CHECK(HasError(result, 0));
}

TEST_CASE("Custom shader texture budgets identify the offending property and reserve target bindings") {
	for (const auto target : { ShaderTarget::Mesh3D, ShaderTarget::Sprite2D, ShaderTarget::UI,
		ShaderTarget::PostProcess, ShaderTarget::Skybox }) {
		for (const int count : { 0, 6, 7, 16 }) {
			std::string source = std::string("// @target ") + ShaderTargetToString(target) + "\n";
			for (int i = 0; i < count; ++i) source += "// @property texture image" + std::to_string(i) + " = white\n";
			source += "fn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n";
			const auto parsed = ParseCustomShader(source);
			CHECK(parsed.HasErrors() == (count > 6));
			if (count > 6) {
				CHECK(HasError(parsed, 8));
				CHECK(parsed.Diagnostics.front().Message.find("image6") != std::string::npos);
			}
			CHECK(ValidateCustomShaderTextureBudget(parsed.Description, 16, 16).empty() == (count <= 6));
			// Mesh3D: shadow, point/spot shadow, AO, indirect light, the two environment cubes and the probes; comparison and
			// environment samplers.
			const uint32_t reservedTextures = target == ShaderTarget::PostProcess ? 4
				: target == ShaderTarget::Skybox ? 0 : target == ShaderTarget::Mesh3D ? 7 : 2;
			const uint32_t reservedSamplers = target == ShaderTarget::Skybox ? 0 : 2;
			CHECK(ValidateCustomShaderTextureBudget(parsed.Description, reservedTextures + 6, reservedSamplers + 6).empty() == (count <= 6));
			CHECK(ValidateCustomShaderTextureBudget(parsed.Description, reservedTextures + 5, reservedSamplers + 6).empty() == (count == 0));
			CHECK(ValidateCustomShaderTextureBudget(parsed.Description, reservedTextures + 6, reservedSamplers + 5).empty() == (count == 0));
			if (reservedTextures > 0) CHECK_FALSE(ValidateCustomShaderTextureBudget(parsed.Description, reservedTextures - 1, 16).empty());
		}
	}
}

TEST_CASE("Composed shaders keep user lines addressable and declare properties for the template") {
	const ShaderParseResult parsed = ParseCustomShader(k_WaterShader);
	REQUIRE_FALSE(parsed.HasErrors());
	const ComposedShader composed = ComposeCustomShader(parsed.Description, k_WaterShader);
	CHECK(composed.Wgsl.find("speed: f32,") != std::string::npos);
	CHECK(composed.Wgsl.find("var noise: texture_2d<f32>;") != std::string::npos);
	CHECK(composed.Wgsl.find("var noiseSampler: sampler;") != std::string::npos);
	CHECK(composed.Wgsl.find("FNK_VERTEX_CALL") == std::string::npos);
	CHECK(composed.Wgsl.find("const FNK_BLEND_MODE: u32 = 1u;") != std::string::npos);

	// Line 12 of the user file (fn surface) is found again in the composed text.
	int line = 1;
	size_t pos = 0;
	while (line < composed.UserLineOffset + 12) {
		pos = composed.Wgsl.find('\n', pos) + 1;
		++line;
	}
	CHECK(composed.Wgsl.compare(pos, 10, "fn surface") == 0);
	CHECK(composed.ToUserLine(composed.UserLineOffset + 12) == 12);
	CHECK(composed.ToUserLine(1) == 0);

	const ShaderParseResult withVertex = ParseCustomShader("// @target Sprite2D\nfn vertex(v: VertexData) -> VertexData { return v; }\n"
		"fn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n");
	const ComposedShader sprite = ComposeCustomShader(withVertex.Description, "");
	CHECK(sprite.Wgsl.find("v = vertex(v);") != std::string::npos);
	CHECK(sprite.Wgsl.find("fnk_unused: vec4<f32>") != std::string::npos);
}

TEST_CASE("Material JSON round-trips the shader GUID and every property type") {
	Material material;
	material.Shader = 9223372036854775901ull;
	material.Properties["speed"] = { ShaderPropertyType::Float, { 2.5f, 0.0f, 0.0f, 0.0f }, 0 };
	material.Properties["scale"] = { ShaderPropertyType::Vec2, { 3.0f, 4.0f, 0.0f, 0.0f }, 0 };
	material.Properties["offset"] = { ShaderPropertyType::Vec3, { 1.0f, 2.0f, 3.0f, 0.0f }, 0 };
	material.Properties["data"] = { ShaderPropertyType::Vec4, { 1.0f, 2.0f, 3.0f, 4.0f }, 0 };
	material.Properties["tint"] = { ShaderPropertyType::Color, { 0.25f, 0.5f, 0.75f, 1.0f }, 0 };
	material.Properties["noise"] = { ShaderPropertyType::Texture, glm::vec4(0.0f), 18446744073709551557ull };

	const Json::Value json = MaterialToJson(material);
	REQUIRE(json.FindMember("shader"));
	CHECK(json.FindMember("shader")->AsStringOr() == "9223372036854775901");
	Json::Value reparsed;
	REQUIRE(Json::TryParse(Json::Stringify(json, true), reparsed));
	const Material loaded = MaterialFromJson(reparsed);
	CHECK(loaded == material);
	CHECK(loaded.Properties.at("noise").Texture == 18446744073709551557ull);
}

TEST_CASE("Materials without a shader write no shader keys and old files load with the standard shader") {
	const Json::Value json = MaterialToJson(Material{});
	CHECK_FALSE(json.FindMember("shader"));
	CHECK_FALSE(json.FindMember("properties"));

	Json::Value legacy;
	REQUIRE(Json::TryParse(R"({ "type": "Material", "version": 1, "metallic": 0.3 })", legacy));
	const Material material = MaterialFromJson(legacy);
	CHECK(material.Shader == 0);
	CHECK(material.Properties.empty());
}

TEST_CASE("Material properties resolve against the shader: defaults, type mismatches and ranges") {
	const ShaderParseResult parsed = ParseCustomShader(k_WaterShader);
	REQUIRE_FALSE(parsed.HasErrors());
	const ShaderDescription& d = parsed.Description;

	Material material;
	material.Properties["speed"] = { ShaderPropertyType::Float, { 10.0f, 0.0f, 0.0f, 0.0f }, 0 };
	// A vec4 value feeds a color property; a float value does not feed a vec2.
	material.Properties["shallow"] = { ShaderPropertyType::Vec4, { 0.1f, 0.2f, 0.3f, 0.4f }, 0 };
	material.Properties["scale"] = { ShaderPropertyType::Float, { 7.0f, 0.0f, 0.0f, 0.0f }, 0 };

	CHECK(ResolveMaterialProperty(material, *d.FindProperty("speed")).Value.x == doctest::Approx(4.0f));
	CHECK(ResolveMaterialProperty(material, *d.FindProperty("shallow")).Value.w == doctest::Approx(0.4f));
	CHECK(ResolveMaterialProperty(material, *d.FindProperty("scale")).Value.x == doctest::Approx(4.0f));
	CHECK(ResolveMaterialProperty(material, *d.FindProperty("noise")).Texture == 0);

	std::vector<uint8_t> bytes;
	PackMaterialProperties(material, d, bytes);
	REQUIRE(bytes.size() == d.UniformSize);
	float speed = 0.0f;
	float scale[2] = {};
	std::memcpy(&speed, bytes.data() + d.FindProperty("speed")->Offset, sizeof(float));
	std::memcpy(scale, bytes.data() + d.FindProperty("scale")->Offset, sizeof(scale));
	CHECK(speed == doctest::Approx(4.0f));
	CHECK(scale[1] == doctest::Approx(2.0f));
}

#if FUNKE_WITH_2D
TEST_CASE("SpriteRenderer material and PostProcessing2D custom effects survive the component serializer") {
	auto scene = Scene::CreateDetachedScene("CustomShaderRoundTrip");

	Entity src = scene->CreateEntity("Src");
	src.AddComponent<SpriteRendererComponent>().Material = 18446744073709551557ull;
	auto& effects = src.AddComponent<PostProcessing2DComponent>();
	effects.CustomEffects = { 0, 9223372036854775901ull, 0, 42 };

	const Json::Value sprite = SceneSerializer::SerializeComponent(*scene, src.GetHandle(), "SpriteRenderer");
	const Json::Value post = SceneSerializer::SerializeComponent(*scene, src.GetHandle(), "PostProcessing2D");
	REQUIRE(sprite.FindMember("materialAsset"));

	Entity dst = scene->CreateEntity("Dst");
	dst.AddComponent<SpriteRendererComponent>();
	dst.AddComponent<PostProcessing2DComponent>();
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, dst.GetHandle(), "SpriteRenderer", sprite));
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, dst.GetHandle(), "PostProcessing2D", post));
	CHECK(dst.GetComponent<SpriteRendererComponent>().Material == 18446744073709551557ull);
	CHECK(dst.GetComponent<PostProcessing2DComponent>().CustomEffects == effects.CustomEffects);

	auto& restored = dst.GetComponent<PostProcessing2DComponent>();
	CHECK(restored.EffectCount() == 4);
	CHECK_FALSE(post.FindMember("customEffectsVersion"));
	effects.CustomEffects[4] = 55;
	effects.DisabledEffects = 2;
	const auto five = SceneSerializer::SerializeComponent(*scene, src.GetHandle(), "PostProcessing2D");
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, dst.GetHandle(), "PostProcessing2D", five));
	CHECK(restored.EffectCount() == 5);
	CHECK(restored.CustomEffects[4] == 55);
	CHECK(restored.DisabledEffects == 2);
	auto full = five;
	for (size_t i = 5; i < PostProcessing2DComponent::MaxCustomEffects; ++i)
		full.FindMember("customEffects")->Append(Json::Value("1"));
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, dst.GetHandle(), "PostProcessing2D", full));
	CHECK(restored.EffectCount() == PostProcessing2DComponent::MaxCustomEffects);
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, dst.GetHandle(), "PostProcessing2D", five));
	auto malformed = five;
	malformed.FindMember("customEffects")->Append(Json::Value("1bad"));
	SceneSerializer::DeserializeComponent(*scene, dst.GetHandle(), "PostProcessing2D", malformed);
	CHECK(restored.EffectCount() == 5);
	auto invalid = full;
	invalid.FindMember("customEffects")->Append(Json::Value("1"));
	SceneSerializer::DeserializeComponent(*scene, dst.GetHandle(), "PostProcessing2D", invalid);
	CHECK(restored.EffectCount() == 5);
	CHECK(restored.CustomEffects[4] == 55);
	CHECK(restored.DisabledEffects == 2);

	// Without materials no keys are written, so older prefabs don't diff against their instances.
	Entity plain = scene->CreateEntity("Plain");
	plain.AddComponent<SpriteRendererComponent>();
	plain.AddComponent<PostProcessing2DComponent>();
	CHECK_FALSE(SceneSerializer::SerializeComponent(*scene, plain.GetHandle(), "SpriteRenderer").FindMember("materialAsset"));
	CHECK_FALSE(SceneSerializer::SerializeComponent(*scene, plain.GetHandle(), "PostProcessing2D").FindMember("customEffects"));
}
#endif

TEST_CASE("Mesh shaders with fn vertex get a shadow entry point and declare their displacement") {
	const ShaderParseResult parsed = ParseCustomShader("// @displacement 0.75\n"
		"fn vertex(v: VertexData) -> VertexData { var o = v; o.worldPosition.y += 0.5; return o; }\n"
		"fn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n");
	REQUIRE_FALSE(parsed.HasErrors());
	CHECK(parsed.Description.HasVertexFunction);
	CHECK(parsed.Description.Displacement == doctest::Approx(0.75f));
	const ComposedShader composed = ComposeCustomShader(parsed.Description, "");
	const size_t shadow = composed.Wgsl.find("fn vs_shadow(");
	REQUIRE(shadow != std::string::npos);
	// Both entry points run the user's vertex function.
	CHECK(composed.Wgsl.find("v = vertex(v);", shadow) != std::string::npos);
	CHECK(composed.Wgsl.find("fnk_frame.lightViewProj", shadow) != std::string::npos);

	CHECK(HasError(ParseCustomShader("// @displacement -1\nfn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n"), 1));
	CHECK(HasError(ParseCustomShader("fn vs_shadow() {}\nfn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n"), 1));
}

TEST_CASE("Image material survives the component serializer; Post Processing knows when it has an effect") {
	auto scene = Scene::CreateDetachedScene("ImageMaterial");
	Entity src = scene->CreateEntity("Src");
	src.AddComponent<ImageComponent>().Material = 18446744073709551557ull;
	const Json::Value json = SceneSerializer::SerializeComponent(*scene, src.GetHandle(), "Image");
	REQUIRE(json.FindMember("materialAsset"));
	Entity dst = scene->CreateEntity("Dst");
	dst.AddComponent<ImageComponent>();
	REQUIRE(SceneSerializer::DeserializeComponent(*scene, dst.GetHandle(), "Image", json));
	CHECK(dst.GetComponent<ImageComponent>().Material == 18446744073709551557ull);

	Entity plain = scene->CreateEntity("Plain");
	plain.AddComponent<ImageComponent>();
	CHECK_FALSE(SceneSerializer::SerializeComponent(*scene, plain.GetHandle(), "Image").FindMember("materialAsset"));

	// Registered without the 2D module, so a Camera3D can carry it.
	PostProcessing2DComponent post;
	CHECK_FALSE(post.HasEnabledEffect());
	post.Vignette.Enabled = true;
	CHECK(post.HasEnabledEffect());
	post.Vignette.Enabled = false;
	post.CustomEffects[2] = 7;
	CHECK(post.HasEnabledEffect());
	Entity camera = scene->CreateEntity("Camera");
	camera.AddComponent<PostProcessing2DComponent>().Bloom.Enabled = true;
	CHECK(SceneSerializer::SerializeComponent(*scene, camera.GetHandle(), "PostProcessing2D").IsObject());
}

TEST_CASE("Custom shaders that read the sun shadow away from the shaded pixel are recognised") {
	auto reads = [](const std::string& target, const std::string& expression) {
		return ParseCustomShader("// @target " + target + "\nfn surface(in: SurfaceInput) -> SurfaceOutput {\n\tvar out: SurfaceOutput;\n\tlet lit = "
			+ expression + ";\n\treturn out;\n}\n").Description.ReadsSunShadow;
	};
	CHECK_FALSE(reads("Mesh3D", "1.0"));
	CHECK_FALSE(reads("Mesh3D", "fnk_shadowFactor(in.relativePosition, in.worldNormal)"));
	CHECK_FALSE(reads("Mesh3D", "1.0 // fnk_shadowFactor(p, n)"));
	CHECK(reads("Mesh3D", "fnk_shadowFactor(in.relativePosition + in.worldNormal, in.worldNormal)"));
	CHECK(reads("Mesh3D", "fnk_shadowFactor(in.relativePosition, in.worldNormal) * fnk_shadowFactor(p, n)"));
	CHECK_FALSE(reads("PostProcess", "1.0"));
	CHECK(reads("PostProcess", "sampleSunVisibility(vec3<f32>(0.0))"));
	CHECK(reads("PostProcess", "sampleRelativeSunVisibility(p)"));
}
