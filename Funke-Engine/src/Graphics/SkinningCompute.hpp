#pragma once
#include "Graphics/SkeletalAnimation.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Funke::SkinningCompute {

	inline constexpr uint32_t k_WorkgroupSize = 64;

	struct Vertex {
		float Position[4];
		float Normal[4];
		uint32_t Joints[4];
		float Weights[4];
		float UV[2];
		uint32_t MorphFirst;
		uint32_t MorphCount;
		float Tangent[4];
	};
	static_assert(sizeof(Vertex) == 96 && offsetof(Vertex, UV) == 64);
	static_assert(sizeof(MeshVertex) == 48 && offsetof(MeshVertex, Normal) == 12 && offsetof(MeshVertex, UV) == 24);

	inline bool FitsLimits(uint64_t vertices, uint64_t joints, uint64_t maxBindingSize, uint64_t maxBufferSize, uint32_t maxWorkgroups) {
		const uint64_t limit = std::min(maxBindingSize, maxBufferSize);
		return vertices > 0 && joints > 0 && vertices <= limit / sizeof(Vertex) && joints <= limit / sizeof(glm::mat4)
			&& (vertices + k_WorkgroupSize - 1) / k_WorkgroupSize <= maxWorkgroups;
	}

	inline constexpr uint64_t k_MorphWeightBytes = k_MaxMorphTargets * sizeof(float);
	static_assert(k_MaxMorphTargets == 1024);

	inline bool MorphsFitLimits(const SkinnedMeshData& data, uint64_t maxBindingSize, uint64_t maxBufferSize) {
		return data.MorphTargets.size() <= k_MaxMorphTargets
			&& data.MorphDeltas.size() <= std::min(maxBindingSize, maxBufferSize) / sizeof(MorphDelta);
	}

	inline bool PackVertices(const SkinnedMeshData& data, std::vector<Vertex>& out) {
		const size_t count = data.BindVertices.size();
		if (data.VertexJoints.size() < count || data.VertexWeights.size() < count) return false;
		out.resize(count);
		for (size_t i = 0; i < count; ++i) {
			const MeshVertex& source = data.BindVertices[i];
			Vertex& vertex = out[i];
			vertex = {};
			std::copy_n(source.Position, 3, vertex.Position);
			vertex.Position[3] = 1.0f;
			std::copy_n(source.Normal, 3, vertex.Normal);
			std::copy_n(source.UV, 2, vertex.UV);
			std::copy_n(source.Tangent, 4, vertex.Tangent);
			if (i < data.VertexMorphs.size()) {
				vertex.MorphFirst = data.VertexMorphs[i].First;
				vertex.MorphCount = data.VertexMorphs[i].Count;
			}
			for (int k = 0; k < 4; ++k) {
				vertex.Joints[k] = data.VertexJoints[i][k];
				vertex.Weights[k] = data.VertexWeights[i][k];
			}
		}
		return true;
	}

	// Scalar output matches MeshVertex's packed vertex layout for every existing draw pipeline.
	inline constexpr const char* k_Shader = R"WGSL(
struct SkinVertex {
    position: vec4<f32>,
    normal: vec4<f32>,
    joints: vec4<u32>,
    weights: vec4<f32>,
    uv: vec2<f32>,
    morph: vec2<u32>,
    tangent: vec4<f32>,
};
@group(0) @binding(0) var<storage, read> source: array<SkinVertex>;
@group(0) @binding(1) var<storage, read> joints: array<mat4x4<f32>>;
@group(0) @binding(2) var<storage, read_write> output: array<f32>;
//MORPH_BINDINGS

@compute @workgroup_size(64)
fn skin(@builtin(global_invocation_id) id: vec3<u32>) {
    if (id.x >= arrayLength(&source)) { return; }
    var vertex = source[id.x];
    //MORPH_APPLY
    let identity = mat4x4<f32>(vec4<f32>(1, 0, 0, 0), vec4<f32>(0, 1, 0, 0),
        vec4<f32>(0, 0, 1, 0), vec4<f32>(0, 0, 0, 1));
    var matrix = mat4x4<f32>();
    for (var k = 0u; k < 4u; k++) {
        let weight = vertex.weights[k];
        if (weight == 0.0) { continue; }
        var joint = identity;
        if (vertex.joints[k] < arrayLength(&joints)) { joint = joints[vertex.joints[k]]; }
        matrix += weight * joint;
    }
    let position = (matrix * vertex.position).xyz;
    let cofactor = mat3x3<f32>(cross(matrix[1].xyz, matrix[2].xyz),
        cross(matrix[2].xyz, matrix[0].xyz), cross(matrix[0].xyz, matrix[1].xyz));
    var normal = cofactor * vertex.normal.xyz;
    if (dot(matrix[0].xyz, cofactor[0]) < 0.0) { normal = -normal; }
    let magnitude = length(normal);
    if (magnitude > 1e-12) { normal /= magnitude; }
    else { normal = vec3<f32>(0, 1, 0); }
    var tangent = (matrix * vec4<f32>(vertex.tangent.xyz, 0.0)).xyz;
    tangent -= normal * dot(normal, tangent);
    let tangentLength = length(tangent);
    var handedness = 0.0;
    if (tangentLength > 1e-12) {
        tangent /= tangentLength;
        handedness = vertex.tangent.w * select(1.0, -1.0, dot(matrix[0].xyz, cofactor[0]) < 0.0);
    }
    let base = id.x * 12u;
    output[base] = position.x;
    output[base + 1u] = position.y;
    output[base + 2u] = position.z;
    output[base + 3u] = normal.x;
    output[base + 4u] = normal.y;
    output[base + 5u] = normal.z;
    output[base + 6u] = vertex.uv.x;
    output[base + 7u] = vertex.uv.y;
    output[base + 8u] = tangent.x;
    output[base + 9u] = tangent.y;
    output[base + 10u] = tangent.z;
    output[base + 11u] = handedness;
}
)WGSL";

	// k_Shader plus morph targets, applied to the bind vertex before the joints. A separate pipeline, so models without
	// targets keep working on devices with only three storage buffers per stage.
	inline std::string MorphShader() {
		std::string code = k_Shader;
		auto replace = [&code](std::string_view marker, std::string_view text) { code.replace(code.find(marker), marker.size(), text); };
		replace("//MORPH_BINDINGS", R"WGSL(
struct MorphDelta { slot: u32, position: array<f32, 3>, normal: array<f32, 3>, tangent: array<f32, 3> };
@group(0) @binding(3) var<storage, read> morphs: array<MorphDelta>;
@group(0) @binding(4) var<uniform> morphWeights: array<vec4<f32>, 256>;
)WGSL");
		replace("//MORPH_APPLY", R"WGSL(
    for (var i = vertex.morph.x; i < vertex.morph.x + vertex.morph.y; i++) {
        let slot = morphs[i].slot;
        let weight = morphWeights[slot >> 2u][slot & 3u];
        if (weight == 0.0) { continue; }
        let p = morphs[i].position;
        let n = morphs[i].normal;
        let t = morphs[i].tangent;
        vertex.position += weight * vec4<f32>(p[0], p[1], p[2], 0.0);
        vertex.normal += weight * vec4<f32>(n[0], n[1], n[2], 0.0);
        vertex.tangent += weight * vec4<f32>(t[0], t[1], t[2], 0.0);
    }
)WGSL");
		return code;
	}
}
