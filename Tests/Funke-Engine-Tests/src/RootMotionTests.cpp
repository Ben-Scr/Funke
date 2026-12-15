#include <doctest/doctest.h>

#if FUNKE_WITH_3D
#include "Animation/AnimatorController.hpp"
#include "Animation/AnimatorRuntime.hpp"
#include "Components/General/AnimatorComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/Camera3DComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Core/GraphicsSettings.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/PrimitiveMesh.hpp"
#include "Graphics/SkeletalAnimation.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/Json.hpp"
#include "Systems/AnimatorSystem.hpp"
#include "Systems/SkinnedMeshAnimationSystem.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#if FUNKE_WITH_PHYSICS3D
#include "Components/Physics3D/CharacterController3DComponent.hpp"
#include "Components/Physics3D/Collider3DComponents.hpp"
#include "Physics3D/PhysicsWorld3D.hpp"
#endif

#include <glm/gtc/quaternion.hpp>

#include <cmath>
#include <memory>
#include <string>

using namespace Funke;

namespace {
	constexpr float k_HalfPi = 1.57079632679f;
	constexpr uint8_t k_Ground = RootMotionAxis::XZ;

	SkeletalChannel Channel(uint32_t node, AnimatedProperty property, std::vector<float> times, std::vector<glm::vec4> values) {
		SkeletalChannel channel;
		channel.Node = node;
		channel.Property = property;
		channel.Times = std::move(times);
		channel.Values = std::move(values);
		return channel;
	}

	glm::vec4 YawQuat(float radians) {
		const glm::quat q = glm::angleAxis(radians, glm::vec3(0.0f, 1.0f, 0.0f));
		return { q.x, q.y, q.z, q.w };
	}

	// Armature (0) > Hips (1, the joint, 1 m up). Walk: 2 m/s along +Z with a 10 cm bob, 1 s. Run: 4 m/s, 0.5 s.
	// Turn: a quarter turn about +Y in 1 s on the spot. Idle: nothing moves.
	std::shared_ptr<SkinnedMeshData> MakeRig() {
		auto data = std::make_shared<SkinnedMeshData>();
		data->Nodes = { { "Armature", -1 }, { "Hips", 0, glm::vec3(0.0f, 1.0f, 0.0f) } };
		data->NodeOrder = { 0, 1 };
		data->Joints = { SkinJoint{ 1 } };
		SkeletalClip walk{ "Walk", 1.0f };
		walk.Channels = { Channel(1, AnimatedProperty::Translation, { 0.0f, 0.5f, 1.0f },
			{ { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 1.1f, 1.0f, 0.0f }, { 0.0f, 1.0f, 2.0f, 0.0f } }) };
		SkeletalClip run{ "Run", 0.5f };
		run.Channels = { Channel(1, AnimatedProperty::Translation, { 0.0f, 0.5f }, { { 0.0f, 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 2.0f, 0.0f } }) };
		SkeletalClip turn{ "Turn", 1.0f };
		turn.Channels = { Channel(1, AnimatedProperty::Rotation, { 0.0f, 1.0f }, { YawQuat(0.0f), YawQuat(k_HalfPi) }) };
		SkeletalClip idle{ "Idle", 1.0f };
		data->Clips = { walk, run, turn, idle };
		return data;
	}

	RootMotionDelta Motion(const SkinnedMeshData& data, int clip, float from, float to, bool loop = true, uint8_t axes = k_Ground) {
		return SkeletalAnimation::ClipRootMotion(data, clip, 1, axes, from, to, loop);
	}

	SkinnedMeshRendererComponent Walker(RootMotionMode mode = RootMotionMode::Apply) {
		SkinnedMeshRendererComponent renderer;
		renderer.Clip = "Walk";
		renderer.Awoken = true;
		renderer.Playing = true;
		renderer.RootMotion = mode;
		return renderer;
	}

	struct RigAsset {
		uint64_t Guid;
		std::shared_ptr<SkinnedMeshData> Data;
		explicit RigAsset(uint64_t guid) : Guid(guid), Data(MakeRig()) {
			MeshAsset asset;
			asset.Skin = Data;
			asset.Data = BuildPrimitiveMesh(PrimitiveMeshType::Cube);
			REQUIRE(MeshLibrary::StoreLoadedAsset(guid, "root-motion-test.gltf", std::move(asset)));
		}
		~RigAsset() { MeshLibrary::Invalidate(Guid); }
	};
}

