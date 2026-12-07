#include "pch.hpp"
#include "File.hpp"
#include "Assets/AssetBundle.hpp"
#include <algorithm>

#ifdef FNK_PLATFORM_WINDOWS
#define WIN32_LEAN_AND_MEAN
#  include <Windows.h>
#endif

namespace Funke {
	bool File::Exists(const std::string& path) {
		const auto native = Path::FromUtf8(path);
		return AssetBundle::ContainsMounted(native) || AssetBundle::IsMountedDirectory(native) || std::filesystem::exists(native);
	}

	bool File::IsRegularFile(const std::filesystem::path& path) {
		return AssetBundle::ContainsMounted(path) || std::filesystem::is_regular_file(path);
	}

	bool File::IsDirectory(const std::filesystem::path& path) {
		return AssetBundle::IsMountedDirectory(path) || std::filesystem::is_directory(path);
	}

	std::vector<std::filesystem::path> File::ListFiles(const std::filesystem::path& directory,
		bool recursive, std::error_code& error) {
		error.clear();
		auto files = AssetBundle::ListMounted(directory, recursive);
		if (std::filesystem::is_directory(directory, error)) {
			auto append = [&](auto iterator) {
				for (decltype(iterator) end; !error && iterator != end; iterator.increment(error)) {
					if (iterator->is_regular_file(error) && !AssetBundle::ContainsMounted(iterator->path())) files.push_back(iterator->path());
				}
			};
			if (recursive) append(std::filesystem::recursive_directory_iterator(directory, error));
			else append(std::filesystem::directory_iterator(directory, error));
		} else if (error == std::errc::no_such_file_or_directory && AssetBundle::IsMountedDirectory(directory)) {
			error.clear();
		}
		// Same order as path::operator< for paths under one root, without its per-element parsing (was most of a big tree scan).
		std::sort(files.begin(), files.end(), [](const std::filesystem::path& a, const std::filesystem::path& b) {
			using Char = std::filesystem::path::value_type;
			constexpr Char k_Slash = static_cast<Char>('/');
			constexpr Char k_Preferred = std::filesystem::path::preferred_separator;
			const auto& x = a.native();
			const auto& y = b.native();
			const size_t count = std::min(x.size(), y.size());
			for (size_t i = 0; i < count; ++i) {
				if (x[i] == y[i]) continue;
				const bool xSep = x[i] == k_Slash || x[i] == k_Preferred;
				const bool ySep = y[i] == k_Slash || y[i] == k_Preferred;
				if (xSep && ySep) continue;
				if (xSep != ySep) return xSep;
				return x[i] < y[i];
			}
			return x.size() < y.size();
		});
		files.erase(std::unique(files.begin(), files.end()), files.end());
		return files;
	}

