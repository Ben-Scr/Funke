#include <doctest/doctest.h>
#include "GpuTestEvidence.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Core/Application.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/GltfImporter.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/SkeletalAnimation.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Serialization/Json.hpp"
#include "Systems/SkinnedMeshAnimationSystem.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <limits>
#include <filesystem>
#include <cstdlib>
#include <string>
#include <vector>

using namespace Funke;

namespace {
	std::string Base64(const std::vector<uint8_t>& bytes) {
		static const char* k_Alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
		std::string out;
		for (size_t i = 0; i < bytes.size(); i += 3) {
			const uint32_t n = (uint32_t(bytes[i]) << 16) | (i + 1 < bytes.size() ? uint32_t(bytes[i + 1]) << 8 : 0u)
				| (i + 2 < bytes.size() ? uint32_t(bytes[i + 2]) : 0u);
			for (int c = 0; c < 4; ++c) out.push_back(c <= int(std::min<size_t>(bytes.size() - i, 3)) ? k_Alphabet[(n >> (18 - 6 * c)) & 63] : '=');
		}
		return out;
	}

	// A triangle (0,0) (1,0) (0,2); the top vertex follows the joint Spine, which "Bend" turns 90 degrees about Z.
	// Target "smile" lifts the top vertex by 1, the sparse target "blink" pushes vertex 1 to z = 2. "Talk" (linear) and
	// "Spline" (cubic) animate both weights; the mesh starts with blink at 0.25.
	std::string FaceJson(bool withSkin = true, const char* blinkCount = "3", float start = 0, float end = 1) {
		std::vector<uint8_t> buffer;
		std::string views, accessors;
		int view = 0;
		auto add = [&](const auto& values, const char* type, int component, size_t count) {
			while (buffer.size() % 4) buffer.push_back(0);
			const auto* bytes = reinterpret_cast<const uint8_t*>(&values);
			views += std::string(view ? "," : "") + "{\"buffer\":0,\"byteOffset\":" + std::to_string(buffer.size()) + ",\"byteLength\":" + std::to_string(sizeof(values)) + "}";
			buffer.insert(buffer.end(), bytes, bytes + sizeof(values));
			if (type) accessors += std::string(accessors.empty() ? "" : ",") + "{\"bufferView\":" + std::to_string(view) + ",\"componentType\":" + std::to_string(component)
				+ ",\"count\":" + std::to_string(count) + ",\"type\":\"" + type + "\"}";
			return view++;
		};
		const float s = std::sqrt(0.5f);
		const float positions[] = { 0, 0, 0, 1, 0, 0, 0, 2, 0 };
		const uint8_t joints[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0 };
		const float weights[] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
		const float inverseBind[] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1 };
		const float times[] = { start, end };
		const float rotations[] = { 0, 0, 0, 1, 0, 0, s, s };
		const float smile[] = { 0, 0, 0, 0, 0, 0, 0, 1, 0 };
		const float talk[] = { 0, 0.5f, 1, -1 };
		// in-tangents, values, out-tangents for both targets, per key
		const float spline[] = { 0, 0, 0, 0, 2, 0, 0, 0, 1, 2, 0, 0 };
		const uint16_t sparseIndex[] = { 1 };
		const float sparseValue[] = { 0, 0, 2 };
		add(positions, "VEC3", 5126, 3);       // accessor 0
		add(joints, "VEC4", 5121, 3);
		add(weights, "VEC4", 5126, 3);
		add(inverseBind, "MAT4", 5126, 2);
		add(times, "SCALAR", 5126, 2);         // 4
		add(rotations, "VEC4", 5126, 2);
		add(smile, "VEC3", 5126, 3);           // 6
		add(talk, "SCALAR", 5126, 4);
		add(spline, "SCALAR", 5126, 12);       // 8
		const int indexView = add(sparseIndex, nullptr, 0, 0);
		const int valueView = add(sparseValue, nullptr, 0, 0);
		accessors += std::string(",{\"componentType\":5126,\"count\":") + blinkCount + ",\"type\":\"VEC3\",\"sparse\":{\"count\":1,\"indices\":{\"bufferView\":" + std::to_string(indexView)
			+ ",\"componentType\":5123},\"values\":{\"bufferView\":" + std::to_string(valueView) + "}}}";   // 9
		return std::string("{\"asset\":{\"version\":\"2.0\"},\"scenes\":[{\"nodes\":[0,2]}],\"nodes\":[{\"name\":\"Hip\",\"children\":[1]},")
			+ "{\"name\":\"Spine\",\"translation\":[0,1,0]},{\"name\":\"Face\",\"mesh\":0" + (withSkin ? ",\"skin\":0" : "") + "}],"
			+ "\"meshes\":[{\"weights\":[0,0.25],\"extras\":{\"targetNames\":[\"smile\",\"blink\"]},\"primitives\":[{\"attributes\":{\"POSITION\":0"
			+ (withSkin ? ",\"JOINTS_0\":1,\"WEIGHTS_0\":2" : "") + "},\"targets\":[{\"POSITION\":6},{\"POSITION\":9}]}]}],"
			+ (withSkin ? "\"skins\":[{\"joints\":[0,1],\"inverseBindMatrices\":3}]," : "")
			+ "\"animations\":[{\"name\":\"Talk\",\"channels\":[{\"sampler\":0,\"target\":{\"node\":2,\"path\":\"weights\"}}],\"samplers\":[{\"input\":4,\"output\":7}]},"
			+ "{\"name\":\"Spline\",\"channels\":[{\"sampler\":0,\"target\":{\"node\":2,\"path\":\"weights\"}}],\"samplers\":[{\"input\":4,\"output\":8,\"interpolation\":\"CUBICSPLINE\"}]},"
			+ "{\"name\":\"Bend\",\"channels\":[{\"sampler\":0,\"target\":{\"node\":1,\"path\":\"rotation\"}}],\"samplers\":[{\"input\":4,\"output\":5}]}],"
			+ "\"buffers\":[{\"byteLength\":" + std::to_string(buffer.size()) + ",\"uri\":\"data:application/octet-stream;base64," + Base64(buffer) + "\"}],"
			+ "\"bufferViews\":[" + views + "],\"accessors\":[" + accessors + "]}";
	}

	MeshAsset Face(bool withSkin = true, const char* blinkCount = "3") {
		const std::string json = FaceJson(withSkin, blinkCount);
		MeshAsset asset;
		std::string error;
		REQUIRE_MESSAGE(ParseGltf({ reinterpret_cast<const uint8_t*>(json.data()), json.size() }, nullptr, asset, &error), error);
		return asset;
	}

	struct Posed {
		std::vector<MeshVertex> Vertices;
		std::vector<float> Weights;
		glm::vec3 Min{ 0 }, Max{ 0 };
		glm::vec3 At(size_t i) const { return { Vertices[i].Position[0], Vertices[i].Position[1], Vertices[i].Position[2] }; }
	};

	Posed Pose(const SkinnedMeshData& data, const SkeletalPoseRequest& request) {
		Posed out;
		std::vector<glm::mat4> nodes, joints;
		SkeletalAnimation::EvaluatePose(data, request, nodes);
		SkeletalAnimation::ComputeJointMatrices(data, nodes, joints);
		SkeletalAnimation::EvaluateMorphWeights(data, request, out.Weights);
		SkeletalAnimation::SkinVertices(data, joints, out.Vertices, out.Weights);
		REQUIRE(SkeletalAnimation::PosedBounds(data, joints, out.Min, out.Max, out.Weights));
		// Nothing may leave the bounds: that is what loses shadows and edges.
		for (size_t i = 0; i < out.Vertices.size(); ++i) {
			for (int axis = 0; axis < 3; ++axis) {
				CHECK(out.At(i)[axis] >= out.Min[axis] - 1e-4f);
				CHECK(out.At(i)[axis] <= out.Max[axis] + 1e-4f);
			}
		}
		return out;
	}

	void Near(const glm::vec3& actual, const glm::vec3& expected) {
		CAPTURE(actual.x); CAPTURE(actual.y); CAPTURE(actual.z);
		CHECK(glm::length(actual - expected) < 1e-3f);
	}
}

