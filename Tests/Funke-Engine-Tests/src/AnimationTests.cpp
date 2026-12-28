#include <doctest/doctest.h>

#include "Animation/AnimationBinding.hpp"
#include "Animation/AnimationClip.hpp"
#include "Animation/AnimatorController.hpp"
#include "Animation/AnimatorRuntime.hpp"
#include "Animation/AnimatorStateMachine.hpp"
#include "Collections/Curve.hpp"
#include "Components/General/AnimatorComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/RectTransform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/ImageComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Inspector/PropertyDescriptor.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/StructFieldBytes.hpp"
#include "Systems/AnimatorSystem.hpp"
#if FUNKE_WITH_3D
#include "Graphics/SkeletalAnimation.hpp"
#endif

#include <algorithm>
#include <string>
#include <cmath>
#include <vector>

using namespace Funke;

namespace {
	AnimationCurve MakeCurve(std::initializer_list<std::pair<float, float>> keys, KeyInterpolation interpolation = KeyInterpolation::Linear) {
		AnimationCurve curve;
		for (const auto& [t, v] : keys) curve.SetKey(t, v, interpolation);
		return curve;
	}

	// Idle (1 s loop) -> Run on IsRunning, Run -> Idle on !IsRunning, Any State -> Jump (0.5 s, once) on the Jump trigger,
	// Jump -> Idle at its end.
	AnimatorController MakeLocomotion() {
		AnimatorController c;
		c.Parameters = {
			{ "IsRunning", AnimatorParameterType::Bool },
			{ "Jump", AnimatorParameterType::Trigger },
			{ "Speed", AnimatorParameterType::Float, 0.0f },
		};
		c.States = { { "Idle", 1 }, { "Run", 2 }, { "Jump", 3, 1.0f, AnimatorStateLoop::Once } };

		AnimatorTransition toRun;
		toRun.From = 0; toRun.To = 1; toRun.Duration = 0.2f;
		toRun.Conditions = { { "IsRunning", AnimatorConditionMode::If } };
		AnimatorTransition toIdle;
		toIdle.From = 1; toIdle.To = 0; toIdle.Duration = 0.2f;
		toIdle.Conditions = { { "IsRunning", AnimatorConditionMode::IfNot } };
		AnimatorTransition jump;
		jump.From = AnimatorTransition::k_AnyState; jump.To = 2; jump.Duration = 0.0f;
		jump.Conditions = { { "Jump", AnimatorConditionMode::If } };
		AnimatorTransition land;
		land.From = 2; land.To = 0; land.Duration = 0.0f; land.HasExitTime = true; land.ExitTime = 1.0f;
		c.Transitions = { toRun, toIdle, jump, land };
		return c;
	}

	std::vector<AnimatorStateClipInfo> LocomotionClips() {
		return { { 1.0f, true }, { 0.5f, true }, { 0.5f, false } };
	}

	class ScriptFieldCallbacksScope {
	public:
		ScriptFieldCallbacksScope()
			: m_PreviousCallbacks(ScriptEngine::GetCallbacks()), m_PreviousCurrent(s_Current) {
			s_Current = this;
			auto& callbacks = const_cast<ManagedCallbacks&>(ScriptEngine::GetCallbacks());
			callbacks = {};
			callbacks.GetScriptFields = [](int32_t handle) -> const char* {
				++s_Current->ReadCount;
				if (handle != k_Handle) return nullptr;
				s_Current->m_Json = s_Current->FieldAvailable
					? "[{\"name\":\"Value\",\"type\":\"" + s_Current->Type + "\",\"value\":\"" + s_Current->Value.ToString() + "\"}]"
					: "[]";
				return s_Current->m_Json.c_str();
			};
			callbacks.SetScriptField = [](int32_t handle, const char* field, const char* value) {
				if (handle == k_Handle && std::string(field) == "Value")
					s_Current->Value = PropertyValue::FromString(PropertyType::Vec2, value);
			};
		}

		~ScriptFieldCallbacksScope() {
			const_cast<ManagedCallbacks&>(ScriptEngine::GetCallbacks()) = m_PreviousCallbacks;
			s_Current = m_PreviousCurrent;
		}

		ScriptFieldCallbacksScope(const ScriptFieldCallbacksScope&) = delete;
		ScriptFieldCallbacksScope& operator=(const ScriptFieldCallbacksScope&) = delete;

		static constexpr uint32_t k_Handle = 91;
		PropertyValue Value = PropertyValue::FromString(PropertyType::Vec2, "0,0");
		std::string Type = "vector2";
		bool FieldAvailable = true;
		int ReadCount = 0;

	private:
		inline static ScriptFieldCallbacksScope* s_Current = nullptr;
		ManagedCallbacks m_PreviousCallbacks;
		ScriptFieldCallbacksScope* m_PreviousCurrent;
		std::string m_Json;
	};
}

TEST_CASE("Animator script channels preserve live fields and reapply constant poses") {
	ScriptFieldCallbacksScope fields;
	auto scene = Scene::CreateDetachedScene("AnimatorScriptFields");
	Entity root = scene->CreateEntity("Root");
	auto& scripts = root.AddComponent<ScriptComponent>();
	scripts.AddScript("AnimatedScript");
	scripts.Scripts.back().SetGCHandle(ScriptFieldCallbacksScope::k_Handle);

	constexpr uint64_t k_ClipGuid = 0xA11CE0004ull;
	AnimationClip clip;
	clip.Length = 1.0f;
	AnimationTrack track;
	track.Component = "AnimatedScript";
	track.Property = "Value.x";
	track.Curve = MakeCurve({ { 0.0f, 2.0f }, { 0.5f, 2.0f }, { 1.0f, 4.0f } });
	clip.Tracks = { track };
	AnimationClipLibrary::Set(k_ClipGuid, clip);

	AnimatorComponent animator;
	animator.Clip = k_ClipGuid;
	AnimatorRuntime runtime;
	REQUIRE(runtime.Sync(animator));
	runtime.ApplyStatePose(*scene, root, 0, 0.0f);
	CHECK(runtime.GetBindingErrors().empty());
	CHECK(fields.Value.FloatVec[0] == doctest::Approx(2.0f));

	SUBCASE("Script changes to unanimated channels survive the next pose") {
		fields.Value.FloatVec[1] = 10.0f;
		runtime.ApplyStatePose(*scene, root, 0, 0.75f);
		CHECK(fields.Value.FloatVec[0] == doctest::Approx(3.0f));
		CHECK(fields.Value.FloatVec[1] == doctest::Approx(10.0f));
	}
	SUBCASE("The same pose overrides later script changes to animated channels") {
		fields.Value.FloatVec[0] = 99.0f;
		runtime.ApplyStatePose(*scene, root, 0, 0.5f);
		CHECK(fields.Value.FloatVec[0] == doctest::Approx(2.0f));
	}

	AnimationClipLibrary::Invalidate(k_ClipGuid);
}

TEST_CASE("Animation script targets validate live fields and restore authored values") {
	ScriptFieldCallbacksScope fields;
	auto scene = Scene::CreateDetachedScene("AnimationScriptTargets");
	Entity root = scene->CreateEntity("Root");
	auto& scripts = root.AddComponent<ScriptComponent>();
	scripts.AddScript("AnimatedScript");
	scripts.Scripts.back().SetGCHandle(ScriptFieldCallbacksScope::k_Handle);
	AnimationTrack track;
	track.Component = "AnimatedScript";
	track.Property = "Value.x";
	AnimationTargetSet targets;
	int channel = -1;
	std::string error;
	const int target = targets.Resolve(*scene, root, track, channel, error);
	REQUIRE(target >= 0);
	PropertyValue authored;
	REQUIRE(targets.Read(*scene, target, authored));

	SUBCASE("A replaced managed instance requires rebinding before reading or writing") {
		scripts.Scripts.back().SetGCHandle(ScriptFieldCallbacksScope::k_Handle + 1);
		const int reads = fields.ReadCount;
		CHECK_FALSE(targets.Read(*scene, target, authored));
		CHECK_FALSE(targets.Write(*scene, target, authored));
		CHECK(fields.ReadCount == reads);
	}
	SUBCASE("A removed field cannot be read from the cached pose") {
		fields.FieldAvailable = false;
		CHECK_FALSE(targets.Read(*scene, target, authored));
	}
	SUBCASE("A changed field type requires rebinding") {
		fields.Type = "float";
		CHECK_FALSE(targets.Read(*scene, target, authored));
	}
	SUBCASE("Restoring the last authored value replaces external script changes") {
		fields.Value.FloatVec[0] = 99.0f;
		CHECK(targets.Write(*scene, target, authored));
		CHECK(fields.Value == authored);
	}
}

TEST_CASE("Animation script tracks match hand-written and stored script identities") {
	CHECK(AnimationScriptClassMatches("Pulse", "Pulse"));
	CHECK(AnimationScriptClassMatches("type:Pulse", "Pulse"));
	CHECK(AnimationScriptClassMatches("type:Game.Pulse", "Pulse"));
	CHECK(AnimationScriptClassMatches("type:Game.Pulse", "Game.Pulse"));
	CHECK(AnimationScriptClassMatches("type:Game.Pulse", "type:Game.Pulse"));
	CHECK(AnimationScriptClassMatches("Game.Pulse", "type:Pulse"));
	CHECK(AnimationScriptClassMatches("type:Game.Outer+Pulse", "Pulse"));
	CHECK_FALSE(AnimationScriptClassMatches("type:Game.Pulse", "Other.Pulse"));
	CHECK_FALSE(AnimationScriptClassMatches("type:Game.Pulse", "Puls"));
	CHECK_FALSE(AnimationScriptClassMatches("type:Game.Pulse", "Game"));
	CHECK_FALSE(AnimationScriptClassMatches("type:", ""));
}

