#include <doctest/doctest.h>
#include "Animation/AnimatorController.hpp"
#include "Animation/AnimatorRuntime.hpp"
#include "Components/General/AnimatorComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Systems/AnimatorSystem.hpp"

#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Graphics/GltfImporter.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/SkeletalAnimation.hpp"
#include "Graphics/SkinningCompute.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Systems/SkinnedMeshAnimationSystem.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <limits>
#include <string>
#include <tuple>
#include <vector>

using namespace Funke;

namespace {
	// Two-joint skin: Hip at the origin, Spine 1 up. One triangle; its top vertex follows Spine, which "Bend"
	// rotates 0 -> 90 degrees about Z over one second.
	struct TestModel {
		std::vector<uint8_t> Buffer;

		TestModel() {
			const float positions[] = { 0, 0, 0, 1, 0, 0, 0, 2, 0 };
			const uint8_t joints[] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0 };
			const float weights[] = { 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0 };
			const float inverseBind[] = {
				1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1,
				1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, -1, 0, 1,
			};
			const float times[] = { 0.0f, 1.0f };
			const float s = std::sqrt(0.5f);
			const float rotations[] = { 0, 0, 0, 1, 0, 0, s, s };
			const uint16_t indices[] = { 0, 1, 2, 0 };
			Append(positions, sizeof(positions));     // 0, 36
			Append(joints, sizeof(joints));           // 36, 12
			Append(weights, sizeof(weights));         // 48, 48
			Append(inverseBind, sizeof(inverseBind)); // 96, 128
			Append(times, sizeof(times));             // 224, 8
			Append(rotations, sizeof(rotations));     // 232, 32
			Append(indices, sizeof(indices));         // 264, 8
		}

		void Append(const void* data, size_t size) {
			const auto* bytes = static_cast<const uint8_t*>(data);
			Buffer.insert(Buffer.end(), bytes, bytes + size);
		}

		// bufferUri empty = no uri (the .glb BIN chunk).
		std::string Json(const std::string& bufferUri, bool withSkin = true) const {
			std::string buffer = "{\"byteLength\":" + std::to_string(Buffer.size());
			if (!bufferUri.empty()) buffer += ",\"uri\":\"" + bufferUri + "\"";
			buffer += "}";
			const std::string meshNode = withSkin ? "{\"name\":\"Body\",\"mesh\":0,\"skin\":0}" : "{\"name\":\"Body\",\"mesh\":0,\"translation\":[5,0,0]}";
			const std::string attributes = withSkin
				? "{\"POSITION\":0,\"JOINTS_0\":1,\"WEIGHTS_0\":2}" : "{\"POSITION\":0}";
			return std::string("{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0,2]}],")
				+ "\"nodes\":[{\"name\":\"Hip\",\"children\":[1]},{\"name\":\"Spine\",\"translation\":[0,1,0]}," + meshNode + "],"
				+ "\"meshes\":[{\"primitives\":[{\"attributes\":" + attributes + ",\"indices\":6}]}],"
				+ (withSkin ? "\"skins\":[{\"joints\":[0,1],\"inverseBindMatrices\":3}]," : "")
				+ "\"animations\":[{\"name\":\"Bend\",\"channels\":[{\"sampler\":0,\"target\":{\"node\":1,\"path\":\"rotation\"}}],"
				+ "\"samplers\":[{\"input\":4,\"output\":5}]}],"
				+ "\"buffers\":[" + buffer + "],"
				+ "\"bufferViews\":["
				+ "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":36,\"byteLength\":12},"
				+ "{\"buffer\":0,\"byteOffset\":48,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":96,\"byteLength\":128},"
				+ "{\"buffer\":0,\"byteOffset\":224,\"byteLength\":8},{\"buffer\":0,\"byteOffset\":232,\"byteLength\":32},"
				+ "{\"buffer\":0,\"byteOffset\":264,\"byteLength\":6}],"
				+ "\"accessors\":["
				+ "{\"bufferView\":0,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
				+ "{\"bufferView\":1,\"componentType\":5121,\"count\":3,\"type\":\"VEC4\"},"
				+ "{\"bufferView\":2,\"componentType\":5126,\"count\":3,\"type\":\"VEC4\"},"
				+ "{\"bufferView\":3,\"componentType\":5126,\"count\":2,\"type\":\"MAT4\"},"
				+ "{\"bufferView\":4,\"componentType\":5126,\"count\":2,\"type\":\"SCALAR\"},"
				+ "{\"bufferView\":5,\"componentType\":5126,\"count\":2,\"type\":\"VEC4\"},"
				+ "{\"bufferView\":6,\"componentType\":5123,\"count\":3,\"type\":\"SCALAR\"}]}";
		}

		std::string EmbeddedJson(bool withSkin = true) const {
			return Json("data:application/octet-stream;base64," + Base64(Buffer), withSkin);
		}

		std::vector<uint8_t> Glb() const {
			std::string json = Json("");
			while (json.size() % 4 != 0) json.push_back(' ');
			std::vector<uint8_t> out;
			auto u32 = [&](uint32_t v) { const auto* b = reinterpret_cast<const uint8_t*>(&v); out.insert(out.end(), b, b + 4); };
			u32(0x46546C67);
			u32(2);
			u32(static_cast<uint32_t>(12 + 8 + json.size() + 8 + Buffer.size()));
			u32(static_cast<uint32_t>(json.size()));
			u32(0x4E4F534A);
			out.insert(out.end(), json.begin(), json.end());
			u32(static_cast<uint32_t>(Buffer.size()));
			u32(0x004E4942);
			out.insert(out.end(), Buffer.begin(), Buffer.end());
			return out;
		}

		static std::string Base64(const std::vector<uint8_t>& bytes) {
			static const char* k_Alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
			std::string out;
			for (size_t i = 0; i < bytes.size(); i += 3) {
				const uint32_t n = (uint32_t(bytes[i]) << 16) | (i + 1 < bytes.size() ? uint32_t(bytes[i + 1]) << 8 : 0u)
					| (i + 2 < bytes.size() ? uint32_t(bytes[i + 2]) : 0u);
				out.push_back(k_Alphabet[(n >> 18) & 63]);
				out.push_back(k_Alphabet[(n >> 12) & 63]);
				out.push_back(i + 1 < bytes.size() ? k_Alphabet[(n >> 6) & 63] : '=');
				out.push_back(i + 2 < bytes.size() ? k_Alphabet[n & 63] : '=');
			}
			return out;
		}
	};

	std::span<const uint8_t> AsBytes(const std::string& text) {
		return { reinterpret_cast<const uint8_t*>(text.data()), text.size() };
	}

	glm::vec3 PositionOf(const MeshVertex& v) { return { v.Position[0], v.Position[1], v.Position[2] }; }

	void CheckNear(const glm::vec3& actual, const glm::vec3& expected) {
		CHECK(actual.x == doctest::Approx(expected.x).epsilon(1e-4));
		CHECK(actual.y == doctest::Approx(expected.y).epsilon(1e-4));
		CHECK(actual.z == doctest::Approx(expected.z).epsilon(1e-4));
	}

	std::vector<MeshVertex> Skin(const SkinnedMeshData& data, const SkeletalPoseRequest& request) {
		std::vector<glm::mat4> nodes, joints;
		std::vector<MeshVertex> vertices;
		SkeletalAnimation::EvaluatePose(data, request, nodes);
		SkeletalAnimation::ComputeJointMatrices(data, nodes, joints);
		SkeletalAnimation::SkinVertices(data, joints, vertices);
		return vertices;
	}
}

