#pragma once
#include "Core/Export.hpp"
#include "Project/LauncherProjectEntry.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Funke {

	class LauncherRegistry {
	public:
		// Save only to the file successfully loaded, and only if it still matches that snapshot.
		bool Load(const std::string& path = {});
		bool Save();
		const std::string& GetError() const { return m_Error; }

		const std::vector<LauncherProjectEntry>& GetProjects() const { return m_Projects; }
		uint64_t GetRevision() const { return m_Revision; }
		void AddProject(const std::string& name, const std::string& path);
		void RemoveProject(const std::string& path);
		void UpdateLastOpened(const std::string& path);
		// Updates the launcher's display label only — does NOT modify the project's on-disk project.json.
		bool RenameProject(const std::string& path, const std::string& newName);
		bool ValidateAll();

	private:
		static std::string GetRegistryPath();
		std::string m_Path;
		std::string m_Error;
		std::optional<std::string> m_Snapshot;
		uint64_t m_Revision = 0;
		std::vector<LauncherProjectEntry> m_Projects;
	};

} // namespace Funke
