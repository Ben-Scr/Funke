#pragma once
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/Material.hpp"
#include "Inspector/PropertyRegistration.hpp"
#include "Scene/Entity.hpp"
#include <cctype>

namespace Funke::MaterialShaderFields {
		// "waveHeight" -> "Wave Height"
		inline std::string DisplayName(const std::string& name) {
			std::string result;
			for (size_t i = 0; i < name.size(); ++i) {
				const char c = name[i];
				if (c == '_') {
					result += ' ';
					continue;
				}
				if (i > 0 && std::isupper(static_cast<unsigned char>(c)) && std::islower(static_cast<unsigned char>(name[i - 1]))) result += ' ';
				result += i == 0 ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c;
			}
			return result;
		}

		inline Material Current(uint64_t guid) {
			const Material* material = MaterialLibrary::Get(guid);
			return material ? *material : Material{};
		}

		template <typename Change>
		void Edit(uint64_t guid, bool& writeFailed, Change change) {
			const Material* material = MaterialLibrary::Get(guid);
			if (!material) { writeFailed = true; return; }
			Material updated = *material;
			change(updated);
			writeFailed = !MaterialLibrary::Save(guid, updated);
		}

		inline PropertyDescriptor MakeShaderRef(uint64_t guid, bool& writeFailed) {
			PropertyDescriptor desc;
			desc.Name = "Shader";
			desc.DisplayName = "Shader";
			desc.Type = PropertyType::AssetRef;
			desc.Metadata.AssetKindFilter = AssetKind::Shader;
			desc.Metadata.Tooltip = "A .wgsl user shader. None uses the standard PBR shader and the fields below.";
			desc.Get = [guid](const Entity&) -> PropertyValue {
				PropertyValue v;
				v.Type = PropertyType::AssetRef;
				v.UIntValue = Current(guid).Shader;
				return v;
			};
			desc.Set = [guid, &writeFailed](Entity&, const PropertyValue& v) {
				Edit(guid, writeFailed, [&v](Material& m) { m.Shader = v.UIntValue; });
			};
			return desc;
		}

		template <typename T>
		inline PropertyDescriptor MakeValueField(uint64_t guid, bool& writeFailed, const ShaderProperty& property, PropertyMetadata metadata) {
			const std::string name = property.Name;
			const ShaderProperty declaration = property;
			return Properties::MakeWith<T>(name, DisplayName(name),
				[guid, declaration](const Entity&) {
					const glm::vec4 v = ResolveMaterialProperty(Current(guid), declaration).Value;
					if constexpr (std::is_same_v<T, float>) return v.x;
					else if constexpr (std::is_same_v<T, glm::vec2>) return glm::vec2(v);
					else if constexpr (std::is_same_v<T, glm::vec3>) return glm::vec3(v);
					else if constexpr (std::is_same_v<T, glm::vec4>) return v;
					else return Color(v.r, v.g, v.b, v.a);
				},
				[guid, declaration, &writeFailed](Entity&, T value) {
					MaterialPropertyValue stored;
					stored.Type = declaration.Type;
					if constexpr (std::is_same_v<T, float>) stored.Value = glm::vec4(value, 0.0f, 0.0f, 0.0f);
					else if constexpr (std::is_same_v<T, glm::vec2>) stored.Value = glm::vec4(value, 0.0f, 0.0f);
					else if constexpr (std::is_same_v<T, glm::vec3>) stored.Value = glm::vec4(value, 0.0f);
					else if constexpr (std::is_same_v<T, glm::vec4>) stored.Value = value;
					else stored.Value = glm::vec4(value.r, value.g, value.b, value.a);
					Edit(guid, writeFailed, [&](Material& m) { m.Properties[declaration.Name] = stored; });
				},
				std::move(metadata));
		}

		inline PropertyDescriptor MakeField(uint64_t guid, bool& writeFailed, const ShaderProperty& property) {
			PropertyMetadata metadata;
			if (property.HasRange) metadata = Properties::Meta::Clamp(property.Min, property.Max, (property.Max - property.Min) / 200.0f);
			else metadata = Properties::Meta::DragSpeed(0.01f);
			switch (property.Type) {
				case ShaderPropertyType::Float: return MakeValueField<float>(guid, writeFailed, property, std::move(metadata));
				case ShaderPropertyType::Vec2: return MakeValueField<glm::vec2>(guid, writeFailed, property, std::move(metadata));
				case ShaderPropertyType::Vec3: return MakeValueField<glm::vec3>(guid, writeFailed, property, std::move(metadata));
				case ShaderPropertyType::Vec4: return MakeValueField<glm::vec4>(guid, writeFailed, property, std::move(metadata));
				case ShaderPropertyType::Color: return MakeValueField<Color>(guid, writeFailed, property, PropertyMetadata{});
				case ShaderPropertyType::Texture:
				case ShaderPropertyType::StorageTexture:
				case ShaderPropertyType::StorageBuffer: break;
			}
			const ShaderProperty declaration = property;
			return Properties::MakeTextureRef(property.Name, DisplayName(property.Name),
				[guid, declaration](const Entity&) { return ResolveMaterialProperty(Current(guid), declaration).Texture; },
				[guid, declaration, &writeFailed](Entity&, uint64_t texture) {
					MaterialPropertyValue stored;
					stored.Type = ShaderPropertyType::Texture;
					stored.Texture = texture;
					Edit(guid, writeFailed, [&](Material& m) { m.Properties[declaration.Name] = stored; });
				},
				Properties::Meta::Tooltip("None samples the shader's default texture."));
		}

}