TEST_CASE("glTF import reads a skinned mesh, its skeleton and clips") {
	const TestModel model;
	const std::string json = model.EmbeddedJson();
	MeshAsset asset;
	std::string error;
	REQUIRE_MESSAGE(ParseGltf(AsBytes(json), nullptr, asset, &error), error);
	REQUIRE(asset.Skin);
	const SkinnedMeshData& data = *asset.Skin;

	CHECK(asset.Data.Vertices.size() == 3);
	CHECK(asset.Data.Indices == std::vector<uint32_t>{ 0, 1, 2 });
	CHECK(data.Nodes.size() == 3);
	CHECK(data.FindNode("Spine") == 1);
	CHECK(data.Nodes[1].Parent == 0);
	CHECK(data.Joints.size() == 2);
	REQUIRE(data.Clips.size() == 1);
	CHECK(data.Clips[0].Name == "Bend");
	CHECK(data.Clips[0].Duration == doctest::Approx(1.0f));
	CHECK(data.FindClip("Bend") == 0);
	CHECK(data.FindClip("Run") == -1);
	// The rest pose is the bind pose; normals were generated for the flat triangle.
	CheckNear(PositionOf(asset.Data.Vertices[2]), { 0.0f, 2.0f, 0.0f });
	CHECK(std::abs(asset.Data.Vertices[0].Normal[2]) == doctest::Approx(1.0f));
}

TEST_CASE("Skinning follows the animated joint with linear and spherical interpolation") {
	const TestModel model;
	const std::string json = model.EmbeddedJson();
	MeshAsset asset;
	REQUIRE(ParseGltf(AsBytes(json), nullptr, asset));
	const SkinnedMeshData& data = *asset.Skin;

	SkeletalPoseRequest end;
	end.Clip = 0;
	end.Time = 1.0f;
	std::vector<MeshVertex> posed = Skin(data, end);
	CheckNear(PositionOf(posed[2]), { -1.0f, 1.0f, 0.0f });
	// Vertices bound to the unanimated Hip stay put.
	CheckNear(PositionOf(posed[1]), { 1.0f, 0.0f, 0.0f });

	SkeletalPoseRequest half = end;
	half.Time = 0.5f;
	posed = Skin(data, half);
	const float s = std::sqrt(0.5f);
	CheckNear(PositionOf(posed[2]), { -s, 1.0f + s, 0.0f });

	// Past the last key the clip holds its final pose.
	SkeletalPoseRequest beyond = end;
	beyond.Time = 4.0f;
	CheckNear(PositionOf(Skin(data, beyond)[2]), { -1.0f, 1.0f, 0.0f });

	// Cross-fading halfway from the rest pose (no clip) to the bent pose lands at 45 degrees.
	SkeletalPoseRequest fade = end;
	fade.PreviousClip = 0;
	fade.PreviousTime = 0.0f;
	fade.Fade = 0.5f;
	CheckNear(PositionOf(Skin(data, fade)[2]), { -s, 1.0f + s, 0.0f });
}

TEST_CASE("Posed bounds follow the animated joints") {
	const TestModel model;
	const std::string json = model.EmbeddedJson();
	MeshAsset asset;
	REQUIRE(ParseGltf(AsBytes(json), nullptr, asset));
	const SkinnedMeshData& data = *asset.Skin;
	std::vector<glm::mat4> nodes, joints;
	glm::vec3 minPoint, maxPoint;

	// Rest pose == bind pose here, where the joint boxes are exact.
	SkeletalAnimation::EvaluatePose(data, {}, nodes);
	SkeletalAnimation::ComputeJointMatrices(data, nodes, joints);
	REQUIRE(SkeletalAnimation::PosedBounds(data, joints, minPoint, maxPoint));
	CheckNear(minPoint, { 0.0f, 0.0f, 0.0f });
	CheckNear(maxPoint, { 1.0f, 2.0f, 0.0f });

	// Bent 90 degrees the top vertex swings to (-1, 1).
	SkeletalPoseRequest end;
	end.Clip = 0;
	end.Time = 1.0f;
	SkeletalAnimation::EvaluatePose(data, end, nodes);
	SkeletalAnimation::ComputeJointMatrices(data, nodes, joints);
	REQUIRE(SkeletalAnimation::PosedBounds(data, joints, minPoint, maxPoint));
	CheckNear(minPoint, { -1.0f, 0.0f, 0.0f });
	CheckNear(maxPoint, { 1.0f, 1.0f, 0.0f });

	SkinnedMeshData unbounded = data;
	for (SkinJoint& joint : unbounded.Joints) joint = { joint.Node, joint.InverseBind };
	CHECK_FALSE(SkeletalAnimation::PosedBounds(unbounded, joints, minPoint, maxPoint));
}

TEST_CASE("Posed bounds contain weighted vertices through cross-fades and nonuniform joint scales") {
	const TestModel model;
	MeshAsset asset;
	REQUIRE(ParseGltf(AsBytes(model.EmbeddedJson()), nullptr, asset));
	SkinnedMeshData data = *asset.Skin;
	data.Nodes[0].Translation = { 5.0f, -3.0f, 2.0f };
	data.Nodes[0].Scale = { -2.0f, 0.4f, 3.0f };
	data.Nodes[1].Scale = { 0.25f, 4.0f, 0.5f };
	data.VertexJoints[2] = { 0, 1, 0, 0 };
	data.VertexWeights[2] = { 0.4f, 0.8f, 0.0f, 0.0f };
	SkeletalAnimation::ComputeJointBounds(data);
	REQUIRE(data.JointBoundsValid);
	std::vector<glm::mat4> nodes, joints;
	std::vector<NodePose> scratch, previous;
	std::vector<MeshVertex> vertices;
	for (int step = 0; step <= 20; ++step) {
		SkeletalPoseRequest request;
		request.Clip = 0;
		request.Time = 1.0f;
		request.PreviousClip = 0;
		request.Fade = static_cast<float>(step) / 20.0f;
		SkeletalAnimation::EvaluatePose(data, request, nodes, scratch, previous);
		SkeletalAnimation::ComputeJointMatrices(data, nodes, joints);
		SkeletalAnimation::SkinVertices(data, joints, vertices);
		glm::vec3 minimum, maximum;
		REQUIRE(SkeletalAnimation::PosedBounds(data, joints, minimum, maximum));
		for (const MeshVertex& vertex : vertices) {
			for (int axis = 0; axis < 3; ++axis) {
				CHECK(vertex.Position[axis] >= minimum[axis]);
				CHECK(vertex.Position[axis] <= maximum[axis]);
			}
		}
	}
}

