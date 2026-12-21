#include "pch.hpp"
#include "Gui/ViewportTooltip.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/General/NameComponent.hpp"
#include "Core/Application.hpp"
#include "Editor/EditorPreferences.hpp"
#include "Editor/ExternalEditor.hpp"
#include "Gui/EditorUI.hpp"
#include "Gui/Foldout.hpp"
#include "Gui/ImGuiImplWebGPU.hpp"
#include "Gui/ImGuiUtils.hpp"
#include "Inspector/PropertyDescriptor.hpp"
#include "Inspector/PropertyDrawer.hpp"
#include "Inspector/PropertyType.hpp"
#include "Inspector/PropertyValue.hpp"
#include "Inspector/ReferencePicker.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/DynamicComponentStorage.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/NativeScriptFieldProperties.hpp"
#include "Scripting/ScriptFieldDescriptors.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptComponentInspector.hpp"
#include "Scripting/BoltScriptHost.hpp"
#include "Scripting/ScriptDiscovery.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/DataAssetManager.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/StructFieldBytes.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Undo/InspectorUndoRecorder.hpp"
#include "Undo/StructureEditCommand.hpp"
#include "Utils/StringHelper.hpp"

#include <imgui.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {

	namespace {
		bool DrawManagedTypeStatus(const std::string& className) {
			if (!ScriptEngine::IsInitialized()) {
				ImGui::TextDisabled("Script host is not ready.");
				return false;
			}
			auto query = ScriptEngine::GetCallbacks().GetClassFieldDefs;
			Json::Value status;
			const char* json = query ? query(("status:" + className).c_str()) : nullptr;
			if (!json || !Json::TryParse(json, status) || !status.IsObject()) {
				ImGui::TextDisabled("Script metadata is not available.");
				return false;
			}
			const auto* exists = status.FindMember("exists");
			if (!exists || !exists->AsBoolOr(false)) {
				ImGui::TextWrapped("Script type '%s' is not available in the loaded assembly. Its attachment and saved values are retained.", EditorScriptDiscovery::ClassDisplayName(className).c_str());
				if (ImGui::SmallButton("Open Console")) ImGui::SetWindowFocus("Log");
				const std::string output = ScriptSystem::GetLastRebuildOutput();
				if (!output.empty() && EditorUI::BeginFoldout("Last build / reload failure")) {
					ImGui::TextWrapped("%s", output.c_str());
					EditorUI::EndFoldout();
				}
				return false;
			}
			const auto* warnings = status.FindMember("warnings");
			if (warnings && warnings->IsArray() && !warnings->GetArray().empty()
				&& EditorUI::BeginFoldout("Unsupported Inspector fields")) {
				for (const auto& warning : warnings->GetArray()) {
					const auto* path = warning.FindMember("path");
					const auto* type = warning.FindMember("type");
					const auto* reason = warning.FindMember("reason");
					if (path && type && reason) ImGui::TextWrapped("%s (%s): %s", path->AsStringOr().c_str(), type->AsStringOr().c_str(), reason->AsStringOr().c_str());
				}
				EditorUI::EndFoldout();
			}
			return true;
		}

		// Renders the "open script" button for all inspector types; shows the on-disk filename, falls back to fallbackLabel when discovery can't locate the file.
		template <typename Predicate>
		void DrawOpenScriptButton(const std::string& className, Predicate predicate,
			const std::string& fallbackLabel) {
			std::filesystem::path scriptPath;
			std::vector<EditorScriptDiscovery::ScriptEntry> entries;
			EditorScriptDiscovery::CollectProjectScriptEntries(entries);
			for (const auto& entry : entries) {
				if (ScriptEngine::ManagedTypeNamesMatch(entry.ClassName, className) && predicate(entry)) {
					scriptPath = entry.Path;
					break;
				}
			}
			std::error_code sourceError;
			if (!std::filesystem::is_regular_file(scriptPath, sourceError)) scriptPath.clear();
			const std::string buttonText = scriptPath.empty()
				? fallbackLabel
				: scriptPath.filename().string();

			ImGuiUtils::DrawInspectorValue("Script", [&buttonText, &scriptPath](const char* id) {
				ImGui::Button((buttonText + id).c_str(),
					ImVec2(ImGui::GetContentRegionAvail().x, 0.0f));
				EditorUI::Tooltip("Double-click to open script");
				if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left) && !scriptPath.empty()) {
					ExternalEditor::OpenFile(scriptPath.string());
				}
			});
		}

		std::string MakeFieldKey(std::size_t scriptIndex, const std::string& className,
			const std::string& fieldName)
		{
			return className + "#" + std::to_string(scriptIndex) + "." + fieldName;
		}

		// â”€â”€ Nested struct/class grouping â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
		// C# flattens a plain struct/class field into dotted records
		// ("P" -> "P.X", "P.Y"). Rebuild that shape as collapsible groups;
		// leaves still draw through the normal PropertyDrawer path.
		struct FieldTreeNode {
			std::string Label;
			int RecordIndex = -1;   // >= 0 => leaf record index
			std::vector<FieldTreeNode> Children;

			FieldTreeNode* FindGroupChild(const std::string& label) {
				for (auto& c : Children) {
					if (c.RecordIndex < 0 && c.Label == label) return &c;
				}
				return nullptr;
			}
		};

		void InsertFieldPath(FieldTreeNode& root, const std::string& name, int recordIndex) {
			FieldTreeNode* cur = &root;
			std::size_t start = 0;
			while (true) {
				const std::size_t dot = name.find('.', start);
				if (dot == std::string::npos) {
					FieldTreeNode leaf;
					leaf.Label = name.substr(start);
					leaf.RecordIndex = recordIndex;
					cur->Children.push_back(std::move(leaf));
					return;
				}
				const std::string seg = name.substr(start, dot - start);
				FieldTreeNode* child = cur->FindGroupChild(seg);
				if (!child) {
					FieldTreeNode group;
					group.Label = seg;
					cur->Children.push_back(std::move(group));
					child = &cur->Children.back();
				}
				cur = child;
				start = dot + 1;
			}
		}

		template <typename Record, typename DrawLeafFn>
		void RenderFieldTree(const FieldTreeNode& node, const std::vector<Record>& records,
			const std::string& idPrefix, DrawLeafFn& drawLeaf)
		{
			for (const auto& child : node.Children) {
				if (child.RecordIndex >= 0) {
					drawLeaf(records[static_cast<std::size_t>(child.RecordIndex)]);
					continue;
				}
				const std::string nodeId = idPrefix + "/" + child.Label;
				const std::string label = child.Label + "##grp_" + nodeId;
				// Framed so the fill goes through RenderFrame with the theme's
				// FrameRounding (rounded corners), matching component-section bars;
				// a plain TreeNode highlight is hardcoded to sharp corners.
				if (EditorUI::BeginFoldout(label.c_str(),
					ImGuiTreeNodeFlags_DefaultOpen | ImGuiTreeNodeFlags_Framed | ImGuiTreeNodeFlags_SpanAvailWidth)) {
					RenderFieldTree(child, records, nodeId, drawLeaf);
					EditorUI::EndFoldout();
				}
			}
		}

		// Draws records as a nested tree when any field name is dotted, else a
		// flat list. drawLeaf renders one row via PropertyDrawer.
		template <typename Record, typename DrawLeafFn>
		void RenderRecordsGrouped(const std::vector<Record>& records,
			const std::string& idPrefix, DrawLeafFn drawLeaf)
		{
			bool anyNested = false;
			for (const auto& r : records) {
				if (r.Name.find('.') != std::string::npos) { anyNested = true; break; }
			}
			if (!anyNested) {
				for (const auto& rec : records) drawLeaf(rec);
				return;
			}
			FieldTreeNode root;
			for (int i = 0; i < static_cast<int>(records.size()); ++i) {
				InsertFieldPath(root, records[static_cast<std::size_t>(i)].Name, i);
			}
			RenderFieldTree(root, records, idPrefix, drawLeaf);
		}

		void RenderScriptFieldsForInstance(ScriptComponent& sc,
			const ScriptInstance& instance, std::size_t scriptIndex,
			std::span<const Entity> entities, bool multiEditEnabled)
		{
			auto& callbacks = ScriptEngine::GetCallbacks();
			const bool isPlaying = Application::GetIsPlaying();
			const bool hasLiveInstance = instance.HasManagedInstance();
			const std::string& className = instance.GetClassName();

			const char* json = nullptr;
			if (hasLiveInstance && callbacks.GetScriptFields) {
				json = callbacks.GetScriptFields(static_cast<int32_t>(instance.GetGCHandle()));
			}
			else if (callbacks.GetClassFieldDefs) {
				json = callbacks.GetClassFieldDefs(className.c_str());
			}
			if (!json || !*json || (json[0] == '[' && json[1] == ']')) {
				ImGui::TextDisabled("No displayable Inspector fields.");
				return;
			}

			auto records = ParseEditorFields(json);
			if (records.empty()) return;

			// Patch primary's reference records with primary's PendingFieldValues
			// so the class-default fallback used for entities-without-snapshots
			// matches what the user authored on the primary in editor mode.
			if (!hasLiveInstance) {
				for (auto& rec : records) {
					const std::string key = className + "." + rec.Name;
					auto it = sc.PendingFieldValues.find(key);
					if (it != sc.PendingFieldValues.end()) rec.Value = it->second;
				}
			}

			auto perEntityValues = ReadScriptValues(entities, instance, scriptIndex, records);

			// Normal view hides read-only / computed values (get-only properties,
			// const/readonly fields); Detailed shows them as disabled rows. Filter
			// before grouping so an all-readonly nested struct leaves no empty header;
			// the full `records` is still the [EnabledIf] sibling list.
			const bool detailedView = EditorPreferences::GetInspectorComponentView()
				== InspectorComponentView::Detailed;
			std::vector<EditorFieldRecord> filteredRecords;
			if (!detailedView) {
				for (const EditorFieldRecord& r : records) {
					if (!r.ReadOnly) filteredRecords.push_back(r);
				}
			}
			const std::vector<EditorFieldRecord>& displayRecords = detailedView ? records : filteredRecords;

			ImGui::Indent(8.0f);
			RenderRecordsGrouped(displayRecords, MakeFieldKey(scriptIndex, className, ""),
				[&](const EditorFieldRecord& rec) {
					const std::string fieldKey = MakeFieldKey(scriptIndex, className, rec.Name);
					PropertyDescriptor descriptor = BuildScriptFieldDescriptor(
						rec, className, scriptIndex, multiEditEnabled, isPlaying, perEntityValues, records);
					PropertyDrawer::Draw(entities, descriptor, fieldKey);
				});
			ImGui::Unindent(8.0f);
		}

		// The scene placeholder is resolved at replay time because Play/Stop replaces the scene instance.
		PropertyDescriptor BuildSceneSystemFieldDescriptor(EditorFieldRecord rec,
			const std::string& className)
		{
			PropertyDescriptor d;
			d.Name = rec.Name;
			d.DisplayName = rec.DisplayName;
			d.Type = ResolveScriptFieldType(rec);
			d.Metadata.ReadOnly = rec.ReadOnly;
			d.Metadata.Tooltip = rec.Tooltip;
			d.Metadata.HeaderContent = rec.HeaderContent;
			d.Metadata.HeaderSize = rec.HeaderSize;
			d.Metadata.HasSpace = rec.HasSpace;
			d.Metadata.SpaceHeight = rec.SpaceHeight;
			d.Metadata.HasClamp = rec.HasClamp;
			d.Metadata.ClampMin = rec.ClampMin;
			d.Metadata.ClampMax = rec.ClampMax;
			d.Metadata.Enum = rec.Enum;
			d.Metadata.IsPhysicsLayerMask = rec.TypeTag == "physicslayer";
			d.Metadata.ComponentTypeName = rec.ComponentTypeName;
			d.Metadata.AssetKindFilter = ScriptAssetKindForTag(rec.TypeTag);
			// Script TextureRefs carry only a UUID â€” slices can't round-trip, so keep them out of the picker.
			d.Metadata.SuppressTextureSlices = true;
			const auto value = std::make_shared<std::string>(rec.Value);

			if (const PropertyType itemType = ConfigureListItemMetadata(d, rec); d.Type == PropertyType::List) {
				ListItemSchema schema = d.Metadata.ListItemFields;
				d.Get = [value, itemType, schema](const Entity&) -> PropertyValue {
					return MakeListPropertyValue(*value, itemType, schema);
				};
				d.Set = [className, fieldName = rec.Name, schema, value](Entity& entity, const PropertyValue& v) {
					Scene* scene = entity.GetScene();
					if (!scene) return;
					const std::string s = EncodeScriptList(v.ListValue, schema);
					*value = s;
					scene->SetSceneSystemFieldValue(className, fieldName, s);
					uint32_t handle = scene->GetSceneSystemHandle(className);
					if (handle != 0) {
						ScriptEngine::SetSceneSystemField(handle, fieldName.c_str(), s.c_str());
					}
				};
				return d;
			}

			d.Get = [value, type = d.Type](const Entity&) -> PropertyValue {
				return PropertyValue::FromString(type, *value);
			};

			d.Set = [className, fieldName = rec.Name, value](Entity& entity, const PropertyValue& v) {
				Scene* scene = entity.GetScene();
				if (!scene) return;
				const std::string newValueStr = v.ToString();
				*value = newValueStr;
				scene->SetSceneSystemFieldValue(className, fieldName, newValueStr);
				uint32_t handle = scene->GetSceneSystemHandle(className);
				if (handle != 0) {
					ScriptEngine::SetSceneSystemField(handle, fieldName.c_str(), newValueStr.c_str());
				}
			};
			return d;
		}

		void RenderFieldsForManagedComponent(ScriptComponent& sc,
			const std::string& className, std::size_t componentIndex,
			std::span<const Entity> entities, bool /*multiEditEnabled*/)
		{
			auto& callbacks = ScriptEngine::GetCallbacks();
			if (!callbacks.GetClassFieldDefs) return;

			const char* json = callbacks.GetClassFieldDefs(className.c_str());
			if (!json || !*json || (json[0] == '[' && json[1] == ']')) return;

			auto records = ParseEditorFields(json);
			if (records.empty()) return;

			// Patch primary's reference records with primary's PendingFieldValues
			// so the descriptor's class-default fallback matches the primary
			// entity's authored value.
			for (auto& rec : records) {
				const std::string key = className + "." + rec.Name;
				auto it = sc.PendingFieldValues.find(key);
				if (it != sc.PendingFieldValues.end()) rec.Value = it->second;
			}

			// No live managed instance in edit mode â€” build the per-entity snapshot from PendingFieldValues.
			auto perEntityValues = std::make_shared<ScriptFieldValueMap>();
			for (const Entity& e : entities) {
				if (!e.HasComponent<ScriptComponent>()) continue;
				const auto& eSc = e.GetComponent<ScriptComponent>();
				if (!eSc.HasManagedComponent(className)) continue;

				auto& bucket = (*perEntityValues)[static_cast<uint32_t>(e.GetHandle())];
				for (const auto& r : records) {
					const std::string key = className + "." + r.Name;
					auto it = eSc.PendingFieldValues.find(key);
					bucket[r.Name] = (it != eSc.PendingFieldValues.end()) ? it->second : r.Value;
				}
			}

			// Normal view hides read-only / computed values (get-only properties,
			// const/readonly fields); Detailed shows them as disabled rows. Filter
			// before grouping so an all-readonly nested struct leaves no empty header;
			// the full `records` is still the [EnabledIf] sibling list.
			const bool detailedView = EditorPreferences::GetInspectorComponentView()
				== InspectorComponentView::Detailed;
			std::vector<EditorFieldRecord> filteredRecords;
			if (!detailedView) {
				for (const EditorFieldRecord& r : records) {
					if (!r.ReadOnly) filteredRecords.push_back(r);
				}
			}
			const std::vector<EditorFieldRecord>& displayRecords = detailedView ? records : filteredRecords;

			ImGui::Indent(8.0f);
			const std::string idPrefix = className + "#component" + std::to_string(componentIndex);
			RenderRecordsGrouped(displayRecords, idPrefix, [&](const EditorFieldRecord& rec) {
				const std::string fieldKey = idPrefix + "." + rec.Name;
				PropertyDescriptor descriptor = BuildManagedComponentFieldDescriptor(rec, className, perEntityValues, records);
				PropertyDrawer::Draw(entities, descriptor, fieldKey);
			});
			ImGui::Unindent(8.0f);
		}

	} // namespace

	namespace {
		using ScriptPickerEntry = EditorScriptDiscovery::ScriptEntry;

		// Grouped so Shutdown() can reset all picker state in one assignment.
		struct ScriptPickerState {
			bool Open = false;
			char Search[128] = {};
			std::vector<ScriptPickerEntry> Entries;
			std::vector<size_t> Matches;
			EntityHandle TargetEntity = entt::null;
		};
		ScriptPickerState s_PickerState;

		void FilterScriptPicker() {
			const auto filter = StringHelper::ToLower(s_PickerState.Search);
			auto& matches = s_PickerState.Matches;
			matches.clear();
			for (size_t i = 0; i < s_PickerState.Entries.size(); ++i) {
				const auto& entry = s_PickerState.Entries[i];
				// Only scripts that can run as an EntityScript belong here.
				if (entry.IsSceneSystem || entry.IsGlobalSystem || (entry.IsPackage() && entry.IsManagedComponent)) continue;
				if (!filter.empty() && StringHelper::ToLower(entry.ClassName).find(filter) == std::string::npos
					&& StringHelper::ToLower(entry.Path.string()).find(filter) == std::string::npos) continue;
				matches.push_back(i);
			}
		}

		void OpenScriptPicker(EntityHandle entity) {
			s_PickerState.Open = true;
			s_PickerState.Search[0] = '\0';
			s_PickerState.TargetEntity = entity;
			s_PickerState.Entries.clear();
			EditorScriptDiscovery::CollectProjectScriptEntries(s_PickerState.Entries);
			FilterScriptPicker();
		}

		void RenderScriptPicker() {
			if (!s_PickerState.Open) return;

			ImGui::SetNextWindowSize(ImVec2(320, 380), ImGuiCond_FirstUseEver);
			ImGuiImplWebGPU::SetNextWindowAsNativeDialog();
			if (!ImGui::Begin("Select Script", &s_PickerState.Open)) {
				ImGui::End();
				return;
			}

			const float closeButtonSize = ImGui::GetFrameHeight();
			const float searchWidth = std::max(ImGui::GetContentRegionAvail().x - closeButtonSize - ImGui::GetStyle().ItemSpacing.x, 1.0f);
			if (EditorUI::SearchField("##ScriptSearch", s_PickerState.Search, sizeof(s_PickerState.Search), "Search...", searchWidth))
				FilterScriptPicker();
			ImGui::SameLine();
			if (EditorUI::IconButton("##ScriptPickerClose", "clear", "Close")) {
				s_PickerState.Open = false;
			}
			ImGui::Separator();

			ImGui::BeginChild("##ScriptList");

			ImGuiListClipper clipper;
			clipper.Begin(static_cast<int>(s_PickerState.Matches.size()));
			while (clipper.Step()) for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
				const auto& entry = s_PickerState.Entries[s_PickerState.Matches[i]];
				bool truncated = false;
				const std::string displayLabel = ImGuiUtils::Ellipsize(
					EditorScriptDiscovery::MenuLabel(entry),
					ImGui::GetContentRegionAvail().x,
					&truncated);
				std::string label = displayLabel + "##" + EditorScriptDiscovery::EntryId(entry);
				if (ImGui::Selectable(label.c_str(), false)) {
					Scene* scene = ScriptEngine::GetScene();
					if (!scene) scene = SceneManager::GetActiveScene();
					if (scene && scene->IsValid(s_PickerState.TargetEntity)
						&& scene->HasComponent<ScriptComponent>(s_PickerState.TargetEntity)) {
						auto& sc = scene->GetComponent<ScriptComponent>(s_PickerState.TargetEntity);
						if (!sc.HasScript(entry.ClassName, entry.Type)) {
							sc.AddScript(entry.ClassName, entry.Type);
							scene->MarkDirty();
						}
					}
					s_PickerState.Open = false;
				}

				if (ImGui::IsItemHovered() && (truncated || !entry.Path.empty() || entry.IsPackage())) {
					const std::string where = entry.IsPackage()
						? EditorScriptDiscovery::ClassDisplayName(entry.ClassName) + "  (" + EditorScriptDiscovery::PackageDisplayName(entry.Package) + " package)"
						: Path::ToProjectRelativeDisplay(entry.Path.string());
					EditorRuntime::ShowTooltip(where.c_str());
				}
			}

			ImGui::EndChild();
			ImGui::End();
		}

		// Shape must match across the selection: mismatched script index `i` refers to different scripts on different entities.
		bool ScriptComponentShapeMatches(const ScriptComponent& a, const ScriptComponent& b) {
			if (a.ManagedComponents.size() != b.ManagedComponents.size()) return false;
			if (a.Scripts.size() != b.Scripts.size()) return false;
			for (std::size_t i = 0; i < a.ManagedComponents.size(); ++i) {
				if (a.ManagedComponents[i] != b.ManagedComponents[i]) return false;
			}
			for (std::size_t i = 0; i < a.Scripts.size(); ++i) {
				if (a.Scripts[i].GetClassName() != b.Scripts[i].GetClassName()) return false;
				if (a.Scripts[i].GetType() != b.Scripts[i].GetType()) return false;
			}
			return true;
		}
	}

	bool BeginScriptSections(std::span<const Entity> entities, ScriptSectionPass& pass)
	{
		pass = {};
		if (entities.empty()) return false;
		for (Entity entity : entities) {
			if (entity.HasComponent<ScriptComponent>())
				entity.GetComponent<ScriptComponent>().MigrateManagedIdentities(ScriptEngine::ResolveManagedTypeName);
		}

		// Selection may not uniformly carry ScriptComponent (mid-edit add/remove, stale undo); bail rather than trip EnTT's assertion.
		const Entity& primary = entities[0];
		if (!primary.HasComponent<ScriptComponent>()) {
			return false;
		}
		const auto& scriptComp = primary.GetComponent<ScriptComponent>();
		bool shapeUniform = true;
		for (std::size_t i = 1; i < entities.size(); ++i) {
			if (!entities[i].HasComponent<ScriptComponent>()) {
				shapeUniform = false;
				continue;
			}
			const auto& other = entities[i].GetComponent<ScriptComponent>();
			if (!ScriptComponentShapeMatches(scriptComp, other)) {
				shapeUniform = false;
				break;
			}
		}
		pass.Entities = entities;
		pass.MultiEdit = shapeUniform;
		pass.Propagation = shapeUniform ? entities : std::span<const Entity>(&primary, 1);
		return true;
	}

	void DrawManagedComponentSection(ScriptSectionPass& pass, std::size_t i)
	{
		if (pass.Entities.empty() || !pass.Entities[0].HasComponent<ScriptComponent>()) return;
		auto& scriptComp = const_cast<Entity&>(pass.Entities[0]).GetComponent<ScriptComponent>();
		if (i >= scriptComp.ManagedComponents.size()) return;

		const std::string& className = scriptComp.ManagedComponents[i];
		const std::string displayName = EditorScriptDiscovery::ClassDisplayName(className);
		std::string label = className.empty() ? "C# Component" : displayName + " (C# Component)";

		ImGui::PushID(("managed-component-" + std::to_string(i)).c_str());

		bool removeRequested = false;
		bool open = ImGuiUtils::BeginComponentSection(label.c_str(), removeRequested, {}, "script");
		if (removeRequested) pass.RemoveManagedIndex = i;

		if (open) {
			if (DrawManagedTypeStatus(className)) {
				DrawOpenScriptButton(className,
					[](const EditorScriptDiscovery::ScriptEntry& e) {
						return e.Type == ScriptType::Managed;
					},
					displayName);

				RenderFieldsForManagedComponent(scriptComp, className, i, pass.Propagation, pass.MultiEdit);
			}
			ImGuiUtils::EndComponentSection();
		}
		ImGui::PopID();
	}

	void DrawScriptSection(ScriptSectionPass& pass, std::size_t i)
	{
		if (pass.Entities.empty() || !pass.Entities[0].HasComponent<ScriptComponent>()) return;
		auto& scriptComp = const_cast<Entity&>(pass.Entities[0]).GetComponent<ScriptComponent>();
		if (i >= scriptComp.Scripts.size()) return;

		auto& instance = scriptComp.Scripts[i];
		std::string label;
		if (instance.GetClassName().empty()) {
			label = "Script";
		}
		else if (instance.GetType() == ScriptType::Bolt) {
			const std::string path = BoltScriptHost::ResolveAsset(instance.GetClassName());
			label = (path.empty() ? "Missing asset " + instance.GetClassName() : Path::ToUtf8(Path::FromUtf8(path).stem())) + " (Bolt Script)";
		}
		else if (instance.GetType() == ScriptType::Native) {
			label = instance.GetClassName() + " (C++ Script)";
		}
		else {
			const ComponentInfo* dynamicInfo = SceneManager::GetComponentRegistry()
				.FindBySerializedName(instance.GetClassName());
			const bool isNativeComponent = dynamicInfo && dynamicInfo->isDynamic;
			label = EditorScriptDiscovery::ClassDisplayName(instance.GetClassName())
				+ (isNativeComponent ? " (C# Native Component)" : " (C# Script)");
		}

		ImGui::PushID(static_cast<int>(i));

		bool removeRequested = false;
		bool open = ImGuiUtils::BeginComponentSection(label.c_str(), removeRequested, {},
			EditorScriptDiscovery::ScriptIconName(instance.GetType()));
		if (removeRequested) pass.RemoveScriptIndex = i;

		if (open) {
			const ScriptType instanceType = instance.GetType();
			const bool ready = !CanBeManagedScript(instanceType) || DrawManagedTypeStatus(instance.GetClassName());
			if (ready) {
				DrawOpenScriptButton(instance.GetClassName(),
					[instanceType](const EditorScriptDiscovery::ScriptEntry& e) {
						return e.Type == instanceType;
					},
					label);

				if (instance.GetType() == ScriptType::Native) {
					if (const std::string* fault = ScriptSystem::GetNativeScriptFault(instance)) {
						const std::string text = "Stopped: " + *fault + ". It runs again after the next C++ build, or now with Retry.";
						EditorUI::StatusText(EditorUI::Tone::Error, text.c_str());
						if (ImGui::SmallButton("Retry")) ScriptSystem::RetryNativeScript(pass.Entities[0], i);
					}
					const auto& name = instance.GetClassName();
					auto fields = BuildNativeScriptFieldProperties(name, i);
					if (fields.empty() && !ScriptSystem::GetNativeHost().HasClass(name))
						ImGui::TextDisabled("Compile C++ scripts to show their fields.");
					RenderRecordsGrouped(fields, MakeFieldKey(i, name, ""), [&](const PropertyDescriptor& field) {
						PropertyDrawer::Draw(pass.Propagation, field, MakeFieldKey(i, name, field.Name));
					});
				}
				else if (instanceType == ScriptType::Bolt) {
					for (auto& field : BoltFieldDescriptors(pass.Propagation, instance.GetClassName(), i))
						PropertyDrawer::Draw(pass.Propagation, field, MakeFieldKey(i, instance.GetClassName(), field.Name));
				}
				else if (CanBeManagedScript(instanceType) && ScriptEngine::IsInitialized()) {
					RenderScriptFieldsForInstance(scriptComp, instance, i, pass.Propagation, pass.MultiEdit);
				}
			}
			ImGuiUtils::EndComponentSection();
		}
		ImGui::PopID();
	}

	void EndScriptSections(ScriptSectionPass& pass)
	{
		if (pass.Entities.empty() || !pass.Entities[0].HasComponent<ScriptComponent>()) return;
		const Entity& primary = pass.Entities[0];
		auto& scriptComp = const_cast<Entity&>(primary).GetComponent<ScriptComponent>();
		const std::span<const Entity> entities = pass.Entities;
		Scene* scene = const_cast<Entity&>(primary).GetScene();
		std::vector<EntityHandle> undoHandles;
		std::unique_ptr<StructureEditRecorder> undo;
		if (scene && (pass.RemoveScriptIndex != SIZE_MAX || pass.RemoveManagedIndex != SIZE_MAX)) {
			for (const Entity& entity : pass.Propagation) undoHandles.push_back(entity.GetHandle());
			undo = std::make_unique<StructureEditRecorder>(*scene, undoHandles, "Remove Script");
		}

		if (pass.RemoveScriptIndex != SIZE_MAX) {
			if (pass.MultiEdit) {
				for (const Entity& e : entities) {
					ScriptSystem::RemoveScript(const_cast<Entity&>(e), pass.RemoveScriptIndex);
				}
			}
			else {
				ScriptSystem::RemoveScript(const_cast<Entity&>(primary), pass.RemoveScriptIndex);
			}
		}
		if (pass.RemoveManagedIndex != SIZE_MAX && pass.RemoveManagedIndex < scriptComp.ManagedComponents.size()) {
			const std::string className = scriptComp.ManagedComponents[pass.RemoveManagedIndex];
			if (pass.MultiEdit) {
				for (const Entity& e : entities) {
					auto& sc = const_cast<Entity&>(e).GetComponent<ScriptComponent>();
					if (sc.RemoveManagedComponent(className)) {
						if (Scene* entityScene = const_cast<Entity&>(e).GetScene()) entityScene->MarkDirty();
					}
				}
			}
			else {
				if (scriptComp.RemoveManagedComponent(className)) {
					if (Scene* entityScene = const_cast<Entity&>(primary).GetScene()) entityScene->MarkDirty();
				}
			}
		}

		if (undo) InspectorUndoRecorder::Record(undo->Finish(*scene, undoHandles));
		RenderScriptPicker();
		// NOTE: ReferencePicker::RenderPopup() intentionally NOT called here â€” the outer loop already renders it once; calling it again duplicates IDs and triggers ImGui's conflicting-ID assertion.
	}

	void DrawScriptComponentInspector(std::span<const Entity> entities)
	{
		ScriptSectionPass pass;
		if (!BeginScriptSections(entities, pass)) return;
		if (!pass.MultiEdit) {
			ImGui::TextDisabled("Multi-edit limited - script set differs across selection");
		}
		const auto& scriptComp = entities[0].GetComponent<ScriptComponent>();
		for (std::size_t i = 0; i < scriptComp.ManagedComponents.size(); ++i) DrawManagedComponentSection(pass, i);
		for (std::size_t i = 0; i < scriptComp.Scripts.size(); ++i) DrawScriptSection(pass, i);
		EndScriptSections(pass);
	}

	void DrawSceneSystemFields(Scene& scene, const std::string& className)
	{
		// Render unconditionally so it's visible even when the system has no fields or the engine isn't initialised.
		DrawOpenScriptButton(className,
			[](const EditorScriptDiscovery::ScriptEntry& e) {
				return e.IsSceneSystem;
			},
			EditorScriptDiscovery::ClassDisplayName(className));

		const bool bolt = !BoltScriptHost::ResolveAsset(className).empty();
		const bool native = className.starts_with("cpp:scene:");
		if (!bolt && !native && !ScriptEngine::IsInitialized()) {
			ImGui::TextDisabled("Script engine not initialized");
			return;
		}

		auto& callbacks = ScriptEngine::GetCallbacks();
		const uint32_t handle = scene.GetSceneSystemHandle(className);
		const bool hasLiveInstance = (handle != 0);

		// Live instance: read actual managed state. Edit mode: class defaults patched with authored values below.
		std::string boltFields;
		const char* json = nullptr;
		if (hasLiveInstance) {
			json = ScriptEngine::GetSceneSystemFields(handle);
		}
		else if (native || bolt) {
			boltFields = native ? ScriptSystem::GetNativeHost().FieldJson(className) : BoltScriptHost::SystemFieldDefinitions(className);
			json = boltFields.c_str();
		}
		else if (callbacks.GetClassFieldDefs) {
			json = callbacks.GetClassFieldDefs(className.c_str());
		}
		if (!json || !*json || (json[0] == '[' && json[1] == ']')) return;

		auto records = ParseEditorFields(json);
		if (records.empty()) return;

		// In edit mode: overlay scene's authored values over class defaults so the inspector reflects what will be flushed at Awake.
		if (!hasLiveInstance) {
			if (const auto* overrides = scene.GetSceneSystemFieldValues(className)) {
				for (auto& rec : records) {
					auto it = overrides->find(rec.Name);
					if (it != overrides->end()) rec.Value = it->second;
				}
			}
		}

		// Placeholder entity carries the Scene* so MarkSceneDirty fires; MakeScenePlaceholder avoids Scene::GetEntity which asserts on null handles.
		const Entity placeholder = Entity::MakeScenePlaceholder(scene);
		const std::span<const Entity> entitySpan(&placeholder, 1);

		const std::string idPrefix = "gamesystem:" + className;
		RenderRecordsGrouped(records, idPrefix, [&](const EditorFieldRecord& rec) {
			const std::string fieldKey = idPrefix + "." + rec.Name;
			PropertyDescriptor descriptor = BuildSceneSystemFieldDescriptor(rec, className);
			PropertyDrawer::Draw(entitySpan, descriptor, fieldKey);
		});
	}

	void DrawDataAssetFields(uint64_t assetGuid)
	{
		if (assetGuid == 0) {
			ImGui::TextDisabled("Invalid data asset");
			return;
		}

		// GetFields ensures the managed instance is loaded, then returns its serialized fields.
		const char* json = DataAssetManager::GetFields(assetGuid);
		const std::string typeName = DataAssetManager::GetTypeName(assetGuid);

		if (!typeName.empty()) {
			ImGui::TextDisabled("Type:");
			ImGui::SameLine();
			ImGui::TextUnformatted(typeName.c_str());
			ImGui::Separator();
		}

		if (!json || !*json || (json[0] == '[' && json[1] == ']')) {
			if (typeName.empty()) {
				EditorUI::EmptyState("Data asset type not found", "Is the script assembly built?");
			}
			else {
				EditorUI::EmptyState("No editable fields");
			}
			return;
		}

		auto records = ParseEditorFields(json);
		if (records.empty()) {
			EditorUI::EmptyState("No editable fields");
			return;
		}

		// No entity backs a data asset; the descriptors ignore the entity argument.
		const Entity placeholder = Entity::Null;
		const std::span<const Entity> entitySpan(&placeholder, 1);

		const std::string idPrefix = "dataasset:" + std::to_string(assetGuid);
		RenderRecordsGrouped(records, idPrefix, [&](const EditorFieldRecord& rec) {
			const std::string fieldKey = idPrefix + "." + rec.Name;
			PropertyDescriptor descriptor = BuildDataAssetFieldDescriptor(rec, assetGuid);
			PropertyDrawer::Draw(entitySpan, descriptor, fieldKey);
		});
	}

	namespace ScriptComponentInspector {
		// Reset all picker state on detach so project-switch / hot-reload starts clean.
		void Shutdown() {
			s_PickerState = ScriptPickerState{};
		}
	}

} // namespace Funke