TEST_CASE("Root motion integrates across loop ends, both directions and whole cycles without a jump") {
	const auto data = MakeRig();
	CHECK(SkeletalAnimation::ResolveRootMotionNode(*data, "") == 1);
	CHECK(SkeletalAnimation::ResolveRootMotionNode(*data, "Armature") == 0);
	CHECK(SkeletalAnimation::ResolveRootMotionNode(*data, "Nope") == -1);

	// Every 50 ms step moves 10 cm, also the ones that wrap from the clip's end to its start.
	float time = 0.8f;
	for (int i = 0; i < 10; ++i, time += 0.05f) {
		const RootMotionDelta step = Motion(*data, 0, time, time + 0.05f);
		CHECK(step.Translation.z == doctest::Approx(0.1f).epsilon(1e-3));
		CHECK(step.Translation.x == doctest::Approx(0.0f));
		// The bob stays in the pose unless Y is extracted.
		CHECK(step.Translation.y == 0.0f);
	}
	CHECK(Motion(*data, 0, 0.5f, 3.5f).Translation.z == doctest::Approx(6.0f).epsilon(1e-3));
	CHECK(Motion(*data, 0, 1.1f, 0.9f).Translation.z == doctest::Approx(-0.4f).epsilon(1e-3));
	CHECK(Motion(*data, 0, -0.2f, 0.1f).Translation.z == doctest::Approx(0.6f).epsilon(1e-3));
	// A clamped clip stops at its end.
	CHECK(Motion(*data, 0, 0.9f, 1.4f, false).Translation.z == doctest::Approx(0.2f).epsilon(1e-3));
	CHECK(Motion(*data, 0, 0.0f, 0.5f, true, RootMotionAxis::Y).Translation.y == doctest::Approx(0.1f).epsilon(1e-3));
	CHECK(Motion(*data, 0, 0.0f, 0.5f, true, RootMotionAxis::Y).Translation.z == 0.0f);

	// Turning: a quarter turn per cycle, kept across the wrap; walking after it goes along the new facing.
	CHECK(Motion(*data, 2, 0.5f, 1.5f, true, RootMotionAxis::Yaw).Yaw == doctest::Approx(k_HalfPi).epsilon(1e-3));
	CHECK(Motion(*data, 2, 0.0f, 4.0f, true, RootMotionAxis::Yaw).Yaw == doctest::Approx(4.0f * k_HalfPi).epsilon(1e-3));
	RootMotionDelta path = Motion(*data, 2, 0.0f, 1.0f, true, RootMotionAxis::Yaw);
	path.Append(Motion(*data, 0, 0.0f, 0.5f));
	CHECK(path.Translation.x == doctest::Approx(1.0f).epsilon(1e-3));
	CHECK(path.Translation.z == doctest::Approx(0.0f).epsilon(1e-3));
	const RootMotionDelta back = path.Inverse();
	RootMotionDelta there = path;
	there.Append(back);
	CHECK(glm::length(there.Translation) == doctest::Approx(0.0f).epsilon(1e-4));
	CHECK(there.Yaw == doctest::Approx(0.0f).epsilon(1e-4));
}

