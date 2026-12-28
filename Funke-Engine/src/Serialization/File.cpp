#include "pch.hpp"
#include "Serialization/StreamText.hpp"
#include "File.hpp"
#include "Assets/AssetBundle.hpp"
#include "Serialization/StagedFile.hpp"
#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <utility>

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

	namespace {
		thread_local bool t_FailClose = false;

		bool WriteAtomically(const std::string& path, const void* data, size_t size) {
			try {
				const auto target = Path::FromUtf8(path);
				StagedFile file(target);
				file.Write(data, size);
				file.Publish(target);
				return true;
			} catch (const std::system_error& error) {
				FNK_CORE_ERROR("Could not save '{}': {}", path, error.what());
				return false;
			}
		}
	}

	void FileTesting::FailNextClose() { t_FailClose = true; }

	StagedFile::StagedFile(const std::filesystem::path& target) {
		static std::atomic_uint64_t sequence{ static_cast<uint64_t>(std::chrono::steady_clock::now().time_since_epoch().count()) };
		for (int attempt = 0; attempt < 64; ++attempt) {
			m_Path = target.parent_path() / (".fnk-" + std::to_string(sequence.fetch_add(1, std::memory_order_relaxed)) + ".tmp");
			if (m_Path == target) continue;
#ifdef FNK_PLATFORM_WINDOWS
			// The sibling name can cross MAX_PATH even when the destination still fits.
			if (m_Path.native().size() >= MAX_PATH && !m_Path.native().starts_with(L"\\\\?\\")) {
				const auto native = std::filesystem::absolute(m_Path).lexically_normal().make_preferred().native();
				m_Path = native.starts_with(L"\\\\") ? L"\\\\?\\UNC\\" + native.substr(2) : L"\\\\?\\" + native;
			}
			const int error = _wfopen_s(&m_File, m_Path.c_str(), L"wbx");
#else
			m_File = std::fopen(m_Path.c_str(), "wbx");
			const int error = errno;
#endif
			if (m_File) return;
			if (error != EEXIST) throw std::system_error(error, std::generic_category(), "create temporary file");
		}
		throw std::system_error(std::make_error_code(std::errc::file_exists), "no free temporary file");
	}

	StagedFile::~StagedFile() {
		if (m_File) std::fclose(m_File);
		if (!m_Path.empty()) {
			std::error_code ignored;
			std::filesystem::remove(m_Path, ignored);
		}
	}

	void StagedFile::Write(const void* data, size_t size) {
		if (size && (std::fwrite(data, 1, size, m_File) != size || std::ferror(m_File)))
			throw std::system_error(errno, std::generic_category(), "write temporary file");
	}

	void StagedFile::Close() {
		if (!m_File) return;
		const bool simulateFailure = std::exchange(t_FailClose, false);
		if (std::fclose(std::exchange(m_File, nullptr)) != 0 || simulateFailure)
			throw std::system_error(simulateFailure ? EIO : errno, std::generic_category(), "close temporary file");
	}

	void StagedFile::Publish(const std::filesystem::path& target) {
		Close();
#ifdef FNK_PLATFORM_WINDOWS
		// A simultaneous replacement can briefly keep the destination open on Windows.
		for (int attempt = 0; ; ++attempt) {
			if (MoveFileExW(m_Path.c_str(), target.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) break;
			const DWORD error = GetLastError();
			if (attempt == 3 || (error != ERROR_ACCESS_DENIED && error != ERROR_SHARING_VIOLATION))
				throw std::system_error(static_cast<int>(error), std::system_category(), "replace file");
			Sleep(1u << attempt);
		}
#else
		std::filesystem::rename(m_Path, target);
#endif
		m_Path.clear();
	}

	bool File::WriteAllText(const std::string& path, const std::string& text) {
		return WriteAtomically(path, text.data(), text.size());
	}

	bool File::WriteAllBytes(const std::string& path, const std::vector<std::uint8_t>& bytes) {
		return WriteAtomically(path, bytes.data(), bytes.size());
	}

	std::string File::ReadAllText(const std::string& path) {
		std::vector<std::uint8_t> bundled;
		if (AssetBundle::ReadMounted(Path::FromUtf8(path), bundled)) return std::string(bundled.begin(), bundled.end());
		std::ifstream file(Path::FromUtf8(path), std::ios::binary);
		if (!file.is_open()) {
			FNK_CORE_ERROR("File couldn't be opened for reading: {}", path);
			return {};
		}

		return ReadStreamText(file);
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
