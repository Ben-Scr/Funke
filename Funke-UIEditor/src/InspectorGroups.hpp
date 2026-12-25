#pragma once
#include "Panels.hpp"
#include "EditorIcons.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Gui/PostProcessingEditing.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/NativeScriptHost.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Graphics/TextureManager.hpp"
#include "Graphics/Texture2D.hpp"
#include "AssetPlacement.hpp"
#include "Inspector/ListItems.hpp"
#include <set>
#include <unordered_map>
#include <unordered_set>

namespace Funke::UIEditor {
	struct InspectorScriptStatus {
		std::string Message, Details, DetailTitle;
		bool Retry = false;

		void Read(const Entity& entity, const std::string& name, ScriptType type, bool managed) {
			if (type == ScriptType::Native && !managed) {
				if (!entity.HasComponent<ScriptComponent>()) return;
				for (const auto& script : entity.GetComponent<ScriptComponent>().Scripts) {
					if (script.GetClassName() != name || script.GetType() != type) continue;
					if (const auto* fault = ScriptSystem::GetNativeScriptFault(script)) {
						Message = "Stopped: " + *fault;
						Retry = true;
					} else if (!ScriptSystem::GetNativeHost().HasClass(name)) Message = "Compile C++ scripts to show their fields.";
					break;
				}
				return;
			}
			if (!managed && !CanBeManagedScript(type)) return;
			if (!ScriptEngine::IsInitialized()) { Message = "Script host is not ready."; return; }
			const auto query = ScriptEngine::GetCallbacks().GetClassFieldDefs;
			const char* json = query ? query(("status:" + name).c_str()) : nullptr;
			Json::Value status;
			if (!json || !Json::TryParse(json, status) || !status.IsObject()) {
				Message = "Script metadata is unavailable.";
				return;
			}
			const auto* exists = status.FindMember("exists");
			if (!exists || !exists->AsBoolOr(false)) {
				Message = "The loaded assembly does not contain " + name + ". Its saved values are retained.";
				DetailTitle = "Last build / reload failure";
				Details = ScriptSystem::GetLastRebuildOutput();
				return;
			}
			const auto* warnings = status.FindMember("warnings");
			if (!warnings || !warnings->IsArray()) return;
			DetailTitle = "Unsupported Inspector fields";
			for (const auto& item : warnings->GetArray()) {
				const auto* path = item.FindMember("path");
				const auto* fieldType = item.FindMember("type");
				const auto* reason = item.FindMember("reason");
				if (!path || !fieldType || !reason) continue;
				if (!Details.empty()) Details += '\n';
				Details += path->AsStringOr() + " (" + fieldType->AsStringOr() + "): " + reason->AsStringOr();
			}
		}
	};

	inline constexpr uint32_t k_ListDragGroup = 0x1157;

	// Where a row belongs when it shows one entry of a list row above it.
	struct ListSlot {
		int Row = -1;
		size_t Index = 0;
		int Field = -1;
		// The row that offers the entries not shown yet.
		bool More = false;
		bool Starts() const { return Field <= 0; }
	};

	// The grid keeps ownership of value widgets and their undo gestures. Section
	// decorations can hide rows without changing any descriptor or picker indices.
	struct InspectorGroups {
		using PP = PostProcessing2DComponent;
		enum class Command { Fold, Log, Retry, Toggle, Up, Down, Remove, DropTexture, IconToggle, ListAdd, ListRemove, ListMore, ListGrip, ListDrop };
		struct Control {
			int Section, Row;
			Command Op;
			std::string Group;
		};
		static constexpr Key First = k_GridFirst + Kit::PropertyGrid::k_LargeRange;
		static_assert(First < k_AssetsFirst);
		std::unordered_map<Key, Control> Controls;
		std::unordered_set<std::string> Closed;
		Key Next = First;
		bool Visible = true;
		std::vector<std::string> Path;
		std::unordered_map<Key, float> Heights;
		// Selected entries of one list at a time, and the entry being dragged.
		struct Selection {
			std::string List;
			std::set<size_t> Items;
			size_t Last = 0;
		} Selected;
		struct Drag { Key Source = 0; std::string List; size_t Index = 0; } Dragged;
		bool ListOpen = false, ItemOpen = false;
		Key HeaderRow = 0, ItemColumn = 0;
		static constexpr Key GripPart = 30, ItemPart = 31;

		void Begin() { Controls.clear(); Heights.clear(); Next = First; }