TEST_CASE("Animator script tracks bind once the script instance exists") {
	ScriptFieldCallbacksScope fields;
	auto scene = Scene::CreateDetachedScene("AnimatorLateScripts");
	Entity root = scene->CreateEntity("Root");

	constexpr uint64_t k_ClipGuid = 0xA11CE0005ull;
	AnimationClip clip;
	clip.Length = 1.0f;
	AnimationTrack track;
	track.Component = "AnimatedScript";
	track.Property = "Value.x";
	track.Curve = MakeCurve({ { 0.0f, 2.0f }, { 1.0f, 4.0f } });
	clip.Tracks = { track };
	AnimationClipLibrary::Set(k_ClipGuid, clip);
	AnimatorComponent animator;
	animator.Clip = k_ClipGuid;
	AnimatorRuntime runtime;
	REQUIRE(runtime.Sync(animator));

	SUBCASE("An attached script binds when its managed instance is created, under its migrated identity") {
		auto& scripts = root.AddComponent<ScriptComponent>();
		scripts.AddScript("type:Game.AnimatedScript");
		runtime.ApplyStatePose(*scene, root, 0, 0.0f);
		REQUIRE(runtime.GetBindingErrors().size() == 1);
		CHECK(runtime.GetBindingErrors()[0].find("no instance yet") != std::string::npos);
		CHECK(fields.Value.FloatVec[0] == doctest::Approx(0.0f));

		root.GetComponent<ScriptComponent>().Scripts.back().SetGCHandle(ScriptFieldCallbacksScope::k_Handle);
		runtime.ApplyStatePose(*scene, root, 0, 0.5f);
		CHECK(runtime.GetBindingErrors().empty());
		CHECK(fields.Value.FloatVec[0] == doctest::Approx(3.0f));
	}
	SUBCASE("A script added after the Animator bound is picked up") {
		runtime.ApplyStatePose(*scene, root, 0, 0.0f);
		REQUIRE(runtime.GetBindingErrors().size() == 1);
		auto& scripts = root.AddComponent<ScriptComponent>();
		scripts.AddScript("AnimatedScript");
		scripts.Scripts.back().SetGCHandle(ScriptFieldCallbacksScope::k_Handle);
		runtime.ApplyStatePose(*scene, root, 0, 1.0f);
		CHECK(runtime.GetBindingErrors().empty());
		CHECK(fields.Value.FloatVec[0] == doctest::Approx(4.0f));
	}
	SUBCASE("A recreated instance (hot reload) rebinds after a gap without one") {
		auto& scripts = root.AddComponent<ScriptComponent>();
		scripts.AddScript("AnimatedScript");
		scripts.Scripts.back().SetGCHandle(ScriptFieldCallbacksScope::k_Handle);
		runtime.ApplyStatePose(*scene, root, 0, 0.0f);
		CHECK(runtime.GetBindingErrors().empty());

		// The reload tears the instance down first; the Animator waits instead of dropping the track.
		root.GetComponent<ScriptComponent>().Scripts.back().Unbind();
		runtime.ApplyStatePose(*scene, root, 0, 0.0f);
		runtime.ApplyStatePose(*scene, root, 0, 0.0f);
		CHECK(runtime.GetBindingErrors().size() == 1);

		root.GetComponent<ScriptComponent>().Scripts.back().SetGCHandle(ScriptFieldCallbacksScope::k_Handle);
		runtime.ApplyStatePose(*scene, root, 0, 0.5f);
		CHECK(runtime.GetBindingErrors().empty());
		CHECK(fields.Value.FloatVec[0] == doctest::Approx(3.0f));
	}

	AnimationClipLibrary::Invalidate(k_ClipGuid);
}

TEST_CASE("Editable curve returns the exact interior key even with a vertical tangent") {
	Curve curve;
	curve.Keys = {
		{ { 0, 0 }, {}, { 0.5f, 0 } },
		{ { 0.5f, 0 }, { 0, 1 }, {} },
		{ { 1, 0 }, {}, {} },
	};
	CHECK(curve.Evaluate(0.5f) == 0.0f);
	CHECK(curve.Evaluate(std::nextafter(0.5f, 0.0f)) > 0.0f);
	CHECK(curve.Evaluate(std::nextafter(0.5f, 1.0f)) == 0.0f);
	curve.Keys[1].Pos.y = -2.5f;
	CHECK(curve.Evaluate(0.5f) == -2.5f);
}

TEST_CASE("Animation curves interpolate linear, step and bezier segments and clamp outside the keys") {
	const AnimationCurve linear = MakeCurve({ { 0.0f, 0.0f }, { 1.0f, 10.0f } });
	CHECK(linear.Evaluate(-1.0f) == doctest::Approx(0.0f));
	CHECK(linear.Evaluate(0.25f) == doctest::Approx(2.5f));
	CHECK(linear.Evaluate(5.0f) == doctest::Approx(10.0f));

	const AnimationCurve step = MakeCurve({ { 0.0f, 1.0f }, { 1.0f, 2.0f } }, KeyInterpolation::Step);
	CHECK(step.Evaluate(0.99f) == doctest::Approx(1.0f));
	CHECK(step.Evaluate(1.0f) == doctest::Approx(2.0f));

	// Flat tangents make an ease-in-out: halfway stays halfway, a quarter in is below linear.
	AnimationCurve bezier = MakeCurve({ { 0.0f, 0.0f }, { 1.0f, 1.0f } }, KeyInterpolation::Bezier);
	CHECK(bezier.Evaluate(0.5f) == doctest::Approx(0.5f));
	CHECK(bezier.Evaluate(0.25f) < 0.25f);
	// Slope-matching tangents reproduce the straight line.
	bezier.Keys[0].OutTangent = 1.0f;
	bezier.Keys[1].InTangent = 1.0f;
	CHECK(bezier.Evaluate(0.25f) == doctest::Approx(0.25f));
}

TEST_CASE("SetKey keeps keys sorted and replaces a key at the same time") {
	AnimationCurve curve;
	curve.SetKey(1.0f, 1.0f);
	curve.SetKey(0.0f, 0.0f);
	curve.SetKey(0.5f, 7.0f);
	const int replaced = curve.SetKey(0.5f, 3.0f);
	REQUIRE(curve.Keys.size() == 3);
	CHECK(replaced == 1);
	CHECK(curve.Keys[1].Value == doctest::Approx(3.0f));
	CHECK(curve.Keys.front().Time == doctest::Approx(0.0f));
}

TEST_CASE("Animation clips round-trip through JSON") {
	AnimationClip clip;
	clip.Length = 2.0f;
	clip.Loop = false;
	clip.SampleRate = 30.0f;
	AnimationTrack position;
	position.Path = "Arm/Hand";
	position.Component = "Transform3D";
	position.Property = "Position.x";
	position.Curve = MakeCurve({ { 0.0f, 1.0f }, { 2.0f, -1.0f } });
	position.Curve.Keys[0].Interpolation = KeyInterpolation::Bezier;
	position.Curve.Keys[0].OutTangent = 0.5f;
	AnimationTrack sprite;
	sprite.Component = "SpriteRenderer";
	sprite.Property = "Texture";
	sprite.DiscreteKeys = { { 0.0f, "123456789012345678" }, { 1.0f, "42" } };
	clip.Tracks = { position, sprite };
	clip.Events = { { 0.5f, "OnFootstep", "left" } };

	const AnimationClip loaded = AnimationClipFromJson(Json::Parse(Json::Stringify(AnimationClipToJson(clip))));
	CHECK(loaded == clip);
}

TEST_CASE("Animation rotation modes round-trip and legacy clips retain multi-turn Euler") {
	AnimationClip clip;
	for (const RotationInterpolation mode : { RotationInterpolation::EulerMultiTurn, RotationInterpolation::ShortestAngle, RotationInterpolation::Quaternion }) {
		AnimationTrack track;
		track.Component = "Transform3D";
		track.Property = "Rotation.z";
		track.RotationMode = mode;
		track.Curve = MakeCurve({ { 0, 0 }, { 1, 1080 } });
		clip.Tracks.push_back(track);
	}
	const Json::Value json = AnimationClipToJson(clip);
	CHECK(AnimationClipFromJson(Json::Parse(Json::Stringify(json))) == clip);
	CHECK(json.FindMember("tracks")->GetArray()[0].FindMember("rotationMode") == nullptr);
	for (const char* mode : { "", ",\"rotationMode\":\"future-mode\"", ",\"rotationMode\":42" }) {
		const auto loaded = AnimationClipFromJson(Json::Parse(std::string("{\"tracks\":[{\"component\":\"Transform3D\",\"property\":\"Rotation.z\"")
			+ mode + ",\"keys\":[{\"t\":0,\"v\":0},{\"t\":1,\"v\":1080}]}]}"));
		REQUIRE(loaded.Tracks.size() == 1);
		CHECK(loaded.Tracks[0].RotationMode == RotationInterpolation::EulerMultiTurn);
		CHECK(loaded.Tracks[0].Curve.Evaluate(0.5f) == doctest::Approx(540.0f));
	}
}

TEST_CASE("Animation shortest-angle curves cross wrap boundaries while Euler preserves full turns") {
	const auto wrap = MakeCurve({ { 0, 350 }, { 1, 10 } });
	CHECK(wrap.Evaluate(0.5f) == doctest::Approx(180.0f));
	CHECK(wrap.Evaluate(0.5f, RotationInterpolation::ShortestAngle) == doctest::Approx(360.0f));
	CHECK(wrap.Evaluate(0.25f, RotationInterpolation::ShortestAngle) == doctest::Approx(355.0f));
	CHECK(wrap.Evaluate(1.0f, RotationInterpolation::ShortestAngle) == doctest::Approx(10.0f));
	const auto signedWrap = MakeCurve({ { 0, -179 }, { 1, 179 } });
	CHECK(signedWrap.Evaluate(0.5f, RotationInterpolation::ShortestAngle) == doctest::Approx(-180.0f));
	const auto turns = MakeCurve({ { 0, -720 }, { 1, 1080 } });
	CHECK(turns.Evaluate(0.25f) == doctest::Approx(-270.0f));
	CHECK(turns.Evaluate(0.75f) == doctest::Approx(630.0f));
	const auto step = MakeCurve({ { 0, 350 }, { 1, 10 } }, KeyInterpolation::Step);
	CHECK(step.Evaluate(0.5f, RotationInterpolation::ShortestAngle) == doctest::Approx(350.0f));
	const auto smooth = MakeCurve({ { 0, 350 }, { 1, 10 } }, KeyInterpolation::Bezier);
	CHECK(smooth.Evaluate(0.5f, RotationInterpolation::ShortestAngle) == doctest::Approx(360.0f));
}

