#pragma once
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptDiscovery.hpp"
#include "Panels.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Gui/InspectorEventEditing.hpp"
#include "Gui/RectTransformEditing.hpp"
#include "Components/UI/ButtonComponent.hpp"
#include "Components/UI/DropdownComponent.hpp"
#include "Components/UI/InputFieldComponent.hpp"
#include "Components/UI/ToggleComponent.hpp"
#include "Scripting/InspectorEventDispatch.hpp"
#include "Utils/CharConv.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>

namespace Funke::UIEditor {
	// Additional rows interleaved with a component's ordinary properties. Related
	// fields (e.g. pivot and anchors) are recorded together on gesture completion.
	class InspectorExtras {
		using Field = Kit::Property;
		using Type = Kit::PropertyType;
		using Apply = std::function<void(Entity&, const Field&)>;
		using Kind = InspectorEventArgKind;
		struct Entry {
			size_t Row;
			Apply Edit;
			size_t* Selection = nullptr;
		};
		std::vector<Entry> m_Entries;

	public:
		Field& Add(Kit::PropertySection& section, std::string name, Type type, Apply edit) {
			m_Entries.push_back({ section.Rows.size(), std::move(edit) });
			auto& p = section.Rows.emplace_back();
			p.Name = std::move(name);
			p.Type = type;
			return p;
		}

		static void Choice(Field& field, const std::string& name, int index, bool selected) {
			if (!field.Choices.empty()) field.Choices += '\n';
			field.Choices += name;
			if (selected) field.Values[0] = float(index);
		}

		void Select(size_t& index) { m_Entries.back().Selection = &index; }