		void Finish(UI::WidgetTree& tree, size_t first) const {
			if (Heights.empty()) return;
			for (auto& widget : tree.MutableNodes().subspan(first)) {
				const auto it = Heights.find(widget.Id);
				if (it == Heights.end()) continue;
				widget.Height = it->second;
				if (widget.Type == UI::Kind::TextField) widget.Options |= UI::Multiline;
			}
		}

		void IconToggle(UI::WidgetTree& tree, Key parent, const Kit::Palette& palette, const Kit::PropertyGrid& grid,
			int s, int r, const std::string& icon) {
			const auto& p = grid.Sections[s].Rows[r];
			auto row = MakeWidget(grid.RowKey(s, r), parent, UI::Kind::Row);
			row.Height = grid.RowHeight;
			row.AlignY = .5f;
			row.Gap = 8;
			tree.Add(row);
			auto indent = MakeWidget(Next++, row.Id, UI::Kind::Spacer);
			indent.Width = grid.Indent;
			tree.Add(indent);
			auto label = MakeLabel(grid.ScrubKey(s, r), row.Id, p.ReadOnly ? palette.MutedText : palette.Text, grid.FontSize);
			label.Width = 0;
			label.WidthPercent = 36;
			label.MaxWidth = grid.LabelWidth - grid.Indent;
			tree.Add(label, p.Name, {}, p.Tooltip);
			const bool on = !p.Mixed && p.Values[0] > .5f;
			auto button = MakeWidget(Next++, row.Id, UI::Kind::Button);
			button.Height = button.Width = 27;
			button.AlignY = .5f;
			button.Radius = 4;
			button.Padding = 0;
			button.BorderWidth = -1;
			button.Background = on ? palette.Accent : palette.Surface;
			if (p.ReadOnly) button.Options |= UI::Disabled;
			tree.Add(button, {}, p.Name, p.Tooltip);
			Controls.emplace(button.Id, Control{ s, r, Command::IconToggle });
			const auto glyph = EditorIcons::Get(p.Mixed ? "minus" : icon, 16);
			if (!glyph.Empty()) Kit::AddIcon(tree, Next++, button.Id, glyph, 16, on ? palette.OnAccent : palette.Text);
			else {
				auto fallback = MakeLabel(Next++, button.Id, palette.Text, 15);
				fallback.AlignX = .5f;
				tree.Add(fallback, p.Mixed ? "-" : p.Name.substr(0, 1));
			}
			tree.Add(MakeWidget(Next++, row.Id, UI::Kind::Spacer));
		}

		static void Button(UI::WidgetTree& tree, Key id, Key parent, const Kit::Palette& palette,
			std::string_view label, bool enabled = true, float width = 0) {
			auto b = MakeWidget(id, parent, UI::Kind::Button);
			b.Width = width;
			b.Height = 27;
			b.AlignY = .5f;
			b.FontSize = 14;
			b.Background = palette.Surface;
			b.Foreground = palette.Text;
			b.BorderWidth = -1;
			b.Radius = 4;
			if (!enabled) b.Options |= UI::Disabled;
			tree.Add(b, label);
		}

		void Note(UI::WidgetTree& tree, Key parent, uint32_t color, const std::string& message) {
			auto text = MakeLabel(Next++, parent, color, 14);
			text.Width = 0;
			text.Overflow = UI::TextOverflow::Wrap;
			tree.Add(text, message);
		}

		bool Header(UI::WidgetTree& tree, Key parent, const Kit::Palette& palette, const Kit::PropertyGrid& grid,
			int s, int r, const std::string& group, const std::string& title, bool toggle = false, size_t depth = 0, bool reset = false) {
			const bool expanded = !Closed.contains(group);
			auto button = MakeWidget(Next++, parent, UI::Kind::Button);
			button.Height = 29;
			button.Padding = 0;
			button.Radius = 4;
			button.BorderWidth = -1;
			button.Background = palette.Surface;
			tree.Add(button, {}, title, reset ? "Right-click to restore this section's defaults" : "");
			Controls.emplace(button.Id, Control{ s, r, Command::Fold, group });
			auto row = MakeWidget(Next++, button.Id, UI::Kind::Row);
			row.AlignY = .5f;
			row.Gap = 7;
			HeaderRow = row.Id;
			tree.Add(row);
			auto indent = MakeWidget(Next++, row.Id, UI::Kind::Spacer);
			indent.Width = 4 + std::min(depth, size_t(8)) * 12.f;
			tree.Add(indent);
			Kit::AddIcon(tree, Next++, row.Id, expanded ? Kit::Icons::ChevronDown : Kit::Icons::ChevronRight, 10, palette.MutedText, 1.6f);
			std::string caption = title;
			if (toggle) {
				const auto& p = grid.Sections[s].Rows[r];
				auto check = MakeWidget(grid.RowKey(s, r) + 5, row.Id, UI::Kind::Checkbox);
				check.Width = check.Height = 17;
				check.AlignY = .5f;
				check.Value = p.Values[0];
				check.Accent = palette.Accent;
				if (p.ReadOnly) check.Options |= UI::Disabled;
				tree.Add(check, {}, "Enable " + title);
				if (p.Mixed) caption += " (mixed)";
			}
			auto label = MakeLabel(Next++, row.Id, palette.Text, 14.5f);
			label.Width = 0;
			label.Style = UI::Bold;
			label.Options = UI::ExcludeSemantics;
			tree.Add(label, caption);
			return expanded;
		}