TEST_CASE("Animation quaternion properties normalize and slerp complete xyzw groups") {
	std::array<AnimationTrack, 4> tracks;
	AnimationRotationBinding binding;
	binding.Active = true;
	binding.Mode = RotationInterpolation::Quaternion;
	const glm::quat from(1, 0, 0, 0);
	const glm::quat to = glm::quat(glm::radians(glm::vec3(120, -35, 80)));
	for (int c = 0; c < 4; ++c) {
		tracks[c].Curve = MakeCurve({ { 0, from[c] * 2.0f }, { 1, -to[c] * 3.0f } });
		binding.Tracks[c] = &tracks[c];
	}
	std::string error;
	REQUIRE(ValidateAnimationRotation(binding, RotationProperty::Quaternion, PropertyType::Vec4, error));
	PropertyValue base;
	base.Type = PropertyType::Vec4;
	base.FloatVec[3] = 1;
	const auto sampled = EvaluateAnimationRotation(binding, RotationProperty::Quaternion, base, 0.25f);
	const glm::quat actual(sampled.FloatVec[3], sampled.FloatVec[0], sampled.FloatVec[1], sampled.FloatVec[2]);
	CHECK(glm::length(actual) == doctest::Approx(1.0f));
	CHECK(std::abs(glm::dot(actual, glm::slerp(from, to, 0.25f))) == doctest::Approx(1.0f));
	PropertyValue destination = base;
	destination.FloatVec = { to.x, to.y, to.z, to.w };
	const auto blended = BlendAnimationRotation(base, destination, 0.25f, RotationProperty::Quaternion, RotationInterpolation::EulerMultiTurn);
	CHECK(std::abs(glm::dot(glm::quat(blended.FloatVec[3], blended.FloatVec[0], blended.FloatVec[1], blended.FloatVec[2]),
		glm::slerp(from, to, 0.25f))) == doctest::Approx(1.0f));

	SUBCASE("Missing quaternion channel is rejected") {
		binding.Tracks[3] = nullptr;
		CHECK_FALSE(ValidateAnimationRotation(binding, RotationProperty::Quaternion, PropertyType::Vec4, error));
	}
	SUBCASE("Quaternion mode also requires complete Euler orientation channels") {
		for (auto& track : tracks) track.RotationMode = RotationInterpolation::Quaternion;
		binding.Tracks[2] = nullptr;
		binding.Tracks[3] = nullptr;
		CHECK_FALSE(ValidateAnimationRotation(binding, RotationProperty::EulerDegrees, PropertyType::Vec3, error));
	}
	SUBCASE("Mismatched times are rejected") {
		tracks[1].Curve.Keys[1].Time = 2;
		CHECK_FALSE(ValidateAnimationRotation(binding, RotationProperty::Quaternion, PropertyType::Vec4, error));
	}
	SUBCASE("Bezier quaternion components are rejected") {
		tracks[1].Curve.Keys[0].Interpolation = KeyInterpolation::Bezier;
		CHECK_FALSE(ValidateAnimationRotation(binding, RotationProperty::Quaternion, PropertyType::Vec4, error));
	}
	SUBCASE("A quaternion property cannot request scalar shortest-angle interpolation") {
		tracks[0].RotationMode = RotationInterpolation::ShortestAngle;
		CHECK_FALSE(ValidateAnimationRotation(binding, RotationProperty::Quaternion, PropertyType::Vec4, error));
	}
	SUBCASE("Zero quaternions fall back to identity") {
		for (auto& track : tracks) for (auto& key : track.Curve.Keys) key.Value = 0;
		CHECK(EvaluateAnimationRotation(binding, RotationProperty::Quaternion, base, 0.25f).FloatVec == base.FloatVec);
	}
}

TEST_CASE("Animator scalar rotation metadata applies shortest-angle to UI transforms") {
	auto scene = Scene::CreateDetachedScene("ScalarRotation");
	Entity root = scene->CreateEntity("Root");
	root.AddComponent<RectTransform2DComponent>();
	constexpr uint64_t k_ClipGuid = 0xA11CE0030ull;
	AnimationClip clip;
	AnimationTrack track;
	track.Component = "RectTransform2D";
	track.Property = "Rotation";
	track.RotationMode = RotationInterpolation::ShortestAngle;
	track.Curve = MakeCurve({ { 0, 350 }, { 1, 10 } });
	clip.Tracks = { track };
	AnimationClipLibrary::Set(k_ClipGuid, clip);
	AnimatorComponent animator;
	animator.Clip = k_ClipGuid;
	AnimatorRuntime runtime;
	REQUIRE(runtime.Sync(animator));
	runtime.ApplyStatePose(*scene, root, 0, 0.5f);
	CHECK(runtime.GetBindingErrors().empty());
	CHECK(glm::degrees(root.GetComponent<RectTransform2DComponent>().LocalRotation) == doctest::Approx(360.0f));
	AnimationClipLibrary::Invalidate(k_ClipGuid);
}

TEST_CASE("Animator controllers round-trip through JSON with transitions referencing states by name") {
	const AnimatorController controller = MakeLocomotion();
	const Json::Value json = AnimatorControllerToJson(controller);
	const AnimatorController loaded = AnimatorControllerFromJson(Json::Parse(Json::Stringify(json)));
	CHECK(loaded == controller);

	// Removing a state drops its transitions and shifts the others.
	AnimatorController edited = loaded;
	edited.RemoveState(0);
	CHECK(edited.States.size() == 2);
	CHECK(edited.Transitions.size() == 1);
	CHECK(edited.Transitions[0].From == AnimatorTransition::k_AnyState);
	CHECK(edited.Transitions[0].To == 1);
}

TEST_CASE("Bool parameters switch Idle and Run with a crossfade") {
	const AnimatorController controller = MakeLocomotion();
	const std::vector<AnimatorStateClipInfo> clips = LocomotionClips();
	AnimatorStateMachine machine;
	machine.Reset(controller);
	CHECK(machine.GetCurrentState() == 0);

	machine.Update(controller, clips, 0.1f);
	CHECK(machine.GetCurrentState() == 0);
	CHECK_FALSE(machine.IsInTransition());

	REQUIRE(machine.SetBool("IsRunning", true));
	machine.Update(controller, clips, 0.016f);
	CHECK(machine.IsInTransition());
	CHECK(machine.GetNextState() == 1);

	machine.Update(controller, clips, 0.1f);
	std::vector<AnimatorPlaybackSample> samples;
	machine.GetSamples(clips, samples);
	REQUIRE(samples.size() == 2);
	CHECK(samples[0].Weight == doctest::Approx(0.5f));
	CHECK(samples[1].Weight == doctest::Approx(0.5f));

	machine.Update(controller, clips, 0.15f);
	CHECK_FALSE(machine.IsInTransition());
	CHECK(machine.GetCurrentState() == 1);

	CHECK_FALSE(machine.SetBool("Missing", true));
	CHECK_FALSE(machine.SetFloat("IsRunning", 1.0f));
}

TEST_CASE("Any State triggers are consumed and exit time returns to Idle") {
	const AnimatorController controller = MakeLocomotion();
	const std::vector<AnimatorStateClipInfo> clips = LocomotionClips();
	AnimatorStateMachine machine;
	machine.Reset(controller);

	REQUIRE(machine.SetTrigger("Jump"));
	machine.Update(controller, clips, 0.016f);
	CHECK(machine.GetCurrentState() == 2);
	CHECK_FALSE(machine.GetBool("Jump"));

	// Not restarted while playing: the trigger was consumed and CanTransitionToSelf is off.
	machine.Update(controller, clips, 0.2f);
	CHECK(machine.GetCurrentState() == 2);
	machine.Update(controller, clips, 0.35f);
	CHECK(machine.GetCurrentState() == 0);
}

TEST_CASE("Exit time of a looping state fires when the loop crosses it") {
	AnimatorController controller;
	controller.States = { { "A", 1 }, { "B", 2 } };
	AnimatorTransition t;
	t.From = 0; t.To = 1; t.HasExitTime = true; t.ExitTime = 0.75f; t.Duration = 0.0f;
	controller.Transitions = { t };
	const std::vector<AnimatorStateClipInfo> clips = { { 1.0f, true }, { 1.0f, true } };

	AnimatorStateMachine machine;
	machine.Reset(controller);
	machine.Update(controller, clips, 0.5f);
	CHECK(machine.GetCurrentState() == 0);
	machine.Update(controller, clips, 0.3f);
	CHECK(machine.GetCurrentState() == 1);
}

TEST_CASE("Play jumps to a normalized time and CrossFade blends") {
	const AnimatorController controller = MakeLocomotion();
	const std::vector<AnimatorStateClipInfo> clips = LocomotionClips();
	AnimatorStateMachine machine;
	machine.Reset(controller);

	REQUIRE(machine.Play(1, 0.5f, clips));
	CHECK(machine.GetCurrentNormalizedTime(clips) == doctest::Approx(0.5f));
	REQUIRE(machine.CrossFade(0, 0.4f));
	machine.Update(controller, clips, 0.1f);
	CHECK(machine.GetTransitionProgress() == doctest::Approx(0.25f));
}

TEST_CASE("1D blend tree weights mix neighbours, clamp at the ends and resolve shared thresholds") {
	// Listed out of order on purpose: the weights follow the thresholds, not the list.
	const std::vector<AnimatorBlendMotion> motions = { { 2, 1.0f }, { 1, 0.0f }, { 3, 3.0f } };
	std::vector<float> w(3);
	auto weights = [&](float value) { ComputeBlendTree1DWeights(motions, value, {}, w); return w; };

	CHECK(weights(-1.0f) == std::vector<float>{ 0.0f, 1.0f, 0.0f });
	CHECK(weights(0.0f) == std::vector<float>{ 0.0f, 1.0f, 0.0f });
	weights(0.25f);
	CHECK(w[0] == doctest::Approx(0.25f));
	CHECK(w[1] == doctest::Approx(0.75f));
	CHECK(w[2] == 0.0f);
	weights(2.0f);
	CHECK(w[0] == doctest::Approx(0.5f));
	CHECK(w[2] == doctest::Approx(0.5f));
	CHECK(weights(3.0f) == std::vector<float>{ 0.0f, 0.0f, 1.0f });
	CHECK(weights(100.0f) == std::vector<float>{ 0.0f, 0.0f, 1.0f });
	CHECK(weights(std::nanf("")) == std::vector<float>{ 0.0f, 1.0f, 0.0f });

	SUBCASE("Motions that cannot play are skipped and their neighbours take over") {
		const std::vector<uint8_t> usable = { 0, 1, 1 };
		ComputeBlendTree1DWeights(motions, 1.5f, usable, w);
		CHECK(w[0] == 0.0f);
		CHECK(w[1] == doctest::Approx(0.5f));
		CHECK(w[2] == doctest::Approx(0.5f));
		const std::vector<uint8_t> none = { 0, 0, 0 };
		ComputeBlendTree1DWeights(motions, 1.5f, none, w);
		CHECK(w == std::vector<float>{ 0.0f, 0.0f, 0.0f });
	}
	SUBCASE("At a shared threshold the motion listed last plays alone") {
		const std::vector<AnimatorBlendMotion> tied = { { 1, 0.0f }, { 2, 1.0f }, { 3, 1.0f } };
		ComputeBlendTree1DWeights(tied, 1.0f, {}, w);
		CHECK(w == std::vector<float>{ 0.0f, 0.0f, 1.0f });
		ComputeBlendTree1DWeights(tied, 0.5f, {}, w);
		CHECK(w[0] == doctest::Approx(0.5f));
		CHECK(w[1] == doctest::Approx(0.5f));
		CHECK(w[2] == 0.0f);
	}
}

