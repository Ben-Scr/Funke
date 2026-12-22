#pragma once
#include "Assets/AssetRegistry.hpp"
#include "Editor/ImportedMaterialAssets.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/ComponentInfo.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include <unordered_set>

namespace Funke::ModelInspector {
    template<class TComponent>
    PropertyDescriptor Slot(uint64_t modelGuid, uint64_t TComponent::* modelField, size_t index, const auto& material) {
        const std::string key = material.Key;
        const std::string name = !material.Name.empty() ? material.Name : key == "default" ? "Default" : "Material";
        PropertyDescriptor property;
        property.Name = "MaterialSlot:" + key;
        property.DisplayName = std::to_string(index) + ": " + name;
        property.Type = PropertyType::AssetRef;
        property.Metadata.AssetKindFilter = AssetKind::Material;
        property.Metadata.Tooltip = "Override this model material. None uses the imported material.";
        property.Get = [modelGuid, key](const Entity& entity) -> PropertyValue {
            PropertyValue value; value.Type = PropertyType::AssetRef;
            value.UIntValue = entity.GetComponent<TComponent>().MaterialOverrides.Get(modelGuid, key);
            return value;
        };
        property.Set = [modelGuid, key, modelField](Entity& entity, const PropertyValue& value) {
            if (entity.GetComponent<TComponent>().*modelField != modelGuid) return;
            MaterialLibrary::Invalidate(value.UIntValue);
            entity.GetComponent<TComponent>().MaterialOverrides.Set(modelGuid, key, value.UIntValue);
        };
        return property;
    }

    inline std::vector<size_t> UsedSlots(const MeshAsset& asset) {
        std::unordered_set<uint32_t> used;
        for (const auto& range : asset.Submeshes) used.insert(range.MaterialIndex);
        std::vector<size_t> slots;
        for (size_t i = 0; i < asset.Materials.size(); ++i)
            if (used.contains(static_cast<uint32_t>(i))) slots.push_back(i);
        return slots;
    }

    inline bool Extract(uint64_t modelGuid, const MeshAsset& asset, ImportedMaterialAssets::Result& result, std::string& error) {
        const auto project = ProjectManager::GetCurrentProject();
        if (!project) {
            error = "No project open";
            return false;
        }
        const auto registerAsset = [](const std::string& path, const TextureImportSettings* settings) -> uint64_t {
            const uint64_t guid = AssetRegistry::ImportAssetPathIncremental(path);
            if (guid == 0) return 0;
            if (settings) {
                TextureMeta metadata = AssetRegistry::ReadTextureMeta(path);
                if (!metadata.HasImportBlock) {
                    metadata.Import = *settings;
                    metadata.HasImportBlock = true;
                    if (!AssetRegistry::WriteTextureMeta(path, metadata)) return 0;
                }
            }
            Json::Value metadataJson;
            if (!Json::TryParse(File::ReadAllText(AssetRegistry::GetMetaPath(path)), metadataJson)) return 0;
            const auto* persistedGuid = metadataJson.FindMember("AssetGUID");
            if (!persistedGuid || persistedGuid->AsStringOr() != std::to_string(guid)) return 0;
            return guid;
        };
        return ImportedMaterialAssets::Extract(modelGuid, asset, Path::FromUtf8(project->AssetsDirectory), registerAsset, result, error);
    }

    template<class Renderer>
    void Assign(Renderer& renderer, uint64_t modelGuid, const ImportedMaterialAssets::Result& result) {
        for (const auto& [key, guid] : result.Materials.Slots)
            if (!renderer.MaterialOverrides.Get(modelGuid, key)) renderer.MaterialOverrides.Set(modelGuid, key, guid);
    }
}
