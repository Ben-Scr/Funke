#pragma once
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/Tags.hpp"
#include "Scene/EditorVisibility.hpp"
#include <algorithm>
#include <charconv>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace Funke::UIEditor {
	// Keep the scene's root order and detect row edits without allocating a key for every entity.
	class HierarchyChanges {
	public:
		std::vector<EntityHandle> Order, Edited, ChangedParents;
		size_t HiddenCount = 0;
		bool Structural = false;
		EntityHandle Added = entt::null;
		uint64_t Removed = 0;

		void Invalidate() { m_Ready = false; }

		static void Rebuild(entt::registry& registry, auto& tree, const std::vector<EntityHandle>& order,
			auto makeRoot, auto include, auto persistentId, auto update, EntityHandle prefabRoot = entt::null) {
			auto populate = [&] {
				auto& root = makeRoot();
				const auto add = [&](auto& self, EntityHandle entity, auto& parent) -> void {
					char key[20];
					const auto end = std::to_chars(key, key + sizeof(key), uint64_t(persistentId(entity))).ptr;
					auto& node = tree.AddChild(parent, std::string_view(key, end - key));
					update(node, entity);
					if (const auto* h = registry.try_get<HierarchyComponent>(entity))
						for (auto child : h->Children)
							if (registry.valid(child) && include(child)) self(self, child, node);
				};
				if (prefabRoot != entt::null) {
					if (const auto* h = registry.try_get<HierarchyComponent>(prefabRoot))
						for (auto child : h->Children)
							if (registry.valid(child) && include(child)) add(add, child, root);
					return;
				}
				for (auto entity : order) {
					const auto* h = registry.try_get<HierarchyComponent>(entity);
					if (!h || h->Parent == entt::null || !registry.valid(h->Parent)) add(add, entity, root);
				}
			};
			tree.Rebuild(std::ref(populate));
		}

		bool Scan(entt::registry& registry, auto include, auto persistentId, auto iconKey, bool refreshIcons) {
			Order.clear();
			HiddenCount = 0;
			Edited.clear();
			ChangedParents.clear();
			for (auto e : registry.view<EntityHandle>())
				if (registry.valid(e) && include(e)) Order.push_back(e);
			std::reverse(Order.begin(), Order.end());
			Added = entt::null;
			Removed = 0;
			Structural = !m_Ready;
			if (Order.size() == m_Previous.size() + 1) Added = Order.back();
			else if (m_Previous.size() == Order.size() + 1 && !m_Previous.back().Children && m_Previous.back().Id)
				Removed = m_Previous.back().Id;
			else if (Order.size() != m_Previous.size()) Structural = true;
			m_Ready = true;
			m_Previous.resize(Order.size());
			for (size_t i = 0; i < Order.size(); ++i) {
				const auto e = Order[i];
				const auto* h = registry.try_get<HierarchyComponent>(e);
				const auto* name = registry.try_get<NameComponent>(e);
				uint64_t children = 0;
				if (h) for (auto child : h->Children)
					children = (children ^ (uint64_t(entt::to_integral(child)) + 1)) * 1099511628211ull;
				auto& old = m_Previous[i];
				const auto icon = refreshIcons || Structural || old.Entity != e || e == Added ? iconKey(e) : old.Icon;
				const Row next{ e, h ? h->Parent : EntityHandle(entt::null), persistentId(e), children, icon,
					name ? std::hash<std::string>{}(name->Name) : 0, registry.all_of<EditorHiddenTag>(e),
					registry.any_of<DisabledTag, InheritedDisabledTag>(e) };
				if (next.Hidden) ++HiddenCount;
				if (e == Added) {
					old = next;
					if (children) Structural = true;
					continue;
				}
				if (old == next) continue;
				if (old.Entity != e || old.Id != next.Id) Structural = true;
				if (old.Parent != next.Parent && (old.Parent == entt::null || next.Parent == entt::null)) Structural = true;
				if (old.Children != children && !Structural) ChangedParents.push_back(e);
				if (old.Name != next.Name || old.Icon != next.Icon || old.Hidden != next.Hidden || old.Disabled != next.Disabled)
					Edited.push_back(e);
				old = next;
			}
			return Structural || Added != entt::null || Removed || !Edited.empty() || !ChangedParents.empty();
		}

		// When the entity order stays stable, a single appended or removed leaf needs no model rebuild.
		bool Apply(entt::registry& registry, auto& tree, std::string_view root, auto include, auto key, auto update) const {
			if (Structural) return false;
			if (Removed && !tree.Remove(std::to_string(Removed))) return false;
			if (Added != entt::null) {
				const auto* h = registry.try_get<HierarchyComponent>(Added);
				const auto parent = h && registry.valid(h->Parent) ? key(h->Parent) : std::string(root);
				const auto id = key(Added);
				if (!tree.Find(parent) || tree.Find(id)) return false;
				auto& node = tree.Add(id, {}, parent);
				node.Expanded = true;
				update(node, Added);
			}
			// Limit repeated shifts in long child vectors during large reorderings.
			int moves = 0;
			for (auto parent : ChangedParents) {
				auto* owner = tree.Find(key(parent));
				if (!owner) return false;
				const auto* h = registry.try_get<HierarchyComponent>(parent);
				if (!h) continue;
				size_t at = 0;
				for (auto e : h->Children) {
					if (!registry.valid(e) || !include(e)) continue;
					if (at >= owner->Children.size() || owner->Children[at]->Tag != uint64_t(entt::to_integral(e))) {
						if (++moves > 32 || !tree.Move(key(e), owner->Key, int(at))) return false;
					}
					++at;
				}
			}
			for (auto e : Edited) {
				auto* node = tree.Find(key(e));
				if (!node) return false;
				update(*node, e);
			}
			tree.Refresh();
			return true;
		}

	private:
		struct Row {
			EntityHandle Entity, Parent;
			uint64_t Id, Children;
			size_t Icon, Name;
			bool Hidden, Disabled;
			bool operator==(const Row&) const = default;
		};
		std::vector<Row> m_Previous;
		bool m_Ready = false;
	};
}
