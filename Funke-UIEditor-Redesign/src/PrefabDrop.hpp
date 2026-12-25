#pragma once

#include "EditorContext.hpp"
#include "Components/General/EntityMetaDataComponent.hpp"
#include "Components/General/PrefabInstanceComponent.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/SceneSerializer.hpp"

#include <optional>
#include <stdexcept>
#include <unordered_set>

namespace Funke::UIEditor {
	// Creating a prefab changes scene ownership as well as a file. Replay just the links with the file
	// history so undo never rewinds unrelated Inspector edits made since the drop.
	class PrefabDrop {
		struct Links {
			EntityMetaData Meta;
			uint64_t Source = 0;
			std::optional<NestedPrefabLinkComponent> Nested;

			static Links Read(Scene& scene, EntityHandle handle) {
				Links result{ *scene.GetEntityMetaData(handle) };
				auto& registry = scene.GetRegistry();
				if (auto* instance = registry.try_get<PrefabInstanceComponent>(handle)) result.Source = instance->SourceEntityId;
				if (auto* nested = registry.try_get<NestedPrefabLinkComponent>(handle)) result.Nested = *nested;
				return result;
			}

			void Apply(Scene& scene, EntityHandle handle) const {
				scene.SetEntityMetaData(handle, Meta.Origin, Meta.PrefabGUID, Meta.SceneGUID, Meta.RuntimeID);
				auto& registry = scene.GetRegistry();
				if (auto* instance = registry.try_get<PrefabInstanceComponent>(handle)) instance->SourceEntityId = Source;
				if (Nested) registry.emplace_or_replace<NestedPrefabLinkComponent>(handle, *Nested);
				else registry.remove<NestedPrefabLinkComponent>(handle);
			}
		};

		struct Entry {
			uint64_t Id;
			Links Before, After;
		};

	public:
		static bool Create(EditorContext& context, EntityHandle root, const std::string& path, AssetFileHistory::Change& change) {
			context.SettlePreview();
			Scene& scene = *context.GetEditedScene();
			std::vector<EntityHandle> handles{ root };
			auto entries = std::make_shared<std::vector<Entry>>();
			std::unordered_set<uint64_t> visited;
			for (size_t i = 0; i < handles.size(); ++i) {
				const auto h = handles[i];
				const auto id = scene.GetEntityPersistentID(h);
				// Refuse cyclic hierarchies or a conflicting ID before the serializer writes anything.
				EntityHandle owner = entt::null;
				if (!id || !visited.insert(id).second || !scene.GetEntityMetaData(h)
					|| (scene.TryResolveRuntimeID(id, owner) && owner != h)
					|| (scene.TryResolveSceneGUID(AssetGUID(id), owner) && owner != h)) return false;
				entries->push_back({ id, Links::Read(scene, h), {} });
				for (auto child : scene.GetEntity(h).GetChildren())
					if (scene.IsValid(child)) handles.push_back(child);
			}
			if (!SceneSerializer::SaveEntityAsPrefabInstance(scene, root, path)) return false;
			for (size_t i = 0; i < handles.size(); ++i) {
				auto& entry = (*entries)[i];
				// Prefab instances use their runtime ID as their persistent ID. Preserve existing field references.
				scene.SetEntityPersistentID(handles[i], entry.Id);
				entry.After = Links::Read(scene, handles[i]);
			}
			context.MarkSceneChanged();
			change.Validate = [&context, entries, sceneId = uint64_t(scene.GetSceneId())](bool redo) {
				Scene* current = context.GetEditedScene();
				if (!current || uint64_t(current->GetSceneId()) != sceneId)
					throw std::runtime_error("Open the scene where the prefab was created first.");
				for (const auto& entry : *entries) {
					EntityHandle handle = entt::null;
					const auto& expected = redo ? entry.Before : entry.After;
					const auto& desired = redo ? entry.After : entry.Before;
					EntityHandle owner = entt::null;
					if (!current->TryResolveEntityRef(entry.Id, handle) || current->GetEntityPersistentID(handle) != entry.Id
						|| (current->TryResolveRuntimeID(desired.Meta.RuntimeID, owner) && owner != handle)
						|| current->GetEntityOrigin(handle) != expected.Meta.Origin
						|| current->GetPrefabGUID(handle) != expected.Meta.PrefabGUID)
						throw std::runtime_error("The original prefab hierarchy has changed.");
				}
			};
			change.Applied = [&context, entries](bool redo) {
				Scene& current = *context.GetEditedScene();
				for (const auto& entry : *entries) {
					EntityHandle handle = entt::null;
					if (current.TryResolveEntityRef(entry.Id, handle))
						(redo ? entry.After : entry.Before).Apply(current, handle);
				}
				context.MarkSceneChanged();
			};
			return true;
		}
	};
}
