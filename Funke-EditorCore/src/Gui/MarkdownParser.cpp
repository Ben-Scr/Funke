#include "Gui/MarkdownPreview.hpp"
#include "Utils/CharConv.hpp"
#include "Utils/StringHelper.hpp"
#include <md4c.h>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <cmath>
#include <fstream>
#include <unordered_map>

namespace Funke {
	namespace {
		constexpr size_t k_MaxPreviewBytes = 1024 * 1024;

		std::string DecodeEntity(std::string_view text) {
			if (text == "&amp;") return "&";
			if (text == "&lt;") return "<";
			if (text == "&gt;") return ">";
			if (text == "&quot;") return "\"";
			if (text == "&apos;") return "'";
			if (text == "&nbsp;") return "\xc2\xa0";
			if (text.size() > 3 && text[1] == '#') {
				const bool hex = text[2] == 'x' || text[2] == 'X';
				unsigned codepoint = 0;
				const char* end = text.data() + text.size() - 1;
				const auto result = std::from_chars(text.data() + (hex ? 3 : 2), end, codepoint, hex ? 16 : 10);
				if (result.ec == std::errc{} && result.ptr == end) {
					if (codepoint == 0 || codepoint > 0x10ffff || (codepoint >= 0xd800 && codepoint <= 0xdfff)) codepoint = 0xfffd;
					if (codepoint < 0x80) return std::string(1, char(codepoint));
					const int extra = codepoint < 0x800 ? 1 : codepoint < 0x10000 ? 2 : 3;
					std::string utf8(1, char((extra == 1 ? 0xc0 : extra == 2 ? 0xe0 : 0xf0) | (codepoint >> (6 * extra))));
					for (int n = extra - 1; n >= 0; --n) utf8 += char(0x80 | ((codepoint >> (6 * n)) & 63));
					return utf8;
				}
			}
			return std::string(text);
		}

		std::string DecodeEntities(std::string_view text) {
			std::string result;
			for (size_t i = 0; i < text.size();) {
				const size_t end = text[i] == '&' ? text.find(';', i) : std::string_view::npos;
				if (end != std::string_view::npos && end - i < 50) {
					result += DecodeEntity(text.substr(i, end - i + 1));
					i = end + 1;
				}
				else result += text[i++];
			}
			return result;
		}

		struct HtmlTag {
			std::string Name;
			bool Closing = false;
			std::unordered_map<std::string, std::string> Attributes;
		};

