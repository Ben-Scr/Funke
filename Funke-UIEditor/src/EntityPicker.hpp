#pragma once
#include "Panels.hpp"
#include <algorithm>
#include <cctype>

namespace Funke::UIEditor {
	// Scene references use persistent IDs. Filtering runs over every eligible
	// entity, while only one page of rows needs keys in the Inspector.
	class EntityPicker {
		static constexpr Key k_Box = k_InspectorFirst + 110, k_First = k_Box + 20;
		static constexpr size_t k_Page = 12;
		struct Item {
			uint64_t Id;
			std::string Name, Search;
		};
		ShellHost& m_Host;
		Kit::SearchField m_Search{ k_Box + 1 };
		std::vector<Item> m_Items;
		std::vector<size_t> m_Matches;
		std::function<void(uint64_t)> m_Choose;
		size_t m_Selected = 0;
		bool m_Focus = false;

		static std::string Lower(std::string text) {
			for (auto& ch : text) ch = char(std::tolower(static_cast<unsigned char>(ch)));
			return text;
		}

		void Filter() {
			m_Matches.clear();
			const auto query = Lower(m_Search.Text);
			for (size_t i = 0; i < m_Items.size(); ++i)
				if (m_Items[i].Search.find(query) != std::string::npos) m_Matches.push_back(i);
			m_Selected = 0;
			m_Host.Invalidate();
		}

		void Choose(size_t row) {
			if (!m_Choose || row >= m_Matches.size()) return;
			const uint64_t id = m_Items[m_Matches[row]].Id;
			auto choose = std::move(m_Choose);
			Close();
			choose(id);
		}

		void Move(int step) {
			if (m_Matches.empty()) return;
			m_Selected = size_t(std::clamp(int(m_Selected) + step, 0, int(m_Matches.size()) - 1));
			m_Host.Invalidate();
		}

	public:
		explicit EntityPicker(ShellHost& host) : m_Host(host) {
			m_Search.Placeholder = "Search entities by name or ID";
			m_Search.Height = 32;
			m_Search.FontSize = 15;
			m_Search.TextChanged = [this](const std::string&) { Filter(); };
			m_Search.Submitted = [this](const std::string&) { Choose(m_Selected); };
		}

		void Add(uint64_t id, std::string name) {
			auto search = Lower(name) + " " + std::to_string(id);
			m_Items.push_back({ id, std::move(name), std::move(search) });
		}

		void Open(uint64_t current, std::function<void(uint64_t)> choose) {
			m_Choose = std::move(choose);
			std::sort(m_Items.begin() + 1, m_Items.end(), [](const Item& a, const Item& b) { return a.Search < b.Search; });
			m_Search.Text.clear();
			Filter();
			for (size_t i = 0; i < m_Items.size(); ++i) if (m_Items[i].Id == current) m_Selected = i;
			m_Focus = true;
		}

		void Close() {
			m_Choose = {};
			m_Items.clear();
			m_Matches.clear();
			m_Focus = false;
			m_Host.Invalidate();
		}

		void Focus(UI::Document& document) {
			if (m_Focus) { document.SetFocus(m_Search.FieldKey()); m_Focus = false; }
		}

		void HandleKeys(const Kit::Keys& keys) {
			if (!m_Choose) return;
			if (keys.WasPressed(Kit::KeyCode::Escape)) Close();
			else if (keys.WasPressed(Kit::KeyCode::Down)) Move(1);
			else if (keys.WasPressed(Kit::KeyCode::Up)) Move(-1);
		}

		bool HandleEvent(UI::Document& document, const UI::Event& e) {
			if (!m_Choose) return false;
			if (m_Search.HandleEvent(document, e)) return true;
			if (e.Id == k_Box && e.Type == UI::EventType::Cancel) { Close(); return true; }
			if (e.Type != UI::EventType::Click) return false;
			if (e.Id == k_Box + 10) Move(-int(k_Page));
			else if (e.Id == k_Box + 11) Move(int(k_Page));
			else if (e.Id >= k_First && e.Id < k_First + k_Page) Choose(m_Selected / k_Page * k_Page + size_t(e.Id - k_First));
			else return false;
			return true;
		}

		void Build(UI::WidgetTree& tree, Key overlay) {
			if (!m_Choose) return;
			using namespace UI;
			const auto& p = m_Host.Palette();
			const size_t start = m_Selected / k_Page * k_Page;
			const size_t end = std::min(start + k_Page, m_Matches.size());
			auto box = MakeWidget(k_Box, overlay, Kind::Column);
			box.WidthPercent = 90;
			box.MaxWidth = 414;
			box.Height = -1;
			box.AlignX = .5f;
			// Filtering changes the height. Keep the search box fixed under the pointer.
			box.Y = 54;
			box.Options = Popover | BlockPointer;
			box.Background = p.Popup;
			box.BorderColor = p.Border;
			box.BorderWidth = 1;
			box.Padding = 12;
			box.Radius = 4;
			box.Gap = 3;
			box.ShadowColor = p.Shadow;
			box.ShadowBlur = 20;
			box.ShadowY = 5;
			box.ZIndex = 3500;
			tree.Add(box, {}, "Select Entity");
			auto bar = MakeWidget(k_Box + 9, k_Box, Kind::Row);
			bar.Height = 29;
			bar.Gap = 6;
			tree.Add(bar);
			auto title = MakeLabel(k_Box + 12, bar.Id, p.Text, 15);
			title.Width = 0;
			tree.Add(title, "Select Entity");
			if (m_Matches.size() > k_Page) {
				auto pages = MakeLabel(k_Box + 13, bar.Id, p.MutedText, 14);
				tree.Add(pages, std::to_string(1 + start / k_Page) + " / " + std::to_string((m_Matches.size() + k_Page - 1) / k_Page));
				for (int i = 0; i < 2; ++i) {
					auto b = MakeWidget(k_Box + 10 + i, bar.Id, Kind::Button);
					b.Width = 32;
					b.Foreground = p.Text;
					b.Background = p.Surface;
					b.Radius = 4;
					if (i ? end == m_Matches.size() : !start) b.Options |= Disabled;
					tree.Add(b, i ? ">" : "<", i ? "Next page" : "Previous page");
				}
			}
			m_Search.Apply(p);
			m_Search.Build(tree, k_Box);
			if (m_Matches.empty()) tree.Add(MakeLabel(k_Box + 14, k_Box, p.MutedText, 15), "No matching entities");
			for (size_t i = start; i < end; ++i) {
				const auto& item = m_Items[m_Matches[i]];
				auto b = MakeWidget(k_First + i - start, k_Box, Kind::Button);
				b.Height = 29;
				b.Radius = 4;
				b.Background = i == m_Selected ? p.Highlight : p.Popup;
				b.Foreground = p.Text;
				b.BorderWidth = -1;
				b.Align = TextAlign::Left;
				b.Padding = 7;
				b.FontSize = 15;
				b.Overflow = TextOverflow::Ellipsis;
				tree.Add(b, item.Name, {}, item.Id ? item.Name + "  #" + std::to_string(item.Id) : item.Name);
			}
		}
	};
}