		// Also the fold state's key, so a list stays closed while other entities are selected.
		static std::string ListKey(const auto& binding, const PropertyDescriptor& list) {
			return (binding.AssetSection.empty() ? binding.OrderKey() : binding.AssetSection) + "/list/" + list.Name;
		}

		void Effects(UI::WidgetTree& tree, Key parent, const Kit::Palette& palette, int s, int r, const PP& pp, size_t i) {
			const auto count = pp.EffectCount();
			if (i >= count) return;
			if (!PostProcessingEditing::Valid(pp.CustomEffects[i]))
				Note(tree, parent, palette.Warning, "Invalid effect. Choose a material with a PostProcess shader.");
			auto row = MakeWidget(Next++, parent, UI::Kind::Row);
			row.Height = 28;
			row.AlignY = .5f;
			row.Gap = 5;
			tree.Add(row);
			auto check = MakeWidget(Next++, row.Id, UI::Kind::Checkbox);
			check.Width = check.Height = 18;
			check.AlignY = .5f;
			check.Value = (pp.DisabledEffects & (1u << i)) ? 0.f : 1.f;
			check.Accent = palette.Accent;
			tree.Add(check, {}, "Enable effect " + std::to_string(i + 1));
			Controls.emplace(check.Id, Control{ s, r, Command::Toggle });
			auto text = MakeLabel(Next++, row.Id, palette.Text, 14);
			text.Width = 0;
			tree.Add(text, "Enabled");
			auto action = [&](Command op, const char* name, bool enabled, float width) {
				Controls.emplace(Next, Control{ s, r, op });
				Button(tree, Next++, row.Id, palette, name, enabled, width);
			};
			action(Command::Up, "Up", i > 0, 40);
			action(Command::Down, "Down", i + 1 < count, 55);
			action(Command::Remove, "Remove", true, 70);
		}

		void Sprite(UI::WidgetTree& tree, Key parent, const Kit::Palette& palette, int s, int r,
			const SpriteRendererComponent& sprite, bool mixed) {
			if (mixed) {
				Note(tree, parent, palette.MutedText, "Mixed textures. Choose a texture to apply it to all selected sprites.");
				return;
			}
			const auto handle = sprite.TextureHandle;
			auto* texture = handle.IsValid() ? TextureManager::GetTexture(handle) : nullptr;
			uint64_t id = uint64_t(sprite.TextureAssetId);
			if (texture && !id) id = TextureManager::GetTextureAssetUUID(handle);
			auto row = MakeWidget(Next++, parent, UI::Kind::Row);
			row.Height = 102;
			row.AlignY = .5f;
			row.Gap = 12;
			tree.Add(row);
			auto preview = MakeWidget(Next++, row.Id, UI::Kind::Stack);
			preview.Width = preview.Height = 96;
			preview.AlignY = .5f;
			preview.Background = palette.Surface;
			preview.Radius = 4;
			preview.Options = UI::DropTarget | UI::ClipChildren;
			preview.DragGroup = k_AssetDragGroup;
			tree.Add(preview, {}, "Texture preview", "Drop a texture here");
			Controls.emplace(preview.Id, Control{ s, r, Command::DropTexture });
			if (texture && id) {
				auto image = MakeWidget(Next++, preview.Id, UI::Kind::Image);
				image.Texture = id;
				image.Fit = UI::ImageFit::Contain;
				image.Options = UI::ExcludeSemantics;
				tree.Add(image);
				auto size = MakeLabel(Next++, row.Id, palette.MutedText, 14);
				tree.Add(size, std::to_string(int(texture->GetWidth())) + " x " + std::to_string(int(texture->GetHeight())) + " px");
			} else {
				auto hint = MakeLabel(Next++, preview.Id, palette.MutedText, 13);
				hint.AlignX = .5f;
				tree.Add(hint, "Drop texture");
			}
		}

