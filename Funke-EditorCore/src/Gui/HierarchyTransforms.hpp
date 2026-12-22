#pragma once

#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include "Systems/TransformHierarchySystem.hpp"

#include <cmath>
#include <vector>

namespace Funke::HierarchyTransforms {
	namespace Detail {
		template<typename V>
		inline bool Finite(const V& value) {
			return !glm::any(glm::isnan(value)) && !glm::any(glm::isinf(value));
		}

		struct Local3D {
			EntityHandle Entity;
			Vec3 Position, Rotation, Scale;
		};

		// In 3D a grouping entity without a transform passes its parent's matrix through.
		// Only the first transform in each branch needs a new local basis.
		inline bool ConvertBranch(const entt::registry& registry, EntityHandle id, const glm::dmat4& change,
			std::vector<Local3D>& edits) {
			const auto* transform = registry.try_get<Transform3DComponent>(id);
			if (!transform) {
				if (const auto* hierarchy = registry.try_get<HierarchyComponent>(id))
					for (auto child : hierarchy->Children)
						if (registry.valid(child) && !ConvertBranch(registry, child, change, edits)) return false;
				return true;
			}

			const Vec3 position(change * glm::dvec4(transform->Position, 1.0));
			if (!Finite(position)) return false;
			// Translation alone should not change the Inspector's Euler representation.
			if (glm::dmat3(change) == glm::dmat3(1.0)) {
				edits.push_back({ id, position, transform->Rotation, transform->Scale });
				return true;
			}
			// Factor out the child's own signed scale first, including any zero axes.
			glm::dmat3 basis = glm::dmat3(change) * glm::dmat3(glm::mat3_cast(transform->GetLocalRotationQuat()));
			glm::dvec3 factors;
			for (int axis = 0; axis < 3; ++axis) {
				factors[axis] = glm::length(basis[axis]);
				if (!std::isfinite(factors[axis]) || factors[axis] == 0) return false;
				basis[axis] /= factors[axis];
			}
			if (glm::determinant(basis) < 0) {
				basis[0] = -basis[0];
				factors.x = -factors.x;
			}
			// Local transforms only store TRS. A sheared basis would silently deform the mesh.
			constexpr double tolerance = 1e-5;
			if (std::abs(glm::dot(basis[0], basis[1])) > tolerance ||
				std::abs(glm::dot(basis[0], basis[2])) > tolerance ||
				std::abs(glm::dot(basis[1], basis[2])) > tolerance) return false;

			const Vec3 scale(factors * glm::dvec3(transform->Scale));
			if (!Finite(scale)) return false;
			// At +/-90 degrees of yaw, pitch and roll share an axis. Choose zero roll.
			const double horizontal = std::hypot(basis[0].x, basis[0].y);
			const glm::dvec3 angles = horizontal < 1e-6
				? glm::dvec3(std::atan2(-basis[2].y, basis[1].y), std::atan2(-basis[0].z, horizontal), 0.0)
				: glm::dvec3(std::atan2(basis[1].z, basis[2].z), std::atan2(-basis[0].z, horizontal), std::atan2(basis[0].y, basis[0].x));
			edits.push_back({ id, position, Vec3(glm::degrees(angles)), scale });
			return true;
		}
	}

	// Editor hierarchy moves only. Construction and script SetParent keep their local-space semantics.
	// Validate the whole move before changing the hierarchy, including mixed 2D and 3D subtrees.
	inline const char* Reparent(Entity child, Entity parent) {
		if (!child.IsValid() || (parent != Entity::Null && (!parent.IsValid() || child.GetScene() != parent.GetScene() ||
			child == parent || child.IsAncestorOf(parent)))) return "Invalid hierarchy move.";
		const Entity previous = child.GetParent();
		if (previous == parent) return nullptr;
		auto& scene = *child.GetScene();
		auto& registry = scene.GetRegistry();
		auto* transform = registry.try_get<Transform2DComponent>(child.GetHandle());
		Vec2 position{}, scale{};
		float rotation = 0;
		if (transform) {
			TransformHierarchySystem::Propagate(scene);
			position = transform->Position;
			scale = transform->Scale;
			rotation = transform->Rotation;
			if (const auto* target = registry.try_get<Transform2DComponent>(parent.GetHandle())) {
				if (target->Scale.x == 0 || target->Scale.y == 0) return "Cannot move under a parent with zero scale.";
				position = Rotate(position - target->Position, -target->Rotation) / target->Scale;
				rotation -= target->Rotation;
				scale /= target->Scale;
				if (!Detail::Finite(position) || !Detail::Finite(scale) || !std::isfinite(rotation))
					return "Cannot represent the new 2D transform.";
			}
		}

		std::vector<Detail::Local3D> edits;
		if (!registry.view<const Transform3DComponent>().empty()) {
			const auto from = Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, previous.GetHandle());
			const auto to = Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, parent.GetHandle());
			if (from != to) {
				// A singular 3D ancestor is irrelevant for a branch containing only 2D entities.
				const auto change = glm::determinant(glm::dmat3(to)) == 0 ? glm::dmat4(0.0) : glm::inverse(to) * from;
				if (!Detail::ConvertBranch(registry, child.GetHandle(), change, edits))
					return "Cannot preserve the world transform. This move would require 3D shear or a singular transform.";
			}
		}

		child.SetParent(parent);
		if (child.GetParent() != parent) return "Could not change the entity's parent.";
		if (transform) {
			transform->LocalPosition = position;
			transform->LocalRotation = rotation;
			transform->LocalScale = scale;
			transform->MarkDirty();
			TransformHierarchySystem::Propagate(scene);
		}
		for (const auto& edit : edits) {
			auto& local = registry.get<Transform3DComponent>(edit.Entity);
			local.Position = edit.Position;
			local.Rotation = edit.Rotation;
			local.Scale = edit.Scale;
		}
		if (!edits.empty() || child.HasComponent<Transform3DComponent>()) Transform3DHierarchySystem::Propagate(scene);
		return nullptr;
	}
}
