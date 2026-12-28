#pragma once

// Script metadata and field access shared by the immediate-mode inspector and the UI editor.
#include "Core/Application.hpp"
#include "Core/Log.hpp"
#include "Inspector/PropertyDescriptor.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/DynamicComponentStorage.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/BoltScriptHost.hpp"
#include "Scripting/DataAssetManager.hpp"
#include "Scripting/ScriptComponent.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/ScriptFieldLists.hpp"
#include "Scripting/StructFieldBytes.hpp"
#include "Serialization/Json.hpp"

#include <functional>
#include <optional>
#include <span>
#include <unordered_map>

namespace Funke {
	namespace {
		// One inline sub-field of an object list element (itemType == "object").
		struct EditorItemFieldRecord {
			std::string Name;
			std::string DisplayName;
			std::string TypeTag;             // leaf wire tag ("int", "entity", "component:Foo", ...)
			std::shared_ptr<EnumDescriptor> Enum;
		};

		// JSON field record produced by C# Funke-ScriptCore (one per
		// [ShowInEditor] field). The C++ side parses this into a
		// PropertyDescriptor and drives the unified PropertyDrawer.
		struct EditorFieldRecord {
			std::string Name;
			std::string DisplayName;
			std::string TypeTag;             // "float", "enum", "component:Foo", ...
			std::string ItemTypeTag;         // for TypeTag == "list": the element's wire tag ("int", "object", ...)
			std::vector<EditorItemFieldRecord> ItemFields;  // for ItemTypeTag == "object": the element schema
			std::string ComponentTypeName;   // populated when TypeTag starts with "component:"
			std::string Value;                // current value as a string (PropertyValue::FromString accepts this)
			std::string Tooltip;
			std::string HeaderContent;
			int HeaderSize = 0;
			bool ReadOnly = false;
			bool HasClamp = false;
			float ClampMin = 0.0f;
			float ClampMax = 0.0f;
			bool HasSpace = false;
			float SpaceHeight = 0.0f;
			// EnabledIf metadata from [EnabledIf("Field", expectedValue)].
			// EnabledIfAny == true means "enable when the named field is
			// truthy" (no expected value supplied to the attribute).
			bool HasEnabledIf = false;
			bool EnabledIfAny = false;
			std::string EnabledIfField;
			std::string EnabledIfValue;
			std::shared_ptr<EnumDescriptor> Enum;
			// Byte slot inside a C# IComponent struct's storage; -1 for script fields.
			int Offset = -1;
			int Size = 0;
		};

		// Script asset types drawn as a filtered AssetRef picker; Unknown = not one of them.
		AssetKind ScriptAssetKindForTag(std::string_view tag) {
			if (tag.rfind("dataasset:", 0) == 0) return AssetKind::DataAsset;
			if (tag == "material") return AssetKind::Material;
			if (tag == "animationclip") return AssetKind::AnimationClip;
			if (tag == "animatorcontroller") return AssetKind::AnimatorController;
			if (tag == "mesh") return AssetKind::Mesh;
			if (tag == "shader") return AssetKind::Shader;
			return AssetKind::Unknown;
		}

		PropertyType ResolveScriptFieldType(const EditorFieldRecord& rec) {
			if (rec.TypeTag.rfind("component:", 0) == 0) return PropertyType::ComponentRef;
			if (ScriptAssetKindForTag(rec.TypeTag) != AssetKind::Unknown) return PropertyType::AssetRef;
			if (rec.TypeTag == "entity") return PropertyType::EntityRef;
			return PropertyTypeFromString(rec.TypeTag);
		}