		void Script(UI::WidgetTree& tree, Key parent, const Kit::Palette& palette, const Kit::PropertyGrid& grid,
			int s, const std::string& owner, const InspectorScriptStatus& status) {
			if (!status.Message.empty()) {
				Note(tree, parent, palette.Warning, status.Message);
				Controls.emplace(Next, Control{ s, 0, status.Retry ? Command::Retry : Command::Log });
				Button(tree, Next++, parent, palette, status.Retry ? "Retry" : "Open Console");
			}
			if (!status.Details.empty() && Header(tree, parent, palette, grid, s, 0, owner + "/status", status.DetailTitle))
				Note(tree, parent, palette.Warning, status.Details);
		}

		bool Nested(UI::WidgetTree& tree, Key parent, const Kit::Palette& palette, const Kit::PropertyGrid& grid,
			int s, int r, const std::string& owner, const std::string& name) {
			size_t start = 0, depth = 0;
			bool open = true;
			for (size_t dot = name.find('.'); dot != std::string::npos; dot = name.find('.', start)) {
				const auto group = owner + "/field/" + name.substr(0, dot);
				if (depth >= Path.size() || Path[depth] != group) {
					Path.resize(depth);
					Path.push_back(group);
					if (open) Header(tree, parent, palette, grid, s, r, group, name.substr(start, dot - start), false, depth);
				}
				open &= !Closed.contains(group);
				start = dot + 1;
				++depth;
			}
			Path.resize(depth);
			return open;
		}

		void ListHeader(UI::WidgetTree& tree, Key parent, const Kit::Palette& palette, const Kit::PropertyGrid& grid,
			int s, int r, const auto& row, const std::string& list) {
			const auto count = ListItems::Count(row.Last);
			ListOpen = Header(tree, parent, palette, grid, s, r, list,
				grid.Sections[s].Rows[r].Name + "  (" + std::to_string(count) + ")", false, Path.size());
			if (!row.Editable) return;
			const auto action = [&](Command op, const Kit::Icon& icon, const char* tip, bool enabled) {
				auto button = MakeWidget(Next++, HeaderRow, UI::Kind::Button);
				button.Width = button.Height = 23;
				button.AlignY = .5f;
				button.Padding = 0;
				button.Radius = 4;
				button.BorderWidth = -1;
				button.Background = 0x00000001;
				if (!enabled) button.Options |= UI::Disabled;
				tree.Add(button, {}, tip, tip);
				Controls.emplace(button.Id, Control{ s, r, op, list });
				Kit::AddIcon(tree, Next++, button.Id, icon, 15, enabled ? palette.Text : palette.MutedText, 2);
			};
			const bool selected = Selected.List == list && !Selected.Items.empty();
			action(Command::ListRemove, EditorIcons::Get("minus", 15, Kit::Icons::Close),
				selected ? "Remove the selected entries" : "Select entries by their grips to remove them", selected);
			action(Command::ListAdd, EditorIcons::Get("plus", 15, Kit::Icons::Plus), "Add an entry", true);
			tree.Add([&] { auto end = MakeWidget(Next++, HeaderRow, UI::Kind::Spacer); end.Width = 3; return end; }());
		}

		void ListItem(UI::WidgetTree& tree, Key parent, const Kit::Palette& palette, Kit::PropertyGrid& grid,
			int s, int r, const auto& row, const std::string& list, bool object) {
			const auto& slot = row.Slot;
			if (slot.More) {
				Controls.emplace(Next, Control{ s, slot.Row, Command::ListMore, list });
				Button(tree, Next++, parent, palette, grid.Sections[s].Rows[r].Name);
				return;
			}
			if (slot.Starts()) {
				const bool selected = Selected.List == list && Selected.Items.contains(slot.Index);
				auto item = MakeWidget(grid.RowKey(s, r) + ItemPart, parent, UI::Kind::Row);
				item.Height = -1;
				item.Gap = 5;
				item.Radius = 4;
				if (selected) item.Background = palette.Highlight;
				if (Dragged.Source && Dragged.List == list) {
					item.Options |= UI::DropTarget;
					item.DragGroup = k_ListDragGroup;
					item.Accent = palette.Accent;
				}
				tree.Add(item);
				Controls.emplace(item.Id, Control{ s, r, Command::ListDrop, list });
				auto grip = MakeWidget(grid.RowKey(s, r) + GripPart, item.Id, UI::Kind::Button);
				grip.Width = 20;
				grip.Height = object ? 29 : grid.RowHeight;
				grip.Padding = 0;
				grip.Radius = 4;
				grip.BorderWidth = -1;
				grip.Background = 0x00000001;
				grip.DragGroup = k_ListDragGroup;
				if (grid.Sections[s].Rows[slot.Row].ReadOnly) grip.Options |= UI::Disabled;
				else grip.Options |= UI::Draggable;
				tree.Add(grip, {}, "Entry " + std::to_string(slot.Index), "Drag to reorder. Click to select, right-click for more.");
				Controls.emplace(grip.Id, Control{ s, r, Command::ListGrip, list });
				Kit::AddIcon(tree, Next++, grip.Id, EditorIcons::Get("move", 14, Kit::Icons::Move), 14, selected ? palette.Accent : palette.MutedText);
				auto column = MakeWidget(Next++, item.Id, UI::Kind::Column);
				column.Width = 0;
				column.Height = -1;
				column.Gap = 4;
				tree.Add(column);
				ItemColumn = column.Id;
				ItemOpen = !object || Header(tree, column.Id, palette, grid, s, r, list + "/" + std::to_string(slot.Index),
					"Element " + std::to_string(slot.Index));
			}
			if (ItemOpen) grid.BuildRow(tree, s, r, ItemColumn);
		}

