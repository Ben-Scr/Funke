#include <doctest/doctest.h>
#include "Editor/AnimationPreview.hpp"
#include "Gui/AnimationKeySelection.hpp"
#include "Gui/AnimatorTransitionPairs.hpp"
#include "Animation/AnimationClip.hpp"
#include "Animation/AnimatorRuntime.hpp"
#include "Components/General/AnimatorComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Core/Application.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scripting/StructFieldBytes.hpp"

using namespace Funke;

TEST_CASE("Dynamic fields appear in track selection and preview survives removal and schema reload") {
    auto scene = Scene::CreateDetachedScene("Dynamic preview");
    auto entity = scene->CreateEmptyEntity();
    auto& registry = SceneManager::GetComponentRegistryOrBuiltIn();
    const auto id = registry.RegisterDynamic("Preview", "type:Preview", "Test", ComponentCategory::Component, 4, 4);
    REQUIRE(id != 0);
    constexpr uint64_t clipId = 98712365;
    struct Cleanup {
        ComponentRegistry& Registry;
        uint64_t Clip;
        ~Cleanup() { AnimationClipLibrary::Invalidate(Clip); Registry.UnregisterAllDynamic(); }
    } cleanup{registry, clipId};
    registry.SetDynamicProperties(id, BuildDynamicFieldProperties(id, 4,
        R"([{"name":"Nested.x","type":"float","offset":0,"size":4},{"name":"ReadOnly","type":"float","offset":0,"size":4,"readOnly":true},{"name":"OutOfBounds","type":"float","offset":4,"size":4}])"));
    const auto* info = registry.GetByTypeId(id);
    REQUIRE(info->properties.size() == 1);
    info->add(entity);
    REQUIRE(WriteStructField(static_cast<uint8_t*>(info->getRaw(entity)), 4, {"float", 0, 4}, "7"));
    auto choices = CollectAnimatableProperties(*scene, entity.GetHandle());
    REQUIRE(choices.size() == 1);
    CHECK(choices[0].Descriptor->Name == "Nested.x");
    AnimationClip clip;
    AnimationTrack track;
    track.Component = "type:Preview";
    track.Property = "Nested.x";
    track.Curve.SetKey(0, 42);
    clip.Tracks.push_back(track);
    AnimationClipLibrary::Set(clipId, clip);
    AnimationPreview preview;
    preview.SetRecording(true);
    preview.SetClipPose(scene.get(), entity.GetHandle(), clipId, 0);
    preview.BeginFrame(scene.get());
    REQUIRE(preview.GetClipErrors().empty());
    CHECK(ReadStructField(static_cast<uint8_t*>(info->getRaw(entity)), 4, {"float", 0, 4}).value() == "42");
    SUBCASE("End of frame restores authored ECS data") {
        preview.EndFrame();
        CHECK(ReadStructField(static_cast<uint8_t*>(info->getRaw(entity)), 4, {"float", 0, 4}).value() == "7");
    }
    SUBCASE("Component removed during recording") {
        info->remove(entity);
        CHECK_NOTHROW(preview.EndFrame());
    }
    SUBCASE("Entity removed during recording") {
        scene->DestroyEntity(entity);
        CHECK_NOTHROW(preview.EndFrame());
    }
    SUBCASE("Registry reload during recording") {
        registry.UnregisterAllDynamic();
        CHECK_NOTHROW(preview.EndFrame());
        CHECK(preview.TakeRecordedChanges().empty());
    }
}

#if FUNKE_WITH_3D
TEST_CASE("Preview binds the first matching sibling and restores shared channels after recording") {
    constexpr uint64_t clipId = 0x1429134225ull;
    struct Cleanup {
        bool Playing;
        uint64_t Clip;
        ~Cleanup() {
            AnimationClipLibrary::Invalidate(Clip);
            Application::SetIsPlaying(Playing);
        }
    } cleanup{Application::GetIsPlaying(), clipId};
    Application::SetIsPlaying(false);

    auto scene = Scene::CreateDetachedScene("Preview siblings");
    auto root = scene->CreateEmptyEntity();
    for (int i = 0; i < 32; ++i) {
        auto child = scene->CreateEmptyEntity();
        child.AddComponent<NameComponent>(i >= 30 ? "Twin" : "Sibling");
        child.AddComponent<Transform3DComponent>();
        child.SetParent(root);
    }
    const auto first = root.GetChildren()[30];
    const auto second = root.GetChildren()[31];
    AnimationClip clip;
    clip.Length = 1.0f;
    for (const char* property : { "Position.x", "position.y", "Position.z" }) {
        AnimationTrack track;
        track.Path = "/Twin/";
        track.Component = "Transform3D";
        track.Property = property;
        track.Curve.SetKey(0, 42.0f);
        clip.Tracks.push_back(track);
    }
    AnimationClipLibrary::Set(clipId, clip);
    AnimatorComponent animator;
    animator.Clip = clipId;
    AnimatorRuntime runtime;
    REQUIRE(runtime.Sync(animator));
    runtime.EnsureBindings(*scene, root);
    REQUIRE(runtime.GetBindingErrors().empty());
    REQUIRE(runtime.GetTargets().GetTargets().size() == 1);
    CHECK(runtime.GetTargets().GetTargets()[0].EntityId == first);

    auto& position = scene->GetComponent<Transform3DComponent>(first).Position;
    position = { 1, 2, 3 };
    AnimationPreview preview;
    preview.SetRecording(true);
    preview.SetClipPose(scene.get(), root.GetHandle(), clipId, 0);
    preview.BeginFrame(scene.get());
    REQUIRE(preview.GetClipErrors().empty());
    CHECK((position == glm::vec3(42)));
    CHECK(scene->GetComponent<Transform3DComponent>(second).Position.x == 0);
    position.x = 17;
    preview.EndFrame();
    CHECK((position == glm::vec3(1, 2, 3)));
    const auto edits = preview.TakeRecordedChanges();
    REQUIRE(edits.size() == 1);
    CHECK(edits[0].Path == "Twin");

    preview.SetRecording(false);
    preview.SetClipPose(scene.get(), root.GetHandle(), clipId, 0);
    preview.BeginFrame(scene.get());
    CHECK(position.x == 42);
    position.x = 11;
    preview.EndFrame();
    CHECK(position.x == 11);
    CHECK(preview.TakeRecordedChanges().empty());
}
#endif