		std::vector<EditorFieldRecord> ParseEditorFields(const char* json) {
			std::vector<EditorFieldRecord> fields;
			if (!json || !*json) return fields;

			Json::Value root;
			std::string parseError;
			if (!Json::TryParse(json, root, &parseError) || !root.IsArray()) {
				FNK_CORE_WARN_TAG("ScriptInspector", "Failed to parse editor field metadata: {}", parseError);
				return fields;
			}

			for (const Json::Value& item : root.GetArray()) {
				if (!item.IsObject()) continue;
				EditorFieldRecord rec;

				if (const Json::Value* v = item.FindMember("name"))           rec.Name = v->AsStringOr();
				if (const Json::Value* v = item.FindMember("displayName"))    rec.DisplayName = v->AsStringOr();
				if (const Json::Value* v = item.FindMember("type"))           rec.TypeTag = v->AsStringOr();
				if (const Json::Value* v = item.FindMember("itemType"))       rec.ItemTypeTag = v->AsStringOr();
				if (const Json::Value* v = item.FindMember("value"))          rec.Value = v->AsStringOr();
				if (const Json::Value* v = item.FindMember("readOnly"))       rec.ReadOnly = v->AsBoolOr(false);
				if (const Json::Value* v = item.FindMember("hasClamp"))       rec.HasClamp = v->AsBoolOr(false);
				if (const Json::Value* v = item.FindMember("clampMin"))       rec.ClampMin = static_cast<float>(v->AsDoubleOr(0.0));
				if (const Json::Value* v = item.FindMember("clampMax"))       rec.ClampMax = static_cast<float>(v->AsDoubleOr(0.0));
				if (const Json::Value* v = item.FindMember("tooltip"))        rec.Tooltip = v->AsStringOr();
				if (const Json::Value* v = item.FindMember("headerContent"))  rec.HeaderContent = v->AsStringOr();
				if (const Json::Value* v = item.FindMember("headerSize"))     rec.HeaderSize = static_cast<int>(v->AsDoubleOr(0.0));
				if (const Json::Value* v = item.FindMember("hasSpace"))       rec.HasSpace = v->AsBoolOr(false);
				if (const Json::Value* v = item.FindMember("spaceHeight"))    rec.SpaceHeight = static_cast<float>(v->AsDoubleOr(0.0));
				if (const Json::Value* v = item.FindMember("hasEnabledIf"))   rec.HasEnabledIf = v->AsBoolOr(false);
				if (const Json::Value* v = item.FindMember("enabledIfAny"))   rec.EnabledIfAny = v->AsBoolOr(false);
				if (const Json::Value* v = item.FindMember("enabledIfField")) rec.EnabledIfField = v->AsStringOr();
				if (const Json::Value* v = item.FindMember("enabledIfValue")) rec.EnabledIfValue = v->AsStringOr();
				if (const Json::Value* v = item.FindMember("offset"))         rec.Offset = static_cast<int>(v->AsDoubleOr(-1.0));
				if (const Json::Value* v = item.FindMember("size"))           rec.Size = static_cast<int>(v->AsDoubleOr(0.0));

				if (rec.TypeTag.rfind("component:", 0) == 0) {
					rec.ComponentTypeName = rec.TypeTag.substr(10);
				}

				const bool isEnumField = (rec.TypeTag == "enum" || rec.TypeTag == "flagenum");
				const bool isEnumItem  = (rec.ItemTypeTag == "enum" || rec.ItemTypeTag == "flagenum");
				if (isEnumField || isEnumItem) {
					rec.Enum = std::make_shared<EnumDescriptor>();
					rec.Enum->IsFlags = (rec.TypeTag == "flagenum" || rec.ItemTypeTag == "flagenum");
					if (const Json::Value* flagsValue = item.FindMember("enumIsFlags")) {
						rec.Enum->IsFlags = flagsValue->AsBoolOr(rec.Enum->IsFlags);
					}
					if (const Json::Value* opts = item.FindMember("enumOptions"); opts && opts->IsArray()) {
						for (const Json::Value& opt : opts->GetArray()) {
							if (!opt.IsObject()) continue;
							EnumOption option;
							if (const Json::Value* name = opt.FindMember("name"))   option.Name = name->AsStringOr();
							if (const Json::Value* value = opt.FindMember("value")) option.Value = static_cast<int64_t>(value->AsDoubleOr(0.0));
							rec.Enum->Options.push_back(std::move(option));
						}
					}
				}

				// Inline object-list element schema (one entry per leaf sub-field).
				if (const Json::Value* itemFields = item.FindMember("itemFields"); itemFields && itemFields->IsArray()) {
					for (const Json::Value& f : itemFields->GetArray()) {
						if (!f.IsObject()) continue;
						EditorItemFieldRecord fr;
						if (const Json::Value* v = f.FindMember("name"))        fr.Name = v->AsStringOr();
						if (const Json::Value* v = f.FindMember("displayName")) fr.DisplayName = v->AsStringOr();
						if (const Json::Value* v = f.FindMember("type"))        fr.TypeTag = v->AsStringOr();
						if (fr.TypeTag == "enum" || fr.TypeTag == "flagenum") {
							fr.Enum = std::make_shared<EnumDescriptor>();
							fr.Enum->IsFlags = (fr.TypeTag == "flagenum");
							if (const Json::Value* fv = f.FindMember("enumIsFlags")) fr.Enum->IsFlags = fv->AsBoolOr(fr.Enum->IsFlags);
							if (const Json::Value* opts = f.FindMember("enumOptions"); opts && opts->IsArray()) {
								for (const Json::Value& opt : opts->GetArray()) {
									if (!opt.IsObject()) continue;
									EnumOption option;
									if (const Json::Value* n = opt.FindMember("name"))   option.Name = n->AsStringOr();
									if (const Json::Value* vv = opt.FindMember("value")) option.Value = static_cast<int64_t>(vv->AsDoubleOr(0.0));
									fr.Enum->Options.push_back(std::move(option));
								}
							}
						}
						if (fr.DisplayName.empty()) fr.DisplayName = fr.Name;
						rec.ItemFields.push_back(std::move(fr));
					}
				}

				if (rec.DisplayName.empty()) rec.DisplayName = rec.Name;
				fields.push_back(std::move(rec));
			}
			return fields;
		}

