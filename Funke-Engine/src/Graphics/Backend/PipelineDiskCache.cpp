#include "pch.hpp"
#include "Graphics/Backend/PipelineDiskCache.hpp"
#include "Core/Log.hpp"
#include "Serialization/Path.hpp"
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <vector>

namespace Funke {

	namespace {
		constexpr uint32_t k_Magic = 0x31435046; // "FPC1"
		constexpr uint64_t k_MaxBytes = 512ull * 1024 * 1024;
		constexpr uint64_t k_PruneTargetBytes = 256ull * 1024 * 1024;

		struct Header {
			uint32_t Magic;
			uint32_t Reserved;
			uint64_t KeySize;
			uint64_t ValueSize;
			uint64_t ValueHash;
		};

		std::mutex g_Mutex;
		bool g_Initialized = false;
		bool g_Enabled = false;
		std::string g_DirectoryUtf8;
		std::filesystem::path g_Directory;
		// Dawn loads every entry twice (size, then bytes); keep the last one so the file is read once.
		std::vector<uint8_t> g_LastKey;
		std::vector<uint8_t> g_LastValue;
		std::atomic<uint64_t> g_Hits{ 0 };
		std::atomic<uint64_t> g_Misses{ 0 };
		std::atomic<uint64_t> g_Stores{ 0 };
		std::atomic<uint64_t> g_TempCounter{ 0 };

		uint64_t Fnv1a(const void* data, size_t size, uint64_t hash = 0xcbf29ce484222325ull) {
			const auto* bytes = static_cast<const uint8_t*>(data);
			for (size_t i = 0; i < size; ++i) {
				hash ^= bytes[i];
				hash *= 0x100000001b3ull;
			}
			return hash;
		}

		std::filesystem::path EntryPath(const void* key, size_t keySize) {
			char name[32];
			std::snprintf(name, sizeof(name), "%016llx.bin", static_cast<unsigned long long>(Fnv1a(key, keySize)));
			return g_Directory / name;
		}

		bool ReadEntry(const void* key, size_t keySize, std::vector<uint8_t>& value) {
			std::ifstream file(EntryPath(key, keySize), std::ios::binary);
			if (!file) return false;
			Header header{};
			if (!file.read(reinterpret_cast<char*>(&header), sizeof(header))) return false;
			if (header.Magic != k_Magic || header.KeySize != keySize || header.ValueSize == 0
				|| header.ValueSize > k_MaxBytes) return false;
			std::vector<uint8_t> storedKey(keySize);
			if (!file.read(reinterpret_cast<char*>(storedKey.data()), static_cast<std::streamsize>(keySize))) return false;
			if (std::memcmp(storedKey.data(), key, keySize) != 0) return false;
			value.resize(static_cast<size_t>(header.ValueSize));
			if (!file.read(reinterpret_cast<char*>(value.data()), static_cast<std::streamsize>(value.size()))) return false;
			return Fnv1a(value.data(), value.size()) == header.ValueHash;
		}

