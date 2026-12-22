#include <doctest/doctest.h>
#include "Gui/MarkdownPreview.hpp"

using namespace Funke;

TEST_CASE("MarkdownPreview bounds input and accepts empty and incomplete documents") {
	MarkdownPreview preview;
	CHECK(preview.SetText(""));
	CHECK(preview.SetText("\xef\xbb\xbf# UTF-8 heading\r\n\r\nText"));
	CHECK(preview.SetText("**unfinished [link](\n```cpp\nno closing fence"));
	CHECK_FALSE(preview.SetText(std::string(1024 * 1024 + 1, 'x')));
	CHECK(preview.SetText("# Recovered"));
}
