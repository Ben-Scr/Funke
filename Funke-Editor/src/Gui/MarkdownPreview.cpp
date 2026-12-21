#include "Gui/MarkdownPreview.hpp"
#include "Gui/ViewportTooltip.hpp"

#include "Gui/EditorTheme.hpp"
#include "Gui/Foldout.hpp"
#include "Utils/CharConv.hpp"
#include "Utils/StringHelper.hpp"

#include <imgui.h>
#include <imgui_internal.h>
#include <md4c.h>
#include <SDL3/SDL_misc.h>

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <fstream>
#include <unordered_map>

namespace Funke {
	namespace {
		bool IsWebLink(const std::string& link) {
			return link.starts_with("https://") || link.starts_with("http://") || link.starts_with("mailto:");
		}

		struct TextStyle {
			int Bold = 0;
			int Italic = 0;
			int Strike = 0;
			int Code = 0;
			std::string Link;
		};

		void DrawText(std::string_view text, const TextStyle& style, bool& sameLine) {
			const char* cursor = text.data();
			const char* end = cursor + text.size();
			while (cursor < end) {
				if (sameLine) ImGui::SameLine(0, 0);
				const float available = std::max(1.0f, ImGui::GetContentRegionAvail().x);
				const char* wrap = ImGui::GetFont()->CalcWordWrapPosition(ImGui::GetFontSize(), cursor, end, available);
				if (sameLine && wrap < end && std::find_if(cursor, wrap, [](char c) { return c == ' ' || c == '\t'; }) == wrap) {
					ImGui::NewLine();
					sameLine = false;
					continue;
				}
				if (wrap == cursor) {
					if (sameLine) { ImGui::NewLine(); sameLine = false; continue; }
					wrap = cursor + 1;
					while (wrap < end && (static_cast<unsigned char>(*wrap) & 0xc0) == 0x80) ++wrap;
				}
				const ImVec2 pos = ImGui::GetCursorScreenPos();
				ImDrawList* draw = ImGui::GetWindowDrawList();
				const ImVec2 size = ImGui::CalcTextSize(cursor, wrap, false);
				if (style.Code) draw->AddRectFilled(pos, ImVec2(pos.x + size.x, pos.y + size.y), ImGui::GetColorU32(ImGuiCol_FrameBg), 2.0f);
				const ImU32 color = style.Link.empty() ? ImGui::GetColorU32(ImGuiCol_Text) : ImGui::GetColorU32(EditorTheme::Colors::Highlight());
				const int vertexStart = draw->VtxBuffer.Size;
				draw->AddText(pos, color, cursor, wrap);
				if (style.Bold) draw->AddText(ImVec2(pos.x + ImGui::GetFontSize() * 0.035f, pos.y), color, cursor, wrap);
				if (style.Italic) {
					for (int i = vertexStart; i < draw->VtxBuffer.Size; ++i)
						draw->VtxBuffer[i].pos.x += (pos.y + size.y - draw->VtxBuffer[i].pos.y) * 0.15f;
				}
				ImGui::Dummy(size);
				if (style.Strike) draw->AddLine(ImVec2(pos.x, pos.y + size.y * 0.55f), ImVec2(pos.x + size.x, pos.y + size.y * 0.55f), color);
				if (!style.Link.empty()) {
					draw->AddLine(ImVec2(pos.x, pos.y + size.y), ImVec2(pos.x + size.x, pos.y + size.y), color);
					if (ImGui::IsItemHovered()) {
						EditorRuntime::ShowTooltip(style.Link.c_str());
						if (IsWebLink(style.Link)) {
							ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
							if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) SDL_OpenURL(style.Link.c_str());
						}
					}
				}
				cursor = wrap;
				sameLine = true;
				if (cursor < end) {
					while (cursor < end && (*cursor == ' ' || *cursor == '\t' || *cursor == '\n')) ++cursor;
					sameLine = false;
				}
			}
		}
	}

	void MarkdownPreview::Render(const std::filesystem::path& path, const ImageResolver& resolveImage) {
		Refresh(path);
		ImGui::Spacing();
		ImGui::Separator();
		ImGui::Spacing();
		ImGui::PushID(path.string().c_str());
		if (ImGui::BeginChild("MarkdownPreview", ImVec2(0, 0))) DrawDocument(resolveImage);
		ImGui::EndChild();
		ImGui::PopID();
	}

	void MarkdownPreview::DrawDocument(const ImageResolver& resolveImage) const {
		if (!m_Error.empty()) { ImGui::TextWrapped("%s", m_Error.c_str()); return; }
		if (m_Events.size() <= 2) { ImGui::TextDisabled("This Markdown file is empty."); return; }
		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(ImGui::GetStyle().ItemSpacing.x, 0));
		TextStyle style;
		bool sameLine = false;
		bool codeBlock = false;
		bool table = false;
		bool tableHeader = false;
		std::vector<std::pair<bool, unsigned>> lists;
		int id = 0;
		float imageRowWidth = 0;
		float imageRowUsed = 0;
		const auto separate = [&]() { sameLine = false; imageRowUsed = 0; ImGui::Dummy(ImVec2(0, ImGui::GetTextLineHeight() * 0.45f)); };
		for (size_t eventIndex = 0; eventIndex < m_Events.size(); ++eventIndex) {
			const auto& event = m_Events[eventIndex];
			if (event.Kind == EventKind::Image) {
				sameLine = false;
				const auto path = ResolveImagePath(m_Path, event.Text);
				const auto image = !path.empty() && resolveImage ? resolveImage(path) : ImageInfo{};
				if (imageRowUsed == 0) imageRowWidth = std::max(1.0f, ImGui::GetContentRegionAvail().x);
				const float zoom = ImGui::GetFontSize() / 15.0f;
				float width = event.Width > 0 ? (event.WidthPercent ? imageRowWidth * event.Width / 100.0f : event.Width * zoom)
					: image.Width > 0 ? image.Width : std::min(240.0f * zoom, imageRowWidth);
				float height = event.Height > 0 ? event.Height * zoom : image.Width > 0 ? width * image.Height / image.Width : width * 0.5625f;
				if (event.Width == 0 && event.Height > 0 && image.Height > 0) width = height * image.Width / image.Height;
				const float scale = std::min(1.0f, imageRowWidth / std::max(1.0f, width));
				const ImVec2 size(std::max(1.0f, width * scale), std::max(1.0f, height * scale));
				const float gap = ImGui::GetStyle().ItemSpacing.x;
				if (imageRowUsed > 0 && imageRowUsed + gap + size.x <= imageRowWidth) {
					ImGui::SameLine(0, gap); imageRowUsed += gap;
				}
				else imageRowUsed = 0;
				if (image.Texture) ImGui::Image(static_cast<ImTextureID>(image.Texture), size,
					ImVec2(0, image.FlipY ? 1.0f : 0.0f), ImVec2(1, image.FlipY ? 0.0f : 1.0f));
				else {
					const ImVec2 pos = ImGui::GetCursorScreenPos();
					ImGui::Dummy(size);
					ImGui::GetWindowDrawList()->AddRect(pos, ImVec2(pos.x + size.x, pos.y + size.y), ImGui::GetColorU32(ImGuiCol_Border));
					const char* status = event.Text.empty() ? "Image source is missing" : path.empty() ? "Remote images are not supported"
						: image.Failed ? "Image could not be loaded" : "Loading image...";
					ImGui::RenderTextClipped(ImVec2(pos.x + 4, pos.y + 4), ImVec2(pos.x + size.x - 4, pos.y + size.y - 4), status, nullptr, nullptr);
				}
				if (ImGui::IsItemHovered()) EditorRuntime::ShowTooltip(event.Alt + "\n" + event.Text);
				imageRowUsed += size.x;
				continue;
			}
			if (event.Kind == EventKind::DetailsOpen) {
				separate();
				ImGui::PushID(static_cast<int>(eventIndex));
				const std::string label = (event.Text.empty() ? "Details" : event.Text) + "###Details";
				const bool open = EditorUI::BeginFoldout(label.c_str(), ImGuiTreeNodeFlags_CollapsingHeader
					| (event.Type ? ImGuiTreeNodeFlags_DefaultOpen : 0));
				ImGui::PopID();
				if (open) ImGui::Indent();
				else eventIndex = event.Value;
				continue;
			}
			if (event.Kind == EventKind::DetailsClose) { ImGui::Unindent(); separate(); EditorUI::EndFoldout(); continue; }
			if (event.Kind == EventKind::Break) { if (sameLine || imageRowUsed > 0) separate(); continue; }
			if (event.Kind == EventKind::Text) {
				imageRowUsed = 0;
				if (event.Type == MD_TEXT_BR) { if (!sameLine) ImGui::NewLine(); sameLine = false; }
				else if (codeBlock) ImGui::TextUnformatted(event.Text.data(), event.Text.data() + event.Text.size());
				else DrawText(event.Text, style, sameLine);
				continue;
			}
			if (event.Kind == EventKind::EnterSpan || event.Kind == EventKind::LeaveSpan) {
				const int delta = event.Kind == EventKind::EnterSpan ? 1 : -1;
				switch (event.Type) {
				case MD_SPAN_STRONG: style.Bold += delta; break;
				case MD_SPAN_EM: style.Italic += delta; break;
				case MD_SPAN_DEL: style.Strike += delta; break;
				case MD_SPAN_CODE: style.Code += delta; break;
				case MD_SPAN_A: style.Link = delta > 0 ? event.Text : ""; break;
				default: break;
				}
				continue;
			}
			if (event.Kind == EventKind::EnterBlock) {
				switch (event.Type) {
				case MD_BLOCK_P: if (sameLine) separate(); break;
				case MD_BLOCK_H:
					separate();
					ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * (1.0f + (7 - event.Value) * 0.1f));
					++style.Bold; break;
				case MD_BLOCK_QUOTE: separate(); ImGui::Indent(); ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled)); break;
				case MD_BLOCK_UL: case MD_BLOCK_OL:
					separate(); lists.emplace_back(event.Type == MD_BLOCK_OL, event.Value); ImGui::Indent(); break;
				case MD_BLOCK_LI:
					sameLine = false;
					if (event.Value) {
						bool checked = event.Value == 2;
						ImGui::PushID(id++);
						ImGui::BeginDisabled(); ImGui::Checkbox("##task", &checked); ImGui::EndDisabled();
						ImGui::PopID();
					}
					else if (!lists.empty() && lists.back().first) ImGui::Text("%u.", lists.back().second++);
					else ImGui::Bullet();
					ImGui::SameLine(); ImGui::BeginGroup(); break;
				case MD_BLOCK_HR: separate(); ImGui::Separator(); break;
				case MD_BLOCK_CODE:
					separate(); ImGui::PushID(id++);
					ImGui::BeginChild("Code", ImVec2(0, 0), ImGuiChildFlags_AutoResizeY | ImGuiChildFlags_Borders, ImGuiWindowFlags_HorizontalScrollbar);
					codeBlock = true; break;
				case MD_BLOCK_TABLE:
					separate(); ImGui::PushID(id++);
					table = event.Value <= 64 && ImGui::BeginTable("Table", static_cast<int>(event.Value), ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchSame);
					break;
				case MD_BLOCK_THEAD: tableHeader = true; ++style.Bold; break;
				case MD_BLOCK_TR: sameLine = false; if (table) ImGui::TableNextRow(tableHeader ? ImGuiTableRowFlags_Headers : 0); break;
				case MD_BLOCK_TH: case MD_BLOCK_TD: sameLine = false; if (table) ImGui::TableNextColumn(); break;
				default: break;
				}
			}
			else {
				switch (event.Type) {
				case MD_BLOCK_H: ImGui::PopFont(); --style.Bold; separate(); break;
				case MD_BLOCK_P: separate(); break;
				case MD_BLOCK_QUOTE: ImGui::PopStyleColor(); ImGui::Unindent(); separate(); break;
				case MD_BLOCK_UL: case MD_BLOCK_OL: ImGui::Unindent(); lists.pop_back(); separate(); break;
				case MD_BLOCK_LI: ImGui::EndGroup(); sameLine = false; break;
				case MD_BLOCK_CODE: ImGui::EndChild(); ImGui::PopID(); codeBlock = false; separate(); break;
				case MD_BLOCK_TABLE: if (table) ImGui::EndTable(); ImGui::PopID(); table = false; separate(); break;
				case MD_BLOCK_THEAD: tableHeader = false; --style.Bold; break;
				default: break;
				}
			}
		}
		ImGui::PopStyleVar();
	}
}
