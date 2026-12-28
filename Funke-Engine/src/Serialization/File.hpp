#pragma once
#include "Core/Export.hpp"
#include "Core/Log.hpp"
#include "Serialization/Path.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <type_traits>
#include <string>
#include <vector>

namespace Funke {
	class FUNKE_API File {
	public:
		File() = delete;

		static bool Exists(const std::string& path);
		static bool IsRegularFile(const std::filesystem::path& path);
		static bool IsDirectory(const std::filesystem::path& path);
		static std::vector<std::filesystem::path> ListFiles(const std::filesystem::path& directory,
			bool recursive, std::error_code& error);

		// Atomic write via ".tmp" rename; [[nodiscard]] — callers MUST check before clearing dirty flags.
		[[nodiscard]] static bool WriteAllText(const std::string& path, const std::string& text);
		[[nodiscard]] static bool WriteAllBytes(const std::string& path, const std::vector<std::uint8_t>& bytes);

		template<size_t Size>
		static void WriteAllLines(const std::string& path, const std::array<std::string, Size> lines) {
			std::ofstream file(Path::FromUtf8(path));
			if (!file.is_open()) {
				FNK_CORE_ERROR("File couldn't be opened for writing: {}", path);
				return;
			}

			for (const std::string& line : lines) {
				file.write(line.c_str(), line.size());
				file.write("\n", 1);
			}

			file.close();
		}

		template<size_t Size>
		static void WriteAllBytes(const std::string& path, const std::array<std::uint8_t, Size> bytes) {
			std::ofstream file(Path::FromUtf8(path), std::ios::binary);
			if (!file.is_open()) {
				FNK_CORE_ERROR("File couldn't be opened for writing: {}", path);
				return;
			}

			file.write(reinterpret_cast<const char*>(bytes.data()), bytes.size());
			file.close();
		}

		// Native object representations are only for trusted data from the same ABI.
		template<typename T> requires std::is_trivially_copyable_v<T>
		[[nodiscard]] static bool WriteObject(const std::string& path, const T& obj) {
			const auto* bytes = reinterpret_cast<const std::uint8_t*>(&obj);
			return WriteAllBytes(path, std::vector<std::uint8_t>(bytes, bytes + sizeof(T)));
		}

		template<typename T> requires (std::is_trivially_copyable_v<T> && std::is_default_constructible_v<T>)
		[[nodiscard]] static std::optional<T> ReadObject(const std::string& path) {
			std::ifstream file(Path::FromUtf8(path), std::ios::binary);
			T obj{};
			if (!file.read(reinterpret_cast<char*>(&obj), sizeof(T))) return std::nullopt;
			return obj;
		}

		static std::string ReadAllText(const std::string& path);
		static std::vector<std::uint8_t> ReadAllBytes(const std::string& path);
	};
}
