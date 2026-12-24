#include "pch.hpp"
#include "Systems/SkinnedMeshAnimationSystem.hpp"

#include "Animation/AnimationCulling.hpp"
#include "Animation/AnimationViewer.hpp"
#include "Components/General/AnimatorComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Profiling/Profiler.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#if FUNKE_WITH_PHYSICS3D
#include "Components/Physics3D/CharacterController3DComponent.hpp"
#include "Components/Physics3D/Rigidbody3DComponent.hpp"
#include "Physics3D/PhysicsSystem3D.hpp"
#endif

#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace Funke {
	namespace {
		float ClipDuration(const SkinnedMeshData& data, int clip) {
			return clip >= 0 && static_cast<size_t>(clip) < data.Clips.size() ? data.Clips[static_cast<size_t>(clip)].Duration : 0.0f;
		}

		GraphicsSettings ProjectGraphics() {
			const Application* application = Application::GetInstance();
			return application ? application->GetEffectiveGraphicsSettings() : GraphicsSettings{};
		}

		// The driving Animator must still exist, be enabled, sit on this entity or an ancestor (a clone copies the
		// field from its original) and, in edit mode, preview there.
		bool DriverStillValid(Scene& scene, EntityHandle entity, const SkinnedMeshRendererComponent& renderer, bool editMode) {
			auto& registry = scene.GetRegistry();
			const EntityHandle driver = renderer.DrivenBy;
			if (driver == entt::null || !registry.valid(driver) || registry.all_of<DisabledTag>(driver)) return false;
			const AnimatorComponent* animator = registry.try_get<AnimatorComponent>(driver);
			if (!animator || (editMode && !animator->ApplyInEditMode)) return false;
			for (Entity current = scene.GetEntity(entity); current.IsValid(); current = current.GetParent()) {
				if (current.GetHandle() == driver) return true;
			}
			return false;
		}

		void ClearRootMotion(SkinnedMeshRendererComponent& renderer) {
			renderer.PendingRootMotion = {};
			renderer.PendingRootMotionTime = 0.0f;
			renderer.RootMotionDeltaPosition = glm::vec3(0.0f);
			renderer.RootMotionDeltaYaw = 0.0f;
		}

		// Whoever root motion moves: the nearest Character Controller 3D / Rigidbody 3D on the renderer or above it, else
		// the Animator that drives it, else the renderer's entity.
		EntityHandle FindRootMotionMover(Scene& scene, EntityHandle entity, const SkinnedMeshRendererComponent& renderer) {
			auto& registry = scene.GetRegistry();
#if FUNKE_WITH_PHYSICS3D
			for (Entity current = scene.GetEntity(entity); current.IsValid(); current = current.GetParent()) {
				const EntityHandle handle = current.GetHandle();
				if (registry.any_of<CharacterController3DComponent, Rigidbody3DComponent>(handle)) return handle;
			}
#endif
			if (renderer.DrivenBy != entt::null && registry.valid(renderer.DrivenBy) && registry.all_of<Transform3DComponent>(renderer.DrivenBy)) {
				return renderer.DrivenBy;
			}
			return entity;
		}

		// Moves and turns a Transform3D by a world-space step (positions and rotations are parent-relative).
		void MoveTransform(Scene& scene, EntityHandle mover, const glm::vec3& worldMove, float yaw) {
			auto& registry = scene.GetRegistry();
			auto* transform = registry.try_get<Transform3DComponent>(mover);
			if (!transform) return;
			const Entity parent = scene.GetEntity(mover).GetParent();
			const glm::mat4 parentWorld = parent.IsValid() && registry.all_of<Transform3DComponent>(parent.GetHandle())
				? Transform3DHierarchySystem::ComputeWorldMatrix(registry, parent.GetHandle()) : glm::mat4(1.0f);
			const glm::mat3 parentLinear(parentWorld);
			if (worldMove != glm::vec3(0.0f) && std::abs(glm::determinant(parentLinear)) > 1e-12f) {
				transform->Position += glm::inverse(parentLinear) * worldMove;
			}
			if (yaw != 0.0f) {
				glm::mat3 basis = parentLinear;
				for (int axis = 0; axis < 3; ++axis) {
					const float length = glm::length(basis[axis]);
					basis[axis] = length > 1e-12f ? basis[axis] / length : glm::vec3(0.0f);
				}
				const glm::quat parentRotation = glm::normalize(glm::quat_cast(basis));
				const glm::quat turn = glm::angleAxis(yaw, glm::vec3(0.0f, 1.0f, 0.0f));
				transform->SetLocalRotationQuat(glm::normalize(glm::inverse(parentRotation) * turn * parentRotation * transform->GetLocalRotationQuat()));
			}
		}

		// Returns true when a Transform3D was moved (the hierarchy then needs a refresh).
		bool ApplyRootMotion(Scene& scene, EntityHandle entity, const SkinnedMeshRendererComponent& renderer, float fixedDt) {
			const EntityHandle mover = FindRootMotionMover(scene, entity, renderer);
			const uint8_t axes = renderer.GetRootMotionAxes();
			const glm::vec3 move = renderer.RootMotionDeltaPosition;
			const float yaw = renderer.RootMotionDeltaYaw;
#if FUNKE_WITH_PHYSICS3D
			auto& registry = scene.GetRegistry();
			if (auto* controller = registry.try_get<CharacterController3DComponent>(mover)) {
				// The controller sweeps the move against the world; a blocked move is simply lost, never owed. Its
				// gravity owns the vertical.
				if (axes & RootMotionAxis::XZ) controller->MoveVelocity = Vec3(move.x, 0.0f, move.z) / fixedDt;
				MoveTransform(scene, mover, glm::vec3(0.0f), yaw);
				return yaw != 0.0f;
			}
			if (const auto* body = registry.try_get<Rigidbody3DComponent>(mover); body && body->Type == BodyType::Dynamic) {
				if (PhysicsWorld3D* world = PhysicsSystem3D::FindWorld(scene, false)) {
					Vec3 velocity = world->GetLinearVelocity(mover);
					if (axes & RootMotionAxis::XZ) {
						velocity.x = move.x / fixedDt;
						velocity.z = move.z / fixedDt;
					}
					if (axes & RootMotionAxis::Y) velocity.y = move.y / fixedDt;
					world->SetLinearVelocity(mover, velocity);
					if (axes & RootMotionAxis::Yaw) {
						Vec3 angular = world->GetAngularVelocity(mover);
						angular.y = yaw / fixedDt;
						world->SetAngularVelocity(mover, angular);
					}
					return false;
				}
			}
#else
			(void)fixedDt;
			(void)axes;
#endif
			// Kinematic bodies follow their Transform3D in the physics step.
			MoveTransform(scene, mover, move, yaw);
			return move != glm::vec3(0.0f) || yaw != 0.0f;
		}

		void ReleaseFromAnimator(SkinnedMeshRendererComponent& renderer) {
			renderer.DrivenBy = entt::null;
			renderer.AnimatorPoseValid = false;
			renderer.AnimatorPose = {};
			// Own playback restarts as on Play: PlayOnAwake decides.
			renderer.Awoken = false;
		}
	}

	bool SkinnedMeshAnimationSystem::IsDrivenByAnimator(const SkinnedMeshRendererComponent& renderer) {
		return renderer.DrivenBy != entt::null && renderer.AnimatorPoseValid;
	}

	int SkinnedMeshAnimationSystem::ResolveClip(const SkinnedMeshRendererComponent& renderer, const SkinnedMeshData& data) {
		if (renderer.Clip.empty()) return data.Clips.empty() ? -1 : 0;
		return data.FindClip(renderer.Clip);
	}

	void SkinnedMeshAnimationSystem::Step(SkinnedMeshRendererComponent& renderer, const SkinnedMeshData* data, float dt) {
		if (!data) return;
		const float delta = dt * renderer.Speed;
		if (renderer.Fade < 1.0f) {
			if (renderer.PreviousClip >= 0) {
				SkeletalAnimation::AdvanceTime(renderer.PreviousTime, delta, ClipDuration(*data, renderer.PreviousClip), renderer.PreviousLoop);
			}
			// The fade runs in real time, independent of Speed.
			renderer.Fade = renderer.FadeDuration > 0.0f ? std::min(1.0f, renderer.Fade + std::abs(dt) / renderer.FadeDuration) : 1.0f;
			if (renderer.Fade >= 1.0f) renderer.PreviousClip = -1;
		}
		if (!renderer.Playing) return;
		const int clip = ResolveClip(renderer, *data);
		if (clip < 0) return;
		renderer.ClipLoop = renderer.Loop;
		if (!SkeletalAnimation::AdvanceTime(renderer.Time, delta, ClipDuration(*data, clip), renderer.Loop)) {
			renderer.Playing = false;
		}
	}

	void SkinnedMeshAnimationSystem::Play(SkinnedMeshRendererComponent& renderer, const SkinnedMeshData* data, const std::string& clip, float crossFade) {
		renderer.Awoken = true;
		if (renderer.Playing && renderer.Clip == clip) return;
		const int current = data ? ResolveClip(renderer, *data) : -1;
		if (current >= 0 && crossFade > 0.0f) {
			renderer.PreviousClip = current;
			renderer.PreviousTime = renderer.Time;
			renderer.PreviousLoop = renderer.ClipLoop;
			renderer.Fade = 0.0f;
			renderer.FadeDuration = crossFade;
		}
		else {
			renderer.PreviousClip = -1;
			renderer.Fade = 1.0f;
		}
		renderer.Clip = clip;
		renderer.Time = 0.0f;
		renderer.ClipLoop = renderer.Loop;
		if (data && renderer.Speed < 0.0f) renderer.Time = ClipDuration(*data, ResolveClip(renderer, *data));
		renderer.Playing = true;
	}

	SkeletalPoseRequest SkinnedMeshAnimationSystem::MakePoseRequest(const SkinnedMeshRendererComponent& renderer, const SkinnedMeshData& data) {
		SkeletalPoseRequest request;
		request.Clip = ResolveClip(renderer, data);
		request.Time = renderer.Time;
		if (renderer.Fade < 1.0f && renderer.PreviousClip >= 0) {
			request.PreviousClip = renderer.PreviousClip;
			request.PreviousTime = renderer.PreviousTime;
			request.Fade = renderer.Fade;
		}
		return request;
	}

	SkeletalPoseRequest SkinnedMeshAnimationSystem::GetDrawnPose(const SkinnedMeshRendererComponent& renderer, const SkinnedMeshData& data) {
		SkeletalPoseRequest request;
		if (IsDrivenByAnimator(renderer)) {
			request = renderer.AnimatorPose;
		}
		else if (!renderer.PoseHeld) {
			request = MakePoseRequest(renderer, data);
		}
		else {
			request.Clip = renderer.HeldClip;
			request.Time = renderer.HeldTime;
			request.PreviousClip = renderer.HeldPreviousClip;
			request.PreviousTime = renderer.HeldPreviousTime;
			request.Fade = renderer.HeldFade;
		}
		// Extracted motion leaves the pose, so it isn't shown on top of the entity moving.
		const uint8_t axes = renderer.GetRootMotionAxes();
		const int node = axes != 0 ? SkeletalAnimation::ResolveRootMotionNode(data, renderer.RootMotionBone) : -1;
		if (node >= 0) {
			request.RootMotionNode = node;
			request.RootMotionAxes = axes;
		}
		if (!renderer.MorphWeights.empty()) {
			for (size_t target = 0; target < data.MorphTargets.size(); ++target) {
				if (const auto* set = renderer.FindMorphWeight(data.MorphTargets[target].Name)) {
					request.MorphWeights.push_back({ static_cast<uint32_t>(target), set->Weight });
				}
			}
		}
		return request;
	}

	bool SkinnedMeshAnimationSystem::GetMorphWeight(const SkinnedMeshRendererComponent& renderer, const SkinnedMeshData& data,
		std::string_view name, float& outWeight) {
		for (size_t target = 0; target < data.MorphTargets.size(); ++target) {
			if (data.MorphTargets[target].Name != name) continue;
			if (const auto* set = renderer.FindMorphWeight(name)) {
				outWeight = set->Weight;
				return true;
			}
			thread_local std::vector<float> t_Weights;
			SkeletalAnimation::EvaluateMorphWeights(data, GetDrawnPose(renderer, data), t_Weights);
			outWeight = t_Weights[target];
			return true;
		}
		return false;
	}

	void SkinnedMeshAnimationSystem::Advance(SkinnedMeshRendererComponent& renderer, const SkinnedMeshData* data, float dt) {
		if (!data || !renderer.DeliversRootMotion()) {
			Step(renderer, data, dt);
			return;
		}
		const int clip = ResolveClip(renderer, *data);
		const bool playing = renderer.Playing;
		const float time = renderer.Time;
		const int previousClip = renderer.Fade < 1.0f ? renderer.PreviousClip : -1;
		const float previousTime = renderer.PreviousTime;
		const float fadeBefore = renderer.Fade;
		Step(renderer, data, dt);

		const int node = SkeletalAnimation::ResolveRootMotionNode(*data, renderer.RootMotionBone);
		const uint8_t axes = renderer.GetRootMotionAxes();
		const float delta = dt * renderer.Speed;
		// Unwrapped play head ranges: a loop adds whole cycles instead of jumping back to its start.
		RootMotionDelta motion;
		if (playing) motion = SkeletalAnimation::ClipRootMotion(*data, clip, node, axes, time, time + delta, renderer.Loop);
		if (previousClip >= 0) {
			const RootMotionDelta previous = SkeletalAnimation::ClipRootMotion(*data, previousClip, node, axes, previousTime, previousTime + delta, renderer.PreviousLoop);
			// The cross-fade's weight over this step, like the pose blends it.
			const float fadeAfter = renderer.PreviousClip >= 0 ? renderer.Fade : 1.0f;
			motion = RootMotionDelta::Mix(previous, motion, 0.5f * (fadeBefore + fadeAfter));
		}
		renderer.PendingRootMotion.Append(motion);
		renderer.PendingRootMotionTime += std::abs(dt);
	}

	RootMotionDelta SkinnedMeshAnimationSystem::TakeRootMotion(SkinnedMeshRendererComponent& renderer, float fixedDt) {
		RootMotionDelta& pending = renderer.PendingRootMotion;
		float& time = renderer.PendingRootMotionTime;
		// The tolerance keeps float leftovers of a share from lingering as a sliver of motion.
		if (!(fixedDt > 0.0f) || time <= fixedDt * 1.001f) {
			const RootMotionDelta all = pending;
			pending = {};
			time = 0.0f;
			return all;
		}
		const RootMotionDelta step = pending.TakeShare(fixedDt / time);
		time -= fixedDt;
		return step;
	}

	void SkinnedMeshAnimationSystem::DeliverRootMotion(Scene& scene, float fixedDt) {
		auto& registry = scene.GetRegistry();
		// Collected first: moving a mover may touch other components' storage.
		std::vector<EntityHandle> movers;
		for (auto [entity, renderer] : registry.view<SkinnedMeshRendererComponent>(entt::exclude<DisabledTag>).each()) {
			if (!renderer.DeliversRootMotion()) {
				if (renderer.PendingRootMotionTime != 0.0f || !renderer.PendingRootMotion.IsZero()) ClearRootMotion(renderer);
				continue;
			}
			const RootMotionDelta step = TakeRootMotion(renderer, fixedDt);
			const glm::mat4 world = registry.all_of<Transform3DComponent>(entity)
				? Transform3DHierarchySystem::ComputeWorldMatrix(registry, entity) : glm::mat4(1.0f);
			// The renderer's facing now is the one the step starts in: earlier turns were applied already.
			renderer.RootMotionDeltaPosition = glm::mat3(world) * step.Translation;
			renderer.RootMotionDeltaYaw = step.Yaw;
			if (renderer.RootMotion == RootMotionMode::Apply) movers.push_back(entity);
		}
		bool moved = false;
		for (EntityHandle entity : movers) {
			if (!registry.valid(entity)) continue;
			if (const auto* renderer = registry.try_get<SkinnedMeshRendererComponent>(entity)) moved |= ApplyRootMotion(scene, entity, *renderer, fixedDt);
		}
		// Scripts in this fixed step read current world positions.
		if (moved) Transform3DHierarchySystem::Propagate(scene);
	}

	void SkinnedMeshAnimationSystem::HoldPose(SkinnedMeshRendererComponent& renderer, const SkinnedMeshData& data) {
		const SkeletalPoseRequest request = MakePoseRequest(renderer, data);
		renderer.PoseHeld = true;
		renderer.HeldClip = request.Clip;
		renderer.HeldTime = request.Time;
		renderer.HeldPreviousClip = request.PreviousClip;
		renderer.HeldPreviousTime = request.PreviousTime;
		renderer.HeldFade = request.Fade;
	}

	void SkinnedMeshAnimationSystem::Update(Scene& scene) {
		if (!Application::GetIsPlaying()) return;
		auto& registry = scene.GetRegistry();
		auto view = registry.view<SkinnedMeshRendererComponent>(entt::exclude<DisabledTag>);
		if (view.begin() == view.end()) return;
		FUNKE_PROFILE_SCOPE("SkinnedMeshAnimation");
		const float dt = Time::GetDeltaTime();
		const GraphicsSettings project = ProjectGraphics();
		const uint64_t frame = static_cast<uint64_t>(Time::GetFrameCount());
		std::optional<AnimationViewer> viewer;
		uint32_t posed = 0;
		for (auto [entity, renderer] : view.each()) {
			if (renderer.DrivenBy != entt::null) {
				// The Animator poses it and applies its own culling.
				if (DriverStillValid(scene, entity, renderer, false)) {
					++posed;
					continue;
				}
				ReleaseFromAnimator(renderer);
			}
			const MeshAsset* asset = MeshLibrary::Get(renderer.Model);
			const SkinnedMeshData* data = asset ? asset->Skin.get() : nullptr;
			// Play doesn't reload scenes, so per-session state starts here (scripts may have called Play already).
			if (!renderer.Awoken) {
				renderer.Awoken = true;
				renderer.Playing = renderer.PlayOnAwake;
				renderer.PreviousClip = -1;
				renderer.Fade = 1.0f;
				renderer.Time = data && renderer.Speed < 0.0f ? ClipDuration(*data, ResolveClip(renderer, *data)) : 0.0f;
				renderer.PoseHeld = false;
				renderer.PoseGate = {};
				ClearRootMotion(renderer);
				if (data) ++posed;
				continue;
			}

			AnimationCullingSettings culling = renderer.GetCulling();
			// Moving the entity is gameplay: it must not stop because the camera looks away.
			if (renderer.DeliversRootMotion() && culling.CullingMode == AnimationCullingMode::CullCompletely) {
				culling.CullingMode = AnimationCullingMode::CullPose;
			}
			if (!data || !AnimationCulling::NeedsCamera(culling, project)) {
				renderer.PoseHeld = false;
				Advance(renderer, data, dt);
				if (data) ++posed;
				continue;
			}

			if (!viewer) viewer = AnimationViewer::Find(scene);
			const auto* transform = registry.try_get<Transform3DComponent>(entity);
			const glm::mat4 world = transform ? transform->WorldMatrix : glm::mat4(1.0f);
			// The bind-pose box; the margin in AnimationBounds covers the limbs a clip moves out of it.
			const bool visible = culling.CullingMode == AnimationCullingMode::AlwaysAnimate
				|| AnimationBounds::FromLocalBox(asset->BoundsMin, asset->BoundsMax, world).IsVisible(*viewer);
			uint32_t interval = 1;
			float halfRateDistance = 0.0f;
			float quarterRateDistance = 0.0f;
			if (viewer->Has3D && AnimationCulling::ResolveDistanceRate(culling, project, halfRateDistance, quarterRateDistance)) {
				interval = AnimationCulling::UpdateInterval(viewer->Distance3D(glm::vec3(world[3])), halfRateDistance, quarterRateDistance);
			}
			const uint32_t phase = AnimationCulling::PhaseOf(static_cast<uint32_t>(entt::to_integral(entity)));
			const AnimationPoseGate::Update update = renderer.PoseGate.Plan(culling.CullingMode, visible, interval,
				AnimationCulling::IsDue(frame, phase, interval), renderer.PoseHeld);
			if (update.Advance) Advance(renderer, data, dt);
			if (update.Live) {
				renderer.PoseHeld = false;
				++posed;
			}
			else if (update.Capture) {
				HoldPose(renderer, *data);
				++posed;
			}
		}
		FUNKE_PROFILE_VALUE("Skinned Poses", static_cast<float>(posed));
	}

	void SkinnedMeshAnimationSystem::FixedUpdate(Scene& scene) {
		if (!Application::GetIsPlaying()) return;
		auto view = scene.GetRegistry().view<SkinnedMeshRendererComponent>();
		if (view.begin() == view.end()) return;
		FUNKE_PROFILE_SCOPE("Root Motion");
		DeliverRootMotion(scene, Time::GetFixedDeltaTime());
	}

	void SkinnedMeshAnimationSystem::OnPreRender(Scene& scene) {
		if (Application::GetIsPlaying()) return;
		auto view = scene.GetRegistry().view<SkinnedMeshRendererComponent>(entt::exclude<DisabledTag>);
		if (view.begin() == view.end()) return;
		const float dt = Time::GetUnscaledDeltaTime();
		for (auto [entity, renderer] : view.each()) {
			// Edit-mode previews move nothing, so their motion must not pile up for Play.
			ClearRootMotion(renderer);
			// An Animator previewing in edit mode (Apply In Edit Mode) keeps posing it.
			if (renderer.DrivenBy != entt::null) {
				if (DriverStillValid(scene, entity, renderer, true)) continue;
				ReleaseFromAnimator(renderer);
			}
			// Only runtime fields change here, so nothing leaks into the saved scene.
			renderer.Awoken = false;
			renderer.PreviousClip = -1;
			renderer.Fade = 1.0f;
			renderer.Playing = renderer.PreviewInEditMode;
			renderer.PoseHeld = false;
			renderer.PoseGate = {};
			if (!renderer.PreviewInEditMode) {
				renderer.Time = 0.0f;
				continue;
			}
			const MeshAsset* asset = MeshLibrary::Get(renderer.Model);
			Step(renderer, asset ? asset->Skin.get() : nullptr, dt);
		}
	}
}