		// One-shot: apply the new value of a script field to one entity. Used
		// inside the descriptor's Set lambda; runs once per entity in the
		// PropertyDrawer's selection span.
		void ApplyScriptFieldEdit(const Entity& entity, std::size_t scriptIndex,
			const std::string& className, const std::string& fieldName,
			const std::string& newValueStr, bool isPlaying, const std::string& typeTag = {})
		{
			(void)isPlaying; // edits now persist to PendingFieldValues in both modes; see below
			if (!entity.HasComponent<ScriptComponent>()) return;
			auto& sc = const_cast<Entity&>(entity).GetComponent<ScriptComponent>();
			if (scriptIndex >= sc.Scripts.size()) return;
			const auto& inst = sc.Scripts[scriptIndex];
			if (inst.GetClassName() != className) return;

			auto& callbacks = ScriptEngine::GetCallbacks();
			if (inst.HasManagedInstance() && callbacks.SetScriptField) {
				callbacks.SetScriptField(static_cast<int32_t>(inst.GetGCHandle()),
					fieldName.c_str(), newValueStr.c_str());
			}
			// Record on PendingFieldValues in both edit AND play mode. In edit mode this
			// is the authoritative store; in play mode the live instance already took the
			// value via SetScriptField above, but persisting it here lets the editor's
			// play-exit restore carry an inspector edit made during play back into edit
			// mode (ImGuiEditorLayer::CaptureScriptFieldOverrides / ReapplyScriptFieldOverrides).
			// Runtime gameplay mutations never run through here, so they still revert.
			sc.PendingFieldValues[className + "." + fieldName] = newValueStr;
			if (inst.GetType() == ScriptType::Bolt) {
				if (typeTag == "entity" || typeTag.starts_with("component:")) {
					auto meta = Json::Value::MakeObject();
					meta.AddMember("type", typeTag);
					sc.PendingFieldMetadata[className + "." + fieldName] = Json::Stringify(meta);
				}
				BoltScriptHost::ApplyField(entity, className, fieldName);
			}
		}

		// The raw bytes of a C# IComponent struct on an entity, or null when `className` isn't one / the entity lacks it.
		uint8_t* FindNativeComponentBytes(const Entity& entity, const std::string& className, std::size_t& outSize) {
			outSize = 0;
			const ComponentInfo* info = SceneManager::GetComponentRegistry().FindBySerializedName(className);
			Scene* scene = const_cast<Entity&>(entity).GetScene();
			if (!info || !info->isDynamic || !info->dynamicStorage || !scene) return nullptr;
			void* bytes = info->dynamicStorage->Get(scene->GetRegistry(), entity.GetHandle());
			if (!bytes) return nullptr;
			outSize = info->dynamicStorage->ElementSize();
			return static_cast<uint8_t*>(bytes);
		}

