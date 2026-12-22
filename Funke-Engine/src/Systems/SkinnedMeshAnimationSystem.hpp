#pragma once
#include "Core/Export.hpp"
#include "Graphics/SkeletalAnimation.hpp"
#include "Scene/SceneSystem.hpp"

#include <string>
#include <string_view>

namespace Funke {
	struct SkinnedMeshRendererComponent;

	// Advances every SkinnedMeshRenderer's clip in play mode; in edit mode (OnPreRender) only with PreviewInEditMode.
	// Culling Mode and Distance Rate hold the drawn pose back (no re-skinning) off screen or far from the game camera,
	// while the play head keeps its exact time. Root motion played since the last fixed step is handed out in FixedUpdate,
	// before the scripts' OnFixedUpdate and the physics step.
	class FUNKE_API SkinnedMeshAnimationSystem : public SceneSystem {
	public:
		void Update(Scene& scene) override;
		void FixedUpdate(Scene& scene) override;
		void OnPreRender(Scene& scene) override;

		// The clip index the renderer's Clip name selects; empty = the first clip, -1 = none or unknown.
		static int ResolveClip(const SkinnedMeshRendererComponent& renderer, const SkinnedMeshData& data);
		// Advances playback and the cross-fade by dt (scaled by Speed). Exposed for tests.
		static void Step(SkinnedMeshRendererComponent& renderer, const SkinnedMeshData* data, float dt);
		// Step plus the root motion it played (cross-fades blended), queued for the next fixed steps.
		static void Advance(SkinnedMeshRendererComponent& renderer, const SkinnedMeshData* data, float dt);
		// The share of the queued root motion that belongs to one fixed step: queued motion is spread evenly over the
		// playback time it covers, so batched (culled, rate-limited) frames don't arrive as one jump. Model space.
		static RootMotionDelta TakeRootMotion(SkinnedMeshRendererComponent& renderer, float fixedDt);
		// One fixed step of root motion for every renderer: sets RootMotionDelta* and, with Root Motion Apply, moves the
		// entity (Character Controller 3D, Rigidbody 3D or Transform). Exposed for tests.
		static void DeliverRootMotion(Scene& scene, float fixedDt);
		// Switches to clip, fading from the current pose over crossFade seconds; replaying the running clip only restarts
		// it when it has finished. data may be null (model not loaded yet): the switch then happens without a fade.
		static void Play(SkinnedMeshRendererComponent& renderer, const SkinnedMeshData* data, const std::string& clip, float crossFade);
		// The play head's pose.
		static SkeletalPoseRequest MakePoseRequest(const SkinnedMeshRendererComponent& renderer, const SkinnedMeshData& data);
		// The pose that is drawn (skinning, picking, bones for scripts): the held one while it is held back.
		static SkeletalPoseRequest GetDrawnPose(const SkinnedMeshRendererComponent& renderer, const SkinnedMeshData& data);
		// The drawn weight of the model's first morph target called name: the renderer's own setting, else the clips' or
		// the default one. False when the model has no such target.
		static bool GetMorphWeight(const SkinnedMeshRendererComponent& renderer, const SkinnedMeshData& data, std::string_view name, float& outWeight);
		// Draws the play head's current pose until the next hold or release.
		static void HoldPose(SkinnedMeshRendererComponent& renderer, const SkinnedMeshData& data);
		// An Animator poses this renderer (its controller plays the model's clips); Play / Pause / Time then don't show.
		static bool IsDrivenByAnimator(const SkinnedMeshRendererComponent& renderer);
	};
}
