#pragma once

#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace Funke::EditorUI {

	namespace FoldoutDetail {
		inline float AdvancePhase(float phase, bool open, float deltaTime) {
			constexpr float k_Duration = 0.16f;
			const float step = std::min(deltaTime, 1.0f / 30.0f) / k_Duration;
			return std::clamp(phase + (open ? step : -step), 0.0f, 1.0f);
		}

		inline float Ease(float phase) {
			return phase * phase * (3.0f - 2.0f * phase);
		}

		struct Body {
			ImGuiWindow* Window;
			ImGuiID HeightId;
			float Top;
			float PreviousMax;
			float VisibleHeight;
			bool Tree;
		};
		inline std::vector<Body> g_Bodies;

		// Rotate only the chevron emitted by this node, keeping ImGui's native hit area and navigation.
		inline void RotateArrow(int firstVertex, ImVec2 center, float angle, bool framed) {
			const float font = ImGui::GetFontSize();
			const float radius = font * (framed ? 0.39f : 0.31f) + 1.0f;
			const float cosine = std::cos(angle);
			const float sine = std::sin(angle);
			auto& vertices = ImGui::GetWindowDrawList()->VtxBuffer;
			for (int i = firstVertex; i < vertices.Size; ++i) {
				ImVec2& pos = vertices[i].pos;
				const float x = pos.x - center.x;
				const float y = pos.y - center.y;
				if (std::abs(x) > radius || std::abs(y) > radius) continue;
				pos = ImVec2(center.x + cosine * x - sine * y, center.y + sine * x + cosine * y);
			}
		}
	}

	struct FoldoutHeader {
		bool Open = false;
		bool Tree = false;
		float Fraction = 0.0f;
		ImGuiID HeightId = 0;

		// Header buttons and context menus stay outside the moving clip rectangle.
		[[nodiscard]] bool BeginBody(float fullHeight = -1.0f) const {
			if (!Open && Fraction <= 0.0f) return false;
			ImGuiWindow* window = ImGui::GetCurrentWindow();
			const float top = window->DC.CursorPos.y;
			float visible = -1.0f;
			if (Fraction < 1.0f) {
				if (fullHeight < 0.0f) fullHeight = ImGui::GetStateStorage()->GetFloat(HeightId);
				visible = std::round(fullHeight * Fraction);
				ImGui::PushClipRect(window->ClipRect.Min, ImVec2(window->ClipRect.Max.x, top + visible), true);
				ImGui::PushItemFlag(ImGuiItemFlags_Disabled, true);
			}
			FoldoutDetail::g_Bodies.push_back({window, HeightId, top, window->DC.CursorMaxPos.y, visible, Tree});
			return true;
		}
	};

	[[nodiscard]] inline FoldoutHeader DrawFoldoutHeader(const char* label, ImGuiTreeNodeFlags flags = 0, bool immediate = false,
		const char* displayLabel = nullptr) {
		ImGuiWindow* window = ImGui::GetCurrentWindow();
		if (window->SkipItems) return {};
		const int firstVertex = window->DrawList->VtxBuffer.Size;
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const bool open = displayLabel ? ImGui::TreeNodeEx(label, flags, "%s", displayLabel) : ImGui::TreeNodeEx(label, flags);
		const ImGuiID id = ImGui::GetItemID();
		const bool tree = !(flags & ImGuiTreeNodeFlags_NoTreePushOnOpen);
		const ImGuiID heightId = ImHashStr("##FoldHeight", 0, id);
		if (immediate) return {open, tree, open ? 1.0f : 0.0f, heightId};

		ImGuiStorage* storage = ImGui::GetStateStorage();
		const ImGuiID phaseId = ImHashStr("##FoldPhase", 0, id);
		const ImGuiID frameId = ImHashStr("##FoldFrame", 0, id);
		const int frame = ImGui::GetFrameCount();
		const float target = open ? 1.0f : 0.0f;
		float phase = target;
		if (storage->GetInt(frameId, -1) == frame - 1)
			phase = storage->GetFloat(phaseId, target);
		else if (ImGui::IsItemToggledOpen())
			phase = 1.0f - target;
		phase = FoldoutDetail::AdvancePhase(phase, open, ImGui::GetIO().DeltaTime);
		storage->SetFloat(phaseId, phase);
		storage->SetInt(frameId, frame);
		const float fraction = FoldoutDetail::Ease(phase);
		if (fraction != target) {
			const ImVec2 center(origin.x + ImGui::GetStyle().FramePadding.x + ImGui::GetFontSize() * 0.5f,
				ImGui::GetItemRectMin().y + ImGui::GetItemRectSize().y * 0.5f);
			FoldoutDetail::RotateArrow(firstVertex, center, (fraction - target) * IM_PI * 0.5f, flags & ImGuiTreeNodeFlags_Framed);
			// A closing node still submits its children until the last frame.
			if (tree && !open) ImGui::TreePushOverrideID(id);
		}
		return {open, tree, fraction, heightId};
	}

	[[nodiscard]] inline bool BeginFoldout(const char* label, ImGuiTreeNodeFlags flags = 0) {
		return DrawFoldoutHeader(label, flags).BeginBody();
	}

	inline void EndFoldout() {
		auto& bodies = FoldoutDetail::g_Bodies;
		IM_ASSERT(!bodies.empty());
		const auto body = bodies.back();
		bodies.pop_back();
		ImGuiWindow* window = ImGui::GetCurrentWindow();
		IM_ASSERT(window == body.Window);
		const float height = std::max(0.0f, window->DC.CursorPos.y - body.Top);
		// Clipped tables may skip rows. Keep the last full measurement until the transition ends.
		ImGuiStorage* storage = ImGui::GetStateStorage();
		if (body.HeightId && (body.VisibleHeight < 0.0f || storage->GetFloat(body.HeightId) <= 0.0f))
			storage->SetFloat(body.HeightId, height);
		if (body.VisibleHeight >= 0.0f) {
			ImGui::PopItemFlag();
			ImGui::PopClipRect();
			// Both scrolling and enclosing groups must see only the revealed part.
			window->DC.CursorMaxPos.y = body.PreviousMax;
			const float bottom = body.Top + body.VisibleHeight - ImGui::GetStyle().ItemSpacing.y;
			ImGui::SetCursorScreenPos(ImVec2(window->DC.CursorPos.x, bottom));
			ImGui::Dummy(ImVec2(0, 0));
		}
		if (body.Tree) ImGui::TreePop();
	}
}
