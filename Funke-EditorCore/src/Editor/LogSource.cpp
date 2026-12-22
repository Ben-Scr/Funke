#include "pch.hpp"
#include "Editor/LogSource.hpp"
#include "Editor/ExternalEditor.hpp"
#include "Editor/ExternalEditorProjectContext.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <filesystem>
#include <limits>
#include <unordered_map>
#include <vector>

namespace Funke::LogSource {
	namespace {
		bool IsLineBoundary(std::string_view text, size_t pos) {
			return pos == std::string_view::npos
				|| pos >= text.size()
				|| text[pos] == '\n'
				|| text[pos] == '\r';
		}

		bool IsExtensionBoundary(std::string_view text, size_t pos) {
			if (pos >= text.size()) return true;
			const unsigned char c = static_cast<unsigned char>(text[pos]);
			return !std::isalnum(c) && text[pos] != '_';
		}

		bool StartsWithIgnoreCase(std::string_view text, size_t pos, std::string_view prefix) {
			if (pos + prefix.size() > text.size()) return false;
			for (size_t i = 0; i < prefix.size(); i++) {
				const unsigned char a = static_cast<unsigned char>(text[pos + i]);
				const unsigned char b = static_cast<unsigned char>(prefix[i]);
				if (std::tolower(a) != std::tolower(b)) {
					return false;
				}
			}
			return true;
		}

		void SkipWhitespace(std::string_view text, size_t& pos) {
			while (pos < text.size() && text[pos] != '\n' && text[pos] != '\r'
				&& std::isspace(static_cast<unsigned char>(text[pos]))) {
				pos++;
			}
		}