TEST_CASE("Blend trees round-trip through JSON and only they raise the format version") {
	AnimatorController controller = MakeLocomotion();
	CHECK(AnimatorControllerToJson(controller).FindMember("version")->AsIntOr(0) == k_AnimatorControllerLegacyFormatVersion);

	AnimatorState locomotion;
	locomotion.Name = "Locomotion";
	locomotion.UsesBlendTree = true;
	locomotion.BlendTree.Parameter = "Speed";
	locomotion.BlendTree.Motions = { { 1, 0.0f }, { 2, 1.0f, 1.5f }, { 3, 2.5f } };
	controller.States.push_back(locomotion);
	AnimatorState switchedOff = locomotion;
	switchedOff.Name = "Off";
	switchedOff.UsesBlendTree = false;
	switchedOff.Clip = 4;
	controller.States.push_back(switchedOff);

	const Json::Value json = AnimatorControllerToJson(controller);
	CHECK(json.FindMember("version")->AsIntOr(0) == k_AnimatorControllerFormatVersion);
	const AnimatorController loaded = AnimatorControllerFromJson(Json::Parse(Json::Stringify(json)));
	CHECK(loaded == controller);

	// A tree type this build does not know loads as a plain state instead of blending wrongly.
	Json::Value future = Json::Parse(Json::Stringify(json));
	for (Json::Value& state : future.FindMember("states")->GetArray()) {
		if (Json::Value* tree = state.FindMember("blendTree")) {
			*tree->FindMember("type") = Json::Value("2dFreeform");
		}
	}
	const AnimatorController downgraded = AnimatorControllerFromJson(future);
	CHECK_FALSE(downgraded.States[static_cast<size_t>(downgraded.FindState("Locomotion"))].UsesBlendTree);
}

TEST_CASE("A state's time scale stretches its clock, its exit time and its crossfade source") {
	AnimatorController controller;
	controller.States = { { "Tree", 0 }, { "Next", 0 } };
	AnimatorTransition t;
	t.From = 0; t.To = 1; t.HasExitTime = true; t.ExitTime = 1.0f; t.Duration = 0.0f;
	controller.Transitions = { t };
	// Normalized blend-tree time: one cycle per 2 s.
	std::vector<AnimatorStateClipInfo> clips = { { 1.0f, false, 0.5f }, { 1.0f, true } };
	AnimatorStateMachine machine;
	machine.Reset(controller);
	machine.Update(controller, clips, 1.0f);
	CHECK(machine.GetCurrentState() == 0);
	CHECK(machine.GetCurrentNormalizedTime(clips) == doctest::Approx(0.5f));
	machine.Update(controller, clips, 1.0f);
	CHECK(machine.GetCurrentState() == 1);
}

TEST_CASE("Animation events fire once per crossing, on every loop, and at time 0 on entry") {
	AnimationClip clip;
	clip.Length = 1.0f;
	clip.Events = { { 0.0f, "Start" }, { 0.5f, "Mid" } };
	std::vector<std::string> fired;
	auto collect = [&](const AnimationEvent& e) { fired.push_back(e.Function); };

	AnimatorStateMachine::ForEachEventInWindow(clip, true, { 0, 0.0f, 0.25f, true }, collect);
	CHECK(fired == std::vector<std::string>{ "Start" });

	fired.clear();
	AnimatorStateMachine::ForEachEventInWindow(clip, true, { 0, 0.25f, 0.6f, false }, collect);
	CHECK(fired == std::vector<std::string>{ "Mid" });

	fired.clear();
	AnimatorStateMachine::ForEachEventInWindow(clip, true, { 0, 0.6f, 1.55f, false }, collect);
	CHECK(fired == std::vector<std::string>{ "Start", "Mid" });

	fired.clear();
	AnimatorStateMachine::ForEachEventInWindow(clip, false, { 0, 0.6f, 3.0f, false }, collect);
	CHECK(fired.empty());
}

TEST_CASE("Animation events share the rounded end and start of fractional loops") {
	AnimationClip clip;
	clip.Length = 0.1f;
	clip.Events = { { 0.0f, "Start" }, { clip.Length, "End" } };
	std::vector<std::string> fired;
	auto collect = [&](const AnimationEvent& event) { fired.push_back(event.Function); };
	for (int i = 0; i < 50; ++i) {
		CAPTURE(i);
		const float from = i * clip.Length + 0.075f, to = i * clip.Length + 0.125f;
		const float edge = (i + 1) * clip.Length;
		fired.clear();
		AnimatorStateMachine::ForEachEventInWindow(clip, true, { 0, from, to, false }, collect);
		CHECK(fired == std::vector<std::string>{ "End", "Start" });
		fired.clear();
		AnimatorStateMachine::ForEachEventInWindow(clip, true, { 0, from, edge, false }, collect);
		CHECK(fired == std::vector<std::string>{ "End", "Start" });
		fired.clear();
		AnimatorStateMachine::ForEachEventInWindow(clip, true, { 0, edge, to, false }, collect);
		CHECK(fired.empty());
	}
}

TEST_CASE("Animation property paths split off vector channels") {
	CHECK(ParseAnimationProperty("Position.x").Base == "Position");
	CHECK(ParseAnimationProperty("Position.x").Channel == 0);
	CHECK(ParseAnimationProperty("Color.a").Channel == 3);
	CHECK(ParseAnimationProperty("SpriteName").Channel == -1);
	CHECK(ParseAnimationProperty("Stats.Speed").Base == "Stats.Speed");
}

TEST_CASE("Animator components round-trip through their registry serializer") {
	const ComponentInfo* info = SceneManager::GetComponentRegistryOrBuiltIn().FindBySerializedName("Animator");
	REQUIRE(info);
	REQUIRE(info->serialize);
	REQUIRE(info->deserialize);

	auto scene = Scene::CreateDetachedScene("AnimatorSerialize");
	Entity source = scene->CreateEntity("Source");
	AnimatorComponent& animator = source.AddComponent<AnimatorComponent>();
	animator.Controller = 12345678901234567890ull;
	animator.Clip = 42;
	animator.Speed = 1.5f;
	animator.UpdateMode = AnimatorUpdateMode::Fixed;
	animator.ApplyInEditMode = true;
	const Json::Value json = info->serialize(source);
	CHECK(json.FindMember("controllerAsset") != nullptr);

	Entity target = scene->CreateEntity("Target");
	target.AddComponent<AnimatorComponent>();
	info->deserialize(target, Json::Parse(Json::Stringify(json)));
	const AnimatorComponent& loaded = target.GetComponent<AnimatorComponent>();
	CHECK(loaded.Controller == 12345678901234567890ull);
	CHECK(loaded.Clip == 42);
	CHECK(loaded.Speed == doctest::Approx(1.5f));
	CHECK(loaded.UpdateMode == AnimatorUpdateMode::Fixed);
	CHECK(loaded.ApplyInEditMode);

	// Reset Component deserializes an empty object: everything back to defaults.
	info->deserialize(target, Json::Value::MakeObject());
	CHECK(target.GetComponent<AnimatorComponent>().Controller == 0);
	CHECK(target.GetComponent<AnimatorComponent>().Speed == doctest::Approx(1.0f));
}

#if FUNKE_WITH_3D
TEST_CASE("Animator rotation crossfades and controller transitions use explicit modes") {
	struct RotationCase {
		RotationInterpolation Mode;
		glm::vec3 From;
		glm::vec3 To;
		glm::vec3 Half;
	};
	const RotationCase cases[] = {
		{ RotationInterpolation::ShortestAngle, { 350, -179, 20 }, { 10, 179, -20 }, { 360, -180, 0 } },
		{ RotationInterpolation::EulerMultiTurn, { -720, 0, 360 }, { 1080, 1440, -720 }, { 180, 720, -180 } },
		{ RotationInterpolation::Quaternion, { 65, -20, 170 }, { -45, 70, -160 }, {} }
	};
	for (const auto& test : cases) for (bool controllerTransition : { false, true }) {
		INFO("mode=", RotationInterpolationToString(test.Mode), " controllerTransition=", controllerTransition);
		auto scene = Scene::CreateDetachedScene("RotationCrossfade");
		Entity root = scene->CreateEmptyEntity();
		root.AddComponent<NameComponent>("Root");
		root.AddComponent<Transform3DComponent>();
		constexpr uint64_t k_FromGuid = 0xA11CE0020ull;
		constexpr uint64_t k_ToGuid = 0xA11CE0021ull;
		constexpr uint64_t k_ControllerGuid = 0xA11CE0022ull;
		auto makeClip = [&](const glm::vec3& angles, RotationInterpolation mode) {
			AnimationClip clip;
			for (int c = 0; c < 3; ++c) {
				AnimationTrack track;
				track.Component = "Transform3D";
				track.Property = std::string("Rotation.") + AnimationChannelSuffix(PropertyType::Vec3, c);
				track.RotationMode = mode;
				track.Curve = MakeCurve({ { 0, angles[c] } });
				clip.Tracks.push_back(track);
			}
			return clip;
		};
		AnimationClipLibrary::Set(k_FromGuid, makeClip(test.From, RotationInterpolation::EulerMultiTurn));
		AnimationClipLibrary::Set(k_ToGuid, makeClip(test.To, test.Mode));
		AnimatorController controller;
		controller.States = { { "From", k_FromGuid }, { "To", k_ToGuid } };
		controller.Parameters = { { "Go", AnimatorParameterType::Trigger } };
		AnimatorTransition transition;
		transition.From = 0;
		transition.To = 1;
		transition.Duration = 1.0f;
		transition.Conditions = { { "Go", AnimatorConditionMode::If } };
		controller.Transitions = { transition };
		AnimatorControllerLibrary::Set(k_ControllerGuid, controller);
		AnimatorComponent animator;
		animator.Controller = k_ControllerGuid;
		AnimatorRuntime runtime;
		REQUIRE(runtime.Sync(animator));
		runtime.Apply(*scene, root);
		REQUIRE(runtime.GetBindingErrors().empty());
		if (controllerTransition) {
			runtime.SetTrigger("Go");
			runtime.Update(*scene, root, 0, false);
		}
		else REQUIRE(runtime.CrossFade("To", 1));
		runtime.Update(*scene, root, 0.5f, false);
		const auto& transform = root.GetComponent<Transform3DComponent>();
		if (test.Mode == RotationInterpolation::Quaternion) {
			const glm::quat a(glm::radians(test.From));
			glm::quat b(glm::radians(test.To));
			if (glm::dot(a, b) < 0) b = -b;
			const glm::quat expected = glm::normalize(glm::slerp(a, b, 0.5f));
			CHECK(std::abs(glm::dot(transform.GetLocalRotationQuat(), expected)) == doctest::Approx(1.0f));
			CHECK(std::abs(glm::dot(glm::quat(glm::radians((test.From + test.To) * 0.5f)), expected)) < 0.99f);
		}
		else for (int c = 0; c < 3; ++c) CHECK(transform.Rotation[c] == doctest::Approx(test.Half[c]));
		runtime.Update(*scene, root, 0.5f, false);
		CHECK_FALSE(runtime.GetStateMachine().IsInTransition());
		CHECK(std::abs(glm::dot(transform.GetLocalRotationQuat(), glm::quat(glm::radians(test.To)))) == doctest::Approx(1.0f));
		if (test.Mode == RotationInterpolation::EulerMultiTurn)
			for (int c = 0; c < 3; ++c) CHECK(transform.Rotation[c] == doctest::Approx(test.To[c]));
		AnimationClipLibrary::Invalidate(k_FromGuid);
		AnimationClipLibrary::Invalidate(k_ToGuid);
		AnimatorControllerLibrary::Invalidate(k_ControllerGuid);
	}
}