		// Keeps the folder bounded across Dawn/driver upgrades and shader edits; runs at most once a day.
		void PruneIfDue() {
			std::error_code ec;
			const auto stamp = g_Directory / "prune.stamp";
			const auto now = std::filesystem::file_time_type::clock::now();
			if (std::filesystem::exists(stamp, ec) && now - std::filesystem::last_write_time(stamp, ec) < std::chrono::hours(24)) return;
			std::ofstream(stamp, std::ios::trunc).put('\n');

			struct Entry { std::filesystem::path Path; std::filesystem::file_time_type Time; uint64_t Size; };
			std::vector<Entry> entries;
			uint64_t total = 0;
			for (std::filesystem::directory_iterator it(g_Directory, ec), end; !ec && it != end; it.increment(ec)) {
				if (!it->is_regular_file(ec) || it->path().extension() != ".bin") continue;
				const uint64_t size = it->file_size(ec);
				entries.push_back({ it->path(), it->last_write_time(ec), size });
				total += size;
			}
			if (total <= k_MaxBytes) return;
			std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) { return a.Time < b.Time; });
			for (const Entry& entry : entries) {
				if (total <= k_PruneTargetBytes) break;
				if (std::filesystem::remove(entry.Path, ec)) total -= entry.Size;
			}
		}
	}

	bool PipelineDiskCache::Initialize() {
		std::lock_guard lock(g_Mutex);
		if (g_Initialized) return g_Enabled;
		g_Initialized = true;
#if defined(FNK_PLATFORM_WEB)
		return false;
#else
		if (const char* off = std::getenv("FUNKE_NO_SHADER_CACHE"); off && off[0] == '1') {
			FNK_CORE_INFO_TAG("ShaderCache", "Disabled by FUNKE_NO_SHADER_CACHE");
			return false;
		}
		const std::string base = Path::GetSpecialFolderPath(SpecialFolder::LocalAppData);
		if (base.empty()) return false;
		std::error_code ec;
		g_Directory = Path::FromUtf8(base) / "Funke" / "ShaderCache";
		std::filesystem::create_directories(g_Directory, ec);
		if (ec || !std::filesystem::is_directory(g_Directory, ec)) {
			FNK_CORE_WARN_TAG("ShaderCache", "Cache folder unavailable, compiling shaders every launch: {}", ec.message());
			return false;
		}
		g_DirectoryUtf8 = Path::ToUtf8(g_Directory);
		try { PruneIfDue(); }
		catch (const std::exception& e) { FNK_CORE_WARN_TAG("ShaderCache", "Prune failed: {}", e.what()); }
		g_Enabled = true;
		return true;
#endif
	}

	bool PipelineDiskCache::IsEnabled() {
		std::lock_guard lock(g_Mutex);
		return g_Enabled;
	}

	const std::string& PipelineDiskCache::GetDirectory() {
		return g_DirectoryUtf8;
	}

	size_t PipelineDiskCache::Load(const void* key, size_t keySize, void* value, size_t valueSize, void*) {
		if (key == nullptr || keySize == 0) return 0;
		std::lock_guard lock(g_Mutex);
		if (!g_Enabled) return 0;
		const bool cached = g_LastKey.size() == keySize && std::memcmp(g_LastKey.data(), key, keySize) == 0;
		if (!cached) {
			g_LastKey.assign(static_cast<const uint8_t*>(key), static_cast<const uint8_t*>(key) + keySize);
			try {
				if (!ReadEntry(key, keySize, g_LastValue)) g_LastValue.clear();
			}
			catch (...) { g_LastValue.clear(); }
			if (g_LastValue.empty()) g_Misses.fetch_add(1, std::memory_order_relaxed);
			else g_Hits.fetch_add(1, std::memory_order_relaxed);
		}
		if (g_LastValue.empty()) return 0;
		if (value != nullptr && valueSize >= g_LastValue.size()) std::memcpy(value, g_LastValue.data(), g_LastValue.size());
		return g_LastValue.size();
	}

	void PipelineDiskCache::Store(const void* key, size_t keySize, const void* value, size_t valueSize, void*) {
		if (key == nullptr || keySize == 0 || value == nullptr || valueSize == 0 || valueSize > k_MaxBytes) return;
		std::filesystem::path target;
		{
			std::lock_guard lock(g_Mutex);
			if (!g_Enabled) return;
			target = EntryPath(key, keySize);
			// A miss for this key may be remembered from the Load that preceded the compile.
			if (g_LastKey.size() == keySize && std::memcmp(g_LastKey.data(), key, keySize) == 0)
				g_LastValue.assign(static_cast<const uint8_t*>(value), static_cast<const uint8_t*>(value) + valueSize);
		}
		try {
			// Write aside and rename, so another Funke process never reads a half-written entry.
			std::filesystem::path temp = target;
			temp += ".tmp" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count())
				+ "-" + std::to_string(g_TempCounter.fetch_add(1, std::memory_order_relaxed));
			{
				std::ofstream file(temp, std::ios::binary | std::ios::trunc);
				if (!file) return;
				const Header header{ k_Magic, 0, keySize, valueSize, Fnv1a(value, valueSize) };
				file.write(reinterpret_cast<const char*>(&header), sizeof(header));
				file.write(static_cast<const char*>(key), static_cast<std::streamsize>(keySize));
				file.write(static_cast<const char*>(value), static_cast<std::streamsize>(valueSize));
				if (!file) {
					file.close();
					std::error_code ec;
					std::filesystem::remove(temp, ec);
					return;
				}
			}
			std::error_code ec;
			std::filesystem::rename(temp, target, ec);
			if (ec) std::filesystem::remove(temp, ec);
			else g_Stores.fetch_add(1, std::memory_order_relaxed);
		}
		catch (...) {}
	}

	PipelineDiskCache::Stats PipelineDiskCache::GetStats() {
		return { g_Hits.load(std::memory_order_relaxed), g_Misses.load(std::memory_order_relaxed),
			g_Stores.load(std::memory_order_relaxed) };
	}
}