TEST_CASE("Unsafe skin bounds disable culling instead of dropping vertices") {
	const TestModel model;
	MeshAsset asset;
	REQUIRE(ParseGltf(AsBytes(model.EmbeddedJson()), nullptr, asset));
	SkinnedMeshData data = *asset.Skin;
	std::vector<glm::mat4> nodes, joints;
	SkeletalAnimation::EvaluatePose(data, {}, nodes);
	SkeletalAnimation::ComputeJointMatrices(data, nodes, joints);
	glm::vec3 minimum, maximum;
	SUBCASE("missing palette") { joints.pop_back(); }
	SUBCASE("unknown joint") { data.VertexJoints[0][0] = 65535; }
	SUBCASE("negative influence") { data.VertexWeights[0] = { -0.2f, 1.2f, 0.0f, 0.0f }; }
	SUBCASE("zero influences") { data.VertexWeights[0] = glm::vec4(0.0f); }
	SUBCASE("nonfinite influence") { data.VertexWeights[0][0] = std::numeric_limits<float>::quiet_NaN(); }
	SUBCASE("missing influences") { data.VertexWeights.pop_back(); }
	SUBCASE("nonfinite joint") { joints[0][0][0] = std::numeric_limits<float>::infinity(); }
	SkeletalAnimation::ComputeJointBounds(data);
	CHECK_FALSE(SkeletalAnimation::PosedBounds(data, joints, minimum, maximum));
}

TEST_CASE("Compute skinning preserves packed vertex attributes and selects a bounded CPU fallback") {
	const TestModel model;
	MeshAsset asset;
	REQUIRE(ParseGltf(AsBytes(model.EmbeddedJson()), nullptr, asset));
	SkinnedMeshData data = *asset.Skin;
	data.VertexJoints[1] = { 1, 0, 65535, 0 };
	data.VertexWeights[1] = { 0.3f, 0.2f, 0.5f, 0.0f };
	data.BindVertices[1].UV[0] = 0.75f;
	data.BindVertices[1].UV[1] = 0.125f;
	std::vector<SkinningCompute::Vertex> packed;
	REQUIRE(SkinningCompute::PackVertices(data, packed));
	REQUIRE(packed.size() == data.BindVertices.size());
	CHECK(packed[1].Position[0] == data.BindVertices[1].Position[0]);
	CHECK(packed[1].Position[3] == 1.0f);
	CHECK(packed[1].Normal[2] == data.BindVertices[1].Normal[2]);
	CHECK(packed[1].Normal[3] == 0.0f);
	CHECK(packed[1].Joints[2] == 65535);
	CHECK(packed[1].Weights[2] == 0.5f);
	CHECK(packed[1].UV[0] == 0.75f);
	CHECK(packed[1].UV[1] == 0.125f);
	CHECK(SkinningCompute::FitsLimits(64, 2, 64 * sizeof(SkinningCompute::Vertex), 8192, 1));
	CHECK_FALSE(SkinningCompute::FitsLimits(65, 2, 8192, 8192, 1));
	CHECK_FALSE(SkinningCompute::FitsLimits(64, 2, 64 * sizeof(SkinningCompute::Vertex) - 1, 8192, 1));
	CHECK_FALSE(SkinningCompute::FitsLimits(64, 2, 8192, 64 * sizeof(SkinningCompute::Vertex) - 1, 1));
	CHECK_FALSE(SkinningCompute::FitsLimits(1, 129, 8192, 16384, 1));
	CHECK_FALSE(SkinningCompute::FitsLimits(0, 2, 8192, 8192, 1));
	CHECK_FALSE(SkinningCompute::FitsLimits(64, 0, 8192, 8192, 1));
	data.VertexWeights.pop_back();
	CHECK_FALSE(SkinningCompute::PackVertices(data, packed));
	const auto fallback = Skin(data, {});
	CheckNear(PositionOf(fallback.back()), PositionOf(data.BindVertices.back()));
}

TEST_CASE("CPU skinning keeps distinct palettes, invalid joints and zero normal fallbacks") {
	const TestModel model;
	MeshAsset asset;
	REQUIRE(ParseGltf(AsBytes(model.EmbeddedJson()), nullptr, asset));
	SkinnedMeshData data = *asset.Skin;
	SkeletalPoseRequest bent;
	bent.Clip = 0;
	bent.Time = 1.0f;
	std::vector<NodePose> scratch, previous;
	std::vector<glm::mat4> nodes, restJoints, bentJoints;
	SkeletalAnimation::EvaluatePose(data, {}, nodes, scratch, previous);
	SkeletalAnimation::ComputeJointMatrices(data, nodes, restJoints);
	SkeletalAnimation::EvaluatePose(data, bent, nodes, scratch, previous);
	SkeletalAnimation::ComputeJointMatrices(data, nodes, bentJoints);
	std::vector<MeshVertex> rest, posed;
	SkeletalAnimation::SkinVertices(data, restJoints, rest);
	SkeletalAnimation::SkinVertices(data, bentJoints, posed);
	CheckNear(PositionOf(rest[2]), { 0.0f, 2.0f, 0.0f });
	CheckNear(PositionOf(posed[2]), { -1.0f, 1.0f, 0.0f });
	data.VertexJoints[2][0] = 65535;
	data.VertexWeights[1] = glm::vec4(0.0f);
	SkeletalAnimation::SkinVertices(data, bentJoints, posed);
	CheckNear(PositionOf(posed[2]), PositionOf(data.BindVertices[2]));
	CheckNear(PositionOf(posed[1]), glm::vec3(0.0f));
	CheckNear({ posed[1].Normal[0], posed[1].Normal[1], posed[1].Normal[2] }, { 0.0f, 1.0f, 0.0f });
}

TEST_CASE("glTF import reads .glb containers and external buffers") {
	const TestModel model;
	MeshAsset fromGlb;
	std::string error;
	const std::vector<uint8_t> glb = model.Glb();
	REQUIRE_MESSAGE(ParseGltf(glb, nullptr, fromGlb, &error), error);
	REQUIRE(fromGlb.Skin);
	CHECK(fromGlb.Skin->Clips.size() == 1);

	const std::string json = model.Json("Buffers/Robot%20Data.bin");
	std::string requested;
	MeshAsset external;
	REQUIRE(ParseGltf(AsBytes(json), [&](const std::string& uri, std::vector<uint8_t>& out) {
		requested = uri;
		out = model.Buffer;
		return true;
	}, external, &error));
	CHECK(requested == "Buffers/Robot Data.bin");
	CHECK(external.Data.Vertices.size() == 3);
}

TEST_CASE("glTF import rejects unsafe external buffer URIs before reading") {
	const TestModel model;
	const std::array<const char*, 8> unsafeUris = {
		"../Outside.bin",
		"%2e%2e/Outside.bin",
		"..%5cOutside.bin",
		"/etc/passwd",
		"C:%5cWindows%5cSystem32%5cconfig%5cSAM",
		"%5c%5cserver%5cshare%5cBuffer.bin",
		"file%3A///etc/passwd",
		"Buffer%00.bin"
	};
	for (const char* uri : unsafeUris) {
		CAPTURE(uri);
		bool readerCalled = false;
		MeshAsset asset;
		std::string error;
		CHECK_FALSE(ParseGltf(AsBytes(model.Json(uri)), [&](const std::string&, std::vector<uint8_t>& out) {
			readerCalled = true;
			out = model.Buffer;
			return true;
		}, asset, &error));
		CHECK_FALSE(readerCalled);
		CHECK(error.find("unsafe external uri") != std::string::npos);
	}
}