TEST_CASE("glTF rejects invalid animation times without separating keys and tangents") {
	for (float end : { 0.0f, 1.0f, std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN() }) {
		const auto json = FaceJson(true, "3", 1, end);
		MeshAsset asset;
		std::string error;
		CHECK_FALSE(ParseGltf({ reinterpret_cast<const uint8_t*>(json.data()), json.size() }, nullptr, asset, &error));
		CHECK_MESSAGE(error.find("strictly increasing") != std::string::npos, error);
	}
	const auto asset = Face();
	REQUIRE(asset.Skin);
	const auto& clips = asset.Skin->Clips;
	REQUIRE(clips.size() == 3);
	REQUIRE(clips[1].MorphChannels.size() == 1);
	CHECK(clips[1].MorphChannels[0].Times == std::vector<float>{0, 1});
	CHECK(clips[1].MorphChannels[0].Values == std::vector<float>{0, 0, 0, 0, 2, 0, 0, 0, 1, 2, 0, 0});
	REQUIRE(clips[2].Channels.size() == 1);
	CHECK(clips[2].Channels[0].Times == std::vector<float>{0, 1});
	REQUIRE(clips[2].Channels[0].Values.size() == 2);
	CHECK(clips[2].Channels[0].Values[0].w == 1.0f);
	CHECK(clips[2].Channels[0].Values[1].z == doctest::Approx(0.707107f));
}

