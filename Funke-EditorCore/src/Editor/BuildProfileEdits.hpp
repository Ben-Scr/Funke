#pragma once

#include "Core/UUID.hpp"
#include "Project/FunkeBuildProfile.hpp"
#include "Serialization/FileStamp.hpp"
#include "Serialization/Path.hpp"
#include "Undo/AssetFileHistory.hpp"

#include <stdexcept>
#include <utility>

namespace Funke::BuildProfileEdits {
	inline bool Activate(FunkeProject& project, const std::string& name) {
		if (project.ActiveBuildProfileName == name) return true;
		std::string previous = project.ActiveBuildProfileName;
		project.ActiveBuildProfileName = name;
		if (project.Save()) return true;
		project.ActiveBuildProfileName = std::move(previous);
		return false;
	}

	inline bool Rename(FunkeProject& project, const FunkeBuildProfile& profile, const std::string& name,
		bool active, std::string& error) {
		namespace fs = std::filesystem;
		const auto folder = Path::FromUtf8(project.GetBuildProfilesDirectory());
		const auto source = folder / Path::FromUtf8(profile.Name + std::string(FunkeBuildProfile::FileExtension));
		const auto target = folder / Path::FromUtf8(name + std::string(FunkeBuildProfile::FileExtension));
		const auto work = folder / (".rename-" + std::to_string(uint64_t(UUID())));
		const auto original = work / "original", updated = work / "updated";
		std::error_code ec;
		if (folder.empty() || !fs::create_directory(work, ec)) {
			error = "Could not stage the profile rename.";
			return false;
		}

		// Keep the exact original until both the profile and project.json have been saved.
		bool parked = false, published = false;
		try {
			auto copy = profile;
			copy.Name = name;
			if (!copy.Save(Path::ToUtf8(updated))) throw std::runtime_error("Could not save the renamed profile.");
			if (KnownFileStamps::HasChangedOnDisk(Path::ToUtf8(source)))
				throw std::runtime_error("Profile changed on disk. Reloaded it, reapply your change.");
			AssetFileHistory::RenameExclusive(source, original);
			parked = true;
			AssetFileHistory::RenameExclusive(updated, target);
			published = true;
			if (active && !Activate(project, name)) throw std::runtime_error("Could not save project.json.");
		} catch (const std::exception& failure) {
			error = failure.what();
			try {
				if (published) AssetFileHistory::RenameExclusive(target, updated);
				if (parked) AssetFileHistory::RenameExclusive(original, source);
			} catch (const std::exception& rollback) {
				error += " Recovery files in " + Path::ToUtf8(work) + ": " + rollback.what();
				return false;
			}
			fs::remove(updated, ec);
			fs::remove(work, ec);
			return false;
		}
		fs::remove(original, ec);
		fs::remove(work, ec);
		KnownFileStamps::Forget(Path::ToUtf8(source));
		KnownFileStamps::Record(Path::ToUtf8(target));
		return true;
	}
}
