#include "pch.hpp"
#include "Project/PackageAssemblyCopies.hpp"

#include "Project/FunkeProject.hpp"
#include "Serialization/Path.hpp"

namespace Funke::PackageAssemblyCopies {

	namespace {
		bool Differs(const std::filesystem::path& source, const std::filesystem::path& destination) {
			std::error_code ec;
			const auto sourceSize = std::filesystem::file_size(source, ec);
			if (ec) return false;
			const auto destinationSize = std::filesystem::file_size(destination, ec);
			if (ec || sourceSize != destinationSize) return true;
			const auto sourceTime = std::filesystem::last_write_time(source, ec);
			if (ec) return false;
			const auto destinationTime = std::filesystem::last_write_time(destination, ec);
			return ec || sourceTime != destinationTime;
		}
	}

	std::vector<Copy> FindStale(const std::string& projectRootDir, const std::filesystem::path& assemblyDirectory,
		const std::string& configuration) {
		std::vector<Copy> stale;
		std::error_code ec;
		if (projectRootDir.empty() || !std::filesystem::is_directory(assemblyDirectory, ec) || ec) return stale;

		for (const auto& entry : std::filesystem::directory_iterator(assemblyDirectory, std::filesystem::directory_options::skip_permission_denied, ec)) {
			if (ec) break;
			std::error_code entryEc;
			if (!entry.is_regular_file(entryEc) || entryEc) continue;
			const std::filesystem::path& destination = entry.path();
			const std::string extension = Path::ToUtf8(destination.extension());
			const std::string target = Path::ToUtf8(destination.stem());
			if ((extension != ".dll" && extension != ".pdb") || target.rfind("Pkg.", 0) != 0) continue;

			const std::string outputDirectory = FunkeProject::GetProjectPackageOutputDirectory(projectRootDir, target, configuration);
			if (outputDirectory.empty()) continue;
			const std::filesystem::path source = Path::FromUtf8(outputDirectory) / destination.filename();
			if (!std::filesystem::is_regular_file(source, entryEc) || entryEc) continue;
			if (Differs(source, destination)) stale.push_back({ source, destination });
		}
		std::sort(stale.begin(), stale.end(), [](const Copy& a, const Copy& b) { return a.Destination < b.Destination; });
		return stale;
	}

	std::vector<Copy> Refresh(const std::string& projectRootDir, const std::filesystem::path& assemblyDirectory,
		const std::string& configuration, std::string* errorMessage) {
		std::vector<Copy> failed;
		for (const Copy& copy : FindStale(projectRootDir, assemblyDirectory, configuration)) {
			std::error_code ec;
			// FindStale compares write times, and only Windows' copy_file keeps the source's. Read it before
			// copying, so a package rebuilt meanwhile still counts as stale.
			const auto writeTime = std::filesystem::last_write_time(copy.Source, ec);
			if (!ec) std::filesystem::copy_file(copy.Source, copy.Destination, std::filesystem::copy_options::overwrite_existing, ec);
			if (!ec) std::filesystem::last_write_time(copy.Destination, writeTime, ec);
			if (!ec) continue;
			if (errorMessage && errorMessage->empty()) *errorMessage = Path::ToUtf8(copy.Destination) + ": " + ec.message();
			failed.push_back(copy);
		}
		return failed;
	}

} // namespace Funke::PackageAssemblyCopies
