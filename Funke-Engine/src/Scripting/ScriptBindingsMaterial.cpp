#include "pch.hpp"
#include "Scripting/ScriptGlue.hpp"
#include "Scripting/ScriptBindingGuard.hpp"

#include "Graphics/ComputeShader.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/Material.hpp"
#include "Components/Graphics/MaterialInstanceValuesComponent.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/ScriptEntityReference.hpp"

#include <string>
#include <cmath>

// Shader properties of .material assets for C# (Material.SetFloat & co.). Core rather than Funke.3D: sprites and post
// effects use materials too. Changes go to the shared live instance; files are not written.
namespace Funke {
	namespace {
		// Reserved built-in properties use the existing typed property ABI; old callback layouts stay valid.
		uint64_t Material::* StandardTexture(std::string_view name) {
			if (name == "__funke.normalTexture") return &Material::NormalTexture;
			if (name == "__funke.metallicRoughnessTexture") return &Material::MetallicRoughnessTexture;
			if (name == "__funke.emissiveTexture") return &Material::EmissiveTexture;
			if (name == "__funke.occlusionTexture") return &Material::OcclusionTexture;
			return nullptr;
		}
		float Material::* StandardScalar(std::string_view name) {
			if (name == "__funke.normalScale") return &Material::NormalScale;
			if (name == "__funke.occlusionStrength") return &Material::OcclusionStrength;
			if (name == "__funke.alphaCutoff") return &Material::AlphaCutoff;
			return nullptr;
		}
		const ShaderProperty* FindDeclared(const Material& material, const char* name) {
			const ShaderDescription* description = material.Shader != 0 ? CustomShaderLibrary::GetDescription(material.Shader) : nullptr;
			return description ? description->FindProperty(name) : nullptr;
		}

		bool IsFourWide(ShaderPropertyType type) {
			return type == ShaderPropertyType::Vec4 || type == ShaderPropertyType::Color;
		}

		uint64_t Funke_Material_GetShader(uint64_t guid) {
			const Material* material = MaterialLibrary::Get(guid);
			return material ? material->Shader : 0;
		}

		void Funke_Material_SetShader(uint64_t guid, uint64_t shaderGuid) {
			const Material* current = MaterialLibrary::Get(guid);
			if (!current) return;
			Material m = *current;
			m.Shader = shaderGuid;
			MaterialLibrary::Set(guid, m);
		}

		// Returns the property type + 1, or 0 when neither the shader declares it nor the material stores it.
		int Funke_Material_GetProperty(uint64_t guid, const char* name, float* outValues, uint64_t* outTexture) {
			const Material* material = MaterialLibrary::Get(guid);
			if (!material || !name) return 0;
			MaterialPropertyValue value;
			if (auto field = StandardTexture(name)) {
				value.Type = ShaderPropertyType::Texture;
				value.Texture = material->*field;
			}
			else if (auto field = StandardScalar(name)) value.Value.x = material->*field;
			else if (std::string_view(name) == "__funke.doubleSided") value.Value.x = material->DoubleSided ? 1.0f : 0.0f;
			else if (std::string_view(name) == "__funke.transparency") value.Value.x = static_cast<float>(material->Transparency);
			else if (std::string_view(name) == "__funke.transparentShadows") value.Value.x = static_cast<float>(material->TransparentShadows);
			else if (const ShaderProperty* declared = FindDeclared(*material, name)) {
				value = ResolveMaterialProperty(*material, *declared);
			}
			else if (auto it = material->Properties.find(name); it != material->Properties.end()) {
				value = it->second;
			}
			else {
				return 0;
			}
			if (outValues) {
				for (int i = 0; i < 4; ++i) outValues[i] = value.Value[i];
			}
			if (outTexture) *outTexture = value.Texture;
			return static_cast<int>(value.Type) + 1;
		}

