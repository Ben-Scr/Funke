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
		// For passes that restyle a built tree before Submit (such as Kit::Liquefy).
		std::span<Widget> MutableNodes() { return m_Widgets; }
		std::string_view Labels() const { return m_Text; }
		size_t Count() const { return m_Widgets.size(); }

		// The hint is a text field's placeholder, shown while it is empty.
		WidgetTree& Add(Widget widget, std::string_view text = {}, std::string_view accessibleName = {}, std::string_view hint = {}) {
			if (text.size() + accessibleName.size() + hint.size() > UINT32_MAX - m_Text.size())
				throw std::length_error("Widget text exceeds 4 GiB");
			widget.TextOffset = uint32_t(m_Text.size());
			widget.TextLength = uint32_t(text.size());
			m_Text.append(text);
			widget.NameOffset = uint32_t(m_Text.size());
			widget.NameLength = uint32_t(accessibleName.size());
			m_Text.append(accessibleName);
			widget.HintOffset = uint32_t(m_Text.size());
			widget.HintLength = uint32_t(hint.size());
			m_Text.append(hint);
			m_Widgets.push_back(widget);
			return *this;
		}

		template<class TBuild>
		WidgetTree& VirtualList(Widget viewport, Key content, Key firstRow, uint32_t count,
			float height, float offset, TBuild build, uint32_t overscan = 2) {
			ListRange range;
			const bool horizontal = viewport.Options & Horizontal;
			if (viewport.Type != Kind::Scroll || viewport.Padding || !firstRow || count > UINT64_MAX - firstRow
				|| !GetListRange(horizontal ? viewport.Width : viewport.Height, offset, count, height, overscan, range))
				throw std::invalid_argument("Invalid virtual list geometry or keys");
			Add(viewport);
			if (!count) return *this;
			Widget stack{ .Id = content, .Parent = viewport.Id, .Type = Kind::Stack };
			(horizontal ? stack.Width : stack.Height) = range.ContentHeight;
			Add(stack);
			for (auto i = range.First; i < range.End; ++i) {
				Widget row{ .Id = firstRow + i, .Parent = content, .Type = Kind::Box };
				(horizontal ? row.Width : row.Height) = height;
				(horizontal ? row.X : row.Y) = i * height;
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