TEST_CASE("Root motion leaves the pose: the extracted axes stay at rest, the others play") {
	const auto data = MakeRig();
	SkeletalPoseRequest request;
	request.Clip = 0;
	request.Time = 0.75f;
	std::vector<glm::mat4> nodes;
	SkeletalAnimation::EvaluatePose(*data, request, nodes);
	CHECK(nodes[1][3].z == doctest::Approx(1.5f));
	request.RootMotionNode = 1;
	request.RootMotionAxes = k_Ground;
	SkeletalAnimation::EvaluatePose(*data, request, nodes);
	CHECK(nodes[1][3].z == doctest::Approx(0.0f).epsilon(1e-4));
	CHECK(nodes[1][3].y == doctest::Approx(1.05f).epsilon(1e-3));

	request.Clip = 2;
	request.Time = 0.5f;
	request.RootMotionAxes = RootMotionAxis::Yaw;
	SkeletalAnimation::EvaluatePose(*data, request, nodes);
	// Facing back to rest: the forward axis is +Z again.
	CHECK(nodes[1][2].z == doctest::Approx(1.0f).epsilon(1e-4));
	CHECK(nodes[1][2].x == doctest::Approx(0.0f).epsilon(1e-4));

	// The renderer asks for it whenever root motion is on (In Place too), and never when it is off.
	SkinnedMeshRendererComponent renderer = Walker(RootMotionMode::InPlace);
	CHECK(SkinnedMeshAnimationSystem::GetDrawnPose(renderer, *data).RootMotionNode == 1);
	renderer.RootMotion = RootMotionMode::Off;
	CHECK(SkinnedMeshAnimationSystem::GetDrawnPose(renderer, *data).RootMotionNode == -1);
}

TEST_CASE("Skinned Mesh Renderer root motion: pause, backwards, play head jumps and cross-fades") {
	const auto data = MakeRig();
	SkinnedMeshRendererComponent renderer = Walker();
	for (int i = 0; i < 15; ++i) SkinnedMeshAnimationSystem::Advance(renderer, data.get(), 0.1f);
	CHECK(renderer.PendingRootMotion.Translation.z == doctest::Approx(3.0f).epsilon(1e-3));
	CHECK(renderer.PendingRootMotionTime == doctest::Approx(1.5f));

	SUBCASE("Paused, nothing moves; the queued motion still drains") {
		renderer.Playing = false;
		SkinnedMeshAnimationSystem::Advance(renderer, data.get(), 0.5f);
		CHECK(renderer.PendingRootMotion.Translation.z == doctest::Approx(3.0f).epsilon(1e-3));
	}
	SUBCASE("Backwards") {
		renderer.Speed = -1.0f;
		SkinnedMeshAnimationSystem::Advance(renderer, data.get(), 0.6f);
		CHECK(renderer.PendingRootMotion.Translation.z == doctest::Approx(1.8f).epsilon(1e-3));
	}
	SUBCASE("Jumping the play head moves nothing") {
		renderer.Time = 0.95f;
		SkinnedMeshAnimationSystem::Play(renderer, data.get(), "Walk", 0.0f);
		SkinnedMeshAnimationSystem::Advance(renderer, data.get(), 0.1f);
		CHECK(renderer.PendingRootMotion.Translation.z == doctest::Approx(3.2f).epsilon(1e-3));
	}
	SUBCASE("A cross-fade blends the two clips' motion by the fade") {
		renderer.PendingRootMotion = {};
		SkinnedMeshAnimationSystem::Play(renderer, data.get(), "Run", 0.5f);
		SkinnedMeshAnimationSystem::Advance(renderer, data.get(), 0.1f);
		// Walk 0.2 m, run 0.4 m, run's weight averaged over the step (0 -> 0.2).
		CHECK(renderer.PendingRootMotion.Translation.z == doctest::Approx(0.22f).epsilon(1e-3));
		for (int i = 0; i < 4; ++i) SkinnedMeshAnimationSystem::Advance(renderer, data.get(), 0.1f);
		const float faded = renderer.PendingRootMotion.Translation.z;
		SkinnedMeshAnimationSystem::Advance(renderer, data.get(), 0.1f);
		CHECK(renderer.PendingRootMotion.Translation.z - faded == doctest::Approx(0.4f).epsilon(1e-3));
	}
	SUBCASE("In Place and Off queue nothing") {
		renderer.PendingRootMotion = {};
		renderer.RootMotion = RootMotionMode::InPlace;
		SkinnedMeshAnimationSystem::Advance(renderer, data.get(), 0.1f);
		renderer.RootMotion = RootMotionMode::Off;
		SkinnedMeshAnimationSystem::Advance(renderer, data.get(), 0.1f);
		CHECK(renderer.PendingRootMotion.IsZero());
	}
}

