#include <pch.hpp>
#include "Editor/SceneRecovery.hpp"

#include "Core/Application.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/FileStamp.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SceneSerializer.hpp"

#include <algorithm>
#include <system_error>
#include <unordered_set>

namespace Funke::SceneRecovery {
	namespace {
		constexpr const char* k_Extension = ".scene";

		std::string SceneName(const std::filesystem::path& file, Store store) {
			std::string name = Path::ToUtf8(file.stem());
			// Project scene names cannot contain "..". Keep older deferred sessions separate.
			if (store == Store::UIEditor) {
				if (const auto sep = name.find(".."); sep != std::string::npos) name.resize(sep);
			}
			return name;
		}
	}

	std::filesystem::path RecoveryDirectory(Store store) {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project || project->RootDirectory.empty()) return {};
		return Path::FromUtf8(project->RootDirectory) / ".funke" / (store == Store::Editor ? "Recovery" : "UIEditorRecovery");
	}

	SnapshotResult SnapshotDirtyScenes(Store store, const Scene* edited, uint64_t session) {
		SnapshotResult result;
		FunkeProject* project = ProjectManager::GetCurrentProject();
		const std::filesystem::path directory = RecoveryDirectory(store);
		std::error_code ec;
		const auto collectOlderCopies = [&](const std::unordered_set<std::string>& saved) {
			if (directory.empty() || !std::filesystem::is_directory(directory, ec)) return;
			for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
				if (!entry.is_regular_file(ec) || entry.path().extension() != k_Extension) continue;
				std::string name = SceneName(entry.path(), store);
				if (!saved.contains(name)) result.OlderCopies.push_back(std::move(name));
			}
		};
		if (!project || directory.empty()) {
			result.SkipReason = "No project is open.";
			return result;
		}
		// Play mode mutates scenes at runtime; the copy from the last edit-mode snapshot stays.
		if (Application::GetIsPlaying()) {
			result.SkipReason = "The error happened in Play mode, where scene changes are not kept for recovery.";
			collectOlderCopies({});
			return result;
		}

		std::unordered_set<std::string> keep;
		std::unordered_set<std::string> saved;
		bool directoryReady = false;
		for (const std::weak_ptr<Scene>& weak : SceneManager::GetLoadedScenes()) {
			const std::shared_ptr<Scene> scene = weak.lock();
			if (!scene || !scene->IsLoaded() || scene->IsLifecycleSuspended()) continue;
			if (store == Store::UIEditor ? scene.get() != edited : !scene->IsDirty()) continue;

			const std::string name = scene->GetName();
			const std::string fileName = name + (store == Store::UIEditor && session ? ".." + std::to_string(session) : "") + k_Extension;
			keep.insert(fileName);
			if (!directoryReady) {
				std::filesystem::create_directories(directory, ec);
				directoryReady = !ec && std::filesystem::is_directory(directory, ec);
				if (!directoryReady && result.Error.empty())
					result.Error = "Could not create '" + Path::ToUtf8(directory) + "'" + (ec ? ": " + ec.message() : std::string{});
			}
			if (directoryReady && SceneSerializer::SaveToFile(*scene, Path::ToUtf8(directory / Path::FromUtf8(fileName)), false)) {
				// SaveToFile clears the flag; the scene itself is still unsaved.
				scene->MarkDirty();
				result.Saved.push_back(name);
				if (store == Store::UIEditor) result.EditedCopy = directory / Path::FromUtf8(fileName);
				saved.insert(name);
			}
			else {
				scene->MarkDirty();
				result.Failed.push_back(name);
			}
		}
		if (!result.Failed.empty() && result.Error.empty()) result.Error = "The scene could not be written (details in the log).";

		if (store == Store::Editor && std::filesystem::is_directory(directory, ec)) {
			for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
				if (!keep.contains(Path::ToUtf8(entry.path().filename()))) {
					std::filesystem::remove(entry.path(), ec);
				}
			}
		}
		collectOlderCopies(saved);
		return result;
	}

	std::string DescribeCrashSnapshot(const SnapshotResult& result) {
		const auto join = [](const std::vector<std::string>& names) {
			std::string text;
			for (size_t i = 0; i < names.size(); ++i) {
				if (i) text += i + 1 == names.size() ? " and " : ", ";
				text += "'" + names[i] + "'";
			}
			return text;
		};
		std::unordered_set<std::string> older(result.OlderCopies.begin(), result.OlderCopies.end());
		std::vector<std::string> failedWithCopy;
		std::vector<std::string> lost;
		for (const std::string& name : result.Failed) (older.contains(name) ? failedWithCopy : lost).push_back(name);
		std::vector<std::string> otherCopies;
		for (const std::string& name : result.OlderCopies) {
			if (std::find(result.Failed.begin(), result.Failed.end(), name) == result.Failed.end()) otherCopies.push_back(name);
		}

		std::string text;
		const auto line = [&](const std::string& sentence) {
			if (!text.empty()) text += "\n\n";
			text += sentence;
		};
		if (!result.SkipReason.empty()) line(result.SkipReason);
		if (!result.Saved.empty())
			line("Unsaved changes in " + join(result.Saved) + " were kept and will be offered for recovery the next time you open this project.");
		if (!failedWithCopy.empty())
			line("No recovery copy could be written for " + join(failedWithCopy) + " (" + result.Error +
				"). An earlier copy will be offered instead; it may be missing your latest changes.");
		if (!lost.empty())
			line("No recovery copy could be written for " + join(lost) + " (" + result.Error + "). Their unsaved changes are lost.");
		if (!otherCopies.empty())
			line("An earlier recovery copy of " + join(otherCopies) + " will be offered; it may be missing your latest changes.");
		if (text.empty()) line("There were no unsaved scene changes.");
		return text;
	}

	std::vector<PendingScene> FindPending(Store store) {
		std::vector<PendingScene> pending;
		FunkeProject* project = ProjectManager::GetCurrentProject();
		const std::filesystem::path directory = RecoveryDirectory(store);
		std::error_code ec;
		if (!project || directory.empty() || !std::filesystem::is_directory(directory, ec)) return pending;

		for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
			if (!entry.is_regular_file(ec) || entry.path().extension() != k_Extension) continue;
			PendingScene scene;
			scene.SceneName = SceneName(entry.path(), store);
			scene.RecoveryFile = entry.path();
			scene.ScenePath = project->GetSceneFilePath(scene.SceneName);
			if (!scene.ScenePath.empty()) pending.push_back(std::move(scene));
		}
		return pending;
	}

	bool RestoreAll(const std::vector<PendingScene>& pending, std::string* outError) {
		std::error_code ec;
		for (const PendingScene& scene : pending) {
			const std::string source = Path::ToUtf8(scene.RecoveryFile);
			const auto stamp = FileStamp::Read(source);
			Json::Value root;
			if (!stamp.Exists || !SceneSerializer::PrepareFile(source, root) || !root.IsObject()
				|| !root.FindMember("name") || root.FindMember("name")->AsStringOr() != scene.SceneName) {
				if (outError) *outError = "Invalid recovery copy for '" + scene.SceneName + "'. The scene was left unchanged.";
				return false;
			}
			// A valid header is insufficient. Check entity data and identities without touching the live scene.
			const auto candidate = Scene::CreateDetachedScene(scene.SceneName);
			if (!SceneSerializer::DeserializeScene(*candidate, root, source)) {
				if (outError) *outError = "Cannot load the recovery copy of '" + scene.SceneName + "'. The scene was left unchanged.";
				return false;
			}
			const auto bytes = File::ReadAllBytes(source);
			if (bytes.size() != stamp.Size || FileStamp::Read(source) != stamp) {
				if (outError) *outError = "The recovery copy of '" + scene.SceneName + "' changed while reading it.";
				return false;
			}
			const std::filesystem::path target = Path::FromUtf8(scene.ScenePath);
			if (std::filesystem::exists(target, ec)) {
				std::filesystem::path backup = target;
				backup += ".bak";
				std::filesystem::copy_file(target, backup, std::filesystem::copy_options::overwrite_existing, ec);
				if (ec) {
					if (outError) *outError = "Could not back up '" + scene.ScenePath + "': " + ec.message();
					return false;
				}
			}
			std::filesystem::create_directories(target.parent_path(), ec);
			// Publish by rename so a failed copy cannot leave a partial scene in Assets.
			if (ec || !File::WriteAllBytes(scene.ScenePath, bytes)) {
				if (outError) *outError = "Could not restore '" + scene.ScenePath + "'" + (ec ? ": " + ec.message() : ". See Log for details.");
				return false;
			}
		}
		for (const auto& scene : pending) std::filesystem::remove(scene.RecoveryFile, ec);
		return true;
	}

	void DiscardAll() {
		const std::filesystem::path directory = RecoveryDirectory();
		std::error_code ec;
		if (!directory.empty()) std::filesystem::remove_all(directory, ec);
	}
}
