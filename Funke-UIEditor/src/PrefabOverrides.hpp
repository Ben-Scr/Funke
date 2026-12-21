#pragma once

#include "Components/General/PrefabInstanceComponent.hpp"
#include "Gui/PrefabInspector.hpp"
#include "Gui/PrefabVariantState.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Assets/AssetRegistry.hpp"

namespace Funke::UIEditor {
	struct PrefabOverrides {
		EntityHandle Target = entt::null, Root = entt::null;
		uint64_t Guid = 0, SourceId = 0;
		std::string Path;
		bool CanApply = false, CanRevert = false;
		Json::Value Changes = Json::Value::MakeObject();

		static uint64_t SourceOf(Scene& scene, EntityHandle entity) {
			const auto* link = scene.GetRegistry().try_get<PrefabInstanceComponent>(entity);
			return link ? link->SourceEntityId : 0;
		}

		static PrefabOverrides Read(Scene& scene, EntityHandle target) {
			PrefabOverrides state;
			if (!scene.IsValid(target) || scene.GetEntityOrigin(target) != EntityOrigin::Prefab) return state;
			state.Target = target;
			state.Guid = uint64_t(scene.GetPrefabGUID(target));
			state.Root = SceneSerializer::GetPrefabInstanceRoot(scene, target);
			state.SourceId = SourceOf(scene, target);
			if (!state.Guid || state.Root == entt::null || !SceneSerializer::ComputeInstanceOverrides(scene, target, state.Changes)) return state;
			state.Path = AssetRegistry::ResolvePath(state.Guid);
			const bool local = !state.Changes.GetMembers().empty();
			state.CanApply = (state.Root != target && local) || SceneSerializer::HasPrefabInstanceOverrides(scene, target, true);
			state.CanRevert = local || state.CanApply || SceneSerializer::HasPrefabInstanceOverrides(scene, target);
			return state;
		}

		bool Has(const std::string& component) const {
			if (component.empty()) return false;
			for (const auto& [key, value] : Changes.GetMembers())
				if (std::string_view(key).substr(0, key.find('.')) == component) return true;
			return false;
		}

		// Instance UUIDs change during refresh. Source IDs identify the same child in the new tree.
		template<class Visit>
		static void VisitInstance(Scene& scene, EntityHandle root, const Visit& visit) {
			std::vector<EntityHandle> pending{ root };
			while (!pending.empty()) {
				const EntityHandle current = pending.back();
				pending.pop_back();
				visit(current, SourceOf(scene, current));
				for (auto child : scene.GetEntity(current).GetChildren())
					if (SceneSerializer::GetPrefabInstanceRoot(scene, child) == root) pending.push_back(child);
			}
		}

		EntityHandle AfterRefresh(Scene& scene, uint64_t rootId) const {
			EntityHandle root = entt::null;
			if (!scene.TryResolveEntityRef(rootId, root)) return entt::null;
			EntityHandle selected = root;
			if (Target != Root && SourceId) VisitInstance(scene, root, [&](EntityHandle entity, uint64_t id) {
				if (id == SourceId) selected = entity;
			});
			return selected;
		}

		Json::Value* SourceEntity(Json::Value& source) const {
			if (Target == Root) return source.FindMember("Entity");
			auto* entities = source.FindMember("Entities");
			if (!SourceId || !entities || !entities->IsArray()) return nullptr;
			const auto id = std::to_string(SourceId);
			for (auto& entity : entities->GetArray()) {
				const auto* uuid = entity.FindMember("uuid");
				if (uuid && (uuid->AsUInt64Or(0) == SourceId || uuid->AsStringOr() == id)) return &entity;
			}
			return nullptr;
		}

		// A missing optional field means the component's default. Leave its siblings untouched.
		static bool RestoreField(Json::Value& current, const Json::Value& original, std::string_view path) {
			const auto dot = path.find('.');
			const auto key = path.substr(0, dot);
			const auto* from = original.FindMember(key);
			if (dot == std::string_view::npos) {
				if (from) current.AddMember(std::string(key), *from);
				else std::erase_if(current.GetMembers(), [&](const auto& pair) { return pair.first == key; });
				return true;
			}
			auto* next = current.FindMember(key);
			return from && next && next->IsObject() && RestoreField(*next, *from, path.substr(dot + 1));
		}

		bool RevertComponent(Scene& scene, const ComponentInfo& info, const std::string& field) const {
			Json::Value source;
			if (!SceneSerializer::ResolvePrefabSource(Guid, source)) return false;
			const auto* entity = SourceEntity(source);
			if (!entity) return false;
			const auto* original = entity->FindMember(info.serializedName);
			if (!original) {
				Entity target = scene.GetEntity(Target);
				if (!info.remove || !info.has(target)) return false;
				info.remove(target);
			} else {
				Json::Value value = *original;
				if (!field.empty()) {
					value = SceneSerializer::SerializeComponent(scene, Target, info.serializedName);
					if (!value.IsObject() || !RestoreField(value, *original, field)) return false;
				}
				Scene::EntityRefRemapScope remap(scene);
				VisitInstance(scene, Root, [&](EntityHandle member, uint64_t id) {
					if (id) scene.RegisterEntityRefRemap(id, scene.GetEntityPersistentID(member));
				});
				if (!SceneSerializer::DeserializeComponent(scene, Target, info.serializedName, value)) return false;
			}
			scene.MarkTransformDirty(Target);
			scene.MarkDirty();
			return true;
		}

		bool Apply(Scene& scene, const ComponentInfo* info, size_t& refreshed) const {
			std::unique_ptr<Scene> original;
			auto originalRoot = LoadPrefabSourceIntoDetachedScene(Path, "##PrefabOriginal", "UIEditor", original);
			if (originalRoot == entt::null) return false;
			auto source = SceneSerializer::SerializePrefabSourceForApply(scene, Root, info != nullptr);
			if (info) {
				// Start from the saved tree so applying one component cannot publish other local edits.
				auto base = SceneSerializer::SerializePrefabSource(*original, originalRoot, Guid);
				const auto* entity = SourceEntity(source);
				const auto* component = entity ? entity->FindMember(info->serializedName) : nullptr;
				auto* dest = SourceEntity(base);
				if (!component || !dest) return false;
				dest->AddMember(info->serializedName, *component);
				if (Target == Root) {
					*base.FindMember("prefab") = *dest;
					base.FindMember("Entities")->GetArray().front() = *dest;
				}
				source = std::move(base);
			}
			auto staged = Scene::CreateDetachedScene("##PrefabApply");
			auto root = SceneSerializer::DeserializeEntityFromValue(*staged, source);
			if (root == entt::null) return false;
			using Variant = PrefabAuthoringDetail::VariantEditState;
			if (auto* variant = original->GetRegistry().ctx().find<Variant>())
				staged->GetRegistry().ctx().emplace<Variant>(std::move(*variant));
			return SavePrefabSourceTransactionally(*staged, root, Path, "UIEditor", &refreshed);
		}
	};
}
