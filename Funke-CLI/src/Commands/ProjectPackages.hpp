#pragma once
#include <memory>
#include <string>
#include <vector>

namespace Funke {
	struct FunkeProject;
}

namespace Funke::Cli {

	// Loads the native layers of the project's packages into a headless engine host (no window, graphics, audio,
	// physics or scripts), so their components join the component registry that `funke schema` and
	// `funke validate` read. Keep it alive while reading the registry; destruction unloads every package.
	class ProjectPackages {
	public:
		struct Skipped {
			std::string Name;
			std::string Reason;
			bool EnginePackage = false; // from the engine's packages/ folder, not the project's Packages/
		};

		explicit ProjectPackages(const FunkeProject& project);
		~ProjectPackages();
		ProjectPackages(const ProjectPackages&) = delete;
		ProjectPackages& operator=(const ProjectPackages&) = delete;

		const std::vector<std::string>& GetLoaded() const { return m_Loaded; }
		// Listed packages (and their dependencies) with a native layer that did not load; their components stay unchecked.
		const std::vector<Skipped>& GetSkipped() const { return m_Skipped; }

		// One stderr note per skipped package.
		void NoteSkipped() const;

	private:
		struct Host;
		std::string m_ProjectRoot;
		std::unique_ptr<Host> m_Host;
		std::vector<std::string> m_Loaded;
		std::vector<Skipped> m_Skipped;
	};

} // namespace Funke::Cli