		bool ParsePositiveInt(std::string_view text, size_t& pos, int& outValue) {
			SkipWhitespace(text, pos);
			if (pos >= text.size() || !std::isdigit(static_cast<unsigned char>(text[pos]))) {
				return false;
			}

			int value = 0;
			while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos]))) {
				const int digit = text[pos] - '0';
				if (value > (std::numeric_limits<int>::max() - digit) / 10) return false;
				value = value * 10 + digit;
				pos++;
			}

			outValue = value;
			return value > 0;
		}

		bool TryParseLineNumber(std::string_view text, size_t pos, int& outLine, size_t* outEnd = nullptr) {
			if (pos < text.size() && (text[pos] == '"' || text[pos] == '\'')) ++pos;
			SkipWhitespace(text, pos);
			if (pos >= text.size() || IsLineBoundary(text, pos)) {
				return false;
			}

			if (text[pos] == '(') {
				pos++;
				if (!ParsePositiveInt(text, pos, outLine)) return false;
				if (pos < text.size() && text[pos] == ')') pos++;
				if (outEnd) *outEnd = pos;
				return true;
			}

			if (text[pos] == ':' || text[pos] == ',') {
				pos++;
				SkipWhitespace(text, pos);
			}

			if (StartsWithIgnoreCase(text, pos, "line")) {
				pos += 4;
				SkipWhitespace(text, pos);
			}

			if (!ParsePositiveInt(text, pos, outLine)) return false;
			if (outEnd) *outEnd = pos;
			return true;
		}

		std::string CanonicalFilePath(const std::filesystem::path& path) {
			std::error_code ec;
			if (!std::filesystem::is_regular_file(path, ec) || ec) {
				return {};
			}
			std::filesystem::path canonical = std::filesystem::weakly_canonical(path, ec);
			return Path::ToUtf8((ec ? path : canonical).lexically_normal().make_preferred());
		}

		std::string ResolveLogSourceFileUncached(std::string rawPath) {
			if (rawPath.rfind("file:///", 0) == 0) {
				rawPath.erase(0, 7);
#ifdef _WIN32
				if (rawPath.size() > 2 && rawPath[2] == ':') rawPath.erase(0, 1);
#endif
			}
			if (rawPath.empty()) {
				return {};
			}

			if (rawPath.starts_with("\\\\") || rawPath.starts_with("//") || rawPath.find('\0') != std::string::npos) return {};
			const auto sourcePath = Path::FromUtf8(rawPath);
			std::string extension = Path::ToUtf8(sourcePath.extension());
			std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char ch) { return char(std::tolower(ch)); });
			if (!ExternalEditor::IsScriptExtension(extension)) return {};
			std::vector<std::filesystem::path> candidates;
			if (sourcePath.is_absolute()) {
				candidates.push_back(sourcePath);
			}
			else {
				candidates.push_back(std::filesystem::current_path() / sourcePath);
				if (FunkeProject* project = ProjectManager::GetCurrentProject()) {
					if (!project->RootDirectory.empty()) candidates.emplace_back(Path::FromUtf8(project->RootDirectory) / sourcePath);
					if (!project->ScriptsDirectory.empty()) candidates.emplace_back(Path::FromUtf8(project->ScriptsDirectory) / sourcePath);
					if (!project->AssetsDirectory.empty()) candidates.emplace_back(Path::FromUtf8(project->AssetsDirectory) / sourcePath);
				}
			}

			// Native __FILE__ values can be relative to the project that compiled the translation unit.
			if (sourcePath.is_relative()) {
				const auto root = ExternalEditorDetail::EngineSourceRoot();
				if (!root.empty()) {
					candidates.push_back(root / sourcePath);
					for (const char* module : { "Funke-UIEditor", "Funke-EditorCore", "Funke-Engine", "Funke-Tooling" })
						candidates.push_back(root / module / sourcePath);
				}
			}
			for (const std::filesystem::path& candidate : candidates) {
				if (std::string resolved = CanonicalFilePath(candidate); !resolved.empty()) {
					return resolved;
				}
			}

			return {};
		}

		std::string ResolveLogSourceFile(const std::string& rawPath) {
			static thread_local std::unordered_map<std::string, std::string> cache;
			static thread_local std::string cachedRoot;
			static thread_local auto refreshed = std::chrono::steady_clock::now();
			const auto now = std::chrono::steady_clock::now();
			const auto* project = ProjectManager::GetCurrentProject();
			const std::string root = project ? project->RootDirectory : "";
			if (root != cachedRoot || now - refreshed > std::chrono::seconds(2) || cache.size() >= 1024) {
				cache.clear();
				cachedRoot = root;
				refreshed = now;
			}
			if (const auto found = cache.find(rawPath); found != cache.end()) return found->second;
			return cache.emplace(rawPath, ResolveLogSourceFileUncached(rawPath)).first->second;
		}

		std::string ExtractRawSourcePath(std::string_view message, size_t extStart, size_t extEnd, size_t* outPathStart = nullptr) {
			size_t lineStart = message.rfind('\n', extStart);
			lineStart = (lineStart == std::string_view::npos) ? 0 : lineStart + 1;

			size_t start = std::string_view::npos;
			const size_t doubleQuote = message.rfind('"', extStart);
			const size_t singleQuote = message.rfind('\'', extStart);
			if (doubleQuote != std::string_view::npos && doubleQuote >= lineStart) {
				start = doubleQuote + 1;
			}
			if (singleQuote != std::string_view::npos && singleQuote >= lineStart
				&& (start == std::string_view::npos || singleQuote + 1 > start)) {
				start = singleQuote + 1;
			}

			const size_t inToken = message.rfind(" in ", extStart);
			if (start == std::string_view::npos && inToken != std::string_view::npos && inToken >= lineStart) {
				start = inToken + 4;
			}

			if (start == std::string_view::npos) {
				for (size_t i = lineStart; i + 2 < extStart; ++i) {
					if (std::isalpha(static_cast<unsigned char>(message[i])) && message[i + 1] == ':'
						&& (message[i + 2] == '/' || message[i + 2] == '\\')) { start = i; break; }
				}
			}
			if (start == std::string_view::npos) {
				start = lineStart;
				SkipWhitespace(message, start);
				while (start < extStart && message[start] == '[') {
					const size_t tagEnd = message.find(']', start + 1);
					if (tagEnd == std::string_view::npos || tagEnd >= extStart) break;
					start = tagEnd + 1;
					SkipWhitespace(message, start);
				}
			}

			while (start < extStart && std::isspace(static_cast<unsigned char>(message[start]))) {
				start++;
			}

			if (outPathStart) *outPathStart = start;
			return std::string(message.substr(start, extEnd - start));
		}

		std::optional<Location> FindLocation(std::string_view message) {
			for (size_t pos = message.find('.'); pos != std::string_view::npos; pos = message.find('.', pos + 1)) {
				size_t extEnd = pos + 1;
				while (extEnd < message.size() && std::isalnum(static_cast<unsigned char>(message[extEnd]))) ++extEnd;
				if (extEnd == pos + 1 || extEnd - pos > 8 || !IsExtensionBoundary(message, extEnd)) continue;
				int line = 0;
				size_t lineEndPos = 0;
				if (!TryParseLineNumber(message, extEnd, line, &lineEndPos)) {
					continue;
				}

				size_t pathStartPos = 0;
				std::string rawPath = ExtractRawSourcePath(message, pos, extEnd, &pathStartPos);
				if (rawPath.empty()) {
					continue;
				}

				std::string resolved = ResolveLogSourceFile(rawPath);
				if (resolved.empty()) {
					continue;
				}

				Location location;
				location.FilePath = resolved;
				location.Line = line;
				location.LinkText = Path::ToUtf8(Path::FromUtf8(resolved).filename())
					+ ":" + std::to_string(line);
				location.MessageStart = pathStartPos;
				location.MessageEnd = lineEndPos;
				return location;
			}
			return std::nullopt;
		}
	}

	std::optional<Location> Resolve(std::string_view message, const std::string& sourceFile, int sourceLine, bool diagnostic) {
		if (diagnostic || sourceFile.empty()) {
			if (auto reported = FindLocation(message)) return reported;
		}
		if (sourceFile.empty()) return std::nullopt;
		Location location;
		location.FilePath = ResolveLogSourceFile(sourceFile);
		if (location.FilePath.empty()) return diagnostic ? std::nullopt : FindLocation(message);
		location.Line = std::max(0, sourceLine);
		location.LinkText = Path::ToUtf8(Path::FromUtf8(location.FilePath).filename());
		if (location.Line) location.LinkText += ":" + std::to_string(location.Line);
		return location;
	}
}
