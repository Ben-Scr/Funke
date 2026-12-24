#pragma once
#include "Animation/AnimationCulling.hpp"
#include "Core/Export.hpp"
#include "Collections/Color.hpp"
#include "Graphics/ModelMaterialOverrides.hpp"
#include "Graphics/SkeletalAnimation.hpp"
#include "Scene/EntityHandle.hpp"

#include <cstdint>
#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {

	// Draws an animated model (.gltf/.glb mesh asset with a skin or node animation) and plays one of its clips,
	// cross-fading when the clip changes. Compute skinning falls back to the CPU when unavailable; both paths
	// preserve MeshRenderer material, shadow and custom shader behavior.
	struct FUNKE_API SkinnedMeshRendererComponent {
		// Mesh asset GUID (.gltf/.glb); a model without a skeleton draws static.
		uint64_t Model = 0;
		// Whole-model .material override; 0 uses slot overrides/imported materials, or the primitive default.
		uint64_t Material = 0;
		ModelMaterialOverrides MaterialOverrides;
		Funke::Color Color{ 1.0f, 1.0f, 1.0f, 1.0f };
		// Without a material: false draws the flat color and ignores lights. A material's own Lit flag wins.
		bool Lit = true;
		bool CastShadows = true;

		// Clip name from the model; empty = its first clip. Edit mode shows the clip's first frame.
		std::string Clip;
		float Speed = 1.0f;
		bool Loop = true;
		bool PlayOnAwake = true;
		// Editor only: plays the clip in edit mode as a preview.
		bool PreviewInEditMode = false;
		// Off screen (outside the game camera's view): keep animating, keep only the play head (no skinning), or pause.
		AnimationCullingMode CullingMode = AnimationCullingMode::AlwaysAnimate;
		// Fewer pose updates (skinning) far from the camera: every 2nd / 4th frame.
		AnimationDistanceRate DistanceRate = AnimationDistanceRate::ProjectSetting;
		// With DistanceRate Custom: world units from the camera from which the pose updates every 2nd / 4th frame.
		float HalfRateDistance = 20.0f;
		float QuarterRateDistance = 40.0f;

		// Moves the entity by the root bone's animated motion instead of showing it in the pose (also when an Animator
		// plays the clips). Delivered in FixedUpdate.
		RootMotionMode RootMotion = RootMotionMode::Off;
		// Model node whose motion is extracted; empty = the skeleton's top joint.
		std::string RootMotionBone;
		// Extracted parts: horizontal movement, vertical movement, turning about +Y.
		bool RootMotionXZ = true;
		bool RootMotionY = false;
		bool RootMotionYaw = false;

		// Morph target weights by name; they replace what the clips (or the model's defaults) say for every target of that
		// name. Names the model lacks are kept and ignored. Usual range 0..1, but any finite value works.
		struct NamedMorphWeight {
			std::string Name;
			float Weight = 0.0f;
			bool operator==(const NamedMorphWeight&) const = default;
		};
		std::vector<NamedMorphWeight> MorphWeights;

		// Runtime state; not serialized, so every Play session starts fresh.
		// Root motion played but not yet handed to a fixed step (model space), and the playback seconds it covers.
		RootMotionDelta PendingRootMotion;
		float PendingRootMotionTime = 0.0f;
		// What the last fixed step handed out, in world space (Yaw in radians about +Y).
		glm::vec3 RootMotionDeltaPosition{ 0.0f };
		float RootMotionDeltaYaw = 0.0f;
		float Time = 0.0f;
		// Clip index being faded out, -1 = none.
		int PreviousClip = -1;
		float PreviousTime = 0.0f;
		// 0..1 progress of the cross-fade from PreviousClip to Clip.
		float Fade = 1.0f;
		float FadeDuration = 0.0f;
		// Loop as the current clip last played with it, and the one PreviousClip keeps while it fades out: scripts set Loop
		// for the next clip before they call Play, which must not wrap the outgoing clip back to its start.
		bool ClipLoop = true;
		bool PreviousLoop = true;
		bool Playing = false;
		// Set on the first play-mode update, which applies PlayOnAwake.
		bool Awoken = false;
		// While culling or the distance rate holds the drawn pose back, the renderer skins the Held* pose; the play head
		// above keeps the exact time.
		bool PoseHeld = false;
		int HeldClip = -1;
		float HeldTime = 0.0f;
		int HeldPreviousClip = -1;
		float HeldPreviousTime = 0.0f;
		float HeldFade = 1.0f;
		AnimationPoseGate PoseGate;
		// Set by an Animator whose controller plays this model's clips: its own playback (and culling) then pauses and
		// AnimatorPose is drawn. SkinnedMeshAnimationSystem releases it when that Animator goes away.
		EntityHandle DrivenBy = entt::null;
		SkeletalPoseRequest AnimatorPose;
		bool AnimatorPoseValid = false;

		const NamedMorphWeight* FindMorphWeight(std::string_view name) const {
			const auto it = std::find_if(MorphWeights.begin(), MorphWeights.end(), [&](const NamedMorphWeight& w) { return w.Name == name; });
			return it != MorphWeights.end() ? &*it : nullptr;
		}
		void SetMorphWeight(std::string_view name, float weight) {
			const auto it = std::find_if(MorphWeights.begin(), MorphWeights.end(), [&](const NamedMorphWeight& w) { return w.Name == name; });
			if (it != MorphWeights.end()) it->Weight = weight;
			else MorphWeights.push_back({ std::string(name), weight });
		}
		// Back to the clips' (or the model's default) weight.
		bool ClearMorphWeight(std::string_view name) {
			return std::erase_if(MorphWeights, [&](const NamedMorphWeight& w) { return w.Name == name; }) != 0;
		}

		AnimationCullingSettings GetCulling() const { return { CullingMode, DistanceRate, HalfRateDistance, QuarterRateDistance }; }
		uint8_t GetRootMotionAxes() const {
			if (RootMotion == RootMotionMode::Off) return 0;
			return static_cast<uint8_t>((RootMotionXZ ? RootMotionAxis::XZ : 0) | (RootMotionY ? RootMotionAxis::Y : 0)
				| (RootMotionYaw ? RootMotionAxis::Yaw : 0));
		}
		// The motion is extracted and someone gets it (Apply / Script), so it must keep flowing off screen.
		bool DeliversRootMotion() const {
			return (RootMotion == RootMotionMode::Apply || RootMotion == RootMotionMode::Script) && GetRootMotionAxes() != 0;
		}
	};

}
