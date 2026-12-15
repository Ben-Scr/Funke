#pragma once
#include "FunkeUI.hpp"
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

namespace Funke::UI {
	struct ListRange {
		uint32_t First = 0, End = 0;
		float ContentHeight = 0;
	};

	// End is exclusive. Supply the scroll event's offset, in surface pixels.
	FUNKE_UI_API bool GetListRange(float viewportHeight, float offset, uint32_t count,
		float rowHeight, uint32_t overscan, ListRange& out);

	class WidgetTree {
	public:
		void Clear() { m_Widgets.clear(); m_Text.clear(); }
		std::span<const Widget> Nodes() const { return m_Widgets; }
		std::string_view Labels() const { return m_Text; }
		size_t Count() const { return m_Widgets.size(); }

		WidgetTree& Add(Widget widget, std::string_view text = {}) {
			if (text.size() > UINT32_MAX - m_Text.size()) throw std::length_error("Widget text exceeds 4 GiB");
			widget.TextOffset = uint32_t(m_Text.size());
			widget.TextLength = uint32_t(text.size());
			m_Text.append(text);
			m_Widgets.push_back(widget);
			return *this;
		}

		template<class TBuild>
		WidgetTree& VirtualList(Widget viewport, Key content, Key firstRow, uint32_t count,
			float height, float offset, TBuild build, uint32_t overscan = 2) {
			ListRange range;
			if (viewport.Type != Kind::Scroll || viewport.Padding || !firstRow || count > UINT64_MAX - firstRow
				|| !GetListRange(viewport.Height, offset, count, height, overscan, range))
				throw std::invalid_argument("Invalid virtual list geometry or keys");
			Add(viewport);
			if (!count) return *this;
			Add({ .Id = content, .Parent = viewport.Id, .Type = Kind::Stack, .Height = range.ContentHeight });
			for (auto i = range.First; i < range.End; ++i) {
				Widget row{ .Id = firstRow + i, .Parent = content, .Type = Kind::Box, .Height = height, .Y = i * height };
				build(*this, i, row);
			}
			return *this;
		}

		bool Submit(Document& document) const { return document.Submit(m_Widgets, m_Text); }

	private:
		std::vector<Widget> m_Widgets;
		std::string m_Text;
	};
}