		// History survives reloads; resolve the current layout before writing a retained field edit.
		std::optional<bool> ApplyNativeComponentFieldEdit(const Entity& entity, const std::string& className,
			const std::string& fieldName, const std::string& typeTag, const std::string& newValueStr)
		{
			std::size_t byteCount = 0;
			uint8_t* bytes = FindNativeComponentBytes(entity, className, byteCount);
			if (!bytes) return std::nullopt;
			const auto& callbacks = ScriptEngine::GetCallbacks();
			const char* fields = callbacks.GetClassFieldDefs ? callbacks.GetClassFieldDefs(className.c_str()) : nullptr;
			if (!fields || !WriteStructFieldByName(bytes, byteCount, fields, fieldName, typeTag, newValueStr)) {
				FNK_CORE_WARN_TAG("ScriptInspector", "Skipped field edit '{}.{}': its current layout or value is incompatible", className, fieldName);
				return false;
			}
			if (Scene* scene = const_cast<Entity&>(entity).GetScene()) scene->MarkDirty();
			return true;
		}

		void ApplyManagedComponentFieldEdit(const Entity& entity,
			const std::string& className, const std::string& fieldName,
			const std::string& newValueStr)
		{
			if (!entity.HasComponent<ScriptComponent>()) return;
			auto& sc = const_cast<Entity&>(entity).GetComponent<ScriptComponent>();
			sc.PendingFieldValues[className + "." + fieldName] = newValueStr;
		}

		// Per-entity, per-field value cache shared by every descriptor's Get lambda so multi-select sees real per-entity values.
		using ScriptFieldValueMap = std::unordered_map<uint32_t, std::unordered_map<std::string, std::string>>;

		std::shared_ptr<ScriptFieldValueMap> ReadScriptValues(std::span<const Entity> entities,
			const ScriptInstance& instance, size_t scriptIndex, const std::vector<EditorFieldRecord>& records)
		{
			const auto& callbacks = ScriptEngine::GetCallbacks();
			const auto& className = instance.GetClassName();
			const bool hasLiveInstance = instance.HasManagedInstance();
			// Per-entity snapshot â€” GetScriptFields returns a static buffer, so parse each entity fully before moving on.
			auto perEntityValues = std::make_shared<ScriptFieldValueMap>();
			for (const Entity& e : entities) {
				if (!e.HasComponent<ScriptComponent>()) continue;
				const auto& eSc = e.GetComponent<ScriptComponent>();
				if (scriptIndex >= eSc.Scripts.size()) continue;
				const auto& eInst = eSc.Scripts[scriptIndex];
				if (eInst.GetClassName() != className) continue;

				auto& bucket = (*perEntityValues)[static_cast<uint32_t>(e.GetHandle())];
				std::size_t structSize = 0;
				if (const uint8_t* structBytes = FindNativeComponentBytes(e, className, structSize)) {
					// C# IComponent struct: the component bytes are the truth, in edit and play mode alike.
					for (const auto& r : records) {
						std::optional<std::string> value;
						if (r.Offset >= 0) {
							value = ReadStructField(structBytes, structSize,
								StructFieldSlot{ r.TypeTag, static_cast<uint32_t>(r.Offset), static_cast<uint32_t>(r.Size) });
						}
						bucket[r.Name] = value ? std::move(*value) : r.Value;
					}
				}
				else if (eInst.HasManagedInstance() && callbacks.GetScriptFields) {
					if (hasLiveInstance && eInst.GetGCHandle() == instance.GetGCHandle()) {
						for (const auto& r : records) bucket[r.Name] = r.Value;
						continue;
					}
					const char* eJson = callbacks.GetScriptFields(static_cast<int32_t>(eInst.GetGCHandle()));
					if (eJson && *eJson && !(eJson[0] == '[' && eJson[1] == ']')) {
						auto eRecords = ParseEditorFields(eJson);
						for (auto& r : eRecords) {
							bucket[r.Name] = std::move(r.Value);
						}
					}
				}
				else {
					for (const auto& r : records) {
						const std::string key = className + "." + r.Name;
						auto it = eSc.PendingFieldValues.find(key);
						bucket[r.Name] = (it != eSc.PendingFieldValues.end()) ? it->second : r.Value;
					}
				}
			}
			return perEntityValues;
		}