TEST_CASE("glTF import bakes unskinned meshes and reports broken files") {
	const TestModel model;
	MeshAsset asset;
	const std::string staticJson = model.EmbeddedJson(false);
	REQUIRE(ParseGltf(AsBytes(staticJson), nullptr, asset));
	// The node animation is kept (it can move rigid parts), and the node's translation is baked into the rest pose.
	REQUIRE(asset.Skin);
	CheckNear(PositionOf(asset.Data.Vertices[2]), { 5.0f, 2.0f, 0.0f });

	std::string error;
	CHECK_FALSE(ParseGltf(AsBytes(std::string("{not json")), nullptr, asset, &error));
	CHECK_FALSE(error.empty());
	CHECK_FALSE(ParseGltf(AsBytes(std::string("{\"asset\":{\"version\":\"1.0\"}}")), nullptr, asset, &error));
	CHECK_FALSE(ParseGltf(AsBytes(std::string("{\"asset\":{\"version\":\"2.0\"}}")), nullptr, asset, &error));
	CHECK(error.find("no triangle") != std::string::npos);
	const std::string missingBuffer = model.Json("Missing.bin");
	CHECK_FALSE(ParseGltf(AsBytes(missingBuffer), nullptr, asset, &error));
	CHECK(error.find("Missing.bin") != std::string::npos);

	std::vector<uint8_t> decoded;
	REQUIRE(DecodeBase64("aGVsbG8=", decoded));
	CHECK(std::string(decoded.begin(), decoded.end()) == "hello");
	CHECK_FALSE(DecodeBase64("a*b", decoded));
}