TEST_CASE("Animator rotation sampling preserves Euler turns and uses quaternion mixed-axis segments") {
	auto scene = Scene::CreateDetachedScene("RotationSampling");
	Entity root = scene->CreateEmptyEntity();
	root.AddComponent<NameComponent>("Root");
	root.AddComponent<Transform3DComponent>();
	constexpr uint64_t k_ClipGuid = 0xA11CE0023ull;
	const glm::vec3 from(65, -20, 170), to(-45, 70, -160);
	AnimationClip clip;
	for (int c = 0; c < 3; ++c) {
		AnimationTrack track;
		track.Component = "Transform3D";
		track.Property = std::string("Rotation.") + AnimationChannelSuffix(PropertyType::Vec3, c);
		track.RotationMode = RotationInterpolation::Quaternion;
		track.Curve = MakeCurve({ { 0, from[c] }, { 1, to[c] } });
		clip.Tracks.push_back(track);
	}
	SUBCASE("Quaternion mode samples a whole orientation") {
		AnimationClipLibrary::Set(k_ClipGuid, clip);
		AnimatorComponent animator;
		animator.Clip = k_ClipGuid;
		AnimatorRuntime runtime;
		REQUIRE(runtime.Sync(animator));
		runtime.ApplyStatePose(*scene, root, 0, 0.25f);
		CHECK(runtime.GetBindingErrors().empty());
		const glm::quat a(glm::radians(from));
		glm::quat b(glm::radians(to));
		if (glm::dot(a, b) < 0) b = -b;
		CHECK(std::abs(glm::dot(root.GetComponent<Transform3DComponent>().GetLocalRotationQuat(),
			glm::normalize(glm::slerp(a, b, 0.25f)))) == doctest::Approx(1.0f));
	}
	SUBCASE("Invalid quaternion group is reported without applying Euler curves") {
		clip.Tracks[1].Curve.Keys[1].Time = 0.75f;
		AnimationClipLibrary::Set(k_ClipGuid, clip);
		AnimatorComponent animator;
		animator.Clip = k_ClipGuid;
		AnimatorRuntime runtime;
		REQUIRE(runtime.Sync(animator));
		runtime.ApplyStatePose(*scene, root, 0, 0.25f);
		CHECK_FALSE(runtime.GetBindingErrors().empty());
		CHECK((root.GetComponent<Transform3DComponent>().Rotation == glm::vec3(0)));
	}
	SUBCASE("Legacy Euler retains three full revolutions") {
		clip.Tracks.resize(1);
		clip.Tracks[0].RotationMode = RotationInterpolation::EulerMultiTurn;
		clip.Tracks[0].Curve = MakeCurve({ { 0, 0 }, { 1, 1080 } });
		AnimationClipLibrary::Set(k_ClipGuid, AnimationClipFromJson(AnimationClipToJson(clip)));
		AnimatorComponent animator;
		animator.Clip = k_ClipGuid;
		AnimatorRuntime runtime;
		REQUIRE(runtime.Sync(animator));
		runtime.ApplyStatePose(*scene, root, 0, 0.5f);
		CHECK(root.GetComponent<Transform3DComponent>().Rotation.x == doctest::Approx(540.0f));
		runtime.ApplyStatePose(*scene, root, 0, 1.0f);
		CHECK(root.GetComponent<Transform3DComponent>().Rotation.x == doctest::Approx(1080.0f));
	}
	AnimationClipLibrary::Invalidate(k_ClipGuid);
}

TEST_CASE("Animator shortest-angle fades handle missing channels and absent destination tracks") {
	auto scene = Scene::CreateDetachedScene("PartialRotationCrossfade");
	Entity root = scene->CreateEmptyEntity();
	root.AddComponent<NameComponent>("Root");
	auto& transform = root.AddComponent<Transform3DComponent>();
	transform.Rotation = { 37, 22, 350 };
	constexpr uint64_t k_FromGuid = 0xA11CE0024ull, k_ToGuid = 0xA11CE0025ull, k_ControllerGuid = 0xA11CE0026ull;
	AnimationClip from, to;
	AnimationTrack track;
	track.Component = "Transform3D";
	track.Property = "Rotation.z";
	track.RotationMode = RotationInterpolation::ShortestAngle;
	track.Curve = MakeCurve({ { 0, 350 } });
	from.Tracks = { track };
	track.Curve = MakeCurve({ { 0, 10 } });
	to.Tracks = { track };
	SUBCASE("Both states animate only z") {}
	SUBCASE("Only the destination animates z") { from.Tracks.clear(); }
	SUBCASE("Only the source animates z") {
		to.Tracks.clear();
		from.Tracks[0].Curve = track.Curve;
	}
	AnimationClipLibrary::Set(k_FromGuid, from);
	AnimationClipLibrary::Set(k_ToGuid, to);
	AnimatorController controller;
	controller.States = { { "From", k_FromGuid }, { "To", k_ToGuid } };
	AnimatorControllerLibrary::Set(k_ControllerGuid, controller);
	AnimatorComponent animator;
	animator.Controller = k_ControllerGuid;
	AnimatorRuntime runtime;
	REQUIRE(runtime.Sync(animator));
	REQUIRE(runtime.CrossFade("To", 1));
	runtime.Update(*scene, root, 0.5f, false);
	CHECK(runtime.GetBindingErrors().empty());
	CHECK(transform.Rotation.x == doctest::Approx(37.0f));
	CHECK(transform.Rotation.y == doctest::Approx(22.0f));
	CHECK(transform.Rotation.z == doctest::Approx(360.0f));
	AnimationClipLibrary::Invalidate(k_FromGuid);
	AnimationClipLibrary::Invalidate(k_ToGuid);
	AnimatorControllerLibrary::Invalidate(k_ControllerGuid);
}

TEST_CASE("Animation property rotation modes leave skeletal quaternion blending unchanged") {
	std::vector<NodePose> from(1), to(1);
	from[0].Rotation = glm::quat(glm::radians(glm::vec3(65, -20, 170)));
	to[0].Rotation = -glm::quat(glm::radians(glm::vec3(-45, 70, -160)));
	const glm::quat a = from[0].Rotation;
	glm::quat b = to[0].Rotation;
	if (glm::dot(a, b) < 0) b = -b;
	SkeletalAnimation::Blend(from, to, 0.5f);
	CHECK(std::abs(glm::dot(from[0].Rotation, glm::normalize(glm::slerp(a, b, 0.5f)))) == doctest::Approx(1.0f));
}

TEST_CASE("Standalone transform curves preserve live channels and rebind after replacing a clip") {
	auto scene = Scene::CreateDetachedScene("StandaloneTransform");
	Entity root = scene->CreateEmptyEntity();
	root.AddComponent<NameComponent>("Root");
	auto& transform = root.AddComponent<Transform3DComponent>();
	transform.Position = { 0, 0, 17 };
	constexpr uint64_t k_ClipGuid = 0xA11CE10A2ull;
	AnimationClip clip;
	clip.Length = 1.0f;
	clip.Loop = true;
	AnimationTrack track;
	track.Component = "Transform3D";
	track.Property = "Position.x";
	track.Curve = MakeCurve({ { 0, 1 }, { 1, 5 } });
	clip.Tracks.push_back(track);
	track.Property = "Position.y";
	track.Curve = MakeCurve({ { 0, 8 }, { 1, 4 } });
	clip.Tracks.push_back(track);
	AnimationClipLibrary::Set(k_ClipGuid, clip);
	AnimatorComponent animator;
	animator.Clip = k_ClipGuid;
	AnimatorRuntime runtime;
	REQUIRE(runtime.Sync(animator));
	runtime.Update(*scene, root, 0.5f, false);
	REQUIRE(runtime.GetBindingErrors().empty());
	CHECK(transform.Position.x == doctest::Approx(3.0f));
	CHECK(transform.Position.y == doctest::Approx(6.0f));
	CHECK(transform.Position.z == doctest::Approx(17.0f));

	transform.Position = { 99, 99, 31 };
	runtime.Update(*scene, root, 0.25f, false, false);
	CHECK(transform.Position.x == doctest::Approx(99.0f));
	runtime.Update(*scene, root, 0.5f, false);
	const auto& windows = runtime.GetStateMachine().GetLastWindows();
	REQUIRE(windows.size() == 1);
	CHECK(windows[0].From == doctest::Approx(0.75f));
	CHECK(windows[0].To == doctest::Approx(1.25f));
	CHECK(transform.Position.x == doctest::Approx(2.0f));
	CHECK(transform.Position.y == doctest::Approx(7.0f));
	CHECK(transform.Position.z == doctest::Approx(31.0f));

	track.Property = "Scale.x";
	clip.Tracks.push_back(track);
	AnimationClipLibrary::Set(k_ClipGuid, clip);
	REQUIRE(runtime.Sync(animator));
	runtime.Update(*scene, root, 0.25f, false);
	CHECK(transform.Position.y == doctest::Approx(6.0f));
	CHECK(transform.Scale.x == doctest::Approx(6.0f));
	AnimationClipLibrary::Invalidate(k_ClipGuid);
}

TEST_CASE("Animator drives child transforms through the component registry and blends a crossfade") {
	auto scene = Scene::CreateDetachedScene("AnimatorBinding");
	Entity root = scene->CreateEmptyEntity();
	root.AddComponent<NameComponent>("Root");
	root.AddComponent<Transform3DComponent>();
	Entity arm = scene->CreateEmptyEntity();
	arm.AddComponent<NameComponent>("Arm");
	arm.AddComponent<Transform3DComponent>();
	arm.SetParent(root);

	constexpr uint64_t k_IdleGuid = 0xA11CE0001ull;
	constexpr uint64_t k_WaveGuid = 0xA11CE0002ull;
	constexpr uint64_t k_ControllerGuid = 0xA11CE0003ull;

	AnimationClip idle;
	idle.Length = 1.0f;
	AnimationTrack idleY;
	idleY.Path = "Arm";
	idleY.Component = "Transform3D";
	idleY.Property = "Position.y";
	idleY.Curve = MakeCurve({ { 0.0f, 0.0f }, { 1.0f, 0.0f } });
	idle.Tracks = { idleY };
	AnimationClipLibrary::Set(k_IdleGuid, idle);

	AnimationClip wave;
	wave.Length = 1.0f;
	AnimationTrack waveY = idleY;
	waveY.Curve = MakeCurve({ { 0.0f, 2.0f }, { 1.0f, 2.0f } });
	AnimationTrack missing;
	missing.Path = "Leg";
	missing.Component = "Transform3D";
	missing.Property = "Position.x";
	missing.Curve = MakeCurve({ { 0.0f, 5.0f } });
	wave.Tracks = { waveY, missing };
	AnimationClipLibrary::Set(k_WaveGuid, wave);

	AnimatorController controller;
	controller.Parameters = { { "Wave", AnimatorParameterType::Trigger } };
	controller.States = { { "Idle", k_IdleGuid }, { "Wave", k_WaveGuid } };
	AnimatorTransition toWave;
	toWave.From = 0; toWave.To = 1; toWave.Duration = 1.0f;
	toWave.Conditions = { { "Wave", AnimatorConditionMode::If } };
	controller.Transitions = { toWave };
	AnimatorControllerLibrary::Set(k_ControllerGuid, controller);

	AnimatorComponent& animator = root.AddComponent<AnimatorComponent>();
	animator.Controller = k_ControllerGuid;

	AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.1f, false);
	CHECK(arm.GetComponent<Transform3DComponent>().Position.y == doctest::Approx(0.0f));

	AnimatorRuntime* runtime = animator.Runtime.Get();
	REQUIRE(runtime);
	runtime->SetTrigger("Wave");
	AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
	AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.5f, false);
	CHECK(arm.GetComponent<Transform3DComponent>().Position.y == doctest::Approx(1.0f));
	// The track to a missing child is reported, not fatal.
	REQUIRE(runtime->GetBindingErrors().size() == 1);
	CHECK(runtime->GetBindingErrors()[0].find("Leg") != std::string::npos);

	AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.6f, false);
	CHECK(runtime->GetCurrentStateName() == "Wave");
	CHECK(arm.GetComponent<Transform3DComponent>().Position.y == doctest::Approx(2.0f));

	// A copied component starts without playback state.
	AnimatorComponent copy = animator;
	CHECK(copy.Runtime.Get() == nullptr);

	AnimationClipLibrary::Invalidate(k_IdleGuid);
	AnimationClipLibrary::Invalidate(k_WaveGuid);
	AnimatorControllerLibrary::Invalidate(k_ControllerGuid);
}

