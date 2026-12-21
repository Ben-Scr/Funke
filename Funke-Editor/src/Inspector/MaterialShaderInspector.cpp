#include "Inspector/MaterialShaderFields.hpp"
#include <pch.hpp>
#include "Inspector/MaterialShaderInspector.hpp"

#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/Material.hpp"
#include "Gui/EditorUI.hpp"
#include "Inspector/PropertyDrawer.hpp"
#include "Inspector/PropertyRegistration.hpp"
#include "Scene/Entity.hpp"

#include <imgui.h>

#include <cctype>
#include <span>
#include <string>
#include <vector>

namespace Funke::MaterialShaderInspector {
	namespace {
		using namespace MaterialShaderFields;
		void DrawDiagnostics(uint64_t shaderGuid) {
			const std::vector<ShaderDiagnostic> diagnostics = CustomShaderLibrary::GetDiagnostics(shaderGuid);
			if (diagnostics.empty()) return;
			for (const ShaderDiagnostic& diagnostic : diagnostics) {
				const std::string text = diagnostic.Line > 0
					? "Line " + std::to_string(diagnostic.Line) + ": " + diagnostic.Message
					: diagnostic.Message;
				EditorUI::StatusText(diagnostic.IsError ? EditorUI::Tone::Error : EditorUI::Tone::Warning, text.c_str());
			}
		}
	}

	bool Draw(uint64_t materialGuid) {
		const Entity placeholder = Entity::Null;
		const std::span<const Entity> entitySpan(&placeholder, 1);
		const std::string keyPrefix = "material:" + std::to_string(materialGuid) + ".";

		const PropertyDescriptor shaderField = MakeShaderRef(materialGuid);
		PropertyDrawer::Draw(entitySpan, shaderField, keyPrefix + shaderField.Name);
		const uint64_t shaderGuid = Current(materialGuid).Shader;
		if (shaderGuid == 0) return false;

		const ShaderDescription* description = CustomShaderLibrary::GetDescription(shaderGuid);
		if (!description) {
			DrawDiagnostics(shaderGuid);
			EditorUI::StatusText(EditorUI::Tone::Warning, "The shader has not parsed yet; fix its errors to edit its properties.");
			return true;
		}

		const std::string summary = std::string(ShaderTargetToString(description->Target)) + " shader"
			+ (description->Name.empty() ? std::string{} : " \"" + description->Name + "\"");
		ImGui::TextDisabled("%s", summary.c_str());
		DrawDiagnostics(shaderGuid);

		if (description->Properties.empty()) {
			ImGui::TextDisabled("No // @property declarations.");
			return true;
		}
		for (const ShaderProperty& property : description->Properties) {
			if (property.Type == ShaderPropertyType::StorageTexture || property.Type == ShaderPropertyType::StorageBuffer) {
				// Runtime RenderTexture / ComputeBuffer objects: scripts assign them, the file never stores them.
				ImGui::TextDisabled("%s: %s, set from a script", DisplayName(property.Name).c_str(),
					property.Type == ShaderPropertyType::StorageTexture ? "RenderTexture" : "ComputeBuffer");
				continue;
			}
			const PropertyDescriptor field = MakeField(materialGuid, property);
			PropertyDrawer::Draw(entitySpan, field, keyPrefix + "prop." + field.Name);
		}
		const bool resetShader = EditorUI::IconTextButton("reset", "Reset Properties");
		EditorUI::Tooltip("Restore shader property defaults.");
		if (resetShader) {
			Edit(materialGuid, [description](Material& m) {
				for (const ShaderProperty& property : description->Properties) m.Properties.erase(property.Name);
			});
		}
		return true;
	}

}