	private:
		template<class Component>
		void Event(Kit::PropertySection& section, std::span<const Entity> entities, const char* label,
			InspectorEventList Component::* member, Kind live, size_t& selected) {
			using namespace EventEditing;
			const Entity& primary = entities.front();
			const auto& list = primary.GetComponent<Component>().*member;
			for (const Entity& e : entities.subspan(1)) {
				if (EventListsEqual(list, e.GetComponent<Component>().*member)) continue;
				auto& mixed = Add(section, label, Type::Label, [member, list](Entity& target, const Field&) {
					target.GetComponent<Component>().*member = list;
				});
				mixed.Text = "Multiple values";
				mixed.ActionLabel = "Apply primary";
				mixed.ActionTooltip = "Copy the primary entity's listeners to every selected entity";
				return;
			}
			const auto& rows = list.Bindings;
			auto& header = Add(section, label, Type::Label, [member, &selected](Entity& e, const Field&) {
				auto& items = (e.GetComponent<Component>().*member).Bindings;
				selected = items.size();
				items.emplace_back();
			});
			header.Text = rows.empty() ? "No listeners" : std::to_string(rows.size()) + (rows.size() == 1 ? " listener" : " listeners");
			header.ActionLabel = "Add";
			header.ActionTooltip = "Add a listener";
			if (rows.empty()) { selected = 0; return; }
			selected = std::min(selected, rows.size() - 1);
			if (rows.size() > 1) {
				auto& listener = Add(section, "Listener", Type::Enum, {});
				m_Entries.back().Selection = &selected;
				for (size_t i = 0; i < rows.size(); ++i) {
					const auto& b = rows[i];
					const auto name = b.MethodName.empty() ? "Unassigned" : EditorScriptDiscovery::TypeDisplayName(b.ScriptClassName) + "." + b.MethodName;
					Choice(listener, std::to_string(i + 1) + ". " + name, int(i), i == selected);
				}
			}
			const auto& binding = rows[selected];
			auto update = [member, index = selected](auto change) -> Apply {
				return [member, index, change](Entity& e, const Field& p) {
					auto& items = (e.GetComponent<Component>().*member).Bindings;
					if (index < items.size()) change(items[index], p);
				};
			};
			auto& enabled = Add(section, "Enabled", Type::Bool, update([](auto& b, const Field& p) {
				b.Enabled = p.Values[0] > .5f;
			}));
			enabled.Values[0] = binding.Enabled ? 1.f : 0.f;

			auto* scene = primary.GetScene();
			auto reference = [&](const char* name, uint64_t id, bool self, Apply edit) {
				auto& p = Add(section, name, Type::Entity, std::move(edit));
				p.Tag = id;
				const auto target = ResolveRowTarget(*scene, primary.GetHandle(), id);
				if (!id) p.Text = self ? "(Self)" : "(None)";
				else p.Text = scene->IsValid(target) ? EntityName(*scene, target) : "(Missing)";
				return target;
			};
			const auto target = reference("Target", binding.TargetEntityUUID, true, update([](auto& b, const Field& p) {
				b.TargetEntityUUID = p.Tag;
			}));
			auto classes = CollectTargetScriptClasses(*scene, target);
			const auto attached = std::find_if(classes.begin(), classes.end(), [&](const auto& name) {
				return !binding.ScriptClassName.empty() && ScriptEngine::ManagedTypeNamesMatch(name, binding.ScriptClassName);
			});
			const size_t selectedClass = size_t(attached - classes.begin());
			const bool missing = !binding.ScriptClassName.empty() && attached == classes.end();
			if (missing) classes.push_back(binding.ScriptClassName);
			auto& script = Add(section, "Script", Type::Enum, update([classes](auto& b, const Field& p) {
				const size_t i = size_t(p.Values[0]);
				if (i <= classes.size()) SelectClass(b, i ? classes[i - 1] : std::string{});
			}));
			script.Choices = classes.empty() ? "No scripts" : "Select script";
			script.ReadOnly = classes.empty();
			for (size_t i = 0; i < classes.size(); ++i)
				Choice(script, EditorScriptDiscovery::TypeDisplayName(classes[i]) + (missing && i + 1 == classes.size() ? " (missing)" : ""), int(i + 1), i == selectedClass);

			auto methods = ParseMethodEntries(InspectorEvents::GetInvokableMethods(binding.ScriptClassName));
			auto matches = [&](const MethodEntry& m) { return m.Name == binding.MethodName && m.Kind == binding.ArgumentKind; };
			const bool unresolved = !binding.MethodName.empty() && std::none_of(methods.begin(), methods.end(), matches);
			if (unresolved) methods.push_back({ binding.MethodName, binding.ArgumentKind });
			auto& method = Add(section, "Method", Type::Enum, update([methods](auto& b, const Field& p) {
				const size_t i = size_t(p.Values[0]);
				if (i <= methods.size()) SelectMethod(b, i ? methods[i - 1] : MethodEntry{});
			}));
			method.Choices = binding.ScriptClassName.empty() ? "Pick a script" : methods.empty() ? "No invokable methods" : "Select method";
			method.ReadOnly = methods.empty();
			for (size_t i = 0; i < methods.size(); ++i) {
				const auto& m = methods[i];
				auto name = m.Name;
				if (m.Kind != Kind::Void) name += std::string(" (") + ArgKindLabel(m.Kind) + ")";
				if (unresolved && i + 1 == methods.size()) name += " (unavailable)";
				Choice(method, name, int(i + 1), matches(m));
			}

			const auto kind = binding.ArgumentKind;
			if (kind == Kind::EntityRef) {
				reference("Argument", DecodeUInt64(binding.ArgumentValue), false, update([](auto& b, const Field& p) {
					b.ArgumentValue = std::to_string(p.Tag);
				}));
			} else if (kind != Kind::Void) {
				auto& arg = Add(section, "Argument", Type::String, update([](auto& b, const Field& p) {
					b.ArgumentValue = Encode(p);
				}));
				const auto& value = binding.ArgumentValue;
				switch (kind) {
				case Kind::Bool: arg.Type = Type::Bool; arg.Values[0] = value == "1" ? 1.f : 0.f; break;
				case Kind::Float: arg.Type = Type::Float; arg.Values[0] = DecodeFloat(value); break;
				case Kind::Vec2: {
					arg.Type = Type::Vector2;
					const auto v = DecodeVec2(value);
					std::copy(v.begin(), v.end(), arg.Values);
					break;
				}
				case Kind::Color: {
					arg.Type = Type::Color;
					const auto v = DecodeColor(value);
					std::copy(v.begin(), v.end(), arg.Values);
					break;
				}
				// The grid's numeric inputs store floats. Keep all digits for ints and doubles.
				case Kind::Int: case Kind::Double:
					arg.Text = value.empty() ? "0" : value;
					arg.Tag = uint64_t(kind);
					break;
				default: arg.Text = value; break;
				}
				arg.Tooltip = live == kind ? "This event supplies the live value when it fires" : ArgKindLabel(kind);
			}
			auto& remove = Add(section, {}, Type::Label, [member, index = selected](Entity& e, const Field&) {
				auto& items = (e.GetComponent<Component>().*member).Bindings;
				if (index < items.size()) items.erase(items.begin() + index);
			});
			remove.ActionLabel = "Remove listener";
		}