TEST_CASE("glTF import bounds decoded accessor allocations") {
	auto modelWithAccessor = [](int64_t count, const char* type, bool normal = false) {
		return std::string("{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"mesh\":0}],")
			+ "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0"
			+ (normal ? ",\"NORMAL\":1" : "") + "}}]}],\"accessors\":["
			+ "{\"componentType\":5126,\"count\":" + std::to_string(count) + ",\"type\":\"" + type + "\"}"
			+ (normal ? ",{\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}" : "") + "]}";
	};

	for (const auto& [count, type, expected] : std::vector<std::tuple<int64_t, const char*, const char*>>{
		{ int64_t(1) << 28, "VEC3", "element limit" },
		{ 1'000'000, "MAT4", "decoded byte limit" },
		{ 400'000, "VEC3", "unbacked decoded byte limit" },
	}) {
		MeshAsset asset;
		std::string error;
		CHECK_FALSE(ParseGltf(AsBytes(modelWithAccessor(count, type)), nullptr, asset, &error));
		CHECK(error.find(expected) != std::string::npos);
	}

	MeshAsset asset;
	std::string error;
	REQUIRE_MESSAGE(ParseGltf(AsBytes(modelWithAccessor(3, "VEC3", true)), nullptr, asset, &error), error);
	CHECK(asset.Data.Vertices.size() == 3);
	CHECK(asset.Data.Indices == std::vector<uint32_t>{ 0, 1, 2 });
}

TEST_CASE("MeshLibrary loads .gltf files with a nested relative buffer") {
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const std::filesystem::path root = std::filesystem::temp_directory_path() / ("FunkeGltf_" + std::to_string(suffix));
	std::filesystem::create_directories(root / "Buffers");
	const TestModel model;
	REQUIRE(File::WriteAllBytes((root / "Buffers" / "Robot Data.bin").string(), model.Buffer));
	REQUIRE(File::WriteAllText((root / "Robot.gltf").string(), model.Json("Buffers/Robot%20Data.bin")));

	MeshAsset asset;
	CHECK(IsMeshFileExtension(".glb"));
	REQUIRE(MeshLibrary::LoadAssetFromFile((root / "Robot.gltf").string(), asset));
	CHECK(asset.Skin);
	PrimitiveMeshData mesh;
	REQUIRE(MeshLibrary::LoadFromFile((root / "Robot.gltf").string(), mesh));
	CHECK(mesh.Indices.size() == 3);

	std::error_code ec;
	std::filesystem::remove(root / "Buffers" / "Robot Data.bin", ec);
	CHECK_FALSE(MeshLibrary::LoadAssetFromFile((root / "Robot.gltf").string(), asset));
	std::filesystem::remove_all(root, ec);
}

TEST_CASE("MeshLibrary rejects glTF buffer symlinks outside the model directory") {
	const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
	const std::filesystem::path root = std::filesystem::temp_directory_path() / ("FunkeGltfSymlink_" + std::to_string(suffix));
	const std::filesystem::path modelDirectory = root / "Model";
	std::filesystem::create_directories(modelDirectory);
	const TestModel model;
	REQUIRE(File::WriteAllBytes((root / "Outside.bin").string(), model.Buffer));

	std::error_code ec;
	std::filesystem::create_symlink(root / "Outside.bin", modelDirectory / "Linked.bin", ec);
	if (ec) {
		WARN_MESSAGE(false, "File symlinks are unavailable: ", ec.message());
		std::filesystem::remove_all(root, ec);
		return;
	}
	REQUIRE(File::WriteAllText((modelDirectory / "Robot.gltf").string(), model.Json("Linked.bin")));

	MeshAsset asset;
	CHECK_FALSE(MeshLibrary::LoadAssetFromFile((modelDirectory / "Robot.gltf").string(), asset));
	std::filesystem::remove_all(root, ec);
}

TEST_CASE("Clip play heads loop, clamp and finish") {
	float time = 0.9f;
	CHECK(SkeletalAnimation::AdvanceTime(time, 0.3f, 1.0f, true));
	CHECK(time == doctest::Approx(0.2f));
	time = 0.1f;
	CHECK(SkeletalAnimation::AdvanceTime(time, -0.3f, 1.0f, true));
	CHECK(time == doctest::Approx(0.8f));
	time = 0.9f;
	CHECK_FALSE(SkeletalAnimation::AdvanceTime(time, 0.3f, 1.0f, false));
	CHECK(time == doctest::Approx(1.0f));
	time = 0.5f;
	CHECK(SkeletalAnimation::AdvanceTime(time, 0.0f, 0.0f, true));
	CHECK(time == 0.0f);
}

TEST_CASE("SkinnedMeshRenderer playback cross-fades between clips") {
	const TestModel model;
	const std::string json = model.EmbeddedJson();
	MeshAsset asset;
	REQUIRE(ParseGltf(AsBytes(json), nullptr, asset));
	SkinnedMeshData data = *asset.Skin;
	SkeletalClip second = data.Clips[0];
	second.Name = "Wave";
	second.Duration = 2.0f;
	data.Clips.push_back(second);

	SkinnedMeshRendererComponent renderer;
	CHECK(SkinnedMeshAnimationSystem::ResolveClip(renderer, data) == 0);
	SkinnedMeshAnimationSystem::Play(renderer, &data, "Bend", 0.0f);
	CHECK(renderer.Playing);
	CHECK(renderer.Fade == 1.0f);
	SkinnedMeshAnimationSystem::Step(renderer, &data, 0.25f);
	CHECK(renderer.Time == doctest::Approx(0.25f));

	// Playing the running clip again doesn't restart it.
	SkinnedMeshAnimationSystem::Play(renderer, &data, "Bend", 0.5f);
	CHECK(renderer.Time == doctest::Approx(0.25f));

	SkinnedMeshAnimationSystem::Play(renderer, &data, "Wave", 0.5f);
	CHECK(renderer.Clip == "Wave");
	CHECK(renderer.Time == 0.0f);
	CHECK(renderer.PreviousClip == 0);
	CHECK(renderer.PreviousTime == doctest::Approx(0.25f));
	SkeletalPoseRequest request = SkinnedMeshAnimationSystem::MakePoseRequest(renderer, data);
	CHECK(request.Clip == 1);
	CHECK(request.Fade == 0.0f);

	SkinnedMeshAnimationSystem::Step(renderer, &data, 0.25f);
	CHECK(renderer.Fade == doctest::Approx(0.5f));
	SkinnedMeshAnimationSystem::Step(renderer, &data, 0.25f);
	CHECK(renderer.Fade == 1.0f);
	CHECK(renderer.PreviousClip == -1);
	CHECK(SkinnedMeshAnimationSystem::MakePoseRequest(renderer, data).PreviousClip == -1);

	// A non-looping clip stops on its last frame.
	renderer.Loop = false;
	SkinnedMeshAnimationSystem::Step(renderer, &data, 5.0f);
	CHECK_FALSE(renderer.Playing);
	CHECK(renderer.Time == doctest::Approx(2.0f));

	// Unknown clip names hold the rest pose.
	renderer.Clip = "Missing";
	CHECK(SkinnedMeshAnimationSystem::MakePoseRequest(renderer, data).Clip == -1);
}

TEST_CASE("A finished clip keeps its last frame while a looping clip fades in") {
	const TestModel model;
	const std::string json = model.EmbeddedJson();
	MeshAsset asset;
	REQUIRE(ParseGltf(AsBytes(json), nullptr, asset));
	SkinnedMeshData data = *asset.Skin;
	SkeletalClip idle = data.Clips[0];
	idle.Name = "Idle";
	data.Clips.push_back(idle);
	const float length = data.Clips[0].Duration;

	SkinnedMeshRendererComponent renderer;
	renderer.Loop = false;
	SkinnedMeshAnimationSystem::Play(renderer, &data, "Bend", 0.0f);
	SkinnedMeshAnimationSystem::Step(renderer, &data, length * 0.9f);

	// Scripts set Loop for the next clip first; the outgoing one must not start over because of it.
	renderer.Loop = true;
	SkinnedMeshAnimationSystem::Play(renderer, &data, "Idle", length);
	SkinnedMeshAnimationSystem::Step(renderer, &data, length * 0.4f);
	REQUIRE(renderer.PreviousClip == 0);
	CHECK(renderer.PreviousTime == doctest::Approx(length));

	// The other way round a loop goes on turning.
	SkinnedMeshAnimationSystem::Step(renderer, &data, length * 0.5f);
	renderer.Loop = false;
	SkinnedMeshAnimationSystem::Play(renderer, &data, "Bend", length);
	SkinnedMeshAnimationSystem::Step(renderer, &data, length * 0.3f);
	CHECK(renderer.PreviousTime == doctest::Approx(length * 0.2f));
}

TEST_CASE("Weighted skeletal poses mix any number of clips and match the two-clip crossfade") {
	const TestModel model;
	const std::string json = model.EmbeddedJson();
	MeshAsset asset;
	REQUIRE(ParseGltf(AsBytes(json), nullptr, asset));
	const SkinnedMeshData& data = *asset.Skin;

	// Bend at 0 s (0 degrees) and 1 s (90 degrees) half each: the same 45 degrees as a half-way crossfade.
	SkeletalPoseRequest crossfade;
	crossfade.Clip = 0;
	crossfade.Time = 1.0f;
	crossfade.PreviousClip = 0;
	crossfade.PreviousTime = 0.0f;
	crossfade.Fade = 0.5f;
	SkeletalPoseRequest weighted;
	weighted.BlendCount = 2;
	weighted.Blend[0] = { 0, 0.0f, 0.5f };
	weighted.Blend[1] = { 0, 1.0f, 0.5f };
	const std::vector<MeshVertex> expected = Skin(data, crossfade);
	const std::vector<MeshVertex> actual = Skin(data, weighted);
	REQUIRE(actual.size() == expected.size());
	for (size_t i = 0; i < actual.size(); ++i) CheckNear(PositionOf(actual[i]), PositionOf(expected[i]));
	CheckNear(PositionOf(actual[2]), { -std::sqrt(0.5f), 1.0f + std::sqrt(0.5f), 0.0f });

	SUBCASE("Weights short of 1 blend towards the rest pose") {
		SkeletalPoseRequest partial;
		partial.BlendCount = 1;
		partial.Blend[0] = { 0, 1.0f, 0.5f };
		CheckNear(PositionOf(Skin(data, partial)[2]), PositionOf(expected[2]));
	}
	SUBCASE("Unknown clips and zero weights are skipped") {
		SkeletalPoseRequest skipped = weighted;
		skipped.BlendCount = 4;
		skipped.Blend[2] = { 7, 0.5f, 1.0f };
		skipped.Blend[3] = { 0, 0.5f, 0.0f };
		CheckNear(PositionOf(Skin(data, skipped)[2]), PositionOf(expected[2]));
	}
}

TEST_CASE("An Animator drives a child rig's glTF clips through blend trees and hands it back") {
	constexpr uint64_t k_ModelGuid = 0xB0127001;
	constexpr uint64_t k_ControllerGuid = 0xB0127002;
	struct Cleanup {
		~Cleanup() { MeshLibrary::Invalidate(k_ModelGuid); AnimatorControllerLibrary::Invalidate(k_ControllerGuid); }
	} cleanup;

	const TestModel model;
	const std::string json = model.EmbeddedJson();
	MeshAsset asset;
	REQUIRE(ParseGltf(AsBytes(json), nullptr, asset));
	// "Wave" is a slower copy of "Bend" (90 degrees over 2 s).
	auto data = std::make_shared<SkinnedMeshData>(*asset.Skin);
	SkeletalClip wave = data->Clips[0];
	wave.Name = "Wave";
	wave.Duration = 2.0f;
	for (SkeletalChannel& channel : wave.Channels) for (float& t : channel.Times) t *= 2.0f;
	data->Clips.push_back(wave);
	asset.Skin = data;
	REQUIRE(MeshLibrary::StoreLoadedAsset(k_ModelGuid, "animator-rig-test.gltf", std::move(asset)));

	AnimatorController controller;
	controller.Parameters = { { "Speed", AnimatorParameterType::Float } };
	AnimatorState locomotion;
	locomotion.Name = "Locomotion";
	locomotion.UsesBlendTree = true;
	locomotion.BlendTree.Parameter = "Speed";
	AnimatorBlendMotion bend;
	bend.ModelClip = "Bend";
	AnimatorBlendMotion waveMotion;
	waveMotion.ModelClip = "Wave";
	waveMotion.Threshold = 1.0f;
	locomotion.BlendTree.Motions = { bend, waveMotion };
	AnimatorState broken;
	broken.Name = "Broken";
	broken.ModelClip = "Nope";
	controller.States = { locomotion, broken };
	AnimatorControllerLibrary::Set(k_ControllerGuid, controller);

	auto scene = Scene::CreateDetachedScene("Animator rig");
	Entity root = scene->CreateEmptyEntity();
	root.AddComponent<NameComponent>("Character");
	root.AddComponent<Transform3DComponent>();
	Entity body = scene->CreateEmptyEntity();
	body.AddComponent<NameComponent>("Body");
	body.AddComponent<Transform3DComponent>();
	body.AddComponent<SkinnedMeshRendererComponent>().Model = k_ModelGuid;
	body.SetParent(root);
	AnimatorComponent& animator = root.AddComponent<AnimatorComponent>();
	animator.Controller = k_ControllerGuid;
	auto& renderer = body.GetComponent<SkinnedMeshRendererComponent>();

	AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
	AnimatorRuntime* runtime = animator.Runtime.Get();
	REQUIRE(runtime);
	CHECK(runtime->GetRig() == body.GetHandle());
	CHECK(runtime->GetRigClipNames() == std::vector<std::string>{ "Bend", "Wave" });
	CHECK(renderer.DrivenBy == root.GetHandle());
	REQUIRE(SkinnedMeshAnimationSystem::IsDrivenByAnimator(renderer));
	CHECK(renderer.AnimatorPose.BlendCount == 1);
	CHECK(renderer.AnimatorPose.Blend[0].Clip == 0);
	CHECK(SkinnedMeshAnimationSystem::GetDrawnPose(renderer, *data) == renderer.AnimatorPose);

	// The unknown model clip is reported with the clips the model has.
	const auto& errors = runtime->GetBindingErrors();
	REQUIRE(errors.size() == 1);
	CHECK(errors[0].find("'Nope'") != std::string::npos);
	CHECK(errors[0].find("Bend, Wave") != std::string::npos);

	SUBCASE("Blend trees mix model clips in one shared phase") {
		runtime->SetFloat("Speed", 0.5f);
		// Bend (1 s) and Wave (2 s) half each: one cycle lasts 1.5 s.
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.75f, false);
		const SkeletalPoseRequest& pose = renderer.AnimatorPose;
		REQUIRE(pose.BlendCount == 2);
		CHECK(pose.Blend[0].Clip == 0);
		CHECK(pose.Blend[0].Time == doctest::Approx(0.5f));
		CHECK(pose.Blend[0].Weight == doctest::Approx(0.5f));
		CHECK(pose.Blend[1].Clip == 1);
		CHECK(pose.Blend[1].Time == doctest::Approx(1.0f));
		CHECK(pose.Blend[1].Weight == doctest::Approx(0.5f));
		// Both are at 45 degrees; the mix stays there.
		CheckNear(PositionOf(Skin(*data, pose)[2]), { -std::sqrt(0.5f), 1.0f + std::sqrt(0.5f), 0.0f });
	}
	SUBCASE("A state without model clips keeps the rig's last pose") {
		AnimatorController withEmpty = controller;
		AnimatorState idle;
		idle.Name = "Idle";
		withEmpty.States.push_back(idle);
		AnimatorControllerLibrary::Set(k_ControllerGuid, withEmpty);
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.5f, false);
		const SkeletalPoseRequest before = renderer.AnimatorPose;
		REQUIRE(runtime->Play("Idle", 0.0f));
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.5f, false);
		CHECK(renderer.AnimatorPose == before);
		CHECK(renderer.DrivenBy == root.GetHandle());
	}
	SUBCASE("The renderer plays on its own again once the Animator stops previewing") {
		SkinnedMeshAnimationSystem system;
		animator.ApplyInEditMode = true;
		system.OnPreRender(*scene);
		CHECK(renderer.DrivenBy == root.GetHandle());
		animator.ApplyInEditMode = false;
		system.OnPreRender(*scene);
		CHECK(renderer.DrivenBy == entt::null);
		CHECK_FALSE(SkinnedMeshAnimationSystem::IsDrivenByAnimator(renderer));
	}
	SUBCASE("A controller without model clips releases the rig") {
		AnimatorController plain;
		AnimatorState idle;
		idle.Name = "Idle";
		plain.States = { idle };
		AnimatorControllerLibrary::Set(k_ControllerGuid, plain);
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.1f, false);
		CHECK(runtime->GetRig() == entt::null);
		CHECK(renderer.DrivenBy == entt::null);
	}
	SUBCASE("Model clips round-trip through the controller file") {
		const AnimatorController loaded = AnimatorControllerFromJson(Json::Parse(Json::Stringify(AnimatorControllerToJson(controller))));
		CHECK(loaded == controller);
		CHECK(AnimatorControllerToJson(controller).FindMember("version")->AsIntOr(0) == k_AnimatorControllerFormatVersion);
	}
}

