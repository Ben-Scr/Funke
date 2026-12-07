#pragma once
#include "Core/Export.hpp"
#include "Serialization/Json.hpp"

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

namespace Funke {

	// Serialized by name ("float", "int", "bool", "trigger").
	enum class AnimatorParameterType : uint8_t {
		Float = 0,
		Int = 1,
		Bool = 2,
		// A bool that a transition consumes when it fires.
		Trigger = 3
	};

	struct FUNKE_API AnimatorParameter {
		std::string Name;
		AnimatorParameterType Type = AnimatorParameterType::Float;
		float DefaultFloat = 0.0f;
		int DefaultInt = 0;
		bool DefaultBool = false;

		bool operator==(const AnimatorParameter&) const = default;
	};

	// Serialized by name ("greater", "less", "equals", "notEquals", "if", "ifNot").
	enum class AnimatorConditionMode : uint8_t {
		Greater = 0,
		Less = 1,
		Equals = 2,
		NotEquals = 3,
		// Bool true / trigger set.
		If = 4,
		IfNot = 5
	};

	struct FUNKE_API AnimatorCondition {
		std::string Parameter;
		AnimatorConditionMode Mode = AnimatorConditionMode::If;
		float Threshold = 0.0f;

		bool operator==(const AnimatorCondition&) const = default;
	};

	struct FUNKE_API AnimatorTransition {
		// State index; k_AnyState for transitions that can leave any state.
		int From = 0;
		int To = 0;
		std::vector<AnimatorCondition> Conditions;
		bool HasExitTime = false;
		// Normalized time of the source state (1 = one clip length).
		float ExitTime = 1.0f;
		// Crossfade length in seconds.
		float Duration = 0.25f;
		// Any State transitions only: may restart the state that is already playing.
		bool CanTransitionToSelf = false;

		static constexpr int k_AnyState = -1;
		bool operator==(const AnimatorTransition&) const = default;
	};

	// Serialized by name ("clip", "loop", "once").
	enum class AnimatorStateLoop : uint8_t {
		FromClip = 0,
		Loop = 1,
		Once = 2
	};

	// One clip of a blend tree, placed at Threshold on the parameter axis.
	struct FUNKE_API AnimatorBlendMotion {
		uint64_t Clip = 0;
		float Threshold = 0.0f;
		// Playback rate of this clip relative to the others (1.5 reuses a walk as a run); must be > 0.
		float Speed = 1.0f;
		// Clip of the driven Skinned Mesh Renderer's model; used instead of Clip when set.
		std::string ModelClip;

		bool operator==(const AnimatorBlendMotion&) const = default;
	};

	// 1D blend tree: the two motions whose thresholds enclose the parameter value mix linearly; all motions share one
	// normalized time, so their cycles stay in step.
	struct FUNKE_API AnimatorBlendTree {
		// Float or Int parameter.
		std::string Parameter;
		std::vector<AnimatorBlendMotion> Motions;

		bool operator==(const AnimatorBlendTree&) const = default;
	};

	struct FUNKE_API AnimatorState {
		std::string Name;
		// .anim asset GUID; 0 = an empty state that only waits for transitions. Ignored while UsesBlendTree is set.
		uint64_t Clip = 0;
		float Speed = 1.0f;
		AnimatorStateLoop Loop = AnimatorStateLoop::FromClip;
		// Node position in the Animator window.
		glm::vec2 Position{ 0.0f };
		bool UsesBlendTree = false;
		// Kept while UsesBlendTree is off, so toggling it back restores the motions.
		AnimatorBlendTree BlendTree;
		// Clip of the driven Skinned Mesh Renderer's model (glTF animation name); used instead of Clip when set.
		std::string ModelClip;

		bool UsesModelClips() const;
		bool operator==(const AnimatorState&) const = default;
	};

	// One state machine: the base layer's, or an extra layer's. Transitions reference states by name in the file and by
	// index here.
	struct FUNKE_API AnimatorGraph {
		std::vector<AnimatorState> States;
		std::vector<AnimatorTransition> Transitions;
		int DefaultState = 0;
		glm::vec2 EntryPosition{ -250.0f, 0.0f };
		glm::vec2 AnyStatePosition{ -250.0f, 120.0f };

		int FindState(const std::string& name) const;
		// Fixes transition indices after removing a state and drops transitions that touched it.
		void RemoveState(int index);

		bool operator==(const AnimatorGraph&) const = default;
	};