		static std::string Encode(const Field& field) {
			if (field.Type == Type::String) return field.Text;
			if (field.Type == Type::Bool) return field.Values[0] > .5f ? "1" : "0";
			std::string text;
			const int count = field.Type == Type::Vector2 ? 2 : field.Type == Type::Color ? 4 : 1;
			for (int c = 0; c < count; ++c) {
				if (c) text += ',';
				char buffer[48];
				auto result = std::to_chars(buffer, buffer + sizeof(buffer), field.Values[c]);
				text.append(buffer, result.ptr);
			}
			return text;
		}

		template<class T>
		static bool ValidNumber(const std::string& text) {
			T number{};
			const auto* end = text.data() + text.size();
			std::from_chars_result result;
			if constexpr (std::is_floating_point_v<T>) result = CharConv::ParseFloat(text.data(), end, number);
			else result = std::from_chars(text.data(), end, number);
			return result.ec == std::errc{} && result.ptr == end && std::isfinite(number);
		}

	public:
		void Rect(Kit::PropertySection& section, std::span<const Entity> entities, std::array<bool, 2> locks, bool slider) {
			using namespace RectEditing;
			using RTC = RectTransform2DComponent;
			if (entities.empty()) return;
			auto mixed = [&](Field& field, auto read) {
				field.Values[0] = float(read(entities.front().GetComponent<RTC>()));
				for (const auto& e : entities.subspan(1))
					if (float(read(e.GetComponent<RTC>())) != field.Values[0]) field.Mixed = 1;
			};
			auto toggle = [&](const char* name, bool RTC::* member) {
				auto& p = Add(section, name, Type::Bool, [member](Entity& e, const Field& field) {
					e.GetComponent<RTC>().*member = field.Values[0] > .5f;
				});
				mixed(p, [member](const RTC& rect) { return rect.*member; });
			};
			toggle("Ignore Safe Area", &RTC::IgnoreSafeArea);
			toggle("Fill Parent Width", &RTC::FillWidth);
			toggle("Fill Parent Height", &RTC::FillHeight);
			auto& preset = Add(section, "Anchor Preset", Type::Enum, [](Entity& e, const Field& field) {
				const size_t selected = size_t(field.Values[0]);
				if (selected && selected <= std::size(kAnchorPresets))
					ApplyPreset(e.GetComponent<RTC>(), kAnchorPresets[selected - 1].Anchor);
			});
			preset.ReadOnly = slider;
			preset.Tooltip = slider ? "The slider controls the anchors of its fill" : "Set both anchors and the pivot together";
			preset.Choices = "Custom";
			for (auto& item : kAnchorPresets) preset.Choices += std::string("\n") + item.Label;
			mixed(preset, [](const RTC& rect) {
				auto same = [](Vec2 a, Vec2 b) { return a.x == b.x && a.y == b.y; };
				for (int i = 0; i < int(std::size(kAnchorPresets)); ++i) {
					auto point = kAnchorPresets[i].Anchor;
					if (same(rect.AnchorMin, point) && same(rect.AnchorMax, point) && same(rect.Pivot, point)) return i + 1;
				}
				return 0;
			});
			if (locks[0] != locks[1]) {
				for (int axis = 0; axis < 2; ++axis) {
					auto& size = Add(section, axis ? "Height" : "Width", Type::Float, [axis](Entity& e, const Field& field) {
						auto& v = e.GetComponent<RTC>().SizeDelta;
						(axis ? v.y : v.x) = field.Values[0];
					});
					size.Step = 1;
					size.ReadOnly = locks[axis];
					mixed(size, [axis](const RTC& rect) { return axis ? rect.SizeDelta.y : rect.SizeDelta.x; });
				}
			}
			for (auto name : { "Left", "Right", "Bottom", "Top" }) {
				const char edge = name[0];
				auto& p = Add(section, name, Type::Float, [edge](Entity& e, const Field& field) {
					SetEdge(e.GetComponent<RTC>(), edge, field.Values[0]);
				});
				p.Step = 1;
				p.ReadOnly = locks[edge == 'B' || edge == 'T'];
				p.Tooltip = p.ReadOnly ? "Layout controls this dimension" : "Move this edge while keeping its opposite edge fixed";
				mixed(p, [edge](const RTC& rect) {
					const auto lo = rect.GetAuthoredBottomLeft(), hi = rect.GetAuthoredTopRight();
					return edge == 'L' ? lo.x : edge == 'R' ? hi.x : edge == 'B' ? lo.y : hi.y;
				});
			}
		}