TEST_CASE("Queued root motion is spread over the fixed steps, never lost and never dumped at once") {
	const auto data = MakeRig();
	SkinnedMeshRendererComponent renderer = Walker();
	// A culled or rate-limited batch: four frames' motion arrives at once.
	SkinnedMeshAnimationSystem::Advance(renderer, data.get(), 0.4f);
	float delivered = 0.0f;
	for (int i = 0; i < 4; ++i) {
		const RootMotionDelta step = SkinnedMeshAnimationSystem::TakeRootMotion(renderer, 0.1f);
		CHECK(step.Translation.z == doctest::Approx(0.2f).epsilon(1e-3));
		delivered += step.Translation.z;
	}
	CHECK(delivered == doctest::Approx(0.8f).epsilon(1e-3));
	CHECK(renderer.PendingRootMotion.IsZero());
	CHECK(SkinnedMeshAnimationSystem::TakeRootMotion(renderer, 0.1f).IsZero());

	// Fixed steps faster than the frames: each takes what is there.
	SkinnedMeshAnimationSystem::Advance(renderer, data.get(), 0.01f);
	CHECK(SkinnedMeshAnimationSystem::TakeRootMotion(renderer, 0.02f).Translation.z == doctest::Approx(0.02f).epsilon(1e-3));

	// Turning while walking: the share's remainder continues from where that share ends.
	RootMotionDelta turnWalk;
	turnWalk.Yaw = k_HalfPi;
	turnWalk.Translation = { 0.0f, 0.0f, 1.0f };
	RootMotionDelta rest = turnWalk;
	RootMotionDelta first = rest.TakeShare(0.5f);
	first.Append(rest);
	CHECK(first.Yaw == doctest::Approx(turnWalk.Yaw));
	CHECK(first.Translation.z == doctest::Approx(1.0f).epsilon(1e-4));
	CHECK(first.Translation.x == doctest::Approx(0.0f).epsilon(1e-4));
}

TEST_CASE("Root motion Apply moves the Transform3D; teleports and Script mode") {
	const RigAsset rig(0x500750001ull);
	auto scene = Scene::CreateDetachedScene("Root motion transform");
	Entity character = scene->CreateEmptyEntity();
	character.AddComponent<Transform3DComponent>().Position = { 5.0f, 0.0f, 0.0f };
	// Facing +X: the clip's forward (+Z) turns with the entity.
	character.GetComponent<Transform3DComponent>().Rotation = { 0.0f, 90.0f, 0.0f };
	auto& renderer = character.AddComponent<SkinnedMeshRendererComponent>();
	renderer = Walker();
	renderer.Model = rig.Guid;
	Transform3DHierarchySystem::Propagate(*scene);
	auto position = [&] { return character.GetComponent<Transform3DComponent>().GetWorldPosition(); };

	for (int i = 0; i < 10; ++i) {
		SkinnedMeshAnimationSystem::Advance(renderer, rig.Data.get(), 0.1f);
		SkinnedMeshAnimationSystem::DeliverRootMotion(*scene, 0.1f);
	}
	CHECK(position().x == doctest::Approx(7.0f).epsilon(1e-3));
	CHECK(position().z == doctest::Approx(0.0f).epsilon(1e-3));
	CHECK(renderer.RootMotionDeltaPosition.x == doctest::Approx(0.2f).epsilon(1e-3));

	SUBCASE("A teleport moves the entity; root motion goes on from there, nothing is owed") {
		character.GetComponent<Transform3DComponent>().Position = { -3.0f, 0.0f, 0.0f };
		Transform3DHierarchySystem::Propagate(*scene);
		SkinnedMeshAnimationSystem::Advance(renderer, rig.Data.get(), 0.1f);
		SkinnedMeshAnimationSystem::DeliverRootMotion(*scene, 0.1f);
		CHECK(position().x == doctest::Approx(-2.8f).epsilon(1e-3));
	}
	SUBCASE("Script mode only reports the delta") {
		renderer.RootMotion = RootMotionMode::Script;
		SkinnedMeshAnimationSystem::Advance(renderer, rig.Data.get(), 0.1f);
		SkinnedMeshAnimationSystem::DeliverRootMotion(*scene, 0.1f);
		CHECK(position().x == doctest::Approx(7.0f).epsilon(1e-3));
		CHECK(renderer.RootMotionDeltaPosition.x == doctest::Approx(0.2f).epsilon(1e-3));
	}
	SUBCASE("Turning turns the entity") {
		renderer.Clip = "Turn";
		renderer.RootMotionXZ = false;
		renderer.RootMotionYaw = true;
		for (int i = 0; i < 10; ++i) {
			SkinnedMeshAnimationSystem::Advance(renderer, rig.Data.get(), 0.1f);
			SkinnedMeshAnimationSystem::DeliverRootMotion(*scene, 0.1f);
		}
		// 90 + 90 degrees: facing -Z (forward is -Z in Funke; the +Z axis now points along world -Z).
		const glm::vec3 axisZ = glm::normalize(glm::vec3(character.GetComponent<Transform3DComponent>().WorldMatrix[2]));
		CHECK(axisZ.z == doctest::Approx(-1.0f).epsilon(1e-3));
		CHECK(renderer.RootMotionDeltaYaw == doctest::Approx(k_HalfPi * 0.1f).epsilon(1e-3));
	}
}