		// Returns the per-entity value for fieldName, falling back to defaultValue when the entity's slot doesn't match.
		PropertyValue LookupPerEntityValue(const std::shared_ptr<ScriptFieldValueMap>& perEntity,
			const Entity& entity, const std::string& fieldName,
			const std::string& defaultValue, PropertyType type)
		{
			if (perEntity) {
				auto eIt = perEntity->find(static_cast<uint32_t>(entity.GetHandle()));
				if (eIt != perEntity->end()) {
					auto fIt = eIt->second.find(fieldName);
					if (fIt != eIt->second.end()) {
						return PropertyValue::FromString(type, fIt->second);
					}
				}
			}
			return PropertyValue::FromString(type, defaultValue);
		}

		// "Truthy" check used by EnabledIf when the attribute didn't carry
		// an expected value. Mirrors the C# definition: bool/integer != 0,
		// non-empty string, non-empty list. Floats use exact != 0.
		bool IsValueTruthy(const std::string& valueStr, PropertyType type) {
			if (valueStr.empty()) return false;
			switch (type) {
			case PropertyType::Bool:
				return valueStr == "true" || valueStr == "True" || valueStr == "1";
			case PropertyType::Int8:  case PropertyType::Int16:
			case PropertyType::Int32: case PropertyType::Int64:
			case PropertyType::Enum:  case PropertyType::FlagEnum: {
				const PropertyValue parsed = PropertyValue::FromString(type, valueStr);
				return parsed.IntValue != 0;
			}
			case PropertyType::UInt8:  case PropertyType::UInt16:
			case PropertyType::UInt32: case PropertyType::UInt64: {
				const PropertyValue parsed = PropertyValue::FromString(type, valueStr);
				return parsed.UIntValue != 0;
			}
			case PropertyType::Float: case PropertyType::Double: {
				const PropertyValue parsed = PropertyValue::FromString(type, valueStr);
				return parsed.FloatValue != 0.0;
			}
			default:
				return !valueStr.empty();
			}
		}

		// Returns None (= always enabled) when the field isn't found, so a typo in [EnabledIf] doesn't permanently lock the row.
		PropertyType FindFieldType(const std::vector<EditorFieldRecord>& records, const std::string& name) {
			for (const auto& r : records) {
				if (r.Name == name) {
					if (r.TypeTag.rfind("component:", 0) == 0) return PropertyType::ComponentRef;
					if (ScriptAssetKindForTag(r.TypeTag) != AssetKind::Unknown) return PropertyType::AssetRef;
					if (r.TypeTag == "entity") return PropertyType::EntityRef;
					return PropertyTypeFromString(r.TypeTag);
				}
			}
			return PropertyType::None;
		}

		// Build EnabledIfFn: reads gate-field values from the per-entity snapshot so multi-edit sees true mixed state.
		std::function<bool(const Entity&)> BuildScriptEnabledIfPredicate(
			const EditorFieldRecord& rec, const std::vector<EditorFieldRecord>& siblingRecords,
			std::shared_ptr<ScriptFieldValueMap> perEntityValues)
		{
			if (!rec.HasEnabledIf || rec.EnabledIfField.empty()) return {};
			const PropertyType gateType = FindFieldType(siblingRecords, rec.EnabledIfField);
			if (gateType == PropertyType::None) return {};

			std::string targetField = rec.EnabledIfField;
			std::string expectedValue = rec.EnabledIfValue;
			bool any = rec.EnabledIfAny;
			return [perEntityValues, targetField = std::move(targetField),
					expectedValue = std::move(expectedValue), any, gateType]
				(const Entity& e) -> bool {
				if (!perEntityValues) return true;
				auto eIt = perEntityValues->find(static_cast<uint32_t>(e.GetHandle()));
				if (eIt == perEntityValues->end()) return true;
				auto fIt = eIt->second.find(targetField);
				if (fIt == eIt->second.end()) return true;
				if (any) return IsValueTruthy(fIt->second, gateType);
				const PropertyValue current  = PropertyValue::FromString(gateType, fIt->second);
				const PropertyValue expected = PropertyValue::FromString(gateType, expectedValue);
				return current == expected;
			};
		}

