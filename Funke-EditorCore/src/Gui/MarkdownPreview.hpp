#pragma once

#include <chrono>
#include <filesystem>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Funke {

	class MarkdownPreview {
	public:
		bool SetText(std::string_view text, const std::filesystem::path& path = {});

		enum class EventKind { EnterBlock, LeaveBlock, EnterSpan, LeaveSpan, Text, Image, Break, DetailsOpen, DetailsClose };
		struct Event {
			EventKind Kind;
			int Type;
			unsigned Value = 0;
			std::string Text;
			std::string Alt;
			float Width = 0;
			float Height = 0;
			bool WidthPercent = false;
		};

		const auto& Events() const { return m_Events; }
		const auto& Error() const { return m_Error; }
		static std::filesystem::path ResolveImagePath(const std::filesystem::path& document, std::string_view source);
		void Refresh(const std::filesystem::path& path);
	private:
		void NormalizeImagesAndHtml();
		std::vector<Event> m_Events;
		std::filesystem::path m_Path;
		std::filesystem::file_time_type m_WriteTime{};
		std::uintmax_t m_Size = 0;
		std::chrono::steady_clock::time_point m_NextCheck{};
		std::string m_Error;
	};
}
