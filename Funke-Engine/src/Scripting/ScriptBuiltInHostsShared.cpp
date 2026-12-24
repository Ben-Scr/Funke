#include "pch.hpp"
#include "Scripting/ScriptBuiltInHostsInternal.hpp"
#include "Core/Log.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Serialization/Path.hpp"
#include "Utils/StringHelper.hpp"

#include <algorithm>

namespace Funke {
	namespace {
		bool ShouldIgnoreBuildInputDirectory(const std::filesystem::path& directoryPath)
		{
			const std::string name = StringHelper::ToLower(Path::ToUtf8(directoryPath.filename()));
			return name == ".git"
				|| name == ".vs"
				|| name == ".idea"
				|| name == "bin"
				|| name == "bin-int"
				|| name == "obj"
				|| name == "build"
				|| name == "out";
		}

		bool MatchesBuildInputPattern(const std::filesystem::path& filePath, const std::vector<std::string>& patterns)
		{
			if (patterns.empty()) {
				return true;
			}

			const std::string fileName = StringHelper::ToLower(Path::ToUtf8(filePath.filename()));
			const std::string extension = StringHelper::ToLower(Path::ToUtf8(filePath.extension()));

			for (const std::string& pattern : patterns) {
				const std::string normalized = StringHelper::ToLower(pattern);
				if (normalized.empty()) {
					continue;
				}

				if (normalized.front() == '.') {
					if (extension == normalized) {
						return true;
					}
				}
				else if (fileName == normalized) {
					return true;
				}
			}

			return false;
		}

		void UpdateLatestBuildInputTime(
			const std::filesystem::path& filePath,
			std::filesystem::file_time_type& latestWriteTime,
			bool& foundInput)
		{
			std::error_code ec;
			const std::filesystem::file_time_type writeTime = std::filesystem::last_write_time(filePath, ec);
			if (ec) {
				return;
			}

			if (!foundInput || writeTime > latestWriteTime) {
				latestWriteTime = writeTime;
				foundInput = true;
			}
		}

		bool TryGetLatestBuildInputTime(
			const std::vector<std::string>& targets,
			const std::vector<std::string>& patterns,
			std::filesystem::file_time_type& latestWriteTime)
		{
			bool foundInput = false;

			for (const std::string& targetString : targets) {
				if (targetString.empty()) {
					continue;
				}

				const std::filesystem::path target(targetString);
				std::error_code ec;
				if (std::filesystem::is_directory(target, ec) && !ec) {
					for (std::filesystem::recursive_directory_iterator it(target, std::filesystem::directory_options::skip_permission_denied, ec), end;
						 it != end;
						 it.increment(ec)) {
						if (ec) {
							ec.clear();
							continue;
						}

						if (it->is_directory(ec)) {
							if (!ec && ShouldIgnoreBuildInputDirectory(it->path())) {
								it.disable_recursion_pending();
							}
							ec.clear();
							continue;
						}

						if (!it->is_regular_file(ec) || ec || !MatchesBuildInputPattern(it->path(), patterns)) {
							ec.clear();
							continue;
						}

						UpdateLatestBuildInputTime(it->path(), latestWriteTime, foundInput);
					}

					continue;
				}

				ec.clear();
				if (!std::filesystem::is_regular_file(target, ec) || ec || !MatchesBuildInputPattern(target, patterns)) {
					continue;
				}

				UpdateLatestBuildInputTime(target, latestWriteTime, foundInput);
			}

			return foundInput;
		}

	}

	namespace ScriptSystemInternal {
		bool IsTaskRunning(const std::shared_ptr<ScriptSystemProcessTaskState>& task)
		{
			return task && !task->Completed.load(std::memory_order_acquire);
		}

		void AbandonTask(std::shared_ptr<ScriptSystemProcessTaskState>& task, std::string_view description)
		{
			if (!task) {
				return;
			}

			const bool stillRunning = !task->Completed.load(std::memory_order_acquire);
			if (stillRunning) {
				task->Abandoned.store(true, std::memory_order_release);
				FNK_CORE_WARN_TAG("ScriptSystem", "{} is still running during teardown; detaching so shutdown stays non-blocking", description);
			}

			task.reset();
		}

		bool BuildArtifactIsStale(
			const std::vector<std::string>& inputTargets,
			const std::vector<std::string>& inputPatterns,
			const std::filesystem::path& artifactPath)
		{
			std::filesystem::file_time_type latestInputWriteTime{};
			if (!TryGetLatestBuildInputTime(inputTargets, inputPatterns, latestInputWriteTime)) {
				return false;
			}

			std::error_code ec;
			if (artifactPath.empty() || !std::filesystem::exists(artifactPath, ec) || ec) {
				return true;
			}

			const std::filesystem::file_time_type artifactWriteTime = std::filesystem::last_write_time(artifactPath, ec);
			if (ec) {
				return true;
			}

			return latestInputWriteTime > artifactWriteTime;
		}

		void InitializeRegisteredGlobalSystems()
		{
			const FunkeProject* project = ProjectManager::GetCurrentProject();
			std::vector<std::string> classNames;
			if (project) {
				for (const auto& registration : project->GlobalSystems) {
					if (registration.Active && !registration.ClassName.empty()) classNames.push_back(registration.ClassName);
				}
			}
			ScriptEngine::InitializeGlobalSystems(classNames);
		}
	}
} // namespace Funke