		// â”€â”€ List field codec â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€â”€
		// Script list fields ride the single-string wire as their items, each
		// prefixed by a '\n' marker with embedded backslash/newline escaped. The
		// leading marker makes an empty list ("") distinct from a one-element list
		// whose element is empty ("\n") â€” without it, "+ Add" then leaving a None
		// reference (or "") would collapse back to zero elements on the next
		// round-trip. Must match the C# producer (EncodeListString) byte-for-byte.
		// The item type lives in PropertyMetadata::ListItemType, so the codec needs
		// it explicitly (PropertyValue::FromString can't infer it).
		PropertyType ResolveListItemType(const std::string& itemTag,
			std::string& outComponentName, AssetKind& outAssetKind)
		{
			outComponentName.clear();
			outAssetKind = AssetKind::Unknown;
			if (itemTag.rfind("component:", 0) == 0) { outComponentName = itemTag.substr(10); return PropertyType::ComponentRef; }
			if (const AssetKind kind = ScriptAssetKindForTag(itemTag); kind != AssetKind::Unknown) { outAssetKind = kind; return PropertyType::AssetRef; }
			if (itemTag == "entity") return PropertyType::EntityRef;
			return PropertyTypeFromString(itemTag);
		}

		using namespace ScriptFieldLists;

		PropertyValue LookupPerEntityListValue(const std::shared_ptr<ScriptFieldValueMap>& perEntity,
			const Entity& entity, const std::string& fieldName,
			const std::string& defaultValue, PropertyType itemType, const ListItemSchema& schema)
		{
			std::string raw = defaultValue;
			if (perEntity) {
				auto eIt = perEntity->find(static_cast<uint32_t>(entity.GetHandle()));
				if (eIt != perEntity->end()) {
					auto fIt = eIt->second.find(fieldName);
					if (fIt != eIt->second.end()) raw = fIt->second;
				}
			}
			return MakeListPropertyValue(raw, itemType, schema);
		}

		// When d is a list, resolve item metadata and return the (scalar) item type.
		// For inline object lists (ItemTypeTag == "object") it builds the sub-field
		// schema into Metadata.ListItemFields and returns None.
		PropertyType ConfigureListItemMetadata(PropertyDescriptor& d, const EditorFieldRecord& rec) {
			if (d.Type != PropertyType::List && d.Type != PropertyType::NestedList && d.Type != PropertyType::Dictionary)
				return PropertyType::None;
			if (rec.ItemTypeTag == "object") {
				d.Metadata.ListItemFields.clear();
				d.Metadata.ListItemFields.reserve(rec.ItemFields.size());
				for (const EditorItemFieldRecord& f : rec.ItemFields) {
					PropertyMetadata::ListItemField lf;
					lf.Name = f.Name;
					lf.DisplayName = f.DisplayName.empty() ? f.Name : f.DisplayName;
					std::string comp;
					AssetKind kind = AssetKind::Unknown;
					lf.Type = ResolveListItemType(f.TypeTag, comp, kind);
					lf.ComponentTypeName = comp;
					lf.AssetKindFilter = kind;
					lf.Enum = f.Enum;
					d.Metadata.ListItemFields.push_back(std::move(lf));
				}
				d.Metadata.ListItemType = PropertyType::None;
				return PropertyType::None;
			}
			std::string itemComp;
			AssetKind itemKind = AssetKind::Unknown;
			const PropertyType itemType = ResolveListItemType(rec.ItemTypeTag, itemComp, itemKind);
			d.Metadata.ListItemType = itemType;
			if (itemType == PropertyType::ComponentRef) d.Metadata.ComponentTypeName = itemComp;
			if (itemType == PropertyType::AssetRef)     d.Metadata.AssetKindFilter = itemKind;
			return itemType;
		}

