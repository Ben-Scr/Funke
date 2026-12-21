#pragma once
#include "EditorIcons.hpp"
#include "Gui/MarkdownPreview.hpp"
#include <md4c.h>

namespace Funke::UIEditor {
	inline std::string MarkdownAsset(MarkdownPreview& document, const std::filesystem::path& path) {
		document.Refresh(path);
		if (!document.Error().empty()) return document.Error();
		std::string text;
		auto escape = [&](std::string_view value) {
			for (char ch : value) {
				if (ch == '<') text += "&lt;";
				else if (ch == '>') text += "&gt;";
				else if (ch == '&') text += "&amp;";
				else text += ch;
			}
		};
		auto line = [&] { if (!text.empty() && text.back() != '\n') text += '\n'; };
		std::vector<unsigned> lists;
		std::vector<std::string> closing;
		using K = MarkdownPreview::EventKind;
		for (const auto& event : document.Events()) {
			switch (event.Kind) {
			case K::EnterBlock:
				if (event.Type == MD_BLOCK_TD || event.Type == MD_BLOCK_TH) { text += "   "; break; }
				if (event.Type != MD_BLOCK_P || lists.empty()) line();
				switch (event.Type) {
				case MD_BLOCK_H: text += "<h" + std::to_string(std::clamp(event.Value, 1u, 3u)) + ">"; break;
				case MD_BLOCK_QUOTE: text += "  |  "; break;
				case MD_BLOCK_HR: text += "________________________"; break;
				case MD_BLOCK_OL: lists.push_back(event.Value); break;
				case MD_BLOCK_UL: lists.push_back(0); break;
				case MD_BLOCK_LI:
					text.append(lists.size() * 2, ' ');
					if (event.Value) text += event.Value == 2 ? "[x] " : "[ ] ";
					else if (!lists.empty() && lists.back()) text += std::to_string(lists.back()++) + ". ";
					else text += "\xe2\x80\xa2 ";
					break;
				case MD_BLOCK_CODE: text += "<mark=#80808044>"; break;
				}
				break;
			case K::LeaveBlock:
				if (event.Type == MD_BLOCK_UL || event.Type == MD_BLOCK_OL) { if (!lists.empty()) lists.pop_back(); }
				if (event.Type == MD_BLOCK_H) {
					const auto i = text.rfind("<h");
					if (i != std::string::npos) text += "</" + text.substr(i + 1, 3);
				}
				if (event.Type == MD_BLOCK_CODE) text += "</mark>";
				if (event.Type != MD_BLOCK_TD && event.Type != MD_BLOCK_TH) line();
				if (event.Type == MD_BLOCK_P && lists.empty()) text += '\n';
				break;
			case K::EnterSpan: {
				std::string tag;
				switch (event.Type) {
				case MD_SPAN_STRONG: tag = "b"; break;
				case MD_SPAN_EM: tag = "i"; break;
				case MD_SPAN_DEL: tag = "s"; break;
				case MD_SPAN_CODE: tag = "mark=#80808044"; break;
				case MD_SPAN_A:
					if ((event.Text.starts_with("https://") || event.Text.starts_with("http://"))
						&& event.Text.find_first_of("<> \r\n\"") == std::string::npos) tag = "link=" + event.Text;
					else tag = "u";
					break;
				}
				if (!tag.empty()) text += "<" + tag + ">";
				closing.push_back(tag.empty() ? "" : "</" + tag.substr(0, tag.find('=')) + ">");
				break;
			}
			case K::LeaveSpan: if (!closing.empty()) { text += closing.back(); closing.pop_back(); } break;
			case K::Image: {
				const auto file = MarkdownPreview::ResolveImagePath(path, event.Text);
				int w = 0, h = 0;
				const auto image = file.empty() ? 0 : EditorIcons::Thumbnail(file, 256, &w, &h);
				if (image && w > 0 && h > 0) {
					const float width = std::min(256.f, event.Width > 0 ? event.Width * (event.WidthPercent ? 2.56f : 1.f) : float(w));
					text += "<img=" + std::to_string(image) + " w=" + std::to_string(width) + " h=" + std::to_string(width * h / w) + ">";
				} else escape(event.Alt.empty() ? event.Text : event.Alt);
				break;
			}
			case K::Text: escape(event.Text); break;
			case K::Break: text += '\n'; break;
			case K::DetailsOpen: line(); text += "<b>"; escape(event.Text); text += "</b>\n"; break;
			case K::DetailsClose: line(); break;
			}
		}
		return text;
	}
}
