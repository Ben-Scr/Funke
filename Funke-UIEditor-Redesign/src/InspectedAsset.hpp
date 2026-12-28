#pragma once

#include "Inspector/MaterialShaderFields.hpp"
#include "Panels.hpp"
#include "AssetTypeLabel.hpp"
#include "Animation/AnimationClip.hpp"
#include "Animation/AnimatorController.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Core/Platform.hpp"
#include "Gui/PrefabInspector.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/SceneSerializerStorage.hpp"
#include "Graphics/SpriteUVResolver.hpp"
#include "Graphics/TextureManager.hpp"
#include "Inspector/MaterialProperties.hpp"
#include "Scripting/DataAssetManager.hpp"
#include "Scripting/ScriptComponentInspector.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <cstdio>

namespace Funke::UIEditor {
	// The Inspector owns this model for as long as its grid holds descriptor pointers.
	class InspectedAsset {
	public:
		std::string File, Name, Type, Size, Detail;
		uint64_t Id = 0, Preview = 0;
		size_t Count = 0;
		bool Folder = false, Reload = false;
		AssetKind Kind = AssetKind::Unknown;
		std::vector<PropertyDescriptor> Fields;
		std::unique_ptr<Scene> Prefab;
		EntityHandle Root = entt::null;
		std::filesystem::file_time_type Stamp{}, MetaStamp{};
		std::shared_ptr<AssetFileHistory::Change> Change;
		bool Editing = false, WriteFailed = false;

		bool ChangedOnDisk() const {
			std::error_code ec;
			if (std::filesystem::last_write_time(Path::FromUtf8(File), ec) != Stamp) return true;
			return Kind == AssetKind::Texture &&
				std::filesystem::last_write_time(Path::FromUtf8(AssetRegistry::GetMetaPath(File)), ec) != MetaStamp;
		}

		void ReadStamps() {
			std::error_code ec;
			Stamp = std::filesystem::last_write_time(Path::FromUtf8(File), ec);
			if (Kind == AssetKind::Texture)
				MetaStamp = std::filesystem::last_write_time(Path::FromUtf8(AssetRegistry::GetMetaPath(File)), ec);
		}

		bool Load(const std::string& path, size_t count) {
			*this = {};
			File = path;
			Count = count;
			const auto disk = Path::FromUtf8(path);
			std::error_code ec;
			Folder = std::filesystem::is_directory(disk, ec);
			if (!Folder && !std::filesystem::is_regular_file(disk, ec)) return false;
			Name = Path::ToUtf8(disk.filename());
			if (count > 1) {
				Name = std::to_string(count) + " items selected";
				Detail = "Select one item to inspect its properties.";
				ReadStamps();
				return true;
			}
			if (Folder) {
				Type = "Folder";
				ReadStamps();
				return true;
			}
			const auto bytes = std::filesystem::file_size(disk, ec);
			if (!ec) {
				char text[48];
				if (bytes >= 1048576) std::snprintf(text, sizeof(text), "%.2f MB", double(bytes) / 1048576);
				else if (bytes >= 1024) std::snprintf(text, sizeof(text), "%.1f KB", double(bytes) / 1024);
				else std::snprintf(text, sizeof(text), "%llu bytes", (unsigned long long)bytes);
				Size = text;
			}
			Id = AssetRegistry::GetGUID(File);
			Kind = Id ? AssetRegistry::GetKind(Id) : AssetKind::Unknown;
			Type = AssetTypeLabel(Kind);
			if (Kind == AssetKind::Texture) {
				int w = 0, h = 0;
				Preview = EditorIcons::Thumbnail(disk, 230, &w, &h);
				Detail = Preview ? std::to_string(w) + " × " + std::to_string(h) + " px" : "Preview unavailable";
				TextureFields();
			} else if (Kind == AssetKind::Prefab) {
				Root = LoadPrefabSourceIntoDetachedScene(File, "##UIEditorPrefab", "UIEditor", Prefab);
				if (!Prefab) Detail = "Could not read the prefab.";
				else Detail = "Root: " + EntityName(*Prefab, Root);
			} else if (Kind == AssetKind::Material) {
				MaterialLibrary::Invalidate(Id);
				if (const auto* material = MaterialLibrary::Get(Id)) {
					Fields.push_back(MaterialShaderFields::MakeShaderRef(Id, WriteFailed));
					if (!material->Shader) {
						auto standard = MaterialProperties(Id, [this] { WriteFailed = true; });
						Fields.insert(Fields.end(), standard.begin(), standard.end());
					} else {
						const auto shader = material->Shader;
						if (const auto* description = CustomShaderLibrary::GetDescription(shader)) {
							Detail = std::string(ShaderTargetToString(description->Target)) + " shader " + description->Name;
							for (const auto& property : description->Properties) {
								if (property.Type == ShaderPropertyType::StorageTexture || property.Type == ShaderPropertyType::StorageBuffer) {
									Detail += " | " + property.Name + " (script only)";
								} else Fields.push_back(MaterialShaderFields::MakeField(Id, WriteFailed, property));
							}
							PropertyDescriptor reset;
							reset.Name = "__ResetShaderProperties";
							reset.DisplayName = "Shader Defaults";
							reset.Type = PropertyType::Bool;
							reset.Get = [](const Entity&) { PropertyValue v; v.Type = PropertyType::Bool; return v; };
							reset.Set = [this, shader](Entity&, const PropertyValue&) {
								if (auto* desc = CustomShaderLibrary::GetDescription(shader)) {
									auto updated = MaterialShaderFields::Current(Id);
									for (const auto& field : desc->Properties) updated.Properties.erase(field.Name);
									WriteFailed = !MaterialLibrary::Save(Id, updated);
								}
							};
							Fields.push_back(std::move(reset));
						} else Detail = "Could not parse shader";
						for (const auto& diagnostic : CustomShaderLibrary::GetDiagnostics(shader))
							Detail += " | Line " + std::to_string(diagnostic.Line) + ": " + diagnostic.Message;
					}
				}
				else Detail = "Could not read the material. Check the file for JSON errors.";
			} else if (Kind == AssetKind::DataAsset) {
				DataAssetManager::ReloadChangedFromDisk();
				Fields = GetDataAssetProperties(Id, WriteFailed);
				Detail = DataAssetManager::GetTypeName(Id);
				if (Detail.empty()) Detail = "Type unavailable. Check script compilation.";
			} else if (Kind == AssetKind::AnimationClip) {
				AnimationClip clip;
				if (AnimationClipLibrary::LoadFromFile(File, clip)) {
					char text[120];
					std::snprintf(text, sizeof(text), "%.2f s%s, %zu tracks, %zu events", clip.Length, clip.Loop ? ", looping" : "",
						clip.Tracks.size(), clip.Events.size());
					Detail = text;
				} else Detail = "Could not read the animation clip.";
			} else if (Kind == AssetKind::AnimatorController) {
				AnimatorController controller;
				if (AnimatorControllerLibrary::LoadFromFile(File, controller))
					Detail = std::to_string(controller.States.size()) + " states, " + std::to_string(controller.Transitions.size())
						+ " transitions, " + std::to_string(controller.Parameters.size()) + " parameters";
				else Detail = "Could not read the animator controller.";
			}
			ReadStamps();
			return true;
		}