TEST_CASE("glTF morph targets import names, default weights and sparse deltas") {
	const MeshAsset asset = Face();
	const SkinnedMeshData& data = *asset.Skin;
	REQUIRE(data.MorphTargets.size() == 2);
	CHECK(data.MorphTargets[0].Name == "smile");
	CHECK(data.MorphTargets[1].Name == "blink");
	CHECK(data.MorphTargets[1].DefaultWeight == doctest::Approx(0.25f));
	const Posed rest = Pose(data, {});
	Near(rest.At(1), { 1, 0, 0.5f });
	Near(rest.At(2), { 0, 2, 0 });
	// The static mesh shows the stored weights as well.
	CHECK(asset.Data.Vertices[1].Position[2] == doctest::Approx(0.5f));
	for (const MeshVertex& vertex : rest.Vertices) CHECK(std::hypot(vertex.Normal[0], vertex.Normal[1], vertex.Normal[2]) == doctest::Approx(1.0f).epsilon(1e-3));
}

TEST_CASE("Morph targets work without a skeleton and report a damaged target") {
	const MeshAsset plain = Face(false);
	REQUIRE(plain.Skin);
	Near(Pose(*plain.Skin, { 0, 1.0f }).At(2), { 0, 3, 0 });
	// A target whose vertex count does not match is a broken file, like any other mismatched attribute.
	const std::string json = FaceJson(true, "2");
	MeshAsset damaged;
	std::string error;
	CHECK_FALSE(ParseGltf({ reinterpret_cast<const uint8_t*>(json.data()), json.size() }, nullptr, damaged, &error));
	CHECK(error.find("morph target") != std::string::npos);
}

TEST_CASE("Morph weights follow linear and cubic clips, cross-fades and overrides") {
	const MeshAsset asset = Face();
	const SkinnedMeshData& data = *asset.Skin;
	const int talk = data.FindClip("Talk"), spline = data.FindClip("Spline"), bend = data.FindClip("Bend");
	SkeletalPoseRequest request{ talk, 0.5f };
	Posed posed = Pose(data, request);
	CHECK(posed.Weights[0] == doctest::Approx(0.5f));
	CHECK(posed.Weights[1] == doctest::Approx(-0.25f));   // negative weights pass through
	Near(posed.At(1), { 1, 0, -0.5f });

	// Hermite at 0.5: smile (0 + 1) / 2 + 0.125 * 2, blink (0 + 2) / 2.
	posed = Pose(data, { spline, 0.5f });
	CHECK(posed.Weights[0] == doctest::Approx(0.75f));
	CHECK(posed.Weights[1] == doctest::Approx(1.0f));

	SkeletalPoseRequest fade{ talk, 1.0f };
	fade.PreviousClip = bend;   // has no weights: the defaults
	fade.Fade = 0.5f;
	posed = Pose(data, fade);
	CHECK(posed.Weights[0] == doctest::Approx(0.5f));
	CHECK(posed.Weights[1] == doctest::Approx(-0.375f));

	// Overrides beat the clip, also above 1; the morph happens before the bone turns the vertex.
	SkeletalPoseRequest both{ bend, 1.0f };
	both.MorphWeights = { { 0, 2.0f } };
	posed = Pose(data, both);
	Near(posed.At(2), { -3, 1, 0 });
	CHECK(posed.Weights[1] == doctest::Approx(0.25f));
	both.MorphWeights = { { 0, std::nanf("") } };
	CHECK(Pose(data, both).Weights[0] == 0.0f);
}