TEST_CASE("Animator layers mask bones of a rig and add on top of the base pose") {
	constexpr uint64_t k_ModelGuid = 0xB0127101;
	constexpr uint64_t k_ControllerGuid = 0xB0127102;
	struct Cleanup {
		~Cleanup() { MeshLibrary::Invalidate(k_ModelGuid); AnimatorControllerLibrary::Invalidate(k_ControllerGuid); }
	} cleanup;

	const TestModel model;
	const std::string json = model.EmbeddedJson();
	MeshAsset asset;
	REQUIRE(ParseGltf(AsBytes(json), nullptr, asset));
	// "Bent" holds Spine at 90 degrees (the end of "Bend").
	auto data = std::make_shared<SkinnedMeshData>(*asset.Skin);
	SkeletalClip bent = data->Clips[0];
	bent.Name = "Bent";
	for (SkeletalChannel& channel : bent.Channels) channel.Values[0] = channel.Values[1];
	data->Clips.push_back(bent);
	asset.Skin = data;
	REQUIRE(MeshLibrary::StoreLoadedAsset(k_ModelGuid, "animator-layer-test.gltf", std::move(asset)));

	auto stateOf = [](const char* name, const char* clip, float speed = 1.0f) {
		AnimatorState state;
		state.Name = name;
		state.ModelClip = clip;
		state.Speed = speed;
		return state;
	};
	AnimatorController controller;
	// The base holds the rest pose: Bend frozen at its first frame.
	controller.States = { stateOf("Rest", "Bend", 0.0f) };
	AnimatorLayer upper;
	upper.Name = "Upper";
	upper.States = { stateOf("Bent", "Bent") };
	controller.Layers = { upper };

	auto scene = Scene::CreateDetachedScene("Animator rig layers");
	Entity root = scene->CreateEmptyEntity();
	root.AddComponent<NameComponent>("Character");
	root.AddComponent<Transform3DComponent>();
	root.AddComponent<SkinnedMeshRendererComponent>().Model = k_ModelGuid;
	AnimatorComponent& animator = root.AddComponent<AnimatorComponent>();
	animator.Controller = k_ControllerGuid;
	auto& renderer = root.GetComponent<SkinnedMeshRendererComponent>();
	auto top = [&]() { return PositionOf(Skin(*data, renderer.AnimatorPose)[2]); };
	auto run = [&](const AnimatorController& c, float dt = 0.0f) {
		AnimatorControllerLibrary::Set(k_ControllerGuid, c);
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, dt, false);
	};
	const float h = std::sqrt(0.5f);

	SUBCASE("A bone in the mask brings its children along") {
		controller.Layers[0].Mask.Bones = { "Hip" };
		run(controller);
		REQUIRE(renderer.AnimatorPose.LayerCount == 1);
		CheckNear(top(), { -1.0f, 1.0f, 0.0f });
		CHECK(animator.Runtime.Get()->GetBindingErrors().empty());
	}
	SUBCASE("Bones outside the mask keep the base pose") {
		controller.Layers[0].Mask.Bones = { "Body" };
		run(controller);
		CheckNear(top(), { 0.0f, 2.0f, 0.0f });
	}
	SUBCASE("The layer weight blends the override") {
		controller.Layers[0].Weight = 0.5f;
		run(controller);
		CheckNear(top(), { -h, 1.0f + h, 0.0f });
	}
	SUBCASE("An additive layer adds the clip's change from its first frame") {
		// Base bent by 90 degrees, plus half of Bend (0 -> 45 degrees) on top: 135 degrees.
		controller.States = { stateOf("Bent", "Bent") };
		controller.Layers[0].Blending = AnimatorLayerBlending::Additive;
		controller.Layers[0].States = { stateOf("Bend", "Bend") };
		run(controller, 0.5f);
		CheckNear(top(), { -h, 1.0f - h, 0.0f });
	}
	SUBCASE("Unknown mask bones are reported") {
		controller.Layers[0].Mask.Bones = { "Spine", "Tail" };
		run(controller);
		const auto& errors = animator.Runtime.Get()->GetBindingErrors();
		REQUIRE(errors.size() == 1);
		CHECK(errors[0].find("mask bone 'Tail'") != std::string::npos);
		CheckNear(top(), { -1.0f, 1.0f, 0.0f });
	}
}

