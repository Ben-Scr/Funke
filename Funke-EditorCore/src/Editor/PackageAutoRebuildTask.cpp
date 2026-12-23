#include <pch.hpp>
#include "Editor/PackageAutoRebuildTask.hpp"

#include "Core/Log.hpp"
#include "Core/PackageHost.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/PackageAutoRebuild.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <atomic>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace Funke::PackageAutoRebuildTask {

	namespace {
		struct State {
			std::mutex Mutex;
			std::thread Worker;
			std::atomic<bool> Running = false;
			bool Finished = false;
			float Progress = 0.0f;
			std::string Stage;
			std::string Names;
			std::string ProjectRoot;
			PackageAutoRebuild::Result Result;
		};
		// Static: the editor layer is rebuilt by an in-process reload, the startup build is not.
		State s_State;

		std::optional<Failure> s_Failure;

		std::string JoinNames(const std::vector<std::string>& names) {
			std::string joined;
			for (const std::string& name : names) joined += (joined.empty() ? "" : ", ") + name;
			return joined;
		}

		void ShowFailure(std::string names, std::string logPath, std::string projectRoot, std::vector<std::string> errors, bool repeated) {
			s_Failure = Failure{ std::move(names), std::move(logPath), std::move(projectRoot), std::move(errors), repeated };
		}

		void Finish() {
			if (s_State.Worker.joinable()) s_State.Worker.join();
			PackageAutoRebuild::Result result;
			std::string names;
			std::string projectRoot;
			{
				std::scoped_lock lock(s_State.Mutex);
				s_State.Finished = false;
				result = std::move(s_State.Result);
				names = s_State.Names;
				projectRoot = s_State.ProjectRoot;
			}
			PackageHost::SetPendingRebuild(result.StillStale);
			if (result.Succeeded) {
				const size_t loaded = PackageHost::LoadInstalled();
				FNK_CORE_INFO_TAG("Editor", "Rebuilt package(s) {} in {:.1f} s against the running engine; loaded {} package(s).",
					names, result.Seconds, loaded);
				return;
			}
			// Packages that did build load below; only the rest are missing.
			if (!result.StillStale.empty()) names = JoinNames(result.StillStale);
			std::string errors;
			for (const std::string& line : result.Errors) errors += "\n    " + line;
			FNK_CORE_ERROR_TAG("Editor", "Automatic rebuild of package(s) {} failed; the project opens without them. Log: {}{}",
				names, result.LogPath, errors);
			// Whatever did build (other packages, a C# layer) still loads.
			PackageHost::LoadInstalled();
			ShowFailure(names, result.LogPath, projectRoot, result.Errors, false);
		}
	}

	void Begin(const FunkeProject& project) {
		if (s_State.Running.load(std::memory_order_acquire) || project.Packages.empty()) return;
		const std::string configuration = FunkeProject::GetActiveBuildConfiguration();
		std::string engineSha256;
		PackageHostDetail::GetRunningEngineLibraryPath(&engineSha256);
		const PackageAutoRebuild::Inspection inspection = PackageAutoRebuild::Inspect(project, configuration, engineSha256);
		if (inspection.Stale.empty()) return;

		// Source-only edits leave the old DLL ABI-compatible. Loading it here pins the old code for the entire session.
		PackageHost::SetPendingRebuild(inspection.Stale);
		const std::string names = JoinNames(inspection.Stale);
		if (inspection.Blocked) {
			FNK_CORE_ERROR_TAG("Editor", "Package(s) {} are out of date, and their last automatic rebuild for this engine and "
				"these sources failed; not retrying (log: {}). The project opens without them.", names, inspection.LogPath);
			ShowFailure(names, inspection.LogPath, project.RootDirectory, inspection.LastErrors, true);
			return;
		}

		FNK_CORE_INFO_TAG("Editor", "Rebuilding out-of-date package(s) in the background: {}", names);
		{
			std::scoped_lock lock(s_State.Mutex);
			s_State.Finished = false;
			s_State.Progress = 0.0f;
			s_State.Stage = "Preparing package workspace...";
			s_State.Names = names;
			s_State.ProjectRoot = project.RootDirectory;
			s_State.Result = {};
		}
		s_State.Running.store(true, std::memory_order_release);
		// A copy: the main thread keeps editing the open project while this builds.
		s_State.Worker = std::thread([project = project, configuration, engineSha256, stale = inspection.Stale]() {
			PackageAutoRebuild::Result result;
			try {
				result = PackageAutoRebuild::Rebuild(project, configuration, engineSha256, [](float progress, std::string_view stage) {
					std::scoped_lock lock(s_State.Mutex);
					s_State.Progress = std::max(s_State.Progress, progress);
					s_State.Stage = std::string(stage);
				});
			}
			catch (const std::exception& exception) {
				result.StillStale = stale;
				result.Errors.push_back(std::string("Package rebuild failed: ") + exception.what());
			}
			{
				std::scoped_lock lock(s_State.Mutex);
				s_State.Result = std::move(result);
				s_State.Progress = 1.0f;
				s_State.Finished = true;
			}
			s_State.Running.store(false, std::memory_order_release);
		});
	}

	bool Pending() { return s_State.Worker.joinable(); }

	bool HoldsStartup() {
		if (s_State.Running.load(std::memory_order_acquire)) return true;
		bool finished = false;
		{
			std::scoped_lock lock(s_State.Mutex);
			finished = s_State.Finished;
		}
		if (finished) Finish();
		return false;
	}

	std::string GetStatusText() {
		if (!s_State.Running.load(std::memory_order_acquire)) return {};
		std::scoped_lock lock(s_State.Mutex);
		return "Rebuilding " + s_State.Names + " for this engine: " + s_State.Stage;
	}

	float GetProgress() {
		std::scoped_lock lock(s_State.Mutex);
		return s_State.Progress;
	}

	const Failure* GetFailure() { return s_Failure ? &*s_Failure : nullptr; }
	void DismissFailure() { s_Failure.reset(); }

	void Shutdown() {
		s_Failure.reset();
		if (!s_State.Worker.joinable()) return;
		if (s_State.Running.load(std::memory_order_acquire)) Process::CancelAll();
		s_State.Worker.join();
		Process::ResetCancellation();
		std::scoped_lock lock(s_State.Mutex);
		s_State.Finished = false;
	}

} // namespace Funke::PackageAutoRebuildTask