// The same Blender face (fixtures/models/build_face.py) through both exporters.
TEST_CASE("Blender shape keys import alike from GLB and FBX, with their animation") {
	// __FILE__ may be relative, so walk up from it and from the working directory.
	const auto relative = std::filesystem::path("Tests/Funke-Engine-Tests/fixtures/models");
	std::filesystem::path root;
	for (auto directory : { std::filesystem::absolute(std::filesystem::path(__FILE__)).parent_path(), std::filesystem::current_path() }) {
		for (; root.empty(); directory = directory.parent_path()) {
			if (std::filesystem::exists(directory / relative)) root = directory / relative;
			if (directory == directory.parent_path()) break;
		}
	}
	REQUIRE_FALSE(root.empty());
	Posed posed[2];
	for (int i = 0; i < 2; ++i) {
		CAPTURE(i);
		MeshAsset asset;
		REQUIRE(MeshLibrary::LoadAssetFromFile((root / (i ? "face.fbx" : "face.glb")).string(), asset));
		REQUIRE(asset.Skin);
		const SkinnedMeshData& data = *asset.Skin;
		REQUIRE(data.MorphTargets.size() == 2);
		CHECK(data.MorphTargets[0].Name == "smile");
		CHECK(data.MorphTargets[1].Name == "blink");
		REQUIRE(!data.Clips.empty());
		int clip = -1;
		for (size_t c = 0; c < data.Clips.size(); ++c) if (!data.Clips[c].MorphChannels.empty()) clip = int(c);
		REQUIRE(clip >= 0);
		CHECK(data.Clips[clip].Duration == doctest::Approx(1.0f).epsilon(0.05));
		posed[i] = Pose(data, { clip, 0.5f });
		CHECK(posed[i].Weights[0] == doctest::Approx(1.0f).epsilon(0.02));
		CHECK(posed[i].Weights[1] == doctest::Approx(-0.5f).epsilon(0.02));
		CHECK(Pose(data, { clip, data.Clips[clip].Duration }).Weights[1] == doctest::Approx(1.0f).epsilon(0.02));
	}
	glm::vec3 low[2], high[2];
	for (int i = 0; i < 2; ++i) {
		low[i] = high[i] = posed[i].At(0);
		for (size_t v = 1; v < posed[i].Vertices.size(); ++v) { low[i] = glm::min(low[i], posed[i].At(v)); high[i] = glm::max(high[i], posed[i].At(v)); }
		MESSAGE((i ? "fbx" : "glb") << " extents " << (high[i] - low[i]).x << " " << (high[i] - low[i]).y << " " << (high[i] - low[i]).z);
	}
	CHECK(glm::length((high[0] - low[0]) - (high[1] - low[1])) < 0.05f);
}

TEST_CASE("Renderer morph weights reach the pose, scripts and scene files") {
	constexpr uint64_t modelGuid = 0xB0123457;
	struct Scope { ~Scope() { ScriptEngine::SetScene(nullptr); MeshLibrary::Invalidate(modelGuid); } } scope;
	MeshAsset asset = Face();
	const auto skin = asset.Skin;
	REQUIRE(MeshLibrary::StoreLoadedAsset(modelGuid, "morph-test.gltf", std::move(asset)));
	auto scene = Scene::CreateDetachedScene("Morphs");
	ScriptEngine::SetScene(scene.get());
	Entity actor = scene->CreateEmptyEntity();
	actor.AddComponent<NameComponent>("Actor");
	actor.AddComponent<Transform3DComponent>();
	auto& renderer = actor.AddComponent<SkinnedMeshRendererComponent>();
	renderer.Model = modelGuid;

	NativeBindings bindings{};
	ScriptBindings::PopulateNativeBindings(bindings);
	const uint64_t id = scene->GetEntityPersistentID(actor.GetHandle());
	CHECK(bindings.SkinnedMeshRenderer_GetMorphCount(id) == 2);
	char name[16]{};
	bindings.SkinnedMeshRenderer_GetMorphName(id, 1, name, sizeof(name));
	CHECK(std::string(name) == "blink");
	float weight = -1;
	CHECK(bindings.SkinnedMeshRenderer_GetMorphWeight(id, "blink", &weight) == 1);
	CHECK(weight == doctest::Approx(0.5f));   // the first clip's start
	CHECK(bindings.SkinnedMeshRenderer_GetMorphWeight(id, "frown", &weight) == 0);
	CHECK(bindings.SkinnedMeshRenderer_SetMorphWeight(id, "smile", 1.5f) == 1);
	CHECK(bindings.SkinnedMeshRenderer_SetMorphWeight(id, "frown", 1.0f) == 0);
	CHECK(bindings.SkinnedMeshRenderer_SetMorphWeight(id, "smile", std::nanf("")) == 0);
	Near(Pose(*skin, SkinnedMeshAnimationSystem::GetDrawnPose(renderer, *skin)).At(2), { 0, 3.5f, 0 });

	ComponentRegistry registry;
	RegisterBuiltInComponents(registry);
	const ComponentInfo* info = registry.FindBySerializedName("SkinnedMeshRenderer");
	REQUIRE(info);
	Entity copy = scene->CreateEmptyEntity();
	copy.AddComponent<SkinnedMeshRendererComponent>();
	info->deserialize(copy, Json::Parse(Json::Stringify(info->serialize(actor))));
	CHECK(copy.GetComponent<SkinnedMeshRendererComponent>().MorphWeights == renderer.MorphWeights);

	bindings.SkinnedMeshRenderer_ClearMorphWeight(id, "smile");
	CHECK(bindings.SkinnedMeshRenderer_GetMorphWeight(id, "smile", &weight) == 1);
	CHECK(weight == 0.0f);
	bindings.SkinnedMeshRenderer_ClearMorphWeight(id, nullptr);
	CHECK(renderer.MorphWeights.empty());
	CHECK_FALSE(info->serialize(actor).FindMember("morphWeights"));
}