TEST_CASE("Animator blend trees mix clips by a parameter in step and crossfade in and out") {
	auto scene = Scene::CreateDetachedScene("AnimatorBlendTree");
	Entity root = scene->CreateEmptyEntity();
	root.AddComponent<NameComponent>("Root");
	root.AddComponent<Transform3DComponent>();

	constexpr uint64_t k_IdleGuid = 0xB1E4D0001ull;
	constexpr uint64_t k_WalkGuid = 0xB1E4D0002ull;
	constexpr uint64_t k_RunGuid = 0xB1E4D0003ull;
	constexpr uint64_t k_ControllerGuid = 0xB1E4D0004ull;
	constexpr uint64_t k_MissingGuid = 0xB1E4D00FFull;

	// y tells which clip plays (0 / 1 / 3); x runs 0 -> 1 over each clip, so it shows the shared phase.
	auto makeClip = [](float length, float y) {
		AnimationClip clip;
		clip.Length = length;
		clip.Loop = true;
		AnimationTrack ty;
		ty.Component = "Transform3D";
		ty.Property = "Position.y";
		ty.Curve = MakeCurve({ { 0.0f, y }, { length, y } });
		AnimationTrack tx = ty;
		tx.Property = "Position.x";
		tx.Curve = MakeCurve({ { 0.0f, 0.0f }, { length, 1.0f } });
		clip.Tracks = { ty, tx };
		return clip;
	};
	AnimationClipLibrary::Set(k_IdleGuid, makeClip(1.0f, 0.0f));
	AnimationClip walk = makeClip(1.0f, 1.0f);
	walk.Events = { { 0.5f, "WalkStep" } };
	AnimationClipLibrary::Set(k_WalkGuid, walk);
	AnimationClipLibrary::Set(k_RunGuid, makeClip(2.0f, 3.0f));

	AnimatorController controller;
	controller.Parameters = { { "Speed", AnimatorParameterType::Float }, { "Stop", AnimatorParameterType::Trigger } };
	AnimatorState tree;
	tree.Name = "Locomotion";
	tree.UsesBlendTree = true;
	tree.BlendTree.Parameter = "Speed";
	tree.BlendTree.Motions = { { k_IdleGuid, 0.0f }, { k_WalkGuid, 1.0f }, { k_RunGuid, 3.0f } };
	AnimatorState still;
	still.Name = "Still";
	still.Clip = k_IdleGuid;
	controller.States = { tree, still };
	AnimatorTransition stop;
	stop.From = 0; stop.To = 1; stop.Duration = 1.0f;
	stop.Conditions = { { "Stop", AnimatorConditionMode::If } };
	controller.Transitions = { stop };
	AnimatorControllerLibrary::Set(k_ControllerGuid, controller);

	AnimatorComponent& animator = root.AddComponent<AnimatorComponent>();
	animator.Controller = k_ControllerGuid;
	auto position = [&]() { return root.GetComponent<Transform3DComponent>().Position; };

	AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
	AnimatorRuntime* runtime = animator.Runtime.Get();
	REQUIRE(runtime);
	CHECK(runtime->GetBindingErrors().empty());
	CHECK(position().y == doctest::Approx(0.0f));

	SUBCASE("Changing the parameter mixes continuously") {
		float previous = -1.0f;
		for (float speed = 0.0f; speed <= 3.0f; speed += 0.25f) {
			runtime->SetFloat("Speed", speed);
			AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
			// Idle y=0 @0, Walk y=1 @1, Run y=3 @3: the linear mix puts y at the parameter value.
			CHECK(position().y == doctest::Approx(speed));
			CHECK(position().y >= previous);
			previous = position().y;
		}
		const std::span<const float> weights = runtime->GetBlendWeights(0);
		REQUIRE(weights.size() == 3);
		CHECK(weights[2] == doctest::Approx(1.0f));
		CHECK(runtime->GetBlendWeights(1).empty());
	}
	SUBCASE("Motions of different lengths share one phase") {
		// Walk (1 s) and Run (2 s) half each: one cycle lasts 1.5 s.
		runtime->SetFloat("Speed", 2.0f);
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.75f, false);
		CHECK(runtime->GetStateMachine().GetCurrentNormalizedTime(runtime->GetClipInfos()) == doctest::Approx(0.5f));
		CHECK(position().x == doctest::Approx(0.5f));
		CHECK(position().y == doctest::Approx(2.0f));
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.75f, false);
		CHECK(position().x == doctest::Approx(0.0f).epsilon(0.001));
	}
	SUBCASE("A transition crossfades out of the tree") {
		runtime->SetFloat("Speed", 1.0f);
		runtime->SetTrigger("Stop");
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.5f, false);
		CHECK(runtime->GetStateMachine().IsInTransition());
		CHECK(position().y == doctest::Approx(0.5f));
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.6f, false);
		CHECK(runtime->GetCurrentStateName() == "Still");
		CHECK(position().y == doctest::Approx(0.0f));
		REQUIRE(runtime->CrossFade("Locomotion", 1.0f));
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.5f, false);
		CHECK(position().y == doctest::Approx(0.5f));
	}
	SUBCASE("Broken trees are reported and the remaining motions still play") {
		AnimatorController broken = controller;
		broken.States[0].BlendTree.Parameter = "Stop";
		broken.States[0].BlendTree.Motions[1].Clip = k_MissingGuid;
		AnimatorControllerLibrary::Set(k_ControllerGuid, broken);
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
		const auto& errors = runtime->GetBindingErrors();
		auto reported = [&](const char* text) {
			return std::any_of(errors.begin(), errors.end(), [&](const std::string& e) { return e.find(text) != std::string::npos; });
		};
		CHECK(reported("needs a Float or Int"));
		CHECK(reported("motion 2"));
		// The parameter reads 0, so the lowest playable motion (Idle) plays alone.
		CHECK(position().y == doctest::Approx(0.0f));
	}
	SUBCASE("The heaviest motion's clip is the state's clip") {
		runtime->SetFloat("Speed", 1.2f);
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
		const AnimationClip* clip = runtime->GetStateClip(0);
		REQUIRE(clip);
		CHECK(clip->Events.size() == 1);
	}

	AnimationClipLibrary::Invalidate(k_IdleGuid);
	AnimationClipLibrary::Invalidate(k_WalkGuid);
	AnimationClipLibrary::Invalidate(k_RunGuid);
	AnimatorControllerLibrary::Invalidate(k_ControllerGuid);
}