		HtmlTag ParseTag(std::string_view text) {
			HtmlTag tag;
			size_t i = 0;
			const auto skipSpaces = [&]() { while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i]))) ++i; };
			skipSpaces();
			if (i < text.size() && text[i] == '/') { tag.Closing = true; ++i; }
			const size_t nameStart = i;
			while (i < text.size() && std::isalnum(static_cast<unsigned char>(text[i]))) ++i;
			tag.Name = StringHelper::ToLower(text.substr(nameStart, i - nameStart));
			while (i < text.size()) {
				skipSpaces();
				if (i == text.size() || text[i] == '/') break;
				const size_t start = i;
				while (i < text.size() && !std::isspace(static_cast<unsigned char>(text[i])) && text[i] != '=') ++i;
				std::string name = StringHelper::ToLower(text.substr(start, i - start));
				skipSpaces();
				std::string value;
				if (i < text.size() && text[i] == '=') {
					++i; skipSpaces();
					const char quote = i < text.size() && (text[i] == '\'' || text[i] == '"') ? text[i++] : 0;
					const size_t valueStart = i;
					while (i < text.size() && (quote ? text[i] != quote : !std::isspace(static_cast<unsigned char>(text[i])))) ++i;
					value = DecodeEntities(text.substr(valueStart, i - valueStart));
					if (quote && i < text.size()) ++i;
				}
				tag.Attributes[std::move(name)] = std::move(value);
			}
			return tag;
		}

		float ParseDimension(std::string_view text, bool& percent) {
			percent = text.ends_with('%');
			if (percent) text.remove_suffix(1);
			float value = 0;
			const auto parsed = CharConv::ParseFloat(text.data(), text.data() + text.size(), value);
			return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size() && std::isfinite(value) && value > 0
				? std::min(value, percent ? 100.0f : 8192.0f) : 0;
		}

	}
	std::filesystem::path MarkdownPreview::ResolveImagePath(const std::filesystem::path& document, std::string_view source) {
			if (source.empty() || source.starts_with("//")) return {};
			const size_t colon = source.find(':');
			if (colon != std::string_view::npos && colon != 1) return {};
			source = source.substr(0, source.find_first_of("?#"));
			std::string decoded;
			for (size_t i = 0; i < source.size(); ++i) {
				unsigned value = 0;
				if (source[i] == '%' && i + 2 < source.size()) {
					const auto result = std::from_chars(source.data() + i + 1, source.data() + i + 3, value, 16);
					if (result.ec == std::errc{} && result.ptr == source.data() + i + 3 && value != 0) {
						decoded += static_cast<char>(value); i += 2; continue;
					}
				}
				decoded += source[i];
			}
			const std::filesystem::path path(std::u8string(decoded.begin(), decoded.end()));
			return (path.is_absolute() ? path : document.parent_path() / path).lexically_normal();
		}

	bool MarkdownPreview::SetText(std::string_view text, const std::filesystem::path& path) {
		m_Path = path;
		m_Events.clear();
		m_Error.clear();
		if (text.size() > k_MaxPreviewBytes) {
			m_Error = "Markdown preview is limited to 1 MB.";
			return false;
		}
		if (text.starts_with("\xef\xbb\xbf")) text.remove_prefix(3);
		MD_PARSER parser{};
		parser.flags = MD_FLAG_COLLAPSEWHITESPACE | MD_FLAG_TABLES | MD_FLAG_TASKLISTS | MD_FLAG_STRIKETHROUGH;
		parser.enter_block = [](MD_BLOCKTYPE type, void* detail, void* user) {
			Event event{ EventKind::EnterBlock, type };
			if (type == MD_BLOCK_H) event.Value = static_cast<MD_BLOCK_H_DETAIL*>(detail)->level;
			if (type == MD_BLOCK_OL) event.Value = static_cast<MD_BLOCK_OL_DETAIL*>(detail)->start;
			if (type == MD_BLOCK_TABLE) event.Value = static_cast<MD_BLOCK_TABLE_DETAIL*>(detail)->col_count;
			if (type == MD_BLOCK_TH || type == MD_BLOCK_TD) event.Value = static_cast<MD_BLOCK_TD_DETAIL*>(detail)->align;
			if (type == MD_BLOCK_LI) {
				const auto& item = *static_cast<MD_BLOCK_LI_DETAIL*>(detail);
				if (item.is_task) event.Value = item.task_mark == ' ' ? 1 : 2;
			}
			static_cast<MarkdownPreview*>(user)->m_Events.push_back(std::move(event));
			return 0;
		};
		parser.leave_block = [](MD_BLOCKTYPE type, void*, void* user) {
			static_cast<MarkdownPreview*>(user)->m_Events.push_back({ EventKind::LeaveBlock, type }); return 0;
		};
		parser.enter_span = [](MD_SPANTYPE type, void* detail, void* user) {
			Event event{ EventKind::EnterSpan, type };
			if (type == MD_SPAN_A) {
				const auto& href = static_cast<MD_SPAN_A_DETAIL*>(detail)->href;
				event.Text.assign(href.text, href.size);
			}
			if (type == MD_SPAN_IMG) {
				const auto& src = static_cast<MD_SPAN_IMG_DETAIL*>(detail)->src;
				event.Text = DecodeEntities(std::string_view(src.text, src.size));
			}
			static_cast<MarkdownPreview*>(user)->m_Events.push_back(std::move(event)); return 0;
		};
		parser.leave_span = [](MD_SPANTYPE type, void*, void* user) {
			static_cast<MarkdownPreview*>(user)->m_Events.push_back({ EventKind::LeaveSpan, type }); return 0;
		};
		parser.text = [](MD_TEXTTYPE type, const MD_CHAR* data, MD_SIZE size, void* user) {
			std::string value(data, size);
			if (type == MD_TEXT_ENTITY) value = DecodeEntity(value);
			if (type == MD_TEXT_NULLCHAR) value = "\xef\xbf\xbd";
			if (type == MD_TEXT_SOFTBR) value = " ";
			auto& events = static_cast<MarkdownPreview*>(user)->m_Events;
			if (type != MD_TEXT_BR && !events.empty() && events.back().Kind == EventKind::Text && events.back().Type == type)
				events.back().Text += value;
			else
				events.push_back({ EventKind::Text, type, 0, std::move(value) });
			return 0;
		};
		if (md_parse(text.data(), static_cast<MD_SIZE>(text.size()), &parser, this) != 0) {
			m_Events.clear();
			m_Error = "Markdown preview could not be parsed.";
			return false;
		}
		NormalizeImagesAndHtml();
		return true;
	}

	void MarkdownPreview::NormalizeImagesAndHtml() {
		std::vector<Event> events;
		std::vector<size_t> details;
		bool summary = false;
		const auto appendText = [&](std::string_view text) {
			if (summary && !details.empty()) events[details.back()].Text += DecodeEntities(text);
			else if (text.find_first_not_of(" \t\r\n") != std::string_view::npos)
				events.push_back({ EventKind::Text, MD_TEXT_NORMAL, 0, DecodeEntities(text) });
		};
		for (size_t index = 0; index < m_Events.size(); ++index) {
			auto& event = m_Events[index];
			if (event.Kind == EventKind::EnterSpan && event.Type == MD_SPAN_IMG) {
				Event image{ EventKind::Image, 0, 0, std::move(event.Text) };
				int depth = 1;
				while (++index < m_Events.size()) {
					const auto& child = m_Events[index];
					if (child.Kind == EventKind::EnterSpan && child.Type == MD_SPAN_IMG) ++depth;
					if (child.Kind == EventKind::LeaveSpan && child.Type == MD_SPAN_IMG && --depth == 0) break;
					if (child.Kind == EventKind::Text) image.Alt += child.Text;
				}
				events.push_back(std::move(image));
				continue;
			}
			if (event.Kind != EventKind::Text || event.Type != MD_TEXT_HTML) {
				events.push_back(std::move(event)); continue;
			}
			std::string_view html = event.Text;
			while (!html.empty()) {
				const size_t start = html.find('<');
				appendText(html.substr(0, start));
				if (start == std::string_view::npos) break;
				html.remove_prefix(start);
				if (html.starts_with("<!--")) {
					const size_t end = html.find("-->");
					if (end == std::string_view::npos) break;
					html.remove_prefix(end + 3); continue;
				}
				char quote = 0;
				size_t end = 1;
				for (; end < html.size(); ++end) {
					if (quote) { if (html[end] == quote) quote = 0; }
					else if (html[end] == '\'' || html[end] == '"') quote = html[end];
					else if (html[end] == '>') break;
				}
				if (end == html.size()) { appendText(html); break; }
				auto tag = ParseTag(html.substr(1, end - 1));
				if (tag.Name == "img" && !tag.Closing) {
					Event image{ EventKind::Image, 0, 0, tag.Attributes["src"], tag.Attributes["alt"] };
					image.Width = ParseDimension(tag.Attributes["width"], image.WidthPercent);
					bool percent = false;
					image.Height = ParseDimension(tag.Attributes["height"], percent);
					if (percent) image.Height = 0;
					events.push_back(std::move(image));
				}
				else if (tag.Name == "details") {
					summary = false;
					if (!tag.Closing) {
						details.push_back(events.size());
						events.push_back({ EventKind::DetailsOpen, tag.Attributes.contains("open") ? 1 : 0 });
					}
					else if (!details.empty()) {
						events[details.back()].Value = static_cast<unsigned>(events.size());
						details.pop_back(); events.push_back({ EventKind::DetailsClose, 0 });
					}
				}
				else if (tag.Name == "summary") summary = !tag.Closing;
				else if (!summary && (tag.Name == "p" || tag.Name == "div" || tag.Name == "br")) events.push_back({ EventKind::Break, 0 });
				else if (!summary) appendText(html.substr(0, end + 1));
				html.remove_prefix(end + 1);
			}
		}
		while (!details.empty()) {
			events[details.back()].Value = static_cast<unsigned>(events.size());
			details.pop_back(); events.push_back({ EventKind::DetailsClose, 0 });
		}
		m_Events = std::move(events);
	}

	void MarkdownPreview::Refresh(const std::filesystem::path& path) {
		const auto now = std::chrono::steady_clock::now();
		const bool changedPath = path != m_Path;
		if (!changedPath && now < m_NextCheck) return;
		m_NextCheck = now + std::chrono::milliseconds(500);
		std::error_code error;
		const auto stamp = std::filesystem::last_write_time(path, error);
		const auto size = error ? 0 : std::filesystem::file_size(path, error);
		if (!changedPath && !error && m_Error.empty() && stamp == m_WriteTime && size == m_Size) return;
		m_Path = path;
		m_WriteTime = stamp;
		m_Size = size;
		m_Events.clear();
		m_Error.clear();
		if (error) { m_Error = "Markdown file could not be read."; return; }
		if (size > k_MaxPreviewBytes) { m_Error = "Markdown preview is limited to 1 MB."; return; }
		std::ifstream stream(path, std::ios::binary);
		std::string text(static_cast<size_t>(size), '\0');
		if (!stream || (size && !stream.read(text.data(), static_cast<std::streamsize>(size)))) {
			m_Error = "Markdown file could not be read."; return;
		}
		SetText(text, path);
	}

}