		bool Before(UI::WidgetTree& tree, Key parent, const Kit::Palette& palette, Kit::PropertyGrid& grid,
			int s, int r, const auto& binding, const Entity& entity) {
			const auto& row = binding.Rows[r];
			const auto& d = *row.Descriptor;
			if (row.Slot.Row >= 0) {
				const auto& list = *binding.Rows[row.Slot.Row].Descriptor;
				if (ListOpen) ListItem(tree, parent, palette, grid, s, r, row, ListKey(binding, list), !list.Metadata.ListItemFields.empty());
				return false;
			}
			ListOpen = false;
			if (r == 0) {
				Visible = true;
				Path.clear();
				if (!binding.Script.empty()) Script(tree, parent, palette, grid, s, binding.OrderKey(), binding.Status);
			}
			const auto* info = binding.Info;
			if (r == binding.PreviewRow) {
				if (entity.IsValid() && entity.HasComponent<SpriteRendererComponent>())
					Sprite(tree, parent, palette, s, binding.TextureRow, entity.GetComponent<SpriteRendererComponent>(), binding.MixedTexture);
				return false;
			}
			if (binding.FirstEffect >= 0 && r >= binding.FirstEffect) {
				if (r == binding.FirstEffect) Visible = Header(tree, parent, palette, grid, s, r, "PostProcessing2D/custom", "Custom Effects");
				if (!Visible) return false;
				if (r > binding.FirstEffect && entity.IsValid() && entity.HasComponent<PP>())
					Effects(tree, parent, palette, s, r - 1, entity.GetComponent<PP>(), size_t(r - 1 - binding.FirstEffect));
				return true;
			}
			if (binding.Extras.Has(r)) return true;
			if (!d.Metadata.HeaderContent.empty()) {
				const bool toggle = d.Type == PropertyType::Bool && (d.DisplayName == "Enabled" || d.Name == "Enabled" || d.Name == "enabled");
				const std::string owner = binding.AssetSection.empty() ? binding.OrderKey() : binding.AssetSection;
				Visible = Header(tree, parent, palette, grid, s, r, owner + "/" + d.Metadata.HeaderContent,
					d.Metadata.HeaderContent, toggle, 0, info && info->IsModuleActive() && bool(d.Metadata.ResetSectionFn));
				if (toggle) return false;
			}
			if (!Visible) return false;
			if ((!binding.Script.empty() || !binding.AssetSection.empty()) && d.Get
				&& !Nested(tree, parent, palette, grid, s, r, binding.AssetSection.empty() ? binding.OrderKey() : binding.AssetSection, d.Name))
				return false;
			if (d.Metadata.HasSpace && d.Metadata.SpaceHeight > 0) {
				auto space = MakeWidget(Next++, parent, UI::Kind::Spacer);
				space.Height = d.Metadata.SpaceHeight;
				tree.Add(space);
			}
			if (row.Inline) {
				ListHeader(tree, parent, palette, grid, s, r, row, ListKey(binding, d));
				return false;
			}
			if (d.Type == PropertyType::Bool && !d.Metadata.ToggleButtonIcon.empty()) {
				IconToggle(tree, parent, palette, grid, s, r, d.Metadata.ToggleButtonIcon);
				return false;
			}
			if (d.Type == PropertyType::String && d.Metadata.MultiLine) {
				const float height = grid.FontSize * std::clamp(d.Metadata.MultiLineRows, 2, 64) + 22;
				Heights[grid.RowKey(s, r)] = Heights[grid.EditorKey(s, r)] = height;
				Heights[grid.FieldKey(s, r)] = height - 2;
			}
			return true;
		}
	};
}
