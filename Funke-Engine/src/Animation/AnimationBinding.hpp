#pragma once
#include "Core/Export.hpp"
#include "Animation/AnimationClip.hpp"
#include "Inspector/PropertyMetadata.hpp"
#include "Inspector/PropertyValue.hpp"
#include "Scene/Entity.hpp"
#include "Scene/EntityHandle.hpp"

#include <cstdint>
#include <array>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Funke {
	class Scene;
	class ScriptInstance;
	struct AnimationTrack;
	struct PropertyDescriptor;
	struct ComponentInfo;

	// "Position.x" -> { "Position", 0 }; "Color.a" -> { "Color", 3 }; "SpriteName" -> { "SpriteName", -1 }.
	struct AnimationPropertyPath {
		std::string Base;
		int Channel = -1;
	};

	FUNKE_API AnimationPropertyPath ParseAnimationProperty(std::string_view property);
	FUNKE_API const char* AnimationChannelSuffix(PropertyType type, int channel);
	// Number of float channels of a vector/color type; 1 for scalars, 0 for types that can only be stepped.
	FUNKE_API int AnimationChannelCount(PropertyType type);
	// True for values a curve can drive (numbers, bools, vectors, colors); everything else needs discrete keys.
	FUNKE_API bool IsCurveAnimatable(PropertyType type);

	FUNKE_API float ReadAnimationChannel(const PropertyValue& value, int channel);
	FUNKE_API void WriteAnimationChannel(PropertyValue& value, int channel, float channelValue);

	struct AnimationRotationBinding {
		std::array<const AnimationTrack*, 4> Tracks{};
		RotationInterpolation Mode = RotationInterpolation::EulerMultiTurn;
		bool Active = false;
	};

	FUNKE_API bool ValidateAnimationRotation(const AnimationRotationBinding& binding, RotationProperty representation,
		PropertyType type, std::string& error);
	// Requires a successfully validated binding; missing Euler channels use the live base pose.
	FUNKE_API PropertyValue EvaluateAnimationRotation(const AnimationRotationBinding& binding, RotationProperty representation,
		const PropertyValue& base, float time);
	FUNKE_API PropertyValue BlendAnimationRotation(const PropertyValue& from, const PropertyValue& to, float weight,
		RotationProperty representation, RotationInterpolation mode);

	// Child of root reached by '/'-separated entity names; root itself for an empty path; invalid if missing.
	FUNKE_API Entity ResolveAnimationPath(Entity root, std::string_view path);
	// Path from root to target for ResolveAnimationPath; empty for root, and also empty when target is not below root
	// (check with IsAncestorOf first).
	FUNKE_API std::string MakeAnimationPath(Entity root, Entity target);

	// A track or mask path of an Animator's clips that does not name exactly one child.
	struct FUNKE_API AnimationPathProblem {
		std::string Path;
		// Clip file name, or "layer '<name>'" for a mask.
		std::string Source;
		// Several siblings share the name and the first one is animated; otherwise no child matches.
		bool Ambiguous = false;

		std::string Describe() const;
		bool operator==(const AnimationPathProblem&) const = default;
	};
	// Checks every clip the Animator on entity can play. Paths into an imported skeleton are not entity paths and do not count.
	FUNKE_API std::vector<AnimationPathProblem> FindAnimationPathProblems(Entity entity);

	// A track's script name as written by hand ("Pulse", "Game.Pulse") or by the editor ("type:Game.Pulse") against
	// the stored identity of an attached script ("type:Game.Pulse" once the script engine migrated it). A bare class
	// name matches any namespace.
	FUNKE_API bool AnimationScriptClassMatches(std::string_view stored, std::string_view requested);
	// The attached C# script className names, if it has a managed instance. outAttached: a matching script is on
	// the entity, with or without an instance (scripts under a disabled root, before start, during a hot reload).
	FUNKE_API const ScriptInstance* FindAnimationScript(Scene& scene, EntityHandle entity, std::string_view className,
		bool* outAttached = nullptr);

	// Serialized name or C# script class plus property, resolved to something readable and writable.
	struct FUNKE_API AnimationTarget {
		enum class Kind : uint8_t { Property, ScriptField };

		Kind TargetKind = Kind::Property;
		EntityHandle EntityId = entt::null;
		std::string Component;
		std::string Property;

		uint64_t RegistryGeneration = 0;
		const ComponentInfo* Info = nullptr;
		const PropertyDescriptor* Descriptor = nullptr;
		bool IsTransform = false;
		bool IsUI = false;

		std::string ScriptClass;
		uint32_t ScriptHandle = 0;
		PropertyType ScriptType = PropertyType::None;
		// Refreshed from the managed instance before preserving unanimated channels.
		PropertyValue Cached;
		bool HasCached = false;
	};

	namespace Detail {
		// Lives for one rebind. Sibling names and target indices can both change on the next bind.
		struct AnimationBindingIndex {
			Entity ResolvePath(Entity root, std::string_view path);
			struct Siblings {
				size_t Scanned = 0;
				bool Indexed = false;
				std::unordered_map<std::string, EntityHandle> Names;
			};
			std::unordered_map<EntityHandle, Siblings> Children;
			std::unordered_multimap<EntityHandle, size_t> Targets;
		};

		// Why a script field track did not bind: it may bind later, so the Animator retries instead of giving up.
		enum class AnimationScriptWait : uint8_t {
			None,
			// The script is attached but has no managed instance yet.
			Instance,
			// No component or script of that name; a script added later binds it.
			Attach,
		};
	}

	// The targets one Animator writes to. Tracks of all its clips share targets, so a crossfade between clips that
	// animate the same property blends one value.
	class FUNKE_API AnimationTargetSet {
	public:
		// Index into GetTargets(), or -1 with outError set. outChannel receives the parsed channel.
		int Resolve(Scene& scene, Entity root, const AnimationTrack& track, int& outChannel, std::string& outError);

		bool Read(Scene& scene, int target, PropertyValue& outValue);
		// False when the target went away (entity destroyed, script reloaded); the owner should rebind.
		bool Write(Scene& scene, int target, const PropertyValue& value);

		// Adopts an already resolved target (the editor keeps authored values this way); returns its index.
		int Add(const AnimationTarget& target);
		PropertyType GetType(int target) const;
		RotationProperty GetRotation(int target) const;
		const std::vector<AnimationTarget>& GetTargets() const { return m_Targets; }
		void Clear() { m_Targets.clear(); }

		// Looks up the property descriptor of a registered component by (case-insensitive) name.
		static const PropertyDescriptor* FindDescriptor(const ComponentInfo& info, std::string_view name);

	private:
		friend class AnimatorRuntime;
		int Resolve(Scene& scene, Entity root, const AnimationTrack& track, int& outChannel, std::string& outError,
			Detail::AnimationBindingIndex* index, Detail::AnimationScriptWait* outWait = nullptr, EntityHandle* outEntity = nullptr);
		std::vector<AnimationTarget> m_Targets;
	};

}