		// Build a PropertyDescriptor for a [ShowInEditor] field; Get reads the per-entity snapshot, Set propagates through SetScriptField + PendingFieldValues.
		PropertyDescriptor BuildScriptFieldDescriptor(EditorFieldRecord rec,
			const std::string& className, std::size_t scriptIndex,
			bool multiEditEnabled, bool isPlaying,
			std::shared_ptr<ScriptFieldValueMap> perEntityValues,
			const std::vector<EditorFieldRecord>& siblingRecords)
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
			if (auto pred = BuildScriptEnabledIfPredicate(rec, siblingRecords, perEntityValues)) {
				d.Metadata.EnabledIfFn = std::move(pred);
			}

			if (const PropertyType itemType = ConfigureListItemMetadata(d, rec); d.Type == PropertyType::List) {
				ListItemSchema schema = d.Metadata.ListItemFields;
				d.Get = [perEntityValues, fieldName = rec.Name, defaultValue = rec.Value, itemType, schema]
					(const Entity& e) -> PropertyValue {
						return LookupPerEntityListValue(perEntityValues, e, fieldName, defaultValue, itemType, schema);
					};
				d.Set = [className, fieldName = rec.Name, scriptIndex, isPlaying, schema, perEntityValues]
					(Entity& entity, const PropertyValue& v) {
						const std::string value = EncodeScriptList(v.ListValue, schema);
						ApplyScriptFieldEdit(entity, scriptIndex, className, fieldName, value, isPlaying);
						(*perEntityValues)[static_cast<uint32_t>(entity.GetHandle())][fieldName] = value;
					};
				return d;
			}

			d.Get = [perEntityValues, fieldName = rec.Name, defaultValue = rec.Value, type = d.Type]
				(const Entity& e) -> PropertyValue {
					return LookupPerEntityValue(perEntityValues, e, fieldName, defaultValue, type);
				};

			d.Set = [className, fieldName = rec.Name, scriptIndex, multiEditEnabled, isPlaying,
				typeTag = rec.TypeTag, perEntityValues]
				(Entity& entity, const PropertyValue& v) {
					const std::string newValueStr = v.ToString();
					const auto nativeResult = ApplyNativeComponentFieldEdit(entity, className, fieldName, typeTag, newValueStr);
					if (nativeResult && !*nativeResult) return;
					if (!nativeResult) {
						ApplyScriptFieldEdit(entity, scriptIndex, className, fieldName, newValueStr, isPlaying, typeTag);
					}
					(*perEntityValues)[static_cast<uint32_t>(entity.GetHandle())][fieldName] = newValueStr;
					(void)multiEditEnabled; // PropertyDrawer already iterates the span
				};
			return d;
		}

		PropertyDescriptor BuildManagedComponentFieldDescriptor(EditorFieldRecord rec,
			const std::string& className,
			std::shared_ptr<ScriptFieldValueMap> perEntityValues,
			const std::vector<EditorFieldRecord>& siblingRecords)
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
			if (auto pred = BuildScriptEnabledIfPredicate(rec, siblingRecords, perEntityValues)) {
				d.Metadata.EnabledIfFn = std::move(pred);
			}

			if (const PropertyType itemType = ConfigureListItemMetadata(d, rec); d.Type == PropertyType::List) {
				ListItemSchema schema = d.Metadata.ListItemFields;
				d.Get = [perEntityValues, fieldName = rec.Name, defaultValue = rec.Value, itemType, schema]
					(const Entity& e) -> PropertyValue {
						return LookupPerEntityListValue(perEntityValues, e, fieldName, defaultValue, itemType, schema);
					};
				d.Set = [className, fieldName = rec.Name, schema, perEntityValues](Entity& entity, const PropertyValue& v) {
					const std::string value = EncodeScriptList(v.ListValue, schema);
					ApplyManagedComponentFieldEdit(entity, className, fieldName, value);
					(*perEntityValues)[static_cast<uint32_t>(entity.GetHandle())][fieldName] = value;
				};
				return d;
			}

			d.Get = [perEntityValues, fieldName = rec.Name, defaultValue = rec.Value, type = d.Type]
				(const Entity& e) -> PropertyValue {
					return LookupPerEntityValue(perEntityValues, e, fieldName, defaultValue, type);
				};

