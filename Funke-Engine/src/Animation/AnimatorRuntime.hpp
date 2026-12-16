#pragma once
#include "Animation/AnimationBinding.hpp"
#include "Animation/AnimationClip.hpp"
#include "Animation/AnimationCulling.hpp"
#include "Animation/AnimationViewer.hpp"
#include "Animation/AnimatorController.hpp"
#include "Animation/AnimatorStateMachine.hpp"
#include "Core/Export.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Funke {
	class Scene;
	struct AnimatorComponent;
	struct SkinnedMeshData;

	// Playback state of one Animator: loaded assets, state machine and resolved track targets.
	class FUNKE_API AnimatorRuntime {
	public:
		AnimatorRuntime() = default;
		// Layer machines point at m_Machine for the parameters; shared through AnimatorRuntimeHandle, never copied.
		AnimatorRuntime(const AnimatorRuntime&) = delete;
		AnimatorRuntime& operator=(const AnimatorRuntime&) = delete;
		// Picks up the component's assets (first use, GUID change, hot reload). False when nothing can play.
		bool Sync(const AnimatorComponent& component);

		// Advances by dt (already scaled by the component speed) and writes the animated values; without writePose only
		// the state machine and events advance (culled off screen). The base layer's root motion is queued on the rig
		// as covering playbackSeconds of game time (negative: |dt|).
		void Update(Scene& scene, Entity owner, float dt, bool fireEvents, bool writePose = true, float playbackSeconds = -1.0f);
		// Writes the pose of the current state without advancing (after Play from script, editor preview).
		void Apply(Scene& scene, Entity owner);
		// Writes one state's clip at clipTime (clamped to the clip, no looping): the Animation window's scrubbing.
		// For a blend tree state clipTime is its normalized time (0..1), mixed with the current parameter value.
		void ApplyStatePose(Scene& scene, Entity owner, int state, float clipTime);
		// Resolves track targets if needed (first use, asset change, hierarchy change); Apply does this itself.
		void EnsureBindings(Scene& scene, Entity owner);
		const AnimationTargetSet& GetTargets() const { return m_Targets; }
		// The state's clip; for a blend tree the motion with the largest weight right now.
		const AnimationClip* GetStateClip(int state, size_t layer = 0) const;
		// Current weight of each motion of a blend tree state (in the controller's motion order); empty for other states.
		std::span<const float> GetBlendWeights(int state, size_t layer = 0) const;

		// Layer 0 is the base layer, 1.. the controller's Layers (at most k_MaxAnimatorLayers play).
		size_t GetLayerCount() const { return m_Layers.size(); }
		AnimatorStateMachine* GetLayerMachine(size_t layer);
		const AnimatorStateMachine* GetLayerMachine(size_t layer) const;
		std::span<const AnimatorStateClipInfo> GetLayerClipInfos(size_t layer) const;
		// Weight the layer applied with in the last pose (its Weight, or its weight parameter); 1 for the base layer.
		float GetLayerWeight(size_t layer) const;
		// The Skinned Mesh Renderer whose model clips the controller plays (own entity, else the first among the
		// children); null when the controller names no model clips or none was found. Resolved by Update/Apply.
		EntityHandle GetRig() const { return m_Rig; }
		// Clip names of the rig's model, for the editor.
		std::vector<std::string> GetRigClipNames() const;

		AnimatorStateMachine& GetStateMachine() { return m_Machine; }
		const AnimatorStateMachine& GetStateMachine() const { return m_Machine; }
		const AnimatorController* GetController() const { return m_Controller.get(); }
		std::span<const AnimatorStateClipInfo> GetClipInfos() const { return GetLayerClipInfos(0); }

		int FindState(const std::string& name) const;
		std::string GetCurrentStateName() const;

		// Parameter access that logs an unknown name once instead of failing silently.
		void SetFloat(const std::string& name, float value);
		void SetInt(const std::string& name, int value);
		void SetBool(const std::string& name, bool value);
		void SetTrigger(const std::string& name);
		void ResetTrigger(const std::string& name);
		bool Play(const std::string& state, float normalizedTime);
		bool CrossFade(const std::string& state, float duration);

		// Track problems of the loaded clips ("Arm/Hand: no child entity ..."), for the editor.
		const std::vector<std::string>& GetBindingErrors() const { return m_BindingErrors; }
		void InvalidateBindings() { m_BindingsDirty = true; }

		// AnimatorSystem's culling and distance rate: time the skipped frames owe, and where the hierarchy draws.
		struct CullingState {
			AnimationStepClock Clock;
			AnimationBounds Bounds;
			bool BoundsValid = false;
		};
		CullingState& GetCulling() { return m_Culling; }

	private:
		struct TrackBinding {
			int Target = -1;
			int Channel = -1;
		};

		struct Accumulator {
			std::array<float, 4> Sum{};
			std::array<float, 4> Weight{};
			// An additive layer's reference: the same samples at each clip's first frame.
			std::array<float, 4> ReferenceSum{};
			uint8_t ChannelMask = 0;
			float DiscreteWeight = -1.0f;
			const std::string* Discrete = nullptr;
		};

		// A state's clips: one for a plain state, one per motion for a blend tree. Bindings are kept per slot.
		struct StateSlots {
			uint32_t Begin = 0;
			uint32_t Count = 0;
		};

		struct SlotSample {
			int Slot = -1;
			float ClipTime = 0.0f;
			float Weight = 0.0f;
		};

		// One playing state machine: the base layer (index 0, m_Machine) or an extra layer.
		struct Layer {
			const AnimatorGraph* Graph = nullptr;
			const AnimatorLayer* Settings = nullptr;
			AnimatorStateMachine::TransitionIndex Transitions;
			std::vector<StateSlots> Slots;
			std::vector<AnimatorStateClipInfo> Infos;
			// Null for the base layer, whose machine is m_Machine (it owns the parameters).
			std::unique_ptr<AnimatorStateMachine> OwnedMachine;
			std::vector<AnimatorPlaybackSample> Samples;
			std::vector<SlotSample> SlotSamples;
			float Weight = 1.0f;
			// Per target: nonzero = the mask lets this layer animate it. Empty = all targets.
			std::vector<uint8_t> TargetMask;
			// Per rig node, for the skeletal pose; null = all nodes.
			std::shared_ptr<const std::vector<uint8_t>> NodeMask;
		};

		AnimatorStateMachine& MachineOf(Layer& layer) { return layer.OwnedMachine ? *layer.OwnedMachine : m_Machine; }
		const AnimatorStateMachine& MachineOf(const Layer& layer) const { return layer.OwnedMachine ? *layer.OwnedMachine : m_Machine; }

		// Layers, their machines (kept by layer name across a hot reload) and the clip slots of all their states.
		void RebuildLayers(const AnimatorController* previous);
		void RebuildSlots();
		// Clip lengths and loop flags of the states from their slots (after clips or the rig changed).
		void UpdateClipInfos();
		// Finds the rig, resolves model clip names against its model and releases a rig no longer played.
		void SyncRig(Scene& scene, Entity owner);
		void ResolveModelSlots();
		void BuildNodeMasks();
		void WriteRigPose(Scene& scene, Entity owner);
		// The base layer's root motion over its last Update; nextFadeBefore = its crossfade progress before that Update.
		void QueueRootMotion(Scene& scene, float nextFadeBefore, float seconds);
		void ReportModelClipProblems(const std::string& ownerName);
		void ReportLayerProblems(Entity owner, Detail::AnimationBindingIndex& index);
		// Blend tree weights, clock rates and layer weights from the current parameter values.
		void RefreshBlendTrees();
		void RefreshLayerWeights();
		bool IsBlendTree(const Layer& layer, int state) const;
		int DominantSlot(const Layer& layer, int state) const;
		void ExpandSamples(const Layer& layer, const std::vector<AnimatorPlaybackSample>& states, std::vector<SlotSample>& out) const;
		void Rebind(Scene& scene, Entity owner);
		// Marks the bindings dirty once a script field track that did not bind could bind now.
		void CheckWaitingScripts(Scene& scene);
		void ReportBlendTreeProblems(const std::string& ownerName);
		void WritePose(Scene& scene, Entity owner);
		void WriteDirectTransform(Scene& scene);
		void FireEvents(Scene& scene, Entity owner);
		void WarnOnce(const std::string& message);
		void WarnParameter(const std::string& name, const char* type);

		uint64_t m_ControllerGuid = 0;
		uint64_t m_ClipGuid = 0;
		uint64_t m_ClipRevision = 0;
		bool m_ClipsResolved = false;
		bool m_HasStates = false;
		std::shared_ptr<const AnimatorController> m_Controller;
		std::vector<Layer> m_Layers;
		std::vector<std::shared_ptr<const AnimationClip>> m_SlotClips;
		std::vector<uint8_t> m_SlotUsable;
		std::vector<float> m_SlotWeights;
		// Seconds of the slot's clip (.anim or model clip).
		std::vector<float> m_SlotLength;
		// Model clip name of the slot (empty: an .anim slot) and its index in the rig's model, -1 = unresolved.
		std::vector<std::string> m_SlotModelName;
		std::vector<int> m_SlotModelClip;
		bool m_HasBlendTrees = false;
		bool m_HasModelClips = false;

		EntityHandle m_Rig = entt::null;
		// Shared with the mesh asset, so a reimport can't leave it dangling.
		std::shared_ptr<const SkinnedMeshData> m_RigData;
		std::string m_RigModelName;
		bool m_RigLoop = true;
		AnimatorStateMachine m_Machine;

		AnimationTargetSet m_Targets;
		std::vector<std::vector<TrackBinding>> m_Bindings;
		std::vector<std::vector<AnimationRotationBinding>> m_RotationBindings;
		std::vector<std::string> m_BindingErrors;
		bool m_BindingsDirty = true;
		bool m_DirectTransform = false;
		std::array<uint8_t, 4> m_DirectChannels{};
		uint64_t m_RegistryGeneration = 0;
		EntityHandle m_BoundOwner = entt::null;

		struct RigSample {
			int Slot = -1;
			int Clip = -1;
			float Time = 0.0f;
			float Weight = 0.0f;
		};

		std::vector<RigSample> m_RigSamples;
		std::vector<Accumulator> m_Accumulators;
		// Per target, while WritePose composes the layers: the value so far, the value read before, and
		// k_TargetRead / k_TargetChanged flags.
		std::vector<PropertyValue> m_TargetValues;
		std::vector<PropertyValue> m_TargetOriginal;
		std::vector<uint8_t> m_TargetState;
		CullingState m_Culling;
		std::unordered_set<std::string> m_Warned;
		// Script class -> method name -> argument kind, from the managed side's invokable list.
		std::unordered_map<std::string, std::unordered_map<std::string, uint8_t>> m_EventMethods;

		// Script field tracks that did not bind yet. Instance waits are checked each pose (the instance appears without
		// any other signal); attach waits only when the scene's script list changes.
		struct WaitingScript {
			EntityHandle Entity = entt::null;
			std::string Class;
			Detail::AnimationScriptWait Wait = Detail::AnimationScriptWait::None;
		};
		std::vector<WaitingScript> m_WaitingScripts;
		uint64_t m_WaitingScriptListGeneration = 0;
	};

}