		void BeginChange(EditorContext& context) {
			const auto path = Kind == AssetKind::Texture ? AssetRegistry::GetMetaPath(File) : File;
			Change = context.AssetHistory().Begin({ path }, "Edit " + Name);
			// Undo may happen after a different file has been selected. Refresh the original asset.
			if (Prefab) {
				auto previous = std::make_shared<Json::Value>();
				Change->Validate = [file = File, previous](bool) {
					if (!SceneSerializerStorage::ReadRootFromFile(file, *previous))
						throw std::runtime_error("Unable to read prefab before restore.");
				};
				Change->Applied = [file = File, previous, &context](bool) {
					size_t refreshed = 0;
					RefreshPrefabInstancesFromDisk(file, *previous, "UIEditor", &refreshed);
					*previous = {};
					context.PrefabInstancesRefreshed(refreshed);
				};
			} else if (Kind == AssetKind::Material) {
				Change->Applied = [id = Id](bool) { MaterialLibrary::Invalidate(id); };
			} else if (Kind == AssetKind::DataAsset) {
				Change->Applied = [](bool) { DataAssetManager::ReloadChangedFromDisk(); };
			} else if (Kind == AssetKind::Texture) {
				Change->Applied = [file = File](bool) {
					TextureManager::ApplyMetaSamplerToLoaded(file);
					NotifySpriteSliceEpochBumped();
				};
			}
		}

		void ApplyTextureSettings() const {
			TextureManager::ApplyMetaSamplerToLoaded(File);
			NotifySpriteSliceEpochBumped();
		}

	private:
		void TextureFields() {
			// Merge into the latest metadata so editing a sampler cannot discard sprite slices.
			auto read = [this] { return AssetRegistry::ReadTextureMeta(File); };
			auto edit = [this, read](auto set) {
				auto meta = read();
				set(meta);
				meta.HasImportBlock = true;
				if (AssetRegistry::WriteTextureMeta(File, meta)) ApplyTextureSettings();
				else WriteFailed = true;
			};
			Fields.push_back(Properties::MakeWith<Filter>("FilterMode", "Filter Mode",
				[read](const Entity&) { return read().Import.FilterMode; },
				[edit](Entity&, Filter value) { edit([value](TextureMeta& m) { m.Import.FilterMode = value; }); }));
			auto wrap = [&](const char* name, const char* label, Wrap TextureImportSettings::* member) {
				// Wrap uses backend constants beyond the reflection range.
				PropertyDescriptor field;
				field.Name = name;
				field.DisplayName = label;
				field.Type = PropertyType::Enum;
				field.Get = [read, member](const Entity&) {
					PropertyValue value;
					value.Type = PropertyType::Enum;
					value.IntValue = int64_t(read().Import.*member);
					return value;
				};
				field.Set = [edit, member](Entity&, const PropertyValue& value) {
					edit([&](TextureMeta& m) { m.Import.*member = Wrap(value.IntValue); });
				};
				auto desc = std::make_shared<EnumDescriptor>();
				for (Wrap value : EnumValues(std::type_identity<Wrap>{})) desc->Options.push_back({ std::string(ToString(value)), int64_t(value) });
				field.Metadata.Enum = desc;
				Fields.push_back(std::move(field));
			};
			wrap("WrapU", "Wrap U", &TextureImportSettings::WrapU);
			wrap("WrapV", "Wrap V", &TextureImportSettings::WrapV);
			auto border = [&](const char* name, const char* label, int SpriteBorder::* member) {
				Fields.push_back(Properties::MakeWith<int>(name, label,
					[read, member](const Entity&) { return read().Border.*member; },
					[edit, member](Entity&, int value) { edit([=](TextureMeta& m) { m.Border.*member = std::max(0, value); }); },
					Properties::Meta::Tooltip("9-slice border in pixels.")));
			};
			border("BorderLeft", "Border Left", &SpriteBorder::Left);
			border("BorderBottom", "Border Bottom", &SpriteBorder::Bottom);
			border("BorderRight", "Border Right", &SpriteBorder::Right);
			border("BorderTop", "Border Top", &SpriteBorder::Top);
		}
	};
}