	bool File::WriteAllText(const std::string& path, const std::string& text) {
		const std::filesystem::path target = Path::FromUtf8(path);
		std::filesystem::path tmp = target;
		tmp += ".tmp";

		{
			std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
			if (!file.is_open()) {
				FNK_CORE_ERROR("File couldn't be opened for writing: {}", Path::ToUtf8(tmp));
				return false;
			}

			file.write(text.c_str(), text.size());
			if (!file.good()) {
				FNK_CORE_ERROR("Write failed (disk full / IO error): {}", Path::ToUtf8(tmp));
				file.close();
				std::error_code ec;
				std::filesystem::remove(tmp, ec);
				return false;
			}
			file.close();
			if (file.fail()) {
				FNK_CORE_ERROR("Close failed for: {}", Path::ToUtf8(tmp));
				std::error_code ec;
				std::filesystem::remove(tmp, ec);
				return false;
			}
		}

#ifdef FNK_PLATFORM_WINDOWS
		// REPLACE_EXISTING|WRITE_THROUGH: atomic swap with metadata flush — no rename window, safe on power loss.
		const std::wstring tmpW = tmp.wstring();
		const std::wstring targetW = target.wstring();
		if (!MoveFileExW(tmpW.c_str(), targetW.c_str(),
				MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
			const DWORD err = GetLastError();
			FNK_CORE_ERROR("MoveFileEx failed: {} -> {} (Win32 error {})", Path::ToUtf8(tmp), Path::ToUtf8(target), static_cast<unsigned long>(err));
			std::error_code cleanup;
			std::filesystem::remove(tmp, cleanup);
			return false;
		}
#else
		// POSIX rename is atomic and replaces the target unconditionally.
		std::error_code ec;
		std::filesystem::rename(tmp, target, ec);
		if (ec) {
			FNK_CORE_ERROR("Rename failed: {} -> {} ({})", Path::ToUtf8(tmp), Path::ToUtf8(target), ec.message());
			std::error_code cleanup;
			std::filesystem::remove(tmp, cleanup);
			return false;
		}
#endif

		return true;
	}

	bool File::WriteAllBytes(const std::string& path, const std::vector<std::uint8_t>& bytes) {
		const std::filesystem::path target = Path::FromUtf8(path);
		std::filesystem::path tmp = target;
		tmp += ".tmp";

		{
			std::ofstream file(tmp, std::ios::binary | std::ios::trunc);
			if (!file.is_open()) {
				FNK_CORE_ERROR("File couldn't be opened for writing: {}", Path::ToUtf8(tmp));
				return false;
			}

			if (!bytes.empty()) {
				file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
			}
			if (!file.good()) {
				FNK_CORE_ERROR("Write failed (disk full / IO error): {}", Path::ToUtf8(tmp));
				file.close();
				std::error_code ec;
				std::filesystem::remove(tmp, ec);
				return false;
			}
			file.close();
			if (file.fail()) {
				FNK_CORE_ERROR("Close failed for: {}", Path::ToUtf8(tmp));
				std::error_code ec;
				std::filesystem::remove(tmp, ec);
				return false;
			}
		}

#ifdef FNK_PLATFORM_WINDOWS
		const std::wstring tmpW = tmp.wstring();
		const std::wstring targetW = target.wstring();
		if (!MoveFileExW(tmpW.c_str(), targetW.c_str(),
				MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
			const DWORD err = GetLastError();
			FNK_CORE_ERROR("MoveFileEx failed: {} -> {} (Win32 error {})", Path::ToUtf8(tmp), Path::ToUtf8(target), static_cast<unsigned long>(err));
			std::error_code cleanup;
			std::filesystem::remove(tmp, cleanup);
			return false;
		}
#else
		std::error_code ec;
		std::filesystem::rename(tmp, target, ec);
		if (ec) {
			FNK_CORE_ERROR("Rename failed: {} -> {} ({})", Path::ToUtf8(tmp), Path::ToUtf8(target), ec.message());
			std::error_code cleanup;
			std::filesystem::remove(tmp, cleanup);
			return false;
		}
#endif

		return true;
	}

	std::string File::ReadAllText(const std::string& path) {
		std::vector<std::uint8_t> bundled;
		if (AssetBundle::ReadMounted(Path::FromUtf8(path), bundled)) return std::string(bundled.begin(), bundled.end());
		std::ifstream file(Path::FromUtf8(path), std::ios::binary);
		if (!file.is_open()) {
			FNK_CORE_ERROR("File couldn't be opened for reading: {}", path);
			return {};
		}

		return std::string((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
	}

	std::vector<std::uint8_t> File::ReadAllBytes(const std::string& path) {
		std::vector<std::uint8_t> bundled;
		if (AssetBundle::ReadMounted(Path::FromUtf8(path), bundled)) return bundled;
		std::ifstream file(Path::FromUtf8(path), std::ios::binary | std::ios::ate);
		if (!file.is_open()) {
			FNK_CORE_ERROR("File couldn't be opened for reading: {}", path);
			return {};
		}

		std::streamsize size = file.tellg();

		if (size < 0) {
			FNK_CORE_ERROR("tellg() failed while reading file: {}", path);
			return {};
		}

		file.seekg(0, std::ios::beg);

		std::vector<std::uint8_t> buffer(static_cast<std::size_t>(size));

		if (!file.read(reinterpret_cast<char*>(buffer.data()), size)) {
			FNK_CORE_ERROR("File reading failed: {}", path);
			return {};
		}

		file.close();
		return buffer;
	}
}