TEST_CASE("Animator layers override masked entities, add on top and keep their state through a hot reload") {
	auto scene = Scene::CreateDetachedScene("AnimatorLayers");
	Entity root = scene->CreateEmptyEntity();
	root.AddComponent<NameComponent>("Root");
	root.AddComponent<Transform3DComponent>();
	Entity arm = scene->CreateEmptyEntity();
	arm.AddComponent<NameComponent>("Arm");
	arm.AddComponent<Transform3DComponent>();
	arm.SetParent(root);
	Entity hand = scene->CreateEmptyEntity();
	hand.AddComponent<NameComponent>("Hand");
	hand.AddComponent<Transform3DComponent>();
	hand.SetParent(arm);
	Entity leg = scene->CreateEmptyEntity();
	leg.AddComponent<NameComponent>("Leg");
	leg.AddComponent<Transform3DComponent>();
	leg.SetParent(root);

	constexpr uint64_t k_RunGuid = 0xB1E4D0101ull;
	constexpr uint64_t k_WaveGuid = 0xB1E4D0102ull;
	constexpr uint64_t k_NodGuid = 0xB1E4D0103ull;
	constexpr uint64_t k_PointGuid = 0xB1E4D0104ull;
	constexpr uint64_t k_ControllerGuid = 0xB1E4D0105ull;

	// y of every limb: 1 in Run, 5 in Wave, 9 in Point. Run also holds Arm x at 10.
	auto constantClip = [](float y, float armX) {
		AnimationClip clip;
		clip.Length = 1.0f;
		for (const char* path : { "", "Arm", "Arm/Hand", "Leg" }) {
			AnimationTrack track;
			track.Path = path;
			track.Component = "Transform3D";
			track.Property = "Position.y";
			track.Curve = MakeCurve({ { 0.0f, y }, { 1.0f, y } });
			clip.Tracks.push_back(track);
		}
		if (armX != 0.0f) {
			AnimationTrack x;
			x.Path = "Arm";
			x.Component = "Transform3D";
			x.Property = "Position.x";
			x.Curve = MakeCurve({ { 0.0f, armX }, { 1.0f, armX } });
			clip.Tracks.push_back(x);
		}
		return clip;
	};
	AnimationClipLibrary::Set(k_RunGuid, constantClip(1.0f, 10.0f));
	AnimationClipLibrary::Set(k_WaveGuid, constantClip(5.0f, 0.0f));
	AnimationClipLibrary::Set(k_PointGuid, constantClip(9.0f, 0.0f));
	// Nod: Arm x goes 2 -> 3 over a second; as an additive layer only the change from 2 counts.
	AnimationClip nod;
	nod.Length = 1.0f;
	AnimationTrack nodX;
	nodX.Path = "Arm";
	nodX.Component = "Transform3D";
	nodX.Property = "Position.x";
	nodX.Curve = MakeCurve({ { 0.0f, 2.0f }, { 1.0f, 3.0f } });
	nod.Tracks = { nodX };
	AnimationClipLibrary::Set(k_NodGuid, nod);

	AnimatorController controller;
	controller.Parameters = { { "UpperWeight", AnimatorParameterType::Float, 1.0f }, { "Point", AnimatorParameterType::Trigger } };
	controller.States = { { "Run", k_RunGuid } };
	AnimatorLayer upper;
	upper.Name = "Upper Body";
	upper.WeightParameter = "UpperWeight";
	upper.Mask.Paths = { "Arm" };
	upper.States = { { "Wave", k_WaveGuid }, { "Point", k_PointGuid } };
	AnimatorTransition toPoint;
	toPoint.From = 0; toPoint.To = 1; toPoint.Duration = 1.0f;
	toPoint.Conditions = { { "Point", AnimatorConditionMode::If } };
	upper.Transitions = { toPoint };
	AnimatorLayer nodLayer;
	nodLayer.Name = "Nod";
	nodLayer.Blending = AnimatorLayerBlending::Additive;
	nodLayer.States = { { "Nod", k_NodGuid } };
	controller.Layers = { upper, nodLayer };
	AnimatorControllerLibrary::Set(k_ControllerGuid, controller);

	AnimatorComponent& animator = root.AddComponent<AnimatorComponent>();
	animator.Controller = k_ControllerGuid;
	auto y = [](Entity e) { return e.GetComponent<Transform3DComponent>().Position.y; };
	auto armX = [&]() { return arm.GetComponent<Transform3DComponent>().Position.x; };

	AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
	AnimatorRuntime* runtime = animator.Runtime.Get();
	REQUIRE(runtime);
	CHECK(runtime->GetBindingErrors().empty());
	REQUIRE(runtime->GetLayerCount() == 3);

	// The masked layer moves Arm and its child Hand; Leg stays with the base layer.
	CHECK(y(arm) == doctest::Approx(5.0f));
	CHECK(y(hand) == doctest::Approx(5.0f));
	CHECK(y(leg) == doctest::Approx(1.0f));
	CHECK(armX() == doctest::Approx(10.0f));

	SUBCASE("An empty mask path adds only the owner to the named subtrees") {
		CHECK(y(root) == doctest::Approx(1.0f));
		controller.Layers[0].Mask.Paths = { "", "Arm", "Arm/Hand" };
		AnimatorControllerLibrary::Set(k_ControllerGuid, controller);
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
		CHECK(y(root) == doctest::Approx(5.0f));
		CHECK(y(hand) == doctest::Approx(5.0f));
		CHECK(y(leg) == doctest::Approx(1.0f));
	}
	SUBCASE("The weight parameter fades the layer") {
		runtime->SetFloat("UpperWeight", 0.5f);
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
		CHECK(y(arm) == doctest::Approx(3.0f));
		CHECK(runtime->GetLayerWeight(1) == doctest::Approx(0.5f));
		runtime->SetFloat("UpperWeight", 0.0f);
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
		CHECK(y(arm) == doctest::Approx(1.0f));
		// Out of range is clamped.
		runtime->SetFloat("UpperWeight", 7.0f);
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
		CHECK(y(arm) == doctest::Approx(5.0f));
	}
	SUBCASE("An additive layer adds its change from the first frame") {
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.5f, false);
		CHECK(armX() == doctest::Approx(10.5f));
		CHECK(y(arm) == doctest::Approx(5.0f));
	}
	SUBCASE("Layers crossfade between their own states") {
		runtime->SetTrigger("Point");
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.5f, false);
		REQUIRE(runtime->GetLayerMachine(1));
		CHECK(runtime->GetLayerMachine(1)->IsInTransition());
		CHECK(y(arm) == doctest::Approx(7.0f));
		CHECK(y(leg) == doctest::Approx(1.0f));
		// The base layer didn't consume or react to the trigger.
		CHECK(runtime->GetCurrentStateName() == "Run");
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.6f, false);
		CHECK(y(arm) == doctest::Approx(9.0f));

		SUBCASE("A hot reload keeps the layer's state by name") {
			AnimatorController reloaded = controller;
			reloaded.Layers[0].Weight = 0.9f;
			AnimatorControllerLibrary::Set(k_ControllerGuid, reloaded);
			AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
			REQUIRE(runtime->GetLayerMachine(1));
			CHECK(runtime->GetLayerMachine(1)->GetCurrentState() == 1);
			CHECK(y(arm) == doctest::Approx(9.0f));
		}
	}
	SUBCASE("Broken masks and weight parameters are reported") {
		AnimatorController broken = controller;
		broken.Layers[0].Mask.Paths = { "Arm", "Tail" };
		broken.Layers[0].WeightParameter = "Point";
		AnimatorControllerLibrary::Set(k_ControllerGuid, broken);
		AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.0f, false);
		const auto& errors = runtime->GetBindingErrors();
		auto reported = [&](const char* text) {
			return std::any_of(errors.begin(), errors.end(), [&](const std::string& e) { return e.find(text) != std::string::npos; });
		};
		CHECK(reported("mask path 'Tail'"));
		CHECK(reported("is not a Float"));
		// The trigger can't drive the weight; the layer falls back to its Weight (1).
		CHECK(y(arm) == doctest::Approx(5.0f));
	}
	SUBCASE("Layers round-trip through the controller file") {
		const Json::Value json = AnimatorControllerToJson(controller);
		CHECK(json.FindMember("version")->AsIntOr(0) == k_AnimatorControllerFormatVersion);
		CHECK(AnimatorControllerFromJson(Json::Parse(Json::Stringify(json))) == controller);
	}

	AnimationClipLibrary::Invalidate(k_RunGuid);
	AnimationClipLibrary::Invalidate(k_WaveGuid);
	AnimationClipLibrary::Invalidate(k_NodGuid);
	AnimationClipLibrary::Invalidate(k_PointGuid);
	AnimatorControllerLibrary::Invalidate(k_ControllerGuid);
}
#endif

TEST_CASE("Texture reference values keep the sprite slice through text and comparison") {
	const PropertyValue slice = PropertyValue::FromString(PropertyType::TextureRef, "4242|slice|run_1");
	CHECK(slice.UIntValue == 4242);
	CHECK(slice.StringValue == "run_1");
	CHECK(slice.ToString() == "4242|slice|run_1");
	CHECK(slice != PropertyValue::FromString(PropertyType::TextureRef, "4242|slice|run_0"));
	CHECK(slice != PropertyValue::FromString(PropertyType::TextureRef, "4242"));
	CHECK(PropertyValue::FromString(PropertyType::TextureRef, "4242").ToString() == "4242");
	CHECK(PropertyValue::FromString(PropertyType::TextureRef, "").ToString().empty());

	// Image shares the slice-aware Texture property with SpriteRenderer.
	const ComponentInfo* imageInfo = SceneManager::GetComponentRegistryOrBuiltIn().FindBySerializedName("Image");
	REQUIRE(imageInfo);
	const PropertyDescriptor* imageTexture = AnimationTargetSet::FindDescriptor(*imageInfo, "Texture");
	REQUIRE(imageTexture);
	auto scene = Scene::CreateDetachedScene("ImageSlice");
	Entity image = scene->CreateEntity("Image");
	ImageComponent& component = image.AddComponent<ImageComponent>();
	component.TextureAssetId = Funke::UUID(4242);
	component.SpriteName = "button_on";
	CHECK(imageTexture->Get(image).ToString() == "4242|slice|button_on");
}

#if FUNKE_WITH_2D
TEST_CASE("Animator Texture tracks switch between slices of one sprite sheet") {
	auto scene = Scene::CreateDetachedScene("AnimatorSlices");
	Entity root = scene->CreateEntity("Root");
	Entity body = scene->CreateEntity("Body");
	body.SetParent(root);

	constexpr uint64_t k_SheetGuid = 0x5EE7000001ull;
	constexpr uint64_t k_ClipGuid = 0x5EE7000002ull;
	const std::string sheet = std::to_string(k_SheetGuid);

	SpriteRendererComponent& authored = body.AddComponent<SpriteRendererComponent>();
	authored.TextureAssetId = Funke::UUID(k_SheetGuid);
	authored.SpriteName = "run_0";

	const ComponentInfo* info = SceneManager::GetComponentRegistryOrBuiltIn().FindBySerializedName("SpriteRenderer");
	REQUIRE(info);
	const PropertyDescriptor* texture = AnimationTargetSet::FindDescriptor(*info, "Texture");
	REQUIRE(texture);

	// Record and Add Property key the property's value: it must carry the slice, so a slice-only change is a change.
	const PropertyValue run0 = texture->Get(body);
	CHECK(run0.ToString() == sheet + "|slice|run_0");
	body.GetComponent<SpriteRendererComponent>().SpriteName = "run_1";
	CHECK(texture->Get(body) != run0);
	// Writing the read value back (preview restore, undo) keeps the slice.
	texture->Set(body, run0);
	CHECK(body.GetComponent<SpriteRendererComponent>().SpriteName == "run_0");

	AnimationClip clip;
	clip.Length = 0.3f;
	AnimationTrack track;
	track.Path = "Body";
	track.Component = "SpriteRenderer";
	track.Property = "Texture";
	track.DiscreteKeys = { { 0.0f, run0.ToString() }, { 0.1f, sheet + "|slice|run_1" }, { 0.2f, sheet + "|slice|run_2" } };
	clip.Tracks = { track };
	AnimationClipLibrary::Set(k_ClipGuid, clip);

	AnimatorComponent& animator = root.AddComponent<AnimatorComponent>();
	animator.Clip = k_ClipGuid;

	AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.05f, false);
	AnimatorRuntime* runtime = animator.Runtime.Get();
	REQUIRE(runtime);
	CHECK(runtime->GetBindingErrors().empty());
	CHECK(body.GetComponent<SpriteRendererComponent>().SpriteName == "run_0");

	AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.1f, false);
	CHECK(body.GetComponent<SpriteRendererComponent>().SpriteName == "run_1");
	CHECK(body.GetComponent<SpriteRendererComponent>().TextureAssetId == Funke::UUID(k_SheetGuid));

	AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.1f, false);
	CHECK(body.GetComponent<SpriteRendererComponent>().SpriteName == "run_2");

	// Looping back to the first key.
	AnimatorSystem::Step(*scene, root.GetHandle(), animator, 0.1f, false);
	CHECK(body.GetComponent<SpriteRendererComponent>().SpriteName == "run_0");

	AnimationClipLibrary::Invalidate(k_ClipGuid);
}
#endif

TEST_CASE("Animation targets reject an obsolete component registry generation") {
    auto scene = Scene::CreateDetachedScene("AnimationGeneration");
    Entity root = scene->CreateEntity("Root");
    AnimationTrack track;
    track.Component = "Transform2D";
    track.Property = "Position.x";
    AnimationTargetSet targets;
    int channel = -1;
    std::string error;
    const int target = targets.Resolve(*scene, root, track, channel, error);
    REQUIRE(target >= 0);
    PropertyValue value;
    REQUIRE(targets.Read(*scene, target, value));
    // Retained editor values must reject stale metadata just like runtime bindings.
    AnimationTarget stale = targets.GetTargets()[target];
    --stale.RegistryGeneration;
    AnimationTargetSet retained;
    const int old = retained.Add(stale);
    CHECK(retained.GetType(old) == PropertyType::None);
    CHECK(retained.GetRotation(old) == RotationProperty::None);
    CHECK_FALSE(retained.Read(*scene, old, value));
    CHECK_FALSE(retained.Write(*scene, old, value));
}

