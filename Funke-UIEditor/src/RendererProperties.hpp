#pragma once
#include "InspectorExtras.hpp"
#include "Gui/ModelInspectorData.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Graphics/SkeletalAnimation.hpp"
#include "Systems/SkinnedMeshAnimationSystem.hpp"
#include <deque>
#include <format>

namespace Funke::UIEditor {
	struct RendererProperties {
		using Skin = SkinnedMeshRendererComponent;
		using Static = MeshRendererComponent;
		using Type = Kit::PropertyType;
		using Field = Kit::Property;
		std::deque<PropertyDescriptor> Fields;
		size_t Page = 0;
		size_t MorphPage = 0;

		static void Signature(std::string& signature, const ComponentInfo& info, const Entity& entity) {
			if (!info.IsModuleActive()) return;
			if (info.typeId == typeid(Static)) {
				const auto& m = entity.GetComponent<Static>();
				signature += std::format("|mesh:{}:{}|", m.CustomMesh, m.Material != 0);
			} else if (info.typeId == typeid(Skin)) {
				const auto& m = entity.GetComponent<Skin>();
				signature += std::format("|skin:{}:{}:{}:{}|", m.Model, m.Material != 0, int(m.RootMotion), m.MorphWeights.empty());
			}
		}

		static void Animation(const Skin& m, const MeshAsset* asset, InspectorExtras& extras, Kit::PropertySection& section) {
			auto note = [&](const char* title, std::string text) {
				auto& p = extras.Add(section, title, Type::Label, {});
				p.Text = p.Tooltip = std::move(text);
			};
			if (!asset) {
				note("Model", m.Model ? "Model failed to load. See Console." : "No model assigned.");
				return;
			}
			if (!asset->Skin) {
				note("Model", "Static model: no skeleton or animation.");
				return;
			}
			const auto& data = *asset->Skin;
			if (!data.Clips.empty()) {
				const int current = data.FindClip(m.Clip);
				auto& clip = extras.Add(section, "Pick Clip", Type::Enum, [model = m.Model](Entity& entity, const Field& p) {
					auto& renderer = entity.GetComponent<Skin>();
					if (renderer.Model != model) return;
					const auto* asset = MeshLibrary::Get(model);
					const size_t i = size_t(p.Values[0]);
					if (!asset || !asset->Skin || i >= asset->Skin->Clips.size()) return;
					renderer.Clip = asset->Skin->Clips[i].Name;
					renderer.Time = 0;
				});
				for (size_t i = 0; i < data.Clips.size(); ++i) {
					const auto& c = data.Clips[i];
					InspectorExtras::Choice(clip, std::format("{}  ({:.2f} s)", c.Name, c.Duration), int(i), int(i) == current);
				}
				if (current < 0 && !m.Clip.empty()) InspectorExtras::Choice(clip, "(missing clip)", int(data.Clips.size()), true);
			}
			note("Geometry", std::format("{} vertices, {} nodes", data.BindVertices.size(), data.Nodes.size()));
			note("Animation", std::format("{} joints, {} clips", data.Joints.size(), data.Clips.size()));
		}

		static PropertyDescriptor Morph(uint64_t model, const std::string& name) {
			PropertyDescriptor d;
			d.Name = "MorphWeight:" + name;
			d.DisplayName = name;
			d.Type = PropertyType::Float;
			d.Metadata.DragSpeed = .01f;
			d.Metadata.Tooltip = "Morph target weight. Setting it replaces the clip's weight.";
			d.Get = [model, name](const Entity& entity) -> PropertyValue {
				PropertyValue value;
				value.Type = PropertyType::Float;
				const auto& renderer = entity.GetComponent<Skin>();
				const auto* asset = renderer.Model == model ? MeshLibrary::Get(model) : nullptr;
				float weight = 0;
				if (asset && asset->Skin) SkinnedMeshAnimationSystem::GetMorphWeight(renderer, *asset->Skin, name, weight);
				value.FloatValue = weight;
				return value;
			};
			d.Set = [model, name](Entity& entity, const PropertyValue& value) {
				auto& renderer = entity.GetComponent<Skin>();
				if (renderer.Model != model || !std::isfinite(value.FloatValue)) return;
				renderer.ClearMorphWeight(name);
				// Back at the model's own weight (an undo, for example): leave nothing behind in the scene.
				const auto* asset = MeshLibrary::Get(model);
				float own = 0;
				if (asset && asset->Skin && SkinnedMeshAnimationSystem::GetMorphWeight(renderer, *asset->Skin, name, own) && own == value.FloatValue) return;
				renderer.SetMorphWeight(name, float(value.FloatValue));
			};
			return d;
		}

		void Morphs(const Skin& m, const MeshAsset* asset, InspectorExtras& extras, Kit::PropertySection& section, auto append) {
			if (!asset || !asset->Skin || asset->Skin->MorphTargets.empty()) return;
			std::vector<std::string> names;
			for (const auto& target : asset->Skin->MorphTargets)
				if (std::ranges::find(names, target.Name) == names.end()) names.push_back(target.Name);
			constexpr size_t perPage = 32;
			MorphPage = std::min(MorphPage, (names.size() - 1) / perPage);
			auto& header = extras.Add(section, "Morph Targets", Type::Label, [](Entity& entity, const Field&) {
				entity.GetComponent<Skin>().MorphWeights.clear();
			});
			header.Text = std::format("{} targets", names.size());
			if (!m.MorphWeights.empty()) {
				header.ActionLabel = "Reset";
				header.ActionTooltip = "Use the weights of the clips and the model again";
			}
			if (names.size() > perPage) {
				auto& p = extras.Add(section, "Show", Type::Enum, {});
				extras.Select(MorphPage);
				for (size_t i = 0; i * perPage < names.size(); ++i)
					InspectorExtras::Choice(p, std::format("{} - {}", i * perPage + 1, std::min((i + 1) * perPage, names.size())), int(i), i == MorphPage);
			}
			for (size_t i = MorphPage * perPage; i < std::min((MorphPage + 1) * perPage, names.size()); ++i)
				append(&Fields.emplace_back(Morph(m.Model, names[i])));
		}