TEST_CASE("Animation selection preserves drag order and handles additive toggles") {
	AnimationKeySelection selection;
	selection.Add({ 2, 0 });
	selection.Add({ 0, 2 });
	selection.Add({ 2, 0 });
	selection.Select({ 0, 2 }, false);
	REQUIRE(selection.Items().size() == 2);
	CHECK(selection.Items().front().Track == 2);
	selection.Select({ 2, 0 }, true);
	CHECK_FALSE(selection.Contains({ 2, 0 }));
	selection.Select({ 2, 0 }, true);
	CHECK(selection.Items().front().Track == 0);
	selection.Select({ 2, 1 }, false);
	CHECK(selection.Items().size() == 1);
	CHECK_FALSE(selection.Contains({ 0, 2 }));
	CHECK(selection.Contains({ 2, 1 }));
}

TEST_CASE("Animation drags remap numeric and discrete keys and clear only merged tracks") {
	AnimationClip clip;
	clip.Tracks.resize(3);
	auto& numeric = clip.Tracks[0].Curve.Keys;
	numeric = { { 3.0f, 30.0f }, { 1.0f, 10.0f }, { 2.0f, 20.0f } };
	auto& discrete = clip.Tracks[1].DiscreteKeys;
	discrete = { { 1.0f, "a" }, { 0.0f, "b" }, { 1.0f, "c" } };
	auto& merged = clip.Tracks[2].Curve.Keys;
	merged = { { 0.0004f, 2.0f }, { 0.0008f, 3.0f }, { 0.0f, 1.0f } };

	AnimationKeySelection selection;
	selection.Add({ 1, 0 });
	selection.Add({ 0, 0 });
	selection.Add({ 2, 0 });
	selection.Add({ 0, 1 });
	selection.SortAndRemap(clip);
	REQUIRE(selection.Items().size() == 3);
	CHECK(selection.Items().front().Track == 1);
	CHECK(selection.Contains({ 1, 1 }));
	CHECK(selection.Contains({ 0, 0 }));
	CHECK(selection.Contains({ 0, 2 }));
	REQUIRE(merged.size() == 1);
	CHECK(merged[0].Value == 3.0f);
	selection.DeleteFrom(clip);
	CHECK(selection.Items().empty());
	CHECK_FALSE(selection.Contains({ 1, 1 }));
	REQUIRE(numeric.size() == 1);
	CHECK(numeric[0].Value == 20.0f);
	REQUIRE(discrete.size() == 2);
	CHECK(discrete[0].Value == "b");
	CHECK(discrete[1].Value == "c");
	CHECK(merged.size() == 1);
}

TEST_CASE("Animator arrow pairs follow edits that keep the same transition count") {
	AnimatorTransitionPairs pairs;
	std::vector<AnimatorTransition> transitions(4);
	transitions[0].From = AnimatorTransition::k_AnyState;
	transitions[0].To = 1;
	transitions[1].From = 0;
	transitions[1].To = 1;
	transitions[2] = transitions[1];
	transitions[3].From = 1;
	transitions[3].To = 0;
	pairs.Update(transitions);
	pairs.Update(transitions);
	CHECK_FALSE(pairs.HasReverse(0));
	CHECK(pairs.HasReverse(1));
	CHECK(pairs.HasReverse(2));
	CHECK(pairs.HasReverse(3));
	transitions[3].To = 2;
	pairs.Update(transitions);
	CHECK_FALSE(pairs.HasReverse(1));
	CHECK_FALSE(pairs.HasReverse(2));
	CHECK_FALSE(pairs.HasReverse(3));
}
