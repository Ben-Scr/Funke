#pragma once
#include "Graphics/Texture2D.hpp"
#include "Graphics/TextureManager.hpp"
#include "Core/UUID.hpp"
#include "Utils/PackageToolPath.hpp"
#include "Utils/Process.hpp"
#include <algorithm>
#include <chrono>
#include <filesystem>
#include <future>
#include <functional>
#include <utility>
#include <vector>
#include <memory>
#include <string>
#include <unordered_map>

namespace Funke {
	class LibraryThumbnails {
		struct Entry {
			std::future<std::unique_ptr<ImageData>> Pending;
			Texture2D Texture;
			uint64_t Runtime = 0;
			bool Loaded() const { return Runtime || Texture.GetHandle(); }
			void Release() {
				if (Runtime) TextureManager::DestroyRuntimeTexture(std::exchange(Runtime, 0));
				Texture.Destroy();
			}
			std::filesystem::path File;
			bool Cached = false;
			~Entry() {
				Release();
				std::error_code ec;
				if (!File.empty()) std::filesystem::remove(File, ec);
			}
			uint64_t LastFrame = 0;
			uint64_t Generation = 0;
		};
	public:
		enum class State { Missing, Loading, Ready, Failed };
		using Loader = std::function<bool(const std::string&, const std::filesystem::path&)>;
		explicit LibraryThumbnails(Loader loader = Download) : m_Loader(std::move(loader)) {}
		State GetState(const std::string& url, const std::string& version) const {
			const auto it = m_Entries.find(url + "\n" + version);
			if (url.empty() || it == m_Entries.end() || it->second.Generation != m_Generation) return State::Missing;
			if (it->second.Pending.valid()) return State::Loading;
			return it->second.Cached ? State::Ready : State::Failed;
		}
		void Refresh() {
			++m_Generation;
			m_Prune = true;
		}
		void Pump() {
			++m_Frame;
			std::erase_if(m_Active, [this](Entry* entry) {
				if (entry->Pending.valid()) {
					if (entry->Pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
					auto image = entry->Pending.get();
					--m_Loading;
					if (image && entry->Generation == m_Generation) {
						if (m_RuntimeTextures) entry->Runtime = TextureManager::CreateRuntimeTexture(image->Width, image->Height, image->Pixels, Filter::Bilinear);
						else entry->Texture.LoadFromImage(*image, "", false);
					}
					entry->Cached = entry->Loaded();
				}
				if (entry->Generation != m_Generation) {
					m_Prune = true;
					return true;
				}
				if (entry->LastFrame + 120 < m_Frame) entry->Release();
				return !entry->Loaded();
			});
			if (m_Prune) {
				std::erase_if(m_Entries, [this](const auto& pair) {
					return pair.second.Generation != m_Generation && !pair.second.Pending.valid();
				});
				m_Prune = false;
			}
		}
		void UseRuntimeTextures() { m_RuntimeTextures = true; }
		uint64_t RequestRuntime(const std::string& url, const std::string& version) {
			if (!Request(url, version)) return 0;
			return m_Entries.at(url + "\n" + version).Runtime;
		}
		const Texture2D* Request(const std::string& url, const std::string& version) {
			if (url.empty()) return nullptr;
			const std::string key = url + "\n" + version;
			auto it = m_Entries.find(key);
			if (it != m_Entries.end()) {
				auto& entry = it->second;
				entry.LastFrame = m_Frame;
				if (entry.Generation != m_Generation || entry.Pending.valid() || !entry.Cached) return nullptr;
				if (entry.Loaded()) return &entry.Texture;
			}
			if (m_Loading >= 2) return nullptr;

			// Keep the current and previous frame intact, even when requests arrive in a different order.
			if (m_Active.size() >= MaxTextures) {
				auto oldest = m_Active.end();
				for (auto slot = m_Active.begin(); slot != m_Active.end(); ++slot) {
					if ((*slot)->Pending.valid() || (*slot)->LastFrame + 1 >= m_Frame) continue;
					if (oldest == m_Active.end() || (*slot)->LastFrame < (*oldest)->LastFrame) oldest = slot;
				}
				if (oldest == m_Active.end()) return nullptr;
				(*oldest)->Release(); // Keep the downloaded file for a return visit.
				m_Active.erase(oldest);
			}
			if (it == m_Entries.end() && m_Entries.size() >= MaxEntries) {
				auto oldest = m_Entries.end();
				for (auto row = m_Entries.begin(); row != m_Entries.end(); ++row) {
					const auto& candidate = row->second;
					if (candidate.Pending.valid() || candidate.Loaded() || candidate.LastFrame + 1 >= m_Frame) continue;
					if (oldest == m_Entries.end() || candidate.LastFrame < oldest->second.LastFrame) oldest = row;
				}
				if (oldest == m_Entries.end()) return nullptr;
				m_Entries.erase(oldest);
			}
			auto& entry = m_Entries[key];
			entry.Generation = m_Generation;
			entry.LastFrame = m_Frame;
			entry.Pending = std::async(std::launch::async, [url, &entry, cached = entry.Cached, loader = m_Loader] {
				try {
					if (!cached) {
						entry.File = std::filesystem::temp_directory_path() / ("funke-thumbnail-" + std::to_string(static_cast<uint64_t>(UUID())) + ".tmp");
						if (!loader(url, entry.File)) return std::unique_ptr<ImageData>{};
					}
					return Texture2D::DecodeFileToCpu(entry.File.string().c_str(), false, 1024 * 1024);
				} catch (...) { return std::unique_ptr<ImageData>{}; }
			});
			++m_Loading;
			m_Active.push_back(&entry);
			return nullptr;
		}

		void Shutdown() {
			for (auto& [_, entry] : m_Entries) if (entry.Pending.valid()) entry.Pending.wait();
			m_Active.clear();
			m_Entries.clear();
			m_Loading = 0;
		}
		~LibraryThumbnails() { Shutdown(); }
	private:
		static bool Download(const std::string& url, const std::filesystem::path& path) {
			const auto tool = PackageTool::ResolveExecutable();
			if (tool.empty()) return false;
			std::vector<std::string> command;
			if (tool.extension() == ".dll") command.push_back("dotnet");
			command.insert(command.end(), { tool.string(), "thumbnail-download", url, path.string() });
			return Process::Run(command, std::filesystem::path{}, std::chrono::seconds(10)).Succeeded();
		}
		static constexpr size_t MaxTextures = 32;
		static constexpr size_t MaxEntries = 512;
		bool m_RuntimeTextures = false;
		Loader m_Loader;
		std::unordered_map<std::string, Entry> m_Entries;
		// Pending uploads reserve a texture slot. Map element pointers survive rehash.
		std::vector<Entry*> m_Active;
		bool m_Prune = false;
		uint64_t m_Generation = 0;
		uint64_t m_Frame = 0;
		size_t m_Loading = 0;
	};
}
