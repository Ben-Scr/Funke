#pragma once

#include "Animation/AnimationBinding.hpp"
#include "Components/General/AnimatorComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"

#include <algorithm>
#include <map>
#include <span>
#include <string>
#include <vector>

namespace Funke {

	// Clips find their targets by entity name and may be shared by many objects, so the editor never rewrites them on a
	// rename. It compares the Animators above the edited entities before and after an edit and names what stopped matching.
	class AnimationPathWatch {
	public:
		AnimationPathWatch(Scene& scene, std::span<const EntityHandle> edited) {
			for (const EntityHandle handle : edited) {
				for (const Entity animator : Animators(scene, handle)) m_Before.try_emplace(scene.GetEntityPersistentID(animator.GetHandle()), FindAnimationPathProblems(animator));
			}
		}

		// Problems the edit introduced, ready for the console.
		std::vector<std::string> Finish(Scene& scene, std::span<const EntityHandle> edited) const {
			std::map<uint64_t, Entity> animators;
			for (const auto& [id, problems] : m_Before) {
				if (EntityHandle handle = entt::null; scene.TryResolveEntityRef(id, handle)) animators.emplace(id, scene.GetEntity(handle));
			}
			for (const EntityHandle handle : edited) {
				for (const Entity animator : Animators(scene, handle)) animators.emplace(scene.GetEntityPersistentID(animator.GetHandle()), animator);
			}
			std::vector<std::string> messages;
			for (auto& [id, animator] : animators) {
				if (!animator.HasComponent<AnimatorComponent>()) continue;
				const auto before = m_Before.find(id);
				for (const AnimationPathProblem& problem : FindAnimationPathProblems(animator)) {
					if (before != m_Before.end() && std::find(before->second.begin(), before->second.end(), problem) != before->second.end()) continue;
					messages.push_back("Animator on '" + animator.GetName() + "': " + problem.Describe());
				}
			}
			return messages;
		}

	private:
		static std::vector<Entity> Animators(Scene& scene, EntityHandle handle) {
			std::vector<Entity> found;
			if (handle == entt::null || !scene.IsValid(handle)) return found;
			for (Entity current = scene.GetEntity(handle); current.IsValid(); current = current.GetParent())
				if (current.HasComponent<AnimatorComponent>()) found.push_back(current);
			return found;
		}

		std::map<uint64_t, std::vector<AnimationPathProblem>> m_Before;
	};

} // namespace Funke