			d.Set = [className, fieldName = rec.Name, perEntityValues](Entity& entity, const PropertyValue& v) {
				const std::string value = v.ToString();
				ApplyManagedComponentFieldEdit(entity, className, fieldName, value);
				(*perEntityValues)[static_cast<uint32_t>(entity.GetHandle())][fieldName] = value;
			};
			return d;
		}

		std::vector<PropertyDescriptor> BoltFieldDescriptors(std::span<const Entity> entities,
			const std::string& identity, size_t index)
		{
			std::vector<EditorFieldRecord> records;
			auto values = std::make_shared<ScriptFieldValueMap>();
			for (size_t i = 0; i < entities.size(); ++i) {
				const Entity& entity = entities[i];
				auto& bucket = (*values)[static_cast<uint32_t>(entity.GetHandle())];
				for (const auto& field : BoltScriptHost::GetFields(entity, identity)) {
					bucket[field.Name] = field.Value;
					if (i != 0) continue;
					EditorFieldRecord record;
					record.Name = field.Name;
					record.DisplayName = field.DisplayName;
					record.TypeTag = field.Type;
					if (field.Type.starts_with("component:")) record.ComponentTypeName = field.Type.substr(10);
					if (record.TypeTag.starts_with("Vector")) record.TypeTag[0] = 'v';
					else if (record.TypeTag == "Color") record.TypeTag = "color";
					record.Value = field.Value;
					record.ReadOnly = field.ReadOnly;
					record.Tooltip = field.Tooltip;
					record.HeaderContent = field.HeaderContent;
					record.HeaderSize = field.HeaderSize;
					record.SpaceHeight = field.SpaceHeight;
					record.ClampMin = field.ClampMin;
					record.ClampMax = field.ClampMax;
					record.HasSpace = field.HasSpace;
					record.HasClamp = field.HasClamp;
					record.HasEnabledIf = field.HasEnabledIf;
					record.EnabledIfAny = field.EnabledIfAny;
					record.EnabledIfField = field.EnabledIfField;
					record.EnabledIfValue = field.EnabledIfValue;
					records.push_back(std::move(record));
				}
			}
			std::vector<PropertyDescriptor> descriptors;
			for (const auto& record : records) descriptors.push_back(BuildScriptFieldDescriptor(record, identity,
				index, entities.size() > 1, Application::GetIsPlaying(), values, records));
			return descriptors;
		}

		std::vector<EditorFieldRecord> ReadSceneSystemFields(Scene& scene, const std::string& className)
		{
			const bool native = className.starts_with("cpp:scene:");
			const bool bolt = !BoltScriptHost::ResolveAsset(className).empty();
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
			if (!json || !*json) return {};

			auto records = ParseEditorFields(json);

			// In edit mode: overlay scene's authored values over class defaults so the inspector reflects what will be flushed at Awake.
			if (!hasLiveInstance) {
				if (const auto* overrides = scene.GetSceneSystemFieldValues(className)) {
					for (auto& rec : records) {
						auto it = overrides->find(rec.Name);
						if (it != overrides->end()) rec.Value = it->second;
					}
				}
			}
			return records;
		}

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

		// Standalone fields read the record and write to the live managed instance and its file.
		PropertyDescriptor BuildDataAssetFieldDescriptor(EditorFieldRecord rec, uint64_t guid, bool& writeFailed)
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

			auto value = std::make_shared<std::string>(rec.Value);
			auto save = [guid, name = rec.Name, value, &writeFailed](std::string next) {
				DataAssetManager::SetField(guid, name, next);
				writeFailed = !DataAssetManager::Save(guid);
				if (writeFailed) DataAssetManager::SetField(guid, name, *value);
				else *value = std::move(next);
			};
			if (const PropertyType itemType = ConfigureListItemMetadata(d, rec); d.Type == PropertyType::List) {
				ListItemSchema schema = d.Metadata.ListItemFields;
				d.Get = [value, itemType, schema](const Entity&) {
					return MakeListPropertyValue(*value, itemType, schema);
				};
				d.Set = [save, schema](Entity&, const PropertyValue& v) { save(EncodeScriptList(v.ListValue, schema)); };
			} else {
				d.Get = [value, type = d.Type](const Entity&) { return PropertyValue::FromString(type, *value); };
				d.Set = [save](Entity&, const PropertyValue& v) { save(v.ToString()); };
			}
			return d;
		}
	}
}