TEST_CASE("Dynamic IComponent animation writes ECS bytes and rejects removed storage") {
    auto scene = Scene::CreateDetachedScene("Dynamic animation");
    Entity entity = scene->CreateEmptyEntity();
    auto& registry = SceneManager::GetComponentRegistryOrBuiltIn();
    const uint32_t id = registry.RegisterDynamic("Animated", "type:Animated", "Test", ComponentCategory::Component, 8, 4);
    REQUIRE(id != 0);
    struct Cleanup { ComponentRegistry& Registry; ~Cleanup() { Registry.UnregisterAllDynamic(); } } cleanup{registry};
    registry.SetDynamicProperties(id, BuildDynamicFieldProperties(id, 8,
        R"([{"name":"Motion","type":"vector2","offset":0,"size":8},{"name":"Ignored","type":"string","offset":0,"size":8}])"));
    const auto* info = registry.GetByTypeId(id);
    REQUIRE(info);
    REQUIRE(info->properties.size() == 1);
    info->add(entity);
    AnimationTargetSet targets;
    AnimationTrack track;
    track.Component = "type:Animated";
    track.Property = "Motion.x";
    int channel = -1; std::string error;
    const int target = targets.Resolve(*scene, entity, track, channel, error);
    REQUIRE_MESSAGE(target >= 0, error);
    CHECK(channel == 0);
    auto value = PropertyValue::FromString(PropertyType::Vec2, "12,34");
    REQUIRE(targets.Write(*scene, target, value));
    const auto* bytes = static_cast<const uint8_t*>(info->getRaw(entity));
    REQUIRE(bytes);
    CHECK(ReadStructField(bytes, 8, {"vector2", 0, 8}).value() == "12,34");
    info->remove(entity);
    CHECK_FALSE(targets.Write(*scene, target, value));
    info->add(entity);
    REQUIRE(targets.Write(*scene, target, value));
    registry.UnregisterAllDynamic();
    CHECK_FALSE(targets.Write(*scene, target, value));
    CHECK(targets.GetType(target) == PropertyType::None);
}

TEST_CASE("Animation key insertion preserves sorted order and updates the first match within tolerance") {
	AnimationCurve curve;
	CHECK(curve.SetKey(2.0f, 20.0f) == 0);
	CHECK(curve.SetKey(0.0f, 0.0f, KeyInterpolation::Bezier) == 0);
	CHECK(curve.SetKey(0.0008f, 1.0f) == 1);
	CHECK(curve.SetKey(1.0f, 10.0f) == 2);
	curve.Keys.front().OutTangent = 3.0f;
	CHECK(curve.SetKey(0.0004f, 4.0f, KeyInterpolation::Step) == 0);
	CHECK(curve.SetKey(0.0005f, 5.0f) == 0);
	REQUIRE(curve.Keys.size() == 4);
	CHECK(curve.Keys[0].Time == 0.0f);
	CHECK(curve.Keys[0].Value == 5.0f);
	CHECK(curve.Keys[0].Interpolation == KeyInterpolation::Bezier);
	CHECK(curve.Keys[0].OutTangent == 3.0f);
	CHECK(curve.Keys[1].Value == 1.0f);
	CHECK(curve.Keys[2].Time == 1.0f);
	CHECK(curve.Keys[3].Time == 2.0f);
}

TEST_CASE("Animator synchronization follows clip replacement, removal and controller rebinding") {
	constexpr uint64_t clipId = 0xA1170CC1001ull;
	constexpr uint64_t controllerId = 0xA1170CC1002ull;
	AnimationClip clip;
	clip.Length = 2.0f;
	AnimationClipLibrary::Set(clipId, clip);
	AnimatorComponent component;
	component.Clip = clipId;
	AnimatorRuntime runtime;
	REQUIRE(runtime.Sync(component));
	REQUIRE(runtime.Sync(component));
	REQUIRE(runtime.GetClipInfos().size() == 1);
	CHECK(runtime.GetClipInfos()[0].Length == 2.0f);

	clip.Length = 4.0f;
	AnimationClipLibrary::Set(clipId, clip);
	REQUIRE(runtime.Sync(component));
	CHECK(runtime.GetClipInfos()[0].Length == 4.0f);
	AnimationClipLibrary::Invalidate(clipId);
	REQUIRE(runtime.Sync(component));
	CHECK(runtime.GetClipInfos()[0].Length == 0.0f);
	AnimationClipLibrary::Set(clipId, clip);
	REQUIRE(runtime.Sync(component));
	CHECK(runtime.GetClipInfos()[0].Length == 4.0f);

	AnimatorController controller;
	controller.States.resize(2);
	controller.States[0].Name = "Idle";
	controller.States[1].Name = "Run";
	controller.States[1].Clip = clipId;
	AnimatorControllerLibrary::Set(controllerId, controller);
	component.Controller = controllerId;
	REQUIRE(runtime.Sync(component));
	REQUIRE(runtime.GetClipInfos().size() == 2);
	CHECK(runtime.GetClipInfos()[0].Length == 0.0f);
	CHECK(runtime.GetClipInfos()[1].Length == 4.0f);
	AnimatorControllerLibrary::Invalidate(controllerId);
	AnimationClipLibrary::Invalidate(clipId);
}

TEST_CASE("Runtime transition lookup preserves Any State priority and authored order after reload") {
	constexpr uint64_t id = 0xA1170CC1003ull;
	auto scene = Scene::CreateDetachedScene("TransitionOrder");
	auto owner = scene->CreateEntity("Actor");
	AnimatorController controller;
	for (const char* name : { "Idle", "Run", "Jump" }) controller.States.emplace_back().Name = name;
	auto edge = [](int from, int to) {
		AnimatorTransition t;
		t.From = from;
		t.To = to;
		t.Duration = 0.0f;
		return t;
	};
	constexpr int any = AnimatorTransition::k_AnyState;
	controller.Transitions = { edge(0, 1), edge(any, 0), edge(any, 2), edge(any, 1) };
	AnimatorControllerLibrary::Set(id, controller);
	AnimatorComponent component;
	component.Controller = id;
	AnimatorRuntime runtime;
	REQUIRE(runtime.Sync(component));
	runtime.Update(*scene, owner, 0.01f, false, false);
	CHECK(runtime.GetStateMachine().GetCurrentState() == 2);
	controller.Transitions = { edge(0, 2), edge(2, 1), edge(2, 0), edge(1, 0) };
	AnimatorControllerLibrary::Set(id, controller);
	REQUIRE(runtime.Sync(component));
	runtime.Update(*scene, owner, 0.01f, false, false);
	CHECK(runtime.GetStateMachine().GetCurrentState() == 1);
	AnimatorControllerLibrary::Invalidate(id);
}

TEST_CASE("Controller lookup keeps the first named entries and drops unresolved edges") {
	const auto graph = AnimatorControllerFromJson(Json::Parse(R"({
		"parameters":[{"name":"p"},{"name":"p"}],
		"states":[{"name":"A","speed":3},{"name":"A","speed":1},{"name":"B"}],
		"defaultState":"B",
		"transitions":[{"from":"A","to":"B"},{"from":"unknown","to":"A"},{"from":"A","to":"missing"}],
		"layers":[{"name":"Upper"},{"name":"Upper"}]
	})"));
	REQUIRE(graph.States.size() == 2);
	CHECK(graph.States[0].Speed == 3.0f);
	CHECK(graph.DefaultState == 1);
	CHECK(graph.Parameters.size() == 1);
	CHECK(graph.Layers.size() == 1);
	REQUIRE(graph.Transitions.size() == 1);
	CHECK(graph.Transitions[0].From == 0);
	CHECK(graph.Transitions[0].To == 1);
}

TEST_CASE("Animator paths report missing children and same-named siblings") {
	auto scene = Scene::CreateDetachedScene("AnimatorPaths");
	Entity root = scene->CreateEntity("Root");
	Entity body = scene->CreateEntity("Body");
	body.SetParent(root);
	Entity arm = scene->CreateEntity("Arm");
	arm.SetParent(body);
	constexpr uint64_t k_ClipGuid = 0xA11CE0054ull, k_ControllerGuid = 0xA11CE0055ull;
	AnimationClip clip;
	for (const char* property : { "Position.x", "Position.y" }) {
		AnimationTrack track;
		track.Path = "Body/Arm";
		track.Component = "Transform2D";
		track.Property = property;
		track.Curve = MakeCurve({ { 0.0f, 0.0f }, { 1.0f, 1.0f } });
		clip.Tracks.push_back(track);
	}
	AnimationClipLibrary::Set(k_ClipGuid, clip);
	root.AddComponent<AnimatorComponent>().Clip = k_ClipGuid;
	CHECK(FindAnimationPathProblems(root).empty());
	CHECK(FindAnimationPathProblems(body).empty());

	SUBCASE("a renamed child is missing, once per clip") {
		arm.GetComponent<NameComponent>().Name = "Hand";
		const auto problems = FindAnimationPathProblems(root);
		REQUIRE(problems.size() == 1);
		CHECK_FALSE(problems[0].Ambiguous);
		CHECK(problems[0].Describe().find("'Body/Arm'") != std::string::npos);
	}
	SUBCASE("a namesake is ambiguous at any sibling count and level") {
		for (int i = 0; i < 20; ++i) scene->CreateEntity("Filler").SetParent(root);
		Entity twin = scene->CreateEntity("Body");
		twin.SetParent(root);
		const auto problems = FindAnimationPathProblems(root);
		REQUIRE(problems.size() == 1);
		CHECK(problems[0].Ambiguous);
		// The same name elsewhere is no clash.
		twin.GetComponent<NameComponent>().Name = "Legs";
		Entity other = scene->CreateEntity("Arm");
		other.SetParent(twin);
		CHECK(FindAnimationPathProblems(root).empty());
	}
	SUBCASE("controllers check states, blend motions and layer masks") {
		AnimatorController controller;
		AnimatorState state;
		state.Name = "Move";
		state.UsesBlendTree = true;
		state.BlendTree.Motions.push_back({ k_ClipGuid, 0.0f });
		controller.States.push_back(state);
		AnimatorLayer layer;
		layer.Name = "Upper";
		layer.Mask.Paths = { "", "Body/Head" };
		controller.Layers.push_back(layer);
		AnimatorControllerLibrary::Set(k_ControllerGuid, controller);
		root.GetComponent<AnimatorComponent>().Controller = k_ControllerGuid;
		arm.GetComponent<NameComponent>().Name = "Hand";
		const auto problems = FindAnimationPathProblems(root);
		REQUIRE(problems.size() == 2);
		CHECK(problems[0].Path == "Body/Arm");
		CHECK(problems[1].Source == "Layer 'Upper'");
	}
}
