#include "pch.hpp"
#include "Commands/ProjectPackages.hpp"
#include "Cli.hpp"

#include "Core/Application.hpp"
#include "Core/EngineModules.hpp"
#include "Core/Log.hpp"
#include "Core/PackageHost.hpp"
#include "Core/Platform.hpp"
#include "Packages/PackageManifest.hpp"
#include "Project/FunkeProject.hpp"
#include "Scene/SceneManager.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <filesystem>

// PackageHost registers package components through the live SceneManager, which only exists inside an Application.
// The host below is the smallest one that loads packages: no window, renderer, audio, physics, scripts or workers.
namespace Funke::Cli {

	namespace {
		class HeadlessPackageApplication final : public Application {
		public:
			ApplicationConfig GetConfiguration() const override {
				ApplicationConfig config = ApplicationConfig::Headless();
				config.EnablePhysics2D = false;
				config.EnableAudio = false;
				config.EnableScripting = false;
				config.EnablePackageHost = true;
				config.EnableJobSystem = false;
				config.EnableFrameArenas = false;
				config.RegisterBuiltInAssets = false;
				return config;
			}

			// SceneManager refuses to initialize without a scene; this one stays empty.
			void ConfigureScenes() override {
				SceneManager::RegisterScene("##funke-cli-packages").WithoutDefaultCamera2D().SetAsStartupScene();
			}
		};

		// The host's own warnings repeat what the per-package notes say; --verbose shows them.
		class QuietEngineLog {
		public:
			QuietEngineLog() {
				if (Options().Verbose) return;
				for (const std::shared_ptr<spdlog::logger>& logger : { Log::GetCoreLogger(), Log::GetClientLogger() }) {
					if (!logger) continue;
					m_Levels.emplace_back(logger, logger->level());
					logger->set_level(spdlog::level::off);
				}
			}
			~QuietEngineLog() {
				for (const auto& [logger, level] : m_Levels) logger->set_level(level);
			}

		private:
			std::vector<std::pair<std::shared_ptr<spdlog::logger>, spdlog::level::level_enum>> m_Levels;
		};

		// Why a listed native package never reached FunkePackage_OnLoad.
		std::string DescribeUnloadable(const FunkeProject& project, const std::string& name) {
			std::vector<std::filesystem::path> candidates;
			PackageHostDetail::AppendProjectNativeCandidates(project, FunkeProject::GetActiveBuildConfiguration(), { name }, candidates);
			// Engine packages build next to the tools: bin/<config>/Pkg.<Name>.Native/.
			const std::string folder = "Pkg." + name + ".Native";
			const std::filesystem::path engineBuild = Path::FromUtf8(Path::ExecutableDir()).parent_path() / folder
				/ Platform::SharedLibraryFileName(folder);
			std::error_code error;
			if (std::filesystem::exists(engineBuild, error)) candidates.push_back(engineBuild);
			if (candidates.empty()) return "it has no native " + FunkeProject::GetActiveBuildConfiguration() + " build";
			std::string engineSha256;
			std::string engineError;
			(void)PackageHostDetail::GetRunningEngineLibraryPath(&engineSha256, &engineError);
			std::string reason;
			for (const std::filesystem::path& candidate : candidates) {
				if (PackageHostDetail::ValidateNativePackageCompatibility(candidate, engineSha256, reason)) return "package resolution left it out; see funke package list";
			}
			return reason;
		}
	}

	struct ProjectPackages::Host {
		HeadlessPackageApplication App;
		bool Running = false;
	};

	ProjectPackages::ProjectPackages(const FunkeProject& project) : m_ProjectRoot(project.RootDirectory) {
		// Listed packages and their dependencies (Funke.UI.CSharp brings Funke.UI), as PackageHost loads them.
		const std::vector<PackageManifest> manifests = PackageHostDetail::DiscoverPackageManifests(project);
		std::vector<std::string> wanted = project.Packages;
		std::vector<std::string> native;
		std::vector<std::string> engineOwned;
		const std::filesystem::path projectRoot = Path::FromUtf8(project.RootDirectory).lexically_normal();
		for (std::size_t i = 0; i < wanted.size(); ++i) {
			const auto manifest = std::find_if(manifests.begin(), manifests.end(),
				[&](const PackageManifest& candidate) { return candidate.Name == wanted[i]; });
			if (manifest == manifests.end()) continue;
			if (manifest->HasNativeLayer) native.push_back(manifest->Name);
			const std::filesystem::path relative = Path::FromUtf8(manifest->PackageDir).lexically_normal().lexically_relative(projectRoot);
			if (relative.empty() || *relative.begin() == "..") engineOwned.push_back(manifest->Name);
			for (const PackageDependency& dependency : manifest->Dependencies) {
				if (std::find(wanted.begin(), wanted.end(), dependency.Name) == wanted.end()) wanted.push_back(dependency.Name);
			}
		}
		if (native.empty()) return;

		{
			QuietEngineLog quiet;
			m_Host = std::make_unique<Host>();
			m_Host->Running = m_Host->App.BeginRun();
		}
		if (!m_Host->Running) {
			for (const std::string& name : native) {
				m_Skipped.push_back({ name, "the headless package host did not start (rerun with --verbose)", false });
			}
			return;
		}
		// Packages were resolved against the project's modules; the checks still cover every compiled component, as
		// they do without a project.
		EngineModules::ActivateAllCompiled();
		for (const LoadedPackage& loaded : PackageHost::GetLoaded()) m_Loaded.push_back(loaded.Name);
		for (const std::string& name : native) {
			if (PackageHost::IsPackageLoaded(name)) continue;
			const PackageLoadFailure* failure = PackageHost::FindLoadFailure(name);
			const bool engine = std::find(engineOwned.begin(), engineOwned.end(), name) != engineOwned.end();
			m_Skipped.push_back({ name, failure ? failure->Reason : DescribeUnloadable(project, name), engine });
		}
	}

	ProjectPackages::~ProjectPackages() {
		if (!m_Host || !m_Host->Running) return;
		QuietEngineLog quiet;
		Application::SetIsPlaying(false);
		// Scenes and the component registry go first, then PackageHost unloads the libraries.
		m_Host->App.FinishRunCycle();
		// Application shutdown cancels every later Process::Run.
		Process::ResetCancellation();
	}

	void ProjectPackages::NoteSkipped() const {
		std::string projectArgument = m_ProjectRoot;
		if (projectArgument.find(' ') != std::string::npos) projectArgument = "\"" + projectArgument + "\"";
		for (const Skipped& skipped : m_Skipped) {
			// Validation stays read-only; `funke package build` is the editor's rebuild on open without the editor.
			const std::string fix = skipped.EnginePackage
				? "Rebuild the engine package Pkg." + skipped.Name + ".Native with this engine."
				: "`funke package build --project " + projectArgument + "` rebuilds its native layer against this engine.";
			Note("note: package " + skipped.Name + " is not loaded (" + skipped.Reason + "); its components stay unchecked. " + fix);
		}
	}

} // namespace Funke::Cli