		// Returns 0 when the shader declares the property with a type the value cannot feed.
		int Funke_Material_SetProperty(uint64_t guid, const char* name, int type, const float* values, uint64_t texture) {
			const Material* current = MaterialLibrary::Get(guid);
			if (!current || !name || type < 0 || type > static_cast<int>(ShaderPropertyType::StorageBuffer)) return 0;
			if (auto field = StandardTexture(name)) {
				if (type != static_cast<int>(ShaderPropertyType::Texture)) return 0;
				Material updated = *current;
				updated.*field = texture;
				MaterialLibrary::Set(guid, updated);
				return 1;
			}
			if (auto field = StandardScalar(name)) {
				if (type != static_cast<int>(ShaderPropertyType::Float) || !values || !std::isfinite(values[0])) return 0;
				Material updated = *current;
				updated.*field = field == &Material::NormalScale ? std::max(0.0f, values[0]) : std::clamp(values[0], 0.0f, 1.0f);
				MaterialLibrary::Set(guid, updated);
				return 1;
			}
			if (std::string_view(name) == "__funke.doubleSided") {
				if (type != static_cast<int>(ShaderPropertyType::Float) || !values) return 0;
				Material updated = *current;
				updated.DoubleSided = values[0] != 0.0f;
				MaterialLibrary::Set(guid, updated);
				return 1;
			}
			if (std::string_view(name) == "__funke.transparency" || std::string_view(name) == "__funke.transparentShadows") {
				const bool transparency = std::string_view(name) == "__funke.transparency";
				const int count = transparency ? k_MaterialTransparencyCount : k_TransparentShadowModeCount;
				if (type != static_cast<int>(ShaderPropertyType::Float) || !values || !std::isfinite(values[0])) return 0;
				const int mode = static_cast<int>(values[0]);
				if (mode < 0 || mode >= count) return 0;
				Material updated = *current;
				if (transparency) updated.Transparency = static_cast<MaterialTransparency>(mode);
				else updated.TransparentShadows = static_cast<TransparentShadowMode>(mode);
				MaterialLibrary::Set(guid, updated);
				return 1;
			}
			MaterialPropertyValue value;
			value.Type = static_cast<ShaderPropertyType>(type);
			if (values) value.Value = glm::vec4(values[0], values[1], values[2], values[3]);
			value.Texture = texture;
			const bool storage = value.Type == ShaderPropertyType::StorageTexture || value.Type == ShaderPropertyType::StorageBuffer;
			if (storage && texture != 0) {
				// A RenderTexture / ComputeBuffer that does not exist (any more) or does not fit the declaration.
				const ShaderProperty* declared = FindDeclared(*current, name);
				if (value.Type == ShaderPropertyType::StorageTexture) {
					uint32_t width = 0, height = 0;
					StorageTextureFormat format{};
					if (!ComputeShaders::GetStorageTextureInfo(texture, width, height, format)) return 0;
					if (declared && declared->Type == ShaderPropertyType::StorageTexture && declared->StorageFormat != format) {
						FNK_ERROR_TAG("Compute", "Material {}: '{}' is declared {} but the RenderTexture is {}", guid, name,
							StorageTextureFormatToString(declared->StorageFormat), StorageTextureFormatToString(format));
						return 0;
					}
				}
				else {
					uint32_t count = 0, stride = 0;
					if (!ComputeShaders::GetStorageBufferInfo(texture, count, stride)) return 0;
					if (declared && declared->Type == ShaderPropertyType::StorageBuffer && declared->ElementSize != 0 && declared->ElementSize != stride) {
						FNK_ERROR_TAG("Compute", "Material {}: '{}' holds {} ({} bytes) but the ComputeBuffer stride is {}", guid, name,
							declared->ElementType, declared->ElementSize, stride);
						return 0;
					}
				}
			}
			if (const ShaderProperty* declared = FindDeclared(*current, name)) {
				if (storage || declared->Type == ShaderPropertyType::StorageTexture || declared->Type == ShaderPropertyType::StorageBuffer) {
					if (declared->Type != value.Type) return 0;
					return MaterialLibrary::SetProperty(guid, name, value) ? 1 : 0;
				}
				const bool texturesMatch = (declared->Type == ShaderPropertyType::Texture) == (value.Type == ShaderPropertyType::Texture);
				// Any number feeds a float or vector; four-wide values feed colors.
				const bool compatible = texturesMatch && (declared->Type != ShaderPropertyType::Color || IsFourWide(value.Type));
				if (!compatible) return 0;
				value.Type = declared->Type;
				if (declared->HasRange) value.Value = glm::clamp(value.Value, glm::vec4(declared->Min), glm::vec4(declared->Max));
			}
			return MaterialLibrary::SetProperty(guid, name, value) ? 1 : 0;
		}

		// These touch only the entity; the shared material keeps its values.
		void Funke_MaterialInstance_Set(uint64_t entityID, uint64_t name, const float* values) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!values || name == 0 || !ResolveEntityReference(entityID, scene, handle) || !scene->IsValid(handle)) return;
			for (int i = 0; i < 4; ++i) if (!std::isfinite(values[i])) return;
			scene->GetRegistry().get_or_emplace<MaterialInstanceValuesComponent>(handle).Set(name, glm::vec4(values[0], values[1], values[2], values[3]));
		}

		int Funke_MaterialInstance_Get(uint64_t entityID, uint64_t name, float* outValues) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!outValues || !ResolveEntityReference(entityID, scene, handle) || !scene->IsValid(handle)) return 0;
			const auto* values = scene->GetRegistry().try_get<MaterialInstanceValuesComponent>(handle);
			const auto* entry = values ? values->Find(name) : nullptr;
			if (!entry) return 0;
			for (int i = 0; i < 4; ++i) outValues[i] = entry->Value[i];
			return 1;
		}

		void Funke_MaterialInstance_Reset(uint64_t entityID, uint64_t name) {
			Scene* scene = nullptr;
			EntityHandle handle = entt::null;
			if (!ResolveEntityReference(entityID, scene, handle) || !scene->IsValid(handle)) return;
			if (auto* values = scene->GetRegistry().try_get<MaterialInstanceValuesComponent>(handle)) {
				if (name == 0) values->Entries.clear();
				else values->Reset(name);
			}
		}
	}

	void PopulateMaterialBindings(NativeBindings& b) {
		b.Material_GetShader = FNK_GUARDED_BINDING(Funke_Material_GetShader);
		b.Material_SetShader = FNK_GUARDED_BINDING(Funke_Material_SetShader);
		b.Material_GetProperty = FNK_GUARDED_BINDING(Funke_Material_GetProperty);
		b.Material_SetProperty = FNK_GUARDED_BINDING(Funke_Material_SetProperty);
		b.MaterialInstance_Set = FNK_GUARDED_BINDING(Funke_MaterialInstance_Set);
		b.MaterialInstance_Get = FNK_GUARDED_BINDING(Funke_MaterialInstance_Get);
		b.MaterialInstance_Reset = FNK_GUARDED_BINDING(Funke_MaterialInstance_Reset);
	}

}
