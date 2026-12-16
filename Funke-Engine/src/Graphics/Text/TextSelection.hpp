#pragma once

#include "Graphics/Text/TextShaping.hpp"

namespace Funke::TextShaping {

	// A single drawing pass over one selection. The text and the font's shape cache
	// must stay unchanged until the last line has been measured.
	class FUNKE_API SelectionMetrics {
	public:
		struct Line {
			float Width;
			float EndCaretX;
		};

		SelectionMetrics(const Font& font, std::string_view text, float letterSpacing, bool bold, TextDirection direction);
		Line Measure(LineRange line, size_t begin, size_t end, std::vector<std::pair<float, float>>& spans) const;

	private:
		const Font& m_Font;
		std::string_view m_Text;
		const ShapedText& m_Shaped;
		float m_LetterSpacing;
		bool m_Bold;
		std::vector<uint32_t> m_Boundaries;
	};
}