TEST_CASE("Bone queries use current ancestor transforms without propagating the whole scene") {
	constexpr uint64_t modelGuid = 0xB0123456;
	struct QueryScope {
		~QueryScope() { ScriptEngine::SetScene(nullptr); MeshLibrary::Invalidate(modelGuid); }
	} scope;
	const TestModel model;
	MeshAsset asset;
	const std::string json = model.EmbeddedJson();
	REQUIRE(ParseGltf(AsBytes(json), nullptr, asset));
	const auto skin = asset.Skin;
	REQUIRE(MeshLibrary::StoreLoadedAsset(modelGuid, "bone-query-test.gltf", std::move(asset)));
	auto scene = Scene::CreateDetachedScene("Bone query");
	ScriptEngine::SetScene(scene.get());
	Entity parent = scene->CreateEmptyEntity();
	parent.AddComponent<Transform3DComponent>();
	Entity bridge = scene->CreateEmptyEntity();
	bridge.SetParent(parent);
	Entity actor = scene->CreateEmptyEntity();
	actor.AddComponent<Transform3DComponent>().Position = { 1.0f, 2.0f, 3.0f };
	actor.AddComponent<SkinnedMeshRendererComponent>().Model = modelGuid;
	actor.SetParent(bridge);
	Entity unrelated = scene->CreateEmptyEntity();
	unrelated.AddComponent<Transform3DComponent>();
	Transform3DHierarchySystem::Propagate(*scene);
	unrelated.GetComponent<Transform3DComponent>().Position.x = 999.0f;
	auto& parentTransform = parent.GetComponent<Transform3DComponent>();
	parentTransform.Position = { 10.0f, 20.0f, 30.0f };
	parentTransform.Rotation = { 20.0f, 45.0f, 90.0f };
	parentTransform.Scale = { 2.0f, 3.0f, 4.0f };
	auto& renderer = actor.GetComponent<SkinnedMeshRendererComponent>();
	renderer.Time = 1.0f;
	renderer.PoseHeld = true;
	renderer.HeldClip = 0;
	renderer.HeldTime = 0.25f;

	NativeBindings bindings{};
	ScriptBindings::PopulateNativeBindings(bindings);
	REQUIRE(bindings.SkinnedMeshRenderer_GetBone);
	const uint64_t id = scene->GetEntityPersistentID(actor.GetHandle());
	float values[9]{};
	auto checkBone = [&](float poseTime) {
		REQUIRE(bindings.SkinnedMeshRenderer_GetBone(id, "Spine", values, 9) == 1);
		std::vector<glm::mat4> nodes;
		SkeletalAnimation::EvaluatePose(*skin, { 0, poseTime }, nodes);
		const glm::mat4 expected = parent.GetComponent<Transform3DComponent>().GetLocalMatrix()
			* actor.GetComponent<Transform3DComponent>().GetLocalMatrix() * nodes[skin->FindNode("Spine")];
		CheckNear({ values[0], values[1], values[2] }, glm::vec3(expected[3]));
		CheckNear({ values[3], values[4], values[5] }, glm::normalize(-glm::vec3(expected[2])));
		CheckNear({ values[6], values[7], values[8] }, glm::normalize(glm::vec3(expected[1])));
		CHECK(unrelated.GetComponent<Transform3DComponent>().WorldMatrix[3].x == 0.0f);
	};
	checkBone(0.25f);
	parentTransform.Position.x += 7.0f;
	actor.GetComponent<Transform3DComponent>().Position.y -= 4.0f;
	renderer.PoseHeld = false;
	checkBone(1.0f);
	CHECK(bindings.SkinnedMeshRenderer_GetBone(id, "Missing", values, 9) == 0);
	CHECK(bindings.SkinnedMeshRenderer_GetBone(id, nullptr, values, 9) == 0);
}

TEST_CASE("SkinnedMeshRenderer JSON round-trips its fields and conflicts with MeshRenderer") {
	ComponentRegistry registry;
	RegisterBuiltInComponents(registry);
	const ComponentInfo* info = registry.FindBySerializedName("SkinnedMeshRenderer");
	REQUIRE(info);
	CHECK(info->displayName == "Skinned Mesh Renderer");
	auto scene = Scene::CreateDetachedScene("SkinnedSerialization");
	Entity source = scene->CreateEmptyEntity();
	source.AddComponent<NameComponent>("Src");
	auto& renderer = source.AddComponent<SkinnedMeshRendererComponent>();
	renderer.Model = 18446744073709551557ull;
	renderer.Material = 9223372036854775901ull;
	renderer.Color = Color(0.5f, 0.25f, 1.0f, 1.0f);
	renderer.CastShadows = false;
	renderer.Clip = "Run";
	renderer.Speed = -1.5f;
	renderer.Loop = false;
	renderer.PlayOnAwake = false;
	renderer.PreviewInEditMode = true;
	renderer.Time = 3.0f;

	Entity target = scene->CreateEmptyEntity();

	target.AddComponent<NameComponent>("Dst");
	target.AddComponent<SkinnedMeshRendererComponent>();
	info->deserialize(target, Json::Parse(Json::Stringify(info->serialize(source))));
	const auto& loaded = target.GetComponent<SkinnedMeshRendererComponent>();
	CHECK(loaded.Model == renderer.Model);
	CHECK(loaded.Material == renderer.Material);
	CHECK(loaded.Color.g == doctest::Approx(0.25f));
	CHECK_FALSE(loaded.CastShadows);
	CHECK(loaded.Clip == "Run");
	CHECK(loaded.Speed == doctest::Approx(-1.5f));
	CHECK_FALSE(loaded.Loop);
	CHECK_FALSE(loaded.PlayOnAwake);
	CHECK(loaded.PreviewInEditMode);
	// Runtime state isn't saved.
	CHECK(loaded.Time == 0.0f);

	// Reset Component (deserialize from {}) restores the defaults.
	info->deserialize(target, Json::Value::MakeObject());
	CHECK(target.GetComponent<SkinnedMeshRendererComponent>().Clip.empty());
	CHECK(target.GetComponent<SkinnedMeshRendererComponent>().Speed == 1.0f);

	Entity meshEntity = scene->CreateEmptyEntity();

	meshEntity.AddComponent<NameComponent>("Mesh");
	meshEntity.AddComponent<MeshRendererComponent>();
	CHECK(registry.HasConflict(meshEntity, typeid(SkinnedMeshRendererComponent)));
}

