#pragma once

#include "Project/FunkeProject.hpp"

#include <filesystem>
#include <string>
#include <string_view>

// FUNKE_API: Funke-Tooling (project creation and package builds) shares these with the engine.
namespace Funke::ProjectInternal {
	FUNKE_API bool IsValidSceneName(std::string_view value);
	std::string CleanAspectName(std::string_view name);
	FUNKE_API bool IsSafeBuildPathToken(std::string_view value, bool allowDot);
	FUNKE_API void ResolvePaths(FunkeProject& project);
	FUNKE_API void ReportCreateProgress(const FunkeProject::CreateProgressCallback& callback, float progress, std::string_view stage);
	FUNKE_API std::filesystem::path ResolveEngineRoot();
	FUNKE_API std::string GetSharedLibraryFilename(const std::string& targetName);
	FUNKE_API std::string GetNativeBuildPlatformDirectory();
	FUNKE_API bool ConfigurePackages(const FunkeProject& project, std::string* outError);
	FUNKE_API bool EnsureManagedSdkGlobalJson(const FunkeProject& project, std::string* outError);
	FUNKE_API bool EnsureManagedSolutionHeader(const FunkeProject& project, std::string* outError);
	FUNKE_API Json::Value BuildProjectJson(const FunkeProject& project);
}