namespace {
	void ForceCpuSkinning(bool force) {
#ifdef _WIN32
		_putenv_s("FUNKE_REFERENCE_CPU_SKINNING", force ? "1" : "");
#else
		if (force) setenv("FUNKE_REFERENCE_CPU_SKINNING", "1", 1);
		else unsetenv("FUNKE_REFERENCE_CPU_SKINNING");
#endif
	}

	class MorphApplication final : public Application {
	public:
		bool Completed = false;
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Morph targets", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}
		void Update() override {
			Application::Quit();
			if (!GpuTestEvidence::Adapter("morph-targets")) return;
			constexpr uint64_t modelGuid = 0xB0123458;
			REQUIRE(MeshLibrary::StoreLoadedAsset(modelGuid, "morph-gpu.gltf", Face()));
			auto scene = Scene::CreateDetachedScene("Morph GPU");
			Entity actor = scene->CreateEmptyEntity();
			actor.AddComponent<Transform3DComponent>().Rotation = { 0, 30, 0 };
			auto& skinned = actor.AddComponent<SkinnedMeshRendererComponent>();
			skinned.Model = modelGuid;
			skinned.Clip = "Bend";
			skinned.Lit = false;
			skinned.PoseHeld = true;
			skinned.HeldClip = Face().Skin->FindClip("Bend");
			skinned.HeldTime = 0.5f;
			Framebuffer frame(128, 128);
			Camera3DView view;
			view.Projection = glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 200.0f);
			view.Position = { 0, 1, 6 };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0, 1, 0), glm::vec3(0, 1, 0));
			auto draw = [&](bool cpu, float smile) {
				ForceCpuSkinning(cpu);
				Renderer3D renderer;
				REQUIRE(renderer.Initialize());
				skinned.MorphWeights = { { "smile", smile }, { "blink", 0.8f } };
				RenderApi::BindFramebuffer(frame);
				RenderApi::SetViewport(0, 0, 128, 128);
				RenderApi::SetClearColor(Color::Black());
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.RenderScene(*scene, view);
				std::vector<uint8_t> pixels;
				frame.ReadPixelsRGBA8(pixels);
				renderer.Shutdown();
				ForceCpuSkinning(false);
				return pixels;
			};
			auto covered = [](const std::vector<uint8_t>& pixels) {
				size_t n = 0;
				for (size_t i = 0; i < pixels.size(); i += 4) n += pixels[i] > 16;
				return n;
			};
			auto differing = [](const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
				size_t n = 0;
				for (size_t i = 0; i < a.size(); i += 4) n += std::abs(int(a[i]) - int(b[i])) > 8;
				return n;
			};
			const auto gpu = draw(false, 1.5f), cpu = draw(true, 1.5f), rest = draw(false, 0.0f);
			MESSAGE("covered " << covered(rest) << " -> " << covered(gpu) << ", compute vs CPU differing pixels " << differing(gpu, cpu));
			CHECK(covered(rest) > 50);
			CHECK(covered(gpu) > covered(rest));
			CHECK(differing(gpu, cpu) <= 4);
			RenderApi::BindDefaultFramebuffer();
			MeshLibrary::Invalidate(modelGuid);
			Completed = true;
		}
	};
}

TEST_CASE("GPU morph targets match the CPU path" * doctest::skip(!GpuTestEvidence::Requested())) {
	struct Cleanup { ~Cleanup() { Application::SetCommandLineArgs(0, nullptr); RunAutomation::Reset(); } } cleanup;
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	char name[] = "Funke-Morph", background[] = "--background";
	char* arguments[] = { name, background };
	Application::SetCommandLineArgs(2, arguments);
	MorphApplication application;
	CHECK(application.Run() == 0);
	CHECK(application.Completed);
}
