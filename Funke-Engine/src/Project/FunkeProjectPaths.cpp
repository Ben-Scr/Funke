#include "pch.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/FunkeProjectInternal.hpp"
#include "Project/EngineSdk.hpp"
#include "Core/Version.hpp"
#include "Serialization/Path.hpp"
#include <algorithm>
#include <cctype>

// Engine and package paths the runtime needs to load packages; the build tooling lives in Funke-Tooling.
namespace Funke {
	using namespace ProjectInternal;

	bool ProjectInternal::IsSafeBuildPathToken(std::string_view value, bool allowDot) {
		if (value.empty() || value == "." || value == "..") return false;
		if (allowDot && (value.front() == '.' || value.back() == '.'
			|| value.find("..") != std::string_view::npos)) return false;
		return std::all_of(value.begin(), value.end(), [allowDot](unsigned char c) {
			return std::isalnum(c) || c == '-' || c == '_' || (allowDot && c == '.');
		});
	}

	std::string FunkeProject::GetEngineRootDir() {
		const std::filesystem::path root = ResolveEngineRoot();
		return root.empty() ? std::string{} : Path::ToGenericUtf8(root);
	}

	EngineSdk::Installation FunkeProject::GetEngineInstallation() {
		return EngineSdk::Resolve(Path::FromUtf8(Path::ExecutableDir()), EngineSdk::HostPlatform(), EngineSdk::HostArchitecture(), FNK_VERSION);
	}

	std::string FunkeProject::GetProjectPackageOutputDirectory(const std::string& projectRootDir,
		const std::string& packageTarget, const std::string& configuration) {
		const std::string platformDirectory = GetNativeBuildPlatformDirectory();
		if (projectRootDir.empty() || platformDirectory.empty()
			|| !IsSafeBuildPathToken(packageTarget, true)
			|| !IsSafeBuildPathToken(configuration, false)) {
			return {};
		}

		return Path::ToGenericUtf8(Path::FromUtf8(projectRootDir)
			/ ".funke" / "build" / "packages" / "bin"
			/ (configuration + "-" + platformDirectory)
			/ packageTarget);
	}

	std::string FunkeProject::GetProjectNativePackageLibraryPath(const std::string& projectRootDir,
		const std::string& packageName, const std::string& configuration) {
		if (!IsSafeBuildPathToken(packageName, true)) return {};
		const std::string targetName = "Pkg." + packageName + ".Native";
		const std::string outputDirectory =
			GetProjectPackageOutputDirectory(projectRootDir, targetName, configuration);
		if (outputDirectory.empty()) return {};
		return Path::ToGenericUtf8(Path::FromUtf8(outputDirectory)
			/ GetSharedLibraryFilename(targetName));
	}
}
