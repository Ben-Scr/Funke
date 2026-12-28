#pragma once
#include "Assets/AssetRegistry.hpp"
#include "Serialization/FileStamp.hpp"

#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>

namespace Funke {

	// GUID -> shared immutable instance of a JSON asset. Unchanged failed loads retry at most once per second. Each
	// reload or store swaps the pointer so holders can detect changes by comparing it.
	template<typename T>
	class JsonAssetCache {
	public:
		using Loader = bool (*)(const std::string& path, T& out);

		explicit JsonAssetCache(Loader loader) : m_Loader(loader) {}

		std::shared_ptr<const T> Get(uint64_t guid) {
			if (guid == 0) return nullptr;
			auto it = m_Entries.find(guid);
			if (it == m_Entries.end()) {
				it = m_Entries.emplace(guid, Entry{}).first;
				Load(guid, it->second);
			}
			else if (!it->second.Value && RetryDue(it->second)) {
				Load(guid, it->second);
			}
			return it->second.Value;
		}

		void Store(uint64_t guid, const T& value, const std::string& path = {}) {
			Entry& entry = m_Entries[guid];
			entry.Value = std::make_shared<const T>(value);
			++m_Revision;
			if (!path.empty()) {
				entry.Path = path;
				entry.Stamp = FileStamp::Read(path);
				entry.Failed = false;
			}
		}

		void Invalidate(uint64_t guid) {
			if (m_Entries.erase(guid)) ++m_Revision;
		}

		// Holders of successful Get results need to refresh only when an existing value can change.
		uint64_t GetRevision() const { return m_Revision; }

		size_t ReloadChangedFromDisk() {
			size_t reloaded = 0;
			for (auto& [guid, entry] : m_Entries) {
				if (entry.Path.empty()) continue;
				if (FileStamp::Read(entry.Path) == entry.Stamp && !RetryDue(entry)) continue;
				if (Load(guid, entry)) ++reloaded;
			}
			return reloaded;
		}

		size_t GetLoadedCount() const {
            size_t count = 0;
            for (const auto& [guid, entry] : m_Entries) if (entry.Value) ++count;
            return count;
        }

		void Clear() { m_Entries.clear(); ++m_Revision; }

	private:
		struct Entry {
			std::shared_ptr<const T> Value;
			std::string Path;
			FileStamp Stamp;
			bool Failed = false;
			std::chrono::steady_clock::time_point LastAttempt{};
		};

		static bool RetryDue(const Entry& entry) {
			return entry.Failed && std::chrono::steady_clock::now() - entry.LastAttempt >= std::chrono::seconds(1);
		}

		bool Load(uint64_t guid, Entry& entry) {
			entry.LastAttempt = std::chrono::steady_clock::now();
			const auto path = AssetRegistry::ResolvePath(guid);
			if (!path.empty()) entry.Path = path;
			// A direct inspector read can update the global stamp without refreshing this entry.
			entry.Stamp = FileStamp::Read(entry.Path);
			T value{};
			const bool retry = entry.Failed;
			entry.Failed = path.empty() || !m_Loader(path, value);
			if (entry.Failed) return false;
			if (entry.Value || retry) ++m_Revision;
			entry.Value = std::make_shared<const T>(std::move(value));
			return true;
		}

		uint64_t m_Revision = 0;
		Loader m_Loader;
		std::unordered_map<uint64_t, Entry> m_Entries;
	};

}