TEST_CASE("An Animator's root motion: loops, crossfades, play jumps and culling keep the tempo") {
	const RigAsset rig(0x500750002ull);
	constexpr uint64_t k_ControllerGuid = 0x500750003ull;
	AnimatorController controller;
	AnimatorState walk;
	walk.Name = "Walk";
	walk.ModelClip = "Walk";
	AnimatorState run;
	run.Name = "Run";
	run.ModelClip = "Run";
	AnimatorState idle;
	idle.Name = "Idle";
	controller.States = { walk, run, idle };
	AnimatorControllerLibrary::Set(k_ControllerGuid, controller);
	struct Cleanup {
		~Cleanup() { AnimatorControllerLibrary::Invalidate(k_ControllerGuid); }
	} cleanup;

	auto scene = Scene::CreateDetachedScene("Root motion animator");
	Entity camera = scene->CreateEmptyEntity();
	camera.AddComponent<Transform3DComponent>();
	camera.AddComponent<Camera3DComponent>();
	Entity root = scene->CreateEmptyEntity();
	root.AddComponent<NameComponent>("Character");
	root.AddComponent<Transform3DComponent>().Position = { 0.0f, 0.0f, -10.0f };
	Entity body = scene->CreateEmptyEntity();
	body.AddComponent<NameComponent>("Body");
	body.AddComponent<Transform3DComponent>();
	auto& renderer = body.AddComponent<SkinnedMeshRendererComponent>();
	renderer.Model = rig.Guid;
	renderer.RootMotion = RootMotionMode::Apply;
	body.SetParent(root);
	AnimatorComponent& animator = root.AddComponent<AnimatorComponent>();
	animator.Controller = k_ControllerGuid;
	Transform3DHierarchySystem::Propagate(*scene);
	auto pendingZ = [&] { return renderer.PendingRootMotion.Translation.z; };

	AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
	AnimatorRuntime* runtime = animator.Runtime.Get();
	REQUIRE(runtime);
	REQUIRE(runtime->GetRig() == body.GetHandle());
	// The pose the Animator draws has the motion taken out.
	CHECK(SkinnedMeshAnimationSystem::GetDrawnPose(renderer, *rig.Data).RootMotionNode == 1);

	for (int i = 0; i < 15; ++i) AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.1f, false);
	CHECK(pendingZ() == doctest::Approx(3.0f).epsilon(1e-3));
	CHECK(renderer.PendingRootMotionTime == doctest::Approx(1.5f));

	SUBCASE("Play jumps add nothing, a crossfade blends") {
		renderer.PendingRootMotion = {};
		REQUIRE(runtime->Play("Walk", 0.95f));
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.1f, false);
		CHECK(pendingZ() == doctest::Approx(0.2f).epsilon(1e-3));
		renderer.PendingRootMotion = {};
		REQUIRE(runtime->CrossFade("Run", 0.5f));
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.1f, false);
		CHECK(pendingZ() == doctest::Approx(0.22f).epsilon(1e-3));
		// A state without model clips adds no motion but its time still counts.
		renderer.PendingRootMotion = {};
		REQUIRE(runtime->Play("Idle", 0.0f));
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.1f, false);
		CHECK(renderer.PendingRootMotion.IsZero());
	}
	SUBCASE("Animator speed and pausing") {
		renderer.PendingRootMotion = {};
		animator.Speed = -1.0f;
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.1f, false);
		CHECK(pendingZ() == doctest::Approx(-0.2f).epsilon(1e-3));
		animator.Speed = 0.0f;
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.1f, false);
		CHECK(pendingZ() == doctest::Approx(-0.2f).epsilon(1e-3));
	}
	SUBCASE("Off screen and far away, the motion keeps its tempo") {
		const GraphicsSettings project;
		const AnimationCullingMode modes[] = { AnimationCullingMode::CullPose, AnimationCullingMode::CullCompletely };
		for (AnimationCullingMode mode : modes) {
			CAPTURE(static_cast<int>(mode));
			animator.CullingMode = mode;
			// Behind the camera.
			root.GetComponent<Transform3DComponent>().Position = { 0.0f, 0.0f, 20.0f };
			Transform3DHierarchySystem::Propagate(*scene);
			renderer.PendingRootMotion = {};
			renderer.PendingRootMotionTime = 0.0f;
			for (uint64_t frame = 100; frame < 140; ++frame) AnimatorSystem::StepScene(*scene, false, 0.01f, 0.01f, frame, project);
			// Stepped in batches, but every batch carries its time: 2 m per second of played time, nothing dropped.
			CHECK(renderer.PendingRootMotionTime > 0.3f);
			CHECK(pendingZ() == doctest::Approx(2.0f * renderer.PendingRootMotionTime).epsilon(1e-3));
		}
		// Without root motion Cull Completely still pauses.
		renderer.RootMotion = RootMotionMode::InPlace;
		renderer.PendingRootMotion = {};
		renderer.PendingRootMotionTime = 0.0f;
		const float before = runtime->GetStateMachine().GetCurrentNormalizedTime(runtime->GetClipInfos());
		for (uint64_t frame = 140; frame < 160; ++frame) AnimatorSystem::StepScene(*scene, false, 0.01f, 0.01f, frame, project);
		CHECK(runtime->GetStateMachine().GetCurrentNormalizedTime(runtime->GetClipInfos()) == doctest::Approx(before));
		renderer.RootMotion = RootMotionMode::Apply;

		animator.CullingMode = AnimationCullingMode::AlwaysAnimate;
		animator.DistanceRate = AnimationDistanceRate::Custom;
		animator.HalfRateDistance = 1.0f;
		animator.QuarterRateDistance = 2.0f;
		root.GetComponent<Transform3DComponent>().Position = { 0.0f, 0.0f, -50.0f };
		Transform3DHierarchySystem::Propagate(*scene);
		renderer.PendingRootMotion = {};
		renderer.PendingRootMotionTime = 0.0f;
		uint32_t steps = 0;
		for (uint64_t frame = 200; frame < 240; ++frame) steps += AnimatorSystem::StepScene(*scene, false, 0.01f, 0.01f, frame, project);
		CHECK(steps <= 11u);
		CHECK(pendingZ() == doctest::Approx(2.0f * renderer.PendingRootMotionTime).epsilon(1e-3));
		CHECK(renderer.PendingRootMotionTime > 0.35f);
	}
	SUBCASE("Apply moves the Animator's entity, not the mesh below it") {
		renderer.PendingRootMotion = {};
		renderer.PendingRootMotionTime = 0.0f;
		for (int i = 0; i < 5; ++i) {
			AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.1f, false);
			SkinnedMeshAnimationSystem::DeliverRootMotion(*scene, 0.1f);
		}
		CHECK(root.GetComponent<Transform3DComponent>().Position.z == doctest::Approx(-9.0f).epsilon(1e-3));
		CHECK(body.GetComponent<Transform3DComponent>().Position.z == doctest::Approx(0.0f));
	}
}

