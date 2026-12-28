#pragma once
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <span>
#include <sstream>
#include <string>
#include <vector>

namespace Funke::Android {
	enum class PayloadResult { Failed, Installed, Current };

	// APK entries have a known uncompressed size. A short read can make progress,
	// but reaching EOF before that size must not publish a truncated file.
	template<class Read, class Write>
	bool CopyPayloadBytes(uint64_t remaining, std::span<char> buffer, Read read, Write write) {
		while (remaining) {
			const size_t size = static_cast<size_t>(std::min<uint64_t>(remaining, buffer.size()));
			const size_t count = read(buffer.data(), size);
			if (!count || count > size) return false;
			write(buffer.data(), count);
			remaining -= count;
		}
		return true;
	}

	template<class ReadAsset, class InstallFile>
	PayloadResult ExtractPayload(const std::filesystem::path& directory, ReadAsset read, InstallFile install, std::string& error) {
		std::string manifest;
		if (!read("funke-payload.txt", manifest)) {
			error = "Missing funke-payload.txt in APK";
			return PayloadResult::Failed;
		}
		std::istringstream lines(manifest);
		std::string hash;
		std::getline(lines, hash);
		if (!hash.empty() && hash.back() == '\r') hash.pop_back();
		if (hash.empty()) {
			error = "Missing payload hash";
			return PayloadResult::Failed;
		}

		// Old markers could be written after a failed close. Re-extract those installations once.
		const auto marker = directory / ".payload-hash";
		const std::string version = "2:" + hash;
		std::string installed;
		if (std::ifstream in(marker); std::getline(in, installed) && installed == version) return PayloadResult::Current;

		std::error_code ec;
		std::filesystem::remove_all(directory, ec);
		if (ec) {
			error = "Cannot clear previous payload: " + ec.message();
			return PayloadResult::Failed;
		}
		std::string relative;
		std::vector<char> buffer(128 * 1024);
		while (std::getline(lines, relative)) {
			if (!relative.empty() && relative.back() == '\r') relative.pop_back();
			if (relative.empty()) continue;
			const auto path = Path::FromUtf8(relative);
			if (path.has_root_path() || path.lexically_normal() != path || *path.begin() == ".." || path == ".payload-hash") {
				error = "Invalid payload path: " + relative;
				return PayloadResult::Failed;
			}
			const auto target = directory / path;
			std::filesystem::create_directories(target.parent_path(), ec);
			if (ec || !install("payload/" + relative, target, buffer)) {
				error = "Cannot install payload file: " + relative;
				return PayloadResult::Failed;
			}
		}
		if (!File::WriteAllText(Path::ToUtf8(marker), version)) {
			error = "Cannot publish payload marker";
			return PayloadResult::Failed;
		}
		return PayloadResult::Installed;
	}
}