		using Selection = std::array<size_t, 6>;
		bool Pending = false;
		bool Has(size_t row) const { return std::ranges::find(m_Entries, row, &Entry::Row) != m_Entries.end(); }

		void Events(Kit::PropertySection& section, const ComponentInfo& info, auto targets, Selection& selection) {
			const auto type = info.typeId;
			if (type != typeid(ButtonComponent) && type != typeid(SliderComponent) && type != typeid(ToggleComponent)
				&& type != typeid(DropdownComponent) && type != typeid(InputFieldComponent)) return;
			if (!info.IsModuleActive()) return;
			const auto entities = targets();
			if (entities.empty()) return;
			if (type == typeid(ButtonComponent)) Event(section, entities, "On Click", &ButtonComponent::OnClick, Kind::Void, selection[0]);
			else if (type == typeid(SliderComponent)) Event(section, entities, "On Value Changed", &SliderComponent::OnValueChanged, Kind::Float, selection[1]);
			else if (type == typeid(ToggleComponent)) Event(section, entities, "On Value Changed", &ToggleComponent::OnValueChanged, Kind::Bool, selection[2]);
			else if (type == typeid(DropdownComponent)) Event(section, entities, "On Value Changed", &DropdownComponent::OnValueChanged, Kind::Int, selection[3]);
			else if (type == typeid(InputFieldComponent)) {
				Event(section, entities, "On Value Changed", &InputFieldComponent::OnValueChanged, Kind::String, selection[4]);
				Event(section, entities, "On Submitted", &InputFieldComponent::OnSubmitted, Kind::String, selection[5]);
			}
		}

		// edit applies a change to every target as one undo step.
		using EditTargets = std::function<void(const std::string& label, const std::function<void(Entity&)>& change)>;
		void Commit(ShellHost& host, size_t row, const Field& field, const std::string& component, const EditTargets& edit) {
			const auto it = std::ranges::find(m_Entries, row, &Entry::Row);
			if (it == m_Entries.end() || field.ReadOnly) return;
			const auto& entry = *it;
			if (entry.Selection) {
				*entry.Selection = size_t(field.Values[0]);
				host.Invalidate();
				return;
			}
			if (!entry.Edit) return;
			if (field.Type == Type::String && ((field.Tag == uint64_t(Kind::Int) && !ValidNumber<int>(field.Text))
				|| (field.Tag == uint64_t(Kind::Double) && !ValidNumber<double>(field.Text)))) {
				host.ShowStatus(field.Tag == uint64_t(Kind::Int) ? "Enter a 32-bit integer" : "Enter a finite number", StatusTone::Warning);
				return;
			}
			edit("Edit " + component + " " + (field.Name.empty() ? field.ActionLabel : field.Name),
				[change = entry.Edit, field](Entity& entity) { change(entity, field); });
			host.Invalidate();
		}
	};
}