		static void RootBone(const Skin& m, const MeshAsset* asset, InspectorExtras& extras, Kit::PropertySection& section) {
			if (m.RootMotion == RootMotionMode::Off || !asset || !asset->Skin || asset->Skin->Nodes.empty()) return;
			const auto& data = *asset->Skin;
			const int root = SkeletalAnimation::ResolveRootMotionNode(data, m.RootMotionBone);
			auto& bone = extras.Add(section, "Pick Root Bone", Type::Enum, [model = m.Model](Entity& entity, const Field& p) {
				auto& renderer = entity.GetComponent<Skin>();
				if (renderer.Model != model) return;
				if (!p.Values[0]) { renderer.RootMotionBone.clear(); return; }
				const auto* asset = MeshLibrary::Get(model);
				const size_t i = size_t(p.Values[0]) - 1;
				if (!asset || !asset->Skin || i >= asset->Skin->NodeOrder.size()) return;
				const auto& skeleton = *asset->Skin;
				if (skeleton.NodeOrder[i] < skeleton.Nodes.size()) renderer.RootMotionBone = skeleton.Nodes[skeleton.NodeOrder[i]].Name;
			});
			InspectorExtras::Choice(bone, "Auto: " + (m.RootMotionBone.empty() && root >= 0 ? data.Nodes[root].Name : std::string("top joint")), 0, true);
			for (size_t i = 0; i < data.NodeOrder.size(); ++i) {
				const auto node = data.NodeOrder[i];
				if (node >= data.Nodes.size()) { InspectorExtras::Choice(bone, "(invalid node)", int(i + 1), false); continue; }
				size_t depth = 0;
				for (int parent = data.Nodes[node].Parent; size_t(parent) < data.Nodes.size() && depth < 64; parent = data.Nodes[parent].Parent) ++depth;
				InspectorExtras::Choice(bone, std::string(depth * 2, ' ') + data.Nodes[node].Name, int(i + 1), !m.RootMotionBone.empty() && int(node) == root);
			}
			if (root < 0 && !m.RootMotionBone.empty()) InspectorExtras::Choice(bone, "(missing bone)", int(data.NodeOrder.size() + 1), true);
		}

		template<class Renderer>
		void Build(ShellHost& host, const Renderer& renderer, uint64_t Renderer::* member, InspectorExtras& extras,
			Kit::PropertySection& section, auto append) {
			const auto guid = renderer.*member;
			const auto* asset = MeshLibrary::Get(guid);
			const auto slots = asset ? ModelInspector::UsedSlots(*asset) : std::vector<size_t>{};
			if (!slots.empty()) {
				// Leave room in the section key range for the ordinary fields and animation controls.
				constexpr size_t perPage = 64;
				Page = std::min(Page, (slots.size() - 1) / perPage);
				for (size_t i = Page * perPage; i < std::min((Page + 1) * perPage, slots.size()); ++i) {
					const size_t index = slots[i];
					auto& slot = Fields.emplace_back(ModelInspector::Slot(guid, member, index, asset->Materials[index]));
					slot.Metadata.ReadOnly = renderer.Material != 0;
					append(&slot);
				}
				if (slots.size() > perPage) {
					auto& p = extras.Add(section, "Material Slots", Type::Enum, {});
					extras.Select(Page);
					for (size_t i = 0; i * perPage < slots.size(); ++i)
						InspectorExtras::Choice(p, std::format("{} - {}", i * perPage + 1, std::min((i + 1) * perPage, slots.size())), int(i), i == Page);
				}
				if (renderer.Material) {
					auto& p = extras.Add(section, "Model Materials", Type::Label, {});
					p.Text = p.Tooltip = "Clear Material to use individual slots.";
				}
				auto& extract = extras.Add(section, "", Type::Label, [&host, guid, member](Entity& e, const Field&) {
					auto& m = e.GetComponent<Renderer>();
					if (m.*member != guid) return;
					const auto* source = MeshLibrary::Get(guid);
					ImportedMaterialAssets::Result result;
					std::string error;
					if (!source || !ModelInspector::Extract(guid, *source, result, error)) {
						host.ShowStatus("Material extraction failed: " + error, StatusTone::Warning);
						return;
					}
					ModelInspector::Assign(m, guid, result);
					host.ShowStatus("Extracted editable model materials");
				});
				extract.ActionLabel = "Extract Editable Materials";
				extract.ActionTooltip = "Create material and PNG copies. Keep existing files and assigned slots.";
			}
		}

		void Skinned(ShellHost& host, const Skin& renderer, InspectorExtras& extras, Kit::PropertySection& section,
			const std::vector<const PropertyDescriptor*>& fields, auto append) {
			// Keep animation and root-motion pickers with their fields, before optimization.
			const auto* asset = MeshLibrary::Get(renderer.Model);
			auto it = fields.begin();
			while (it != fields.end() && (*it)->Name != "RootMotion" && (*it)->Name != "CullingMode") append(*it++);
			Animation(renderer, asset, extras, section);
			while (it != fields.end() && (*it)->Name != "CullingMode") append(*it++);
			RootBone(renderer, asset, extras, section);
			Morphs(renderer, asset, extras, section, append);
			Build(host, renderer, &Skin::Model, extras, section, append);
			while (it != fields.end()) append(*it++);
		}
	};
}
