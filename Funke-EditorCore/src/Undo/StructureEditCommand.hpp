#pragma once
#include "Undo/EditCommand.hpp"
#include "Undo/StructureReferenceSnapshot.hpp"
#include "Scene/EntityHandle.hpp"
#include "Serialization/Json.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace Funke {
	class Scene;

	// A whole entity subtree, keyed by persistent ids so it can be rebuilt with the
	// same identity (entity refs, other undo entries and selection-by-id keep working).
	struct EntitySubtreeSnapshot {
		uint64_t RootId = 0;
		uint64_t ParentId = 0;   // 0 = scene root
		int SiblingIndex = -1;   // position in the parent's child list; roots use the command's separate order
		std::vector<Json::Value> Entities; // root first; the root carries no parent link
		std::vector<uint64_t> EntityIds;

		// Package and C# (dynamic) components in Entities. Their payload is restorable only while the same
		// restore contract version is registered (0 = not opted in; for C# components a layout fingerprint).
		struct ContractComponent {
			std::string SerializedName;
			std::string Owner; // "Package version" or "C# scripts", for messages
			uint32_t ContractVersion = 0;
			bool Dynamic = false;
		};
		std::vector<ContractComponent> ContractComponents;

		static EntitySubtreeSnapshot Capture(Scene& scene, EntityHandle root);
		// Throws RestoreError (package_unloaded, package_version_mismatch, schema_conflict, restore_rejected) when this
		// snapshot cannot be restored now; never changes a scene.
		void CheckRestorable() const;
	};

	// Undo step for edits that change which entities/components exist or where they
	// sit in the hierarchy: create, delete, duplicate, paste, reparent, add/remove
	// component, prefab unpack. Applying a state destroys every affected subtree
	// and rebuilds the snapshots of that state.
	class StructureEditCommand : public EditCommand {
	public:
		StructureEditCommand(std::string label,
			std::vector<EntitySubtreeSnapshot> before,
			std::vector<EntitySubtreeSnapshot> after,
			std::vector<uint64_t> rootOrderBefore,
			std::vector<uint64_t> rootOrderAfter,
			StructureReferenceState referencesBefore,
			StructureReferenceState referencesAfter);

		void Undo(Scene& scene) override { Apply(scene, m_Before, m_RootOrderBefore, m_ReferencesBefore); }
		void Redo(Scene& scene) override { Apply(scene, m_After, m_RootOrderAfter, m_ReferencesAfter); }
		const char* Name() const override { return "Structure"; }
		std::string Label() const override { return m_Label; }

	private:
		// Checks the target state first; a restore that throws rolls the scene back and throws RestoreError.
		void Apply(Scene& scene, const std::vector<EntitySubtreeSnapshot>& state, const std::vector<uint64_t>& rootOrder,
			const StructureReferenceState& references) const;
		void Replace(Scene& scene, const std::vector<EntitySubtreeSnapshot>& state, const std::vector<uint64_t>& rootOrder,
			const StructureReferenceState& references) const;

		std::string m_Label;
		std::vector<EntitySubtreeSnapshot> m_Before;
		std::vector<EntitySubtreeSnapshot> m_After;
		std::vector<uint64_t> m_RootOrderBefore;
		std::vector<uint64_t> m_RootOrderAfter;
		StructureReferenceState m_ReferencesBefore;
		StructureReferenceState m_ReferencesAfter;
	};

	// Snapshot the affected roots, run the edit, then Finish() with the roots as
	// they exist afterwards (newly created entities, the same entity after a
	// component change, ...). Descendants of another listed root are ignored.
	class StructureEditRecorder {
	public:
		StructureEditRecorder(Scene& scene, std::span<const EntityHandle> rootsBefore, std::string label);

		// Null when the captured state did not change.
		std::unique_ptr<EditCommand> Finish(Scene& scene, std::span<const EntityHandle> rootsAfter);

	private:
		std::string m_Label;
		std::vector<EntitySubtreeSnapshot> m_Before;
		std::vector<uint64_t> m_RootOrderBefore;
		StructureReferenceState m_ReferencesBefore;
	};

	class SceneTransferCommand : public EditCommand {
	public:
		static std::unique_ptr<SceneTransferCommand> Move(const std::shared_ptr<Scene>& source,
			const std::shared_ptr<Scene>& target, std::span<const EntityHandle> roots,
			EntityHandle targetParent, std::vector<EntityHandle>& moved, int targetIndex = -1);
		bool IsAvailable() const override;
		std::string GetUnavailableReason() const override;
		void RebindScene(const std::weak_ptr<Scene>& previous, const std::shared_ptr<Scene>& replacement) override;
		void Undo(Scene&) override;
		void Redo(Scene&) override;
		const char* Name() const override { return "Move Entities Between Scenes"; }
	private:
		struct Snapshot {
			std::vector<EntitySubtreeSnapshot> Roots;
			std::vector<uint64_t> RootOrder;
			StructureReferenceState References;
		};
		static std::vector<EntityHandle> Transfer(Scene& from, Scene& to,
			const Snapshot& departing, const Snapshot& arriving);
		std::weak_ptr<Scene> m_Source;
		std::weak_ptr<Scene> m_Target;
		std::string m_SourceName;
		std::string m_TargetName;
		Snapshot m_Before;
		Snapshot m_After;
		std::vector<uint64_t> m_SourceOrderAfter;
		std::vector<uint64_t> m_TargetOrderBefore;
	};

	struct SceneSystemSnapshot {
		std::string ClassName;
		bool Enabled = true;
		std::unordered_map<std::string, std::string> Fields;
		bool operator==(const SceneSystemSnapshot&) const = default;
	};

	class SceneSystemsEditCommand : public EditCommand {
	public:
		using Snapshot = std::vector<SceneSystemSnapshot>;
		SceneSystemsEditCommand(Snapshot before, Snapshot after)
			: m_Before(std::move(before)), m_After(std::move(after)) {}
		static Snapshot Capture(const Scene& scene);
		void Undo(Scene& scene) override { Apply(scene, m_Before); }
		void Redo(Scene& scene) override { Apply(scene, m_After); }
		const char* Name() const override { return "Edit Scene Systems"; }
	private:
		static void Apply(Scene& scene, const Snapshot& snapshot);
		Snapshot m_Before;
		Snapshot m_After;
	};
}
