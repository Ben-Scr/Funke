#pragma once
#include "Core/Export.hpp"
#include "Graphics/PrimitiveMesh.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {

	struct SkeletonNode {
		std::string Name;
		int32_t Parent = -1;
		glm::vec3 Translation{ 0.0f };
		glm::quat Rotation{ 1.0f, 0.0f, 0.0f, 0.0f };
		glm::vec3 Scale{ 1.0f };
	};

	// What a vertex weight refers to: the node's posed model-space matrix times InverseBind.
	// Rigid (unskinned) parts use their own node with an identity InverseBind.
	struct SkinJoint {
		uint32_t Node = 0;
		glm::mat4 InverseBind{ 1.0f };
		// Bind-space box of the vertices this joint moves (filled by ComputeJointBounds); Min > Max when it moves none.
		glm::vec3 BoundsMin{ 1.0f };
		glm::vec3 BoundsMax{ -1.0f };
	};

	enum class KeyframeInterpolation : uint8_t { Linear, Step, CubicSpline };
	enum class AnimatedProperty : uint8_t { Translation, Rotation, Scale };

	struct SkeletalChannel {
		uint32_t Node = 0;
		AnimatedProperty Property = AnimatedProperty::Translation;
		KeyframeInterpolation Interpolation = KeyframeInterpolation::Linear;
		std::vector<float> Times;
		// xyz (w unused) or a quaternion as xyzw; CubicSpline stores in-tangent, value, out-tangent per key.
		std::vector<glm::vec4> Values;
	};

	struct SkeletalClip {
		std::string Name;
		float Duration = 0.0f;
		std::vector<SkeletalChannel> Channels;
	};

	struct NodePose {
		glm::vec3 Translation{ 0.0f };
		glm::quat Rotation{ 1.0f, 0.0f, 0.0f, 0.0f };
		glm::vec3 Scale{ 1.0f };
	};

	// Skeleton, bind-space vertices and clips of an imported model; vertices and indices line up with MeshAsset::Data.
	struct FUNKE_API SkinnedMeshData {
		std::vector<SkeletonNode> Nodes;
		// Parents before children.
		std::vector<uint32_t> NodeOrder;
		std::vector<SkinJoint> Joints;
		std::vector<MeshVertex> BindVertices;
		std::vector<std::array<uint16_t, 4>> VertexJoints;
		std::vector<glm::vec4> VertexWeights;
		std::vector<SkeletalClip> Clips;
		bool JointBoundsValid = false;
		float BoundsWeightSumMin = 1.0f;
		float BoundsWeightSumMax = 1.0f;

		int FindClip(std::string_view name) const;
		int FindNode(std::string_view name) const;
	};

	struct SkeletalClipSample {
		int Clip = -1;
		float Time = 0.0f;
		float Weight = 0.0f;

		bool operator==(const SkeletalClipSample&) const = default;
	};

	// An Animator layer on top of the base pose: its clips mixed by their weights (summing to 1), applied by Weight to
	// the nodes NodeMask allows.
	struct SkeletalLayerRequest {
		static constexpr int k_MaxBlend = 8;

		uint8_t BlendCount = 0;
		std::array<SkeletalClipSample, k_MaxBlend> Blend{};
		float Weight = 0.0f;
		// Adds each clip's change from its first frame instead of replacing the pose.
		bool Additive = false;
		// One entry per model node, nonzero = the layer moves it; null = all nodes. Shared, so equal masks compare equal.
		std::shared_ptr<const std::vector<uint8_t>> NodeMask;

		bool operator==(const SkeletalLayerRequest&) const = default;
	};

	// Which clips a pose blends: Clip at Time, cross-faded from PreviousClip at PreviousTime while Fade < 1.
	// With BlendCount > 0 (an Animator's crossfades and blend trees) it is the weighted mix of Blend[0..BlendCount)
	// instead, and the fields above are ignored; Layers[0..LayerCount) then apply on top in order.
	struct SkeletalPoseRequest {
		static constexpr int k_MaxBlend = 8;
		static constexpr int k_MaxLayers = 4;

		int Clip = -1;
		float Time = 0.0f;
		int PreviousClip = -1;
		float PreviousTime = 0.0f;
		float Fade = 1.0f;
		uint8_t BlendCount = 0;
		// Entries past BlendCount stay default, so equal poses compare equal (the renderer skips re-skinning them).
		std::array<SkeletalClipSample, k_MaxBlend> Blend{};
		uint8_t LayerCount = 0;
		std::array<SkeletalLayerRequest, k_MaxLayers> Layers{};

		bool operator==(const SkeletalPoseRequest&) const = default;
	};

	namespace SkeletalAnimation {
		FUNKE_API void RestPose(const SkinnedMeshData& data, std::vector<NodePose>& outPose);
		// Overwrites the properties the clip animates; time is clamped to [0, Duration].
		FUNKE_API void SampleClip(const SkeletalClip& clip, float time, std::vector<NodePose>& pose);
		// pose = mix(pose, other, weight); rotations take the shortest arc.
		FUNKE_API void Blend(std::vector<NodePose>& pose, const std::vector<NodePose>& other, float weight);
		FUNKE_API void ComputeNodeMatrices(const SkinnedMeshData& data, const std::vector<NodePose>& pose, std::vector<glm::mat4>& outModel);
		FUNKE_API void ComputeJointMatrices(const SkinnedMeshData& data, const std::vector<glm::mat4>& nodeModel, std::vector<glm::mat4>& outJoints);
		FUNKE_API void SkinVertices(const SkinnedMeshData& data, const std::vector<glm::mat4>& joints, std::vector<MeshVertex>& outVertices);

		FUNKE_API void ComputeJointBounds(SkinnedMeshData& data);
		// False when bounds cannot safely cover the pose; callers must then disable culling.
		FUNKE_API bool PosedBounds(const SkinnedMeshData& data, const std::vector<glm::mat4>& joints, glm::vec3& outMin, glm::vec3& outMax);

		// Rest pose, clip sampling and cross-fade in one call; out-of-range clips sample as the rest pose.
		FUNKE_API void EvaluatePose(const SkinnedMeshData& data, const SkeletalPoseRequest& request, std::vector<glm::mat4>& outNodeModel);
		FUNKE_API void EvaluatePose(const SkinnedMeshData& data, const SkeletalPoseRequest& request, std::vector<glm::mat4>& outNodeModel,
			std::vector<NodePose>& poseScratch, std::vector<NodePose>& previousScratch);

		// Advances a looping or clamped play head; returns false once a non-looping clip has reached its end.
		FUNKE_API bool AdvanceTime(float& time, float delta, float duration, bool loop);
	}

}