TEST_CASE("Backlog skin normals remain perpendicular under nonuniform scale") {
	SkinnedMeshData data;
	MeshVertex vertex{};
	vertex.Normal[0] = vertex.Normal[1] = 0.70710678f;
	data.BindVertices.push_back(vertex);
	data.VertexJoints.push_back({0,0,0,0});
	data.VertexWeights.push_back(glm::vec4(1,0,0,0));
	glm::mat4 scale(1.0f);
	scale[0][0] = 2.0f;
	std::vector<MeshVertex> output;
	SkeletalAnimation::SkinVertices(data, {scale}, output);
	REQUIRE(output.size() == 1);
	const glm::vec3 normal(output[0].Normal[0], output[0].Normal[1], output[0].Normal[2]);
	CHECK(glm::dot(normal, glm::vec3(2,-1,0)) == doctest::Approx(0).epsilon(1e-5));
	CHECK(glm::length(normal) == doctest::Approx(1));
}

TEST_CASE("Backlog glTF rejects overflowing offsets and unsupported strides") {
	TestModel model;
	const std::string valid = model.EmbeddedJson();
	for (const std::string field : {"\"byteStride\":9223372036854775807,", "\"byteOffset\":9223372036854775807,"}) {
		std::string invalid = valid;
		const auto pos = invalid.find("\"bufferView\":0,");
		REQUIRE(pos != std::string::npos);
		if (field.starts_with("\"byteStride")) {
			const auto view = invalid.find("\"buffer\":0,");
			invalid.insert(view, field);
		} else invalid.insert(pos, field);
		MeshAsset asset;
		std::string error;
		CHECK_FALSE(ParseGltf(AsBytes(invalid), nullptr, asset, &error));
		CHECK_FALSE(error.empty());
	}
}

TEST_CASE("Backlog glTF rejects boundary ranges and preserves interleaved accessor data") {
	TestModel model;
	const auto valid = model.EmbeddedJson();
	for (bool inView : {false, true}) for (const char* field : {"byteOffset", "byteLength", "count", "byteStride"}) {
		if (inView != (std::string(field) == "byteLength" || std::string(field) == "byteStride")) continue;
		for (int64_t value : {int64_t(-1), int64_t(4294967295ULL), std::numeric_limits<int64_t>::max()}) {
			auto json = Json::Parse(valid);
			auto& object = json.FindMember(inView ? "bufferViews" : "accessors")->GetArray()[0];
			if (auto* existing = object.FindMember(field)) *existing = Json::Value(value);
			else object.AddMember(field, value);
			MeshAsset asset;
			std::string error;
			CHECK_FALSE(ParseGltf(AsBytes(Json::Stringify(json)), nullptr, asset, &error));
			CHECK_FALSE(error.empty());
		}
	}
	MeshAsset packed;
	REQUIRE(ParseGltf(AsBytes(valid), nullptr, packed));
	std::vector<uint8_t> interleaved;
	for (size_t vertex = 0; vertex < 3; ++vertex) {
		interleaved.insert(interleaved.end(), model.Buffer.begin() + vertex * 12, model.Buffer.begin() + (vertex + 1) * 12);
		interleaved.insert(interleaved.end(), 4, 0x5a);
	}
	interleaved.insert(interleaved.end(), model.Buffer.begin() + 36, model.Buffer.end());
	model.Buffer = std::move(interleaved);
	auto json = Json::Parse(model.EmbeddedJson());
	auto& views = json.FindMember("bufferViews")->GetArray();
	*views[0].FindMember("byteLength") = Json::Value(48);
	views[0].AddMember("byteStride", 16);
	for (size_t i = 1; i < views.size(); ++i) {
		auto* offset = views[i].FindMember("byteOffset");
		*offset = Json::Value(offset->AsInt64Or(0) + 12);
	}
	MeshAsset result;
	REQUIRE(ParseGltf(AsBytes(Json::Stringify(json)), nullptr, result));
	REQUIRE(result.Data.Vertices.size() == packed.Data.Vertices.size());
	CHECK(result.Data.Indices == packed.Data.Indices);
	for (size_t i = 0; i < result.Data.Vertices.size(); ++i) for (int axis = 0; axis < 3; ++axis) {
		CHECK(result.Data.Vertices[i].Position[axis] == packed.Data.Vertices[i].Position[axis]);
		CHECK(result.Data.Vertices[i].Normal[axis] == doctest::Approx(packed.Data.Vertices[i].Normal[axis]));
	}
}

TEST_CASE("Stored node matrices are found for the same model and pose only") {
	auto makeModel = [] {
		auto data = std::make_shared<SkinnedMeshData>();
		data->Nodes.resize(1);
		return std::shared_ptr<const SkinnedMeshData>(data);
	};
	auto model = makeModel();
	const auto other = makeModel();
	SkeletalPoseRequest pose;
	pose.BlendCount = 1;
	pose.Blend[0] = { 0, 0.25f, 1.0f };
	const std::vector<glm::mat4> nodes{ glm::translate(glm::mat4(1.0f), glm::vec3(1, 2, 3)) };
	SkeletalAnimation::StoreNodeMatrices(model, pose, nodes);

	std::vector<glm::mat4> found;
	glm::mat4 node(1.0f);
	CHECK(SkeletalAnimation::FindNodeMatrices(model, pose, found));
	CHECK(found == nodes);
	CHECK(SkeletalAnimation::FindNodeMatrix(model, pose, 0, node));
	CHECK(node == nodes[0]);
	CHECK_FALSE(SkeletalAnimation::FindNodeMatrix(model, pose, 1, node));
	CHECK_FALSE(SkeletalAnimation::FindNodeMatrices(other, pose, found));
	// Not part of the slot's hash: only the full comparison tells these apart.
	SkeletalPoseRequest moved = pose;
	moved.RootMotionNode = 0;
	moved.RootMotionAxes = RootMotionAxis::XZ;
	CHECK_FALSE(SkeletalAnimation::FindNodeMatrices(model, moved, found));
	moved = pose;
	moved.Blend[0].Time = 0.5f;
	CHECK_FALSE(SkeletalAnimation::FindNodeMatrices(model, moved, found));
	moved = pose;
	moved.Time = -0.0f;
	CHECK(SkeletalAnimation::FindNodeMatrices(model, moved, found));

	// A crowd in step: the same clips at the same time, only a layer is mixed differently. Each keeps its own slot.
	int kept = 0;
	const auto crowd = [&](int i) {
		SkeletalPoseRequest one = pose;
		one.LayerCount = 1;
		one.Layers[0].BlendCount = 1;
		one.Layers[0].Weight = 1.0f;
		one.Layers[0].Blend[0] = { 1, 0.1f, 0.05f * static_cast<float>(i + 1) };
		return one;
	};
	for (int i = 0; i < 10; ++i) SkeletalAnimation::StoreNodeMatrices(model, crowd(i), nodes);
	for (int i = 0; i < 10; ++i) kept += SkeletalAnimation::FindNodeMatrices(model, crowd(i), found);
	CHECK(kept >= 8);
}
