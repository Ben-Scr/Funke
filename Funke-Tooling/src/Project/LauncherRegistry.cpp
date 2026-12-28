#include "pch.hpp"
#include "Project/LauncherRegistry.hpp"
#include "Project/FunkeProject.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/File.hpp"
#include "Serialization/StreamText.hpp"
#include "Serialization/Json.hpp"
#include "Utils/LocalTime.hpp"
#include "Core/Log.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#ifdef FNK_PLATFORM_WINDOWS
#include <Windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace Funke {
	namespace {
		// Lock a stable sibling because atomic publication replaces the registry file.
		class RegistryLock {
		public:
			explicit RegistryLock(std::filesystem::path path) {
				if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path());
				path += ".lock";
#ifdef FNK_PLATFORM_WINDOWS
				m_Handle = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
				if (m_Handle != INVALID_HANDLE_VALUE) return;
#else
				m_File = open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
				if (m_File >= 0) {
					if (flock(m_File, LOCK_EX | LOCK_NB) == 0) return;
					close(m_File);
				}
#endif
				throw std::runtime_error("Cannot lock the project list. Check permissions or retry after the other writer finishes.");
			}
			RegistryLock(const RegistryLock&) = delete;
			RegistryLock& operator=(const RegistryLock&) = delete;
			~RegistryLock() {
#ifdef FNK_PLATFORM_WINDOWS
				CloseHandle(m_Handle);
#else
				close(m_File);
#endif
			}
		private:
#ifdef FNK_PLATFORM_WINDOWS
			HANDLE m_Handle;
#else
			int m_File;
#endif
		};

		std::optional<std::string> ReadRegistry(const std::filesystem::path& path) {
			if (!std::filesystem::exists(path)) return std::nullopt;
			std::ifstream input(path, std::ios::binary);
			if (!input) throw std::runtime_error("Cannot open the project list.");
			auto text = ReadStreamText(input);
			if (input.bad() || !input.eof()) throw std::runtime_error("Cannot read the project list.");
			return text;
		}

		// Pre-subfolder location: launcher.json once sat directly in LocalAppData/Funke.
		std::string LegacyRegistryPath() {
			return Path::Combine(
				Path::GetSpecialFolderPath(SpecialFolder::LocalAppData),
				"Funke", "launcher.json");
		}

		// One-time move of the legacy registry into the Launcher/ subfolder so an
		// existing project list survives the relocation. No-op once migrated.
		void MigrateLegacyRegistry(const std::string& newPath) {
			const std::string legacy = LegacyRegistryPath();
			if (legacy == newPath || File::Exists(newPath) || !File::Exists(legacy)) return;

			const auto target = Path::FromUtf8(newPath);
			RegistryLock lock(target);
			if (File::Exists(newPath) || !File::Exists(legacy)) return;
			const auto oldPath = Path::FromUtf8(legacy);
			std::error_code error;
			std::filesystem::rename(oldPath, target, error);
			if (error) {
				const auto original = ReadRegistry(oldPath);
				if (!original || !File::WriteAllText(newPath, *original))
					throw std::runtime_error("Cannot migrate the legacy project list.");
				std::filesystem::remove(oldPath, error);
			}
		}
	}

	std::string LauncherRegistry::GetRegistryPath() {
		return Path::Combine(
			Path::GetSpecialFolderPath(SpecialFolder::LocalAppData),
			"Funke", "Launcher", "launcher.json");
	}

	bool LauncherRegistry::Load(const std::string& path) {
		++m_Revision;
		m_Path.clear();
		try {
			const auto source = path.empty() ? GetRegistryPath() : path;
			if (path.empty()) MigrateLegacyRegistry(source);
			auto snapshot = ReadRegistry(Path::FromUtf8(source));
			std::vector<LauncherProjectEntry> projects;
			if (snapshot) {
				Json::Value root;
				std::string error;
				if (!Json::TryParse(*snapshot, root, &error) || !root.IsArray())
					throw std::runtime_error("Invalid project list in " + source + ". " + error);
				for (const auto& item : root.GetArray()) {
					const auto* name = item.FindMember("name");
					const auto* folder = item.FindMember("path");
					const auto* opened = item.FindMember("lastOpened");
					if (!name || name->AsStringOr().empty() || !folder || folder->AsStringOr().empty()
						|| (opened && !opened->IsString()))
						throw std::runtime_error("Invalid project entry in " + source);
					projects.push_back({ name->AsStringOr(), folder->AsStringOr(), opened ? opened->AsStringOr() : "" });
				}
				std::sort(projects.begin(), projects.end(),
					[](const auto& a, const auto& b) { return a.LastOpened > b.LastOpened; });
			}
			m_Projects = std::move(projects);
			m_Snapshot = std::move(snapshot);
			m_Path = source;
			m_Error.clear();
			return true;
		}
		catch (const std::exception& e) {
			m_Error = e.what();
			FNK_CORE_WARN_TAG("LauncherRegistry", "{}", m_Error);
			return false;
		}
	}

	bool LauncherRegistry::Save() {
		if (m_Path.empty()) {
			if (m_Error.empty()) m_Error = "Load the project list before saving.";
			return false;
		}
		try {
			const auto target = Path::FromUtf8(m_Path);
			RegistryLock lock(target);
			if (ReadRegistry(target) != m_Snapshot)
				throw std::runtime_error("The project list changed on disk. Reload it and retry your change.");

			Json::Value root = Json::Value::MakeArray();
			for (const auto& project : m_Projects) {
				Json::Value item = Json::Value::MakeObject();
				item.AddMember("name", project.Name);
				item.AddMember("path", project.Path);
				item.AddMember("lastOpened", project.LastOpened);
				root.Append(std::move(item));
			}
			auto text = Json::Stringify(root, true);
			if (!File::WriteAllText(m_Path, text)) throw std::runtime_error("Cannot save the project list to " + m_Path);
			m_Snapshot = std::move(text);
			m_Error.clear();
			return true;
		}
		catch (const std::exception& e) {
			m_Error = e.what();
			FNK_CORE_WARN_TAG("LauncherRegistry", "{}", m_Error);
			return false;
		}
	}

	void LauncherRegistry::AddProject(const std::string& name, const std::string& path) {
		++m_Revision;
		for (auto& p : m_Projects) {
			if (p.Path == path) {
				p.LastOpened = LocalTime::NowIso8601();
				// Re-sort so the bumped entry surfaces in the recent-projects view
				// without waiting for the next UpdateLastOpened call.
				std::sort(m_Projects.begin(), m_Projects.end(),
					[](const auto& a, const auto& b) { return a.LastOpened > b.LastOpened; });
				return;
			}
		}

		LauncherProjectEntry entry;
		entry.Name = name;
		entry.Path = path;
		entry.LastOpened = LocalTime::NowIso8601();
		m_Projects.insert(m_Projects.begin(), entry);
	}

	void LauncherRegistry::RemoveProject(const std::string& path) {
		++m_Revision;
		m_Projects.erase(
			std::remove_if(m_Projects.begin(), m_Projects.end(),
				[&](const auto& e) { return e.Path == path; }),
			m_Projects.end());
	}

	bool LauncherRegistry::RenameProject(const std::string& path, const std::string& newName) {
		if (newName.empty()) return false;
		for (auto& p : m_Projects) {
			if (p.Path == path) {
				p.Name = newName;
				++m_Revision;
				return true;
			}
		}
		return false;
	}

	void LauncherRegistry::UpdateLastOpened(const std::string& path) {
		++m_Revision;
		for (auto& p : m_Projects) {
			if (p.Path == path) {
				p.LastOpened = LocalTime::NowIso8601();
				break;
			}
		}
		std::sort(m_Projects.begin(), m_Projects.end(),
			[](const auto& a, const auto& b) { return a.LastOpened > b.LastOpened; });
	}

	bool LauncherRegistry::ValidateAll() {
		const auto removed = std::erase_if(m_Projects, [](const auto& entry) {
			return !FunkeProject::Validate(entry.Path);
		});
		if (removed) ++m_Revision;
		return removed != 0;
	}

} // namespace Funke
