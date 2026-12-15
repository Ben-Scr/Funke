#pragma once
#include "Core/Export.hpp"
#include "Project/LauncherProjectEntry.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace Funke {

	class LauncherRegistry {
	public:
		void Load();
		void Save();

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
		uint64_t m_Revision = 0;
		std::vector<LauncherProjectEntry> m_Projects;
	};

} // namespace Funke
