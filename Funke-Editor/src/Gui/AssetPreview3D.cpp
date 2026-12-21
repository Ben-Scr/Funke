#include "Gui/AssetPreview3D.hpp"
#include "Assets/AssetLoader.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Core/Window.hpp"
#include "Editor/EditorPreferences.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/RenderApi.hpp"
#include "Gui/EditorUI.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/Path.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#include <imgui.h>
#include <algorithm>
#include <cmath>
#include <utility>

namespace Funke {
	void AssetPreview3D::DrawPreview(float width, float height) {
		const ImVec4 background = ImGui::GetStyleColorVec4(ImGuiCol_WindowBg);
		if (!RenderTarget(width, height, EditorPreferences::GetCamera3DSettings(), Color{ background.x, background.y, background.z, 1.0f })) return;
		ImGui::Image(static_cast<ImTextureID>(static_cast<intptr_t>(m_Target.GetColorTextureBackendId())), ImVec2(width, height));
		const bool hovered = ImGui::IsItemHovered();
		const ImGuiIO& io = ImGui::GetIO();
		if (hovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Left) || ImGui::IsMouseClicked(ImGuiMouseButton_Right))) m_Look = true;
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseDown(ImGuiMouseButton_Right)) m_Look = false;
		if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Middle)) m_Pan = true;
		if (!ImGui::IsMouseDown(ImGuiMouseButton_Middle)) m_Pan = false;
		EditorCamera3D::Input input;
		input.Look = m_Look;
		input.Pan = m_Pan && !m_Look;
		input.MouseDelta = (m_Look || m_Pan) ? glm::vec2(io.MouseDelta.x, io.MouseDelta.y) : glm::vec2(0.0f);
		input.Scroll = hovered ? io.MouseWheel : 0.0f;
		m_Camera.Update(Time::GetDeltaTimeUnscaled(), input);
	}

	void AssetPreview3D::Render() {
		if (!IsOpen()) return;
		m_Focused = false;
		if (std::exchange(m_FocusPending, false)) ImGui::SetNextWindowFocus();
		const bool visible = ImGui::Begin("Editor View", nullptr, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
		if (!visible) {
			m_Look = m_Pan = false;
			ImGui::End();
			return;
		}
		m_Focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
		EditorUI::BeginToolbar("##AssetPreview3DToolbar");
		const bool back = EditorUI::Button("Back");
		EditorUI::Tooltip("Return to the scene or prefab (Esc)");
		ImGui::SameLine();
		ImGui::TextUnformatted(Path::ToUtf8(Path::FromUtf8(m_Path).filename()).c_str());
		ImGui::SameLine();
		ImGui::TextDisabled(m_IsMaterial ? "Material preview" : "Model preview");
		ImGui::SameLine();
		if (EditorUI::Button("Frame")) m_FramePending = true;
		EditorUI::Tooltip("Frame preview (F). Drag to orbit, middle-drag to pan, scroll to zoom.");
		EditorUI::EndToolbar();
		if (back || (m_Focused && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_Escape, false))) {
			Close();
			ImGui::End();
			return;
		}
		if (m_Focused && !ImGui::GetIO().WantTextInput && ImGui::IsKeyPressed(ImGuiKey_F, false)) m_FramePending = true;
		const std::string unavailable = Prepare();
		if (!unavailable.empty()) EditorUI::EmptyState(unavailable.c_str());
		else {
			const ImVec2 size = ImGui::GetContentRegionAvail();
			if (size.x >= 1.0f && size.y >= 1.0f) DrawPreview(size.x, size.y);
		}
		ImGui::End();
	}
}