#if FUNKE_WITH_PHYSICS3D
TEST_CASE("Root motion through a Character Controller 3D: a blocked move is dropped, not owed") {
	const RigAsset rig(0x500750004ull);
	auto scene = Scene::CreateDetachedScene("Root motion controller");
	auto box = [&](const Vec3& position, const Vec3& size) {
		Entity entity = scene->CreateEmptyEntity();
		auto& transform = entity.AddComponent<Transform3DComponent>();
		transform.Position = position;
		transform.Scale = size;
		entity.AddComponent<BoxCollider3DComponent>();
		return entity;
	};
	box({ 0.0f, -0.5f, 0.0f }, { 40.0f, 1.0f, 40.0f });
	// A wall 4 m ahead (+Z).
	Entity wall = box({ 0.0f, 1.0f, 4.5f }, { 10.0f, 2.0f, 1.0f });
	Entity player = scene->CreateEmptyEntity();
	player.AddComponent<Transform3DComponent>();
	player.AddComponent<CharacterController3DComponent>();
	Entity body = scene->CreateEmptyEntity();
	body.AddComponent<Transform3DComponent>();
	auto& renderer = body.AddComponent<SkinnedMeshRendererComponent>();
	renderer = Walker();
	renderer.Model = rig.Guid;
	body.SetParent(player);
	PhysicsWorld3D world;
	constexpr float k_Step = 1.0f / 50.0f;
	auto feet = [&] { return player.GetComponent<Transform3DComponent>().GetWorldPosition(); };
	auto step = [&] {
		auto& smr = body.GetComponent<SkinnedMeshRendererComponent>();
		SkinnedMeshAnimationSystem::Advance(smr, rig.Data.get(), k_Step);
		SkinnedMeshAnimationSystem::DeliverRootMotion(*scene, k_Step);
		Transform3DHierarchySystem::Propagate(*scene);
		world.Simulate(*scene, k_Step);
	};

	for (int i = 0; i < 50; ++i) step();
	// 2 m/s for a second.
	CHECK(feet().z == doctest::Approx(2.0f).epsilon(0.05));
	CHECK(player.GetComponent<CharacterController3DComponent>().MoveVelocity.z == doctest::Approx(2.0f).epsilon(1e-3));
	// Pushing against the wall for three seconds.
	for (int i = 0; i < 150; ++i) step();
	const float blockedAt = feet().z;
	CHECK(blockedAt > 3.4f);
	CHECK(blockedAt < 3.65f);
	CHECK(body.GetComponent<SkinnedMeshRendererComponent>().PendingRootMotion.IsZero());

	// The wall goes: the character walks on at clip speed, without the three blocked seconds as a burst.
	scene->DestroyEntity(wall);
	for (int i = 0; i < 10; ++i) step();
	CHECK(feet().z - blockedAt == doctest::Approx(0.4f).epsilon(0.1));
}
#endif