	// Serialized by name ("override", "additive").
	enum class AnimatorLayerBlending : uint8_t {
		// Replaces what the layers below animate, by the layer's weight.
		Override = 0,
		// Adds the difference between each clip and its first frame on top of the layers below.
		Additive = 1
	};

	// What an extra layer may animate. Each list on its own: empty Bones = every bone, empty Paths = every entity.
	struct FUNKE_API AnimatorLayerMask {
		// Bones (glTF node names) of the driven model; each includes everything below it.
		std::vector<std::string> Bones;
		// Entity paths as in .anim tracks ("Arm", "Arm/Hand"); each includes its children. "" is the Animator's own
		// entity alone.
		std::vector<std::string> Paths;

		bool IsEmpty() const { return Bones.empty() && Paths.empty(); }
		bool operator==(const AnimatorLayerMask&) const = default;
	};

	// A state machine on top of the base layer, e.g. an upper body that waves while the legs run.
	struct FUNKE_API AnimatorLayer : AnimatorGraph {
		std::string Name;
		// 0..1; with WeightParameter set, that Float parameter's value (clamped) replaces it while playing.
		float Weight = 1.0f;
		std::string WeightParameter;
		AnimatorLayerBlending Blending = AnimatorLayerBlending::Override;
		AnimatorLayerMask Mask;

		bool operator==(const AnimatorLayer&) const = default;
	};

	// .animctrl asset (JSON, GUID via its .meta). The base layer's graph lives in the controller itself (the format
	// from before layers); Layers apply on top of it in order.
	struct FUNKE_API AnimatorController : AnimatorGraph {
		std::vector<AnimatorParameter> Parameters;
		std::vector<AnimatorLayer> Layers;

		int FindParameter(const std::string& name) const;
		int FindLayer(const std::string& name) const;
		// 0 = the base layer (the controller itself), 1.. = Layers[index - 1].
		size_t GraphCount() const { return Layers.size() + 1; }
		const AnimatorGraph& GetGraph(size_t index) const { return index == 0 ? static_cast<const AnimatorGraph&>(*this) : Layers[index - 1]; }
		AnimatorGraph& GetGraph(size_t index) { return index == 0 ? static_cast<AnimatorGraph&>(*this) : Layers[index - 1]; }

		bool operator==(const AnimatorController&) const = default;
	};

	// Extra layers on top of the base layer; further ones load but don't play (a skeletal pose carries this many).
	inline constexpr int k_MaxAnimatorLayers = 4;

	// Version 2 adds blend trees and model clips; files without them are still written as version 1 so older engines
	// keep reading them.
	inline constexpr int k_AnimatorControllerFormatVersion = 2;
	inline constexpr int k_AnimatorControllerLegacyFormatVersion = 1;
	inline constexpr const char* k_AnimatorControllerExtension = ".animctrl";

	FUNKE_API const char* AnimatorParameterTypeToString(AnimatorParameterType type);
	FUNKE_API const char* AnimatorConditionModeToString(AnimatorConditionMode mode);
	FUNKE_API const char* AnimatorLayerBlendingToString(AnimatorLayerBlending blending);

	// Weights of a 1D blend tree at value, one per motion. Motions with usable[i] == 0 get none (empty span: all usable).
	// Below the lowest threshold the lowest motion plays alone, above the highest the highest; at a threshold shared by
	// several motions the one listed last wins. The weights sum to 1 unless no motion is usable.
	FUNKE_API void ComputeBlendTree1DWeights(std::span<const AnimatorBlendMotion> motions, float value,
		std::span<const uint8_t> usable, std::span<float> outWeights);

	FUNKE_API Json::Value AnimatorControllerToJson(const AnimatorController& controller);
	FUNKE_API AnimatorController AnimatorControllerFromJson(const Json::Value& value);

	// Shared live .animctrl instances by asset GUID (main thread); same contract as AnimationClipLibrary.
	class FUNKE_API AnimatorControllerLibrary {
	public:
		AnimatorControllerLibrary() = delete;
		// Successfully loaded cache entries; does not load or retain assets. Main thread.
		static size_t GetLoadedCount();

		static std::shared_ptr<const AnimatorController> Get(uint64_t guid);

		static bool LoadFromFile(const std::string& path, AnimatorController& outController);
		static bool SaveToFile(const std::string& path, const AnimatorController& controller);

		static bool Save(uint64_t guid, const AnimatorController& controller);
		static void Set(uint64_t guid, const AnimatorController& controller);

		static void Invalidate(uint64_t guid);
		static size_t ReloadChangedFromDisk();
		static void Clear();
	};

}
