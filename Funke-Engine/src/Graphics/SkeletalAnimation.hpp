#pragma once
#include "Core/Export.hpp"
#include "Graphics/PrimitiveMesh.hpp"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <span>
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

	// Animated weights of MorphTargets[FirstTarget, FirstTarget + TargetCount).
	struct MorphChannel {
		uint32_t FirstTarget = 0;
		uint32_t TargetCount = 0;
		KeyframeInterpolation Interpolation = KeyframeInterpolation::Linear;
		std::vector<float> Times;
		// TargetCount weights per key; CubicSpline stores all in-tangents, all values, all out-tangents per key.
		std::vector<float> Values;
	};

	struct SkeletalClip {
		std::string Name;
		float Duration = 0.0f;
		std::vector<SkeletalChannel> Channels;
		std::vector<MorphChannel> MorphChannels;
	};

	// One blend shape of one mesh node. Parts of a face split over several nodes repeat the name.
	struct MorphTarget {
		std::string Name;
		uint32_t Node = 0;
		float DefaultWeight = 0.0f;
	};

	// Change of one vertex at weight 1, in bind space. Uploaded as is: scalars only.
	struct MorphDelta {
		uint32_t Target = 0;
		float Position[3]{};
		float Normal[3]{};
		float Tangent[3]{};
	};
	static_assert(sizeof(MorphDelta) == 40);

	struct VertexMorphDelta {
		uint32_t Vertex = 0;
		MorphDelta Delta;
	};

	struct MorphRange {
		uint32_t First = 0;
		uint32_t Count = 0;
	};

	// Range of a target's position deltas (always including zero) over the vertices one joint moves.
	struct MorphJointBounds {
		uint32_t Joint = 0;
		uint32_t Target = 0;
		glm::vec3 Min{ 0.0f };
		glm::vec3 Max{ 0.0f };
	};

	struct MorphWeight {
		uint32_t Target = 0;
		float Weight = 0.0f;

		bool operator==(const MorphWeight&) const = default;
	};

	// The compute path keeps the weights in one uniform block of this many floats.
	inline constexpr size_t k_MaxMorphTargets = 1024;
	inline constexpr size_t k_MaxMorphDeltas = size_t(4) * 1024 * 1024;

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
		std::vector<MorphTarget> MorphTargets;
		// Grouped by vertex; VertexMorphs is shorter than BindVertices when the last vertices have none.
		std::vector<MorphDelta> MorphDeltas;
		std::vector<MorphRange> VertexMorphs;
		// Sorted by joint (filled by ComputeJointBounds).
		std::vector<MorphJointBounds> MorphBounds;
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
		// Root motion: RootMotionAxes (RootMotionAxis bits) of RootMotionNode are taken out of the final pose.
		int32_t RootMotionNode = -1;
		uint8_t RootMotionAxes = 0;
		// Replace the clips' (or default) weights of these targets.
		std::vector<MorphWeight> MorphWeights;

		bool operator==(const SkeletalPoseRequest&) const = default;
	};

	// Serialized as its integer value; append only.
	enum class RootMotionMode : uint8_t {
		// The root bone moves in the pose as authored.
		Off = 0,
		// Extracted from the pose and moves the entity: a Character Controller 3D or Rigidbody 3D on it or a parent,
		// else the driving Animator's entity, else the renderer's own.
		Apply = 1,
		// Extracted and handed to scripts (RootMotionDelta each fixed step); nothing moves by itself.
		Script = 2,
		// Extracted and dropped: the clip plays on the spot.
		InPlace = 3
	};

	namespace RootMotionAxis {
		inline constexpr uint8_t XZ = 1;
		inline constexpr uint8_t Y = 2;
		inline constexpr uint8_t Yaw = 4;
	}

	// Root motion over some playback, in model space: Translation in the facing at its start, then Yaw (radians about +Y).
	struct FUNKE_API RootMotionDelta {
		glm::vec3 Translation{ 0.0f };
		float Yaw = 0.0f;

		// This motion followed by next.
		void Append(const RootMotionDelta& next);
		// The same motion played backwards.
		RootMotionDelta Inverse() const;
		// Removes and returns the first share (0..1) of this motion; what stays is the rest, from where that share ends.
		RootMotionDelta TakeShare(float share);
		// Weighted mix of two motions over the same time (a cross-fade).
		static RootMotionDelta Mix(const RootMotionDelta& a, const RootMotionDelta& b, float weightB);
		bool IsZero() const { return Yaw == 0.0f && Translation == glm::vec3(0.0f); }
		bool operator==(const RootMotionDelta&) const = default;
	};

	namespace SkeletalAnimation {
		FUNKE_API void RestPose(const SkinnedMeshData& data, std::vector<NodePose>& outPose);
		// Overwrites the properties the clip animates; time is clamped to [0, Duration].
		FUNKE_API void SampleClip(const SkeletalClip& clip, float time, std::vector<NodePose>& pose);
		// pose = mix(pose, other, weight); rotations take the shortest arc.
		FUNKE_API void Blend(std::vector<NodePose>& pose, const std::vector<NodePose>& other, float weight);
		FUNKE_API void ComputeNodeMatrices(const SkinnedMeshData& data, const std::vector<NodePose>& pose, std::vector<glm::mat4>& outModel);
		FUNKE_API void ComputeJointMatrices(const SkinnedMeshData& data, const std::vector<glm::mat4>& nodeModel, std::vector<glm::mat4>& outJoints);
		// Morphs, then skins. Targets past the end of morphWeights use their default weight.
		FUNKE_API void SkinVertices(const SkinnedMeshData& data, const std::vector<glm::mat4>& joints, std::vector<MeshVertex>& outVertices,
			std::span<const float> morphWeights = {});
		// Adds the deltas of vertices [firstVertex, firstVertex + vertexCount), which must follow all earlier ones.
		FUNKE_API void AppendMorphDeltas(SkinnedMeshData& data, uint32_t firstVertex, uint32_t vertexCount, std::span<const VertexMorphDelta> deltas);
		// One weight per morph target for the same clip mix EvaluatePose poses; not clamped to 0..1.
		FUNKE_API void EvaluateMorphWeights(const SkinnedMeshData& data, const SkeletalPoseRequest& request, std::vector<float>& outWeights);

		FUNKE_API void ComputeJointBounds(SkinnedMeshData& data);
		// False when bounds cannot safely cover the pose; callers must then disable culling.
		FUNKE_API bool PosedBounds(const SkinnedMeshData& data, const std::vector<glm::mat4>& joints, glm::vec3& outMin, glm::vec3& outMax,
			std::span<const float> morphWeights = {});

		// Rest pose, clip sampling and cross-fade in one call; out-of-range clips sample as the rest pose.
		FUNKE_API void EvaluatePose(const SkinnedMeshData& data, const SkeletalPoseRequest& request, std::vector<glm::mat4>& outNodeModel);
		FUNKE_API void EvaluatePose(const SkinnedMeshData& data, const SkeletalPoseRequest& request, std::vector<glm::mat4>& outNodeModel,
			std::vector<NodePose>& poseScratch, std::vector<NodePose>& previousScratch);
		// Node matrices of the poses evaluated last, shared by the renderer and by scripts that read bones, so that one
		// drawn pose is evaluated once. A fixed number of entries; models are never changed once loaded, so an entry stays
		// right as long as its model exists. Thread-safe.
		FUNKE_API bool FindNodeMatrices(const std::shared_ptr<const SkinnedMeshData>& data, const SkeletalPoseRequest& request, std::vector<glm::mat4>& outNodeModel);
		FUNKE_API bool FindNodeMatrix(const std::shared_ptr<const SkinnedMeshData>& data, const SkeletalPoseRequest& request, size_t node, glm::mat4& outModel);
		FUNKE_API void StoreNodeMatrices(const std::shared_ptr<const SkinnedMeshData>& data, const SkeletalPoseRequest& request, const std::vector<glm::mat4>& nodeModel);

		// Advances a looping or clamped play head; returns false once a non-looping clip has reached its end.
		FUNKE_API bool AdvanceTime(float& time, float delta, float duration, bool loop);

		// The node whose motion is extracted: bone by name, empty = the skeleton's top joint (else the first node a clip
		// moves). -1 when there is none.
		FUNKE_API int ResolveRootMotionNode(const SkinnedMeshData& data, std::string_view bone);
		// Root motion of clip over the unwrapped play head range from..to (to < from plays backwards). A looping clip
		// adds whole cycles across its end instead of jumping back, a clamped one stops at its ends.
		FUNKE_API RootMotionDelta ClipRootMotion(const SkinnedMeshData& data, int clip, int node, uint8_t axes, float from, float to, bool loop);
		// Takes axes of node's motion out of pose (back to its rest position / facing), so the extracted motion isn't shown twice.
		FUNKE_API void RemoveRootMotion(const SkinnedMeshData& data, std::vector<NodePose>& pose, int node, uint8_t axes);
	}

}