TEST_CASE("Skinned Mesh Renderer root motion fields round-trip and are only written when changed") {
	const ComponentInfo* info = SceneManager::GetComponentRegistryOrBuiltIn().FindBySerializedName("SkinnedMeshRenderer");
	REQUIRE(info);
	auto scene = Scene::CreateDetachedScene("Root motion serialization");
	Entity entity = scene->CreateEmptyEntity();
	auto& renderer = entity.AddComponent<SkinnedMeshRendererComponent>();
	Json::Value plain = info->serialize(entity);
	CHECK(plain.FindMember("rootMotion") == nullptr);
	CHECK(plain.FindMember("rootMotionBone") == nullptr);

	renderer.RootMotion = RootMotionMode::Script;
	renderer.RootMotionBone = "Hips";
	renderer.RootMotionXZ = false;
	renderer.RootMotionY = true;
	renderer.RootMotionYaw = true;
	const Json::Value saved = info->serialize(entity);
	Entity copy = scene->CreateEmptyEntity();
	copy.AddComponent<SkinnedMeshRendererComponent>();
	info->deserialize(copy, saved);
	const auto& loaded = copy.GetComponent<SkinnedMeshRendererComponent>();
	CHECK(loaded.RootMotion == RootMotionMode::Script);
	CHECK(loaded.RootMotionBone == "Hips");
	CHECK_FALSE(loaded.RootMotionXZ);
	CHECK(loaded.RootMotionY);
	CHECK(loaded.RootMotionYaw);
	CHECK(loaded.GetRootMotionAxes() == (RootMotionAxis::Y | RootMotionAxis::Yaw));
}
#endif
