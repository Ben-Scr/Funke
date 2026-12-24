#include "pch.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <thread>

#if defined(FNK_PLATFORM_WINDOWS)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif

namespace Funke {
	namespace {
		std::string TrimWhitespace(std::string value)
		{
			const auto first = std::find_if_not(value.begin(), value.end(), [](unsigned char ch) {
				return std::isspace(ch) != 0;
			});
			const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char ch) {
				return std::isspace(ch) != 0;
			}).base();

			if (first >= last) {
				return {};
			}

			return std::string(first, last);
		}

#if defined(FNK_PLATFORM_WINDOWS)
		std::optional<std::filesystem::path> NormalizeExecutablePath(std::filesystem::path candidate, const char* executableName)
		{
			if (candidate.empty()) {
				return std::nullopt;
			}

			std::error_code ec;
			if (std::filesystem::is_directory(candidate, ec) && !ec) {
				candidate /= executableName;
			}

			ec.clear();
			if (!std::filesystem::is_regular_file(candidate, ec) || ec) {
				return std::nullopt;
			}

			ec.clear();
			const std::filesystem::path canonical = std::filesystem::weakly_canonical(candidate, ec);
			return ec ? candidate.lexically_normal() : canonical;
		}

		std::optional<std::filesystem::path> GetEnvironmentExecutablePath(const char* variableName, const char* executableName)
		{
			const char* value = std::getenv(variableName);
			if (value == nullptr || value[0] == '\0') {
				return std::nullopt;
			}

			return NormalizeExecutablePath(std::filesystem::path(value), executableName);
		}

		std::optional<std::filesystem::path> SearchExecutableOnPath(const char* executableName)
		{
			char stackBuffer[MAX_PATH]{};
			char* filePart = nullptr;
			DWORD length = SearchPathA(nullptr, executableName, nullptr, MAX_PATH, stackBuffer, &filePart);
			if (length > 0 && length < MAX_PATH) {
				return NormalizeExecutablePath(std::filesystem::path(stackBuffer), executableName);
			}

			if (length >= MAX_PATH) {
				std::string dynamicBuffer(static_cast<size_t>(length) + 1, '\0');
				length = SearchPathA(nullptr, executableName, nullptr,
					static_cast<DWORD>(dynamicBuffer.size()), dynamicBuffer.data(), &filePart);
				if (length > 0 && length < dynamicBuffer.size()) {
					dynamicBuffer.resize(length);
					return NormalizeExecutablePath(std::filesystem::path(dynamicBuffer), executableName);
				}
			}

			return std::nullopt;
		}

		void AppendCMakeCandidate(std::vector<std::filesystem::path>& candidates,
			const char* environmentVariable,
			const std::filesystem::path& relativePath)
		{
			const char* root = std::getenv(environmentVariable);
			if (root == nullptr || root[0] == '\0') {
				return;
			}

			candidates.emplace_back(std::filesystem::path(root) / relativePath);
		}

		std::optional<std::filesystem::path> ResolveVisualStudioCMakeWithVswhere()
		{
			const char* programFilesX86 = std::getenv("ProgramFiles(x86)");
			if (programFilesX86 == nullptr || programFilesX86[0] == '\0') {
				return std::nullopt;
			}

			const std::filesystem::path vswherePath =
				std::filesystem::path(programFilesX86) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe";
			auto normalizedVswhere = NormalizeExecutablePath(vswherePath, "vswhere.exe");
			if (!normalizedVswhere) {
				return std::nullopt;
			}

			Process::Result result = Process::Run({
				normalizedVswhere->string(),
				"-latest",
				"-requires", "Microsoft.VisualStudio.Component.VC.CMake.Project",
				"-property", "installationPath"
			});

			if (!result.Succeeded()) {
				return std::nullopt;
			}

			const std::string installPath = TrimWhitespace(result.Output);
			if (installPath.empty()) {
				return std::nullopt;
			}

			return NormalizeExecutablePath(
				std::filesystem::path(installPath) / "Common7" / "IDE" / "CommonExtensions" /
					"Microsoft" / "CMake" / "CMake" / "bin" / "cmake.exe",
				"cmake.exe");
		}

		std::optional<std::string> ResolveCMakeExecutable()
		{
			static std::optional<std::string> cachedCMakeExecutable;
			if (cachedCMakeExecutable) {
				return cachedCMakeExecutable;
			}

			for (const char* variableName : { "FUNKE_CMAKE_PATH", "CMAKE_COMMAND", "CMAKE_EXE" }) {
				if (auto path = GetEnvironmentExecutablePath(variableName, "cmake.exe")) {
					cachedCMakeExecutable = Path::ToUtf8(*path);
					return cachedCMakeExecutable;
				}
			}

			if (auto path = SearchExecutableOnPath("cmake.exe")) {
				cachedCMakeExecutable = Path::ToUtf8(*path);
				return cachedCMakeExecutable;
			}

			if (auto path = ResolveVisualStudioCMakeWithVswhere()) {
				cachedCMakeExecutable = Path::ToUtf8(*path);
				return cachedCMakeExecutable;
			}

			std::vector<std::filesystem::path> candidates;
			AppendCMakeCandidate(candidates, "ProgramFiles", std::filesystem::path("CMake") / "bin" / "cmake.exe");
			AppendCMakeCandidate(candidates, "ProgramFiles(x86)", std::filesystem::path("CMake") / "bin" / "cmake.exe");

			for (const char* version : { "2022", "2019" }) {
				for (const char* edition : { "Enterprise", "Professional", "Community", "BuildTools" }) {
					AppendCMakeCandidate(candidates, "ProgramFiles",
						std::filesystem::path("Microsoft Visual Studio") / version / edition / "Common7" /
							"IDE" / "CommonExtensions" / "Microsoft" / "CMake" / "CMake" / "bin" / "cmake.exe");
					AppendCMakeCandidate(candidates, "ProgramFiles(x86)",
						std::filesystem::path("Microsoft Visual Studio") / version / edition / "Common7" /
							"IDE" / "CommonExtensions" / "Microsoft" / "CMake" / "CMake" / "bin" / "cmake.exe");
				}
			}

			for (const std::filesystem::path& candidate : candidates) {
				if (auto path = NormalizeExecutablePath(candidate, "cmake.exe")) {
					cachedCMakeExecutable = Path::ToUtf8(*path);
					return cachedCMakeExecutable;
				}
			}

			return std::nullopt;
		}
#else
		std::optional<std::string> ResolveCMakeExecutable()
		{
			return std::string("cmake");
		}
#endif

		bool NativeBuildNeedsConfigure(const std::filesystem::path& nativeProjectDirectory, const std::filesystem::path& buildDirectory)
		{
			std::error_code ec;
			const std::filesystem::path cachePath = buildDirectory / "CMakeCache.txt";
			if (!std::filesystem::exists(cachePath, ec) || ec) {
				return true;
			}

			const auto cacheWriteTime = std::filesystem::last_write_time(cachePath, ec);
			if (ec) {
				return true;
			}

			for (const char* name : { "CMakeLists.txt", "FunkeNativeScripts.cmake" }) {
				ec.clear();
				const auto writeTime = std::filesystem::last_write_time(nativeProjectDirectory / name, ec);
				if (!ec && writeTime > cacheWriteTime) return true;
			}
			return false;
		}
	}

	Process::Result ScriptSystem::BuildNativeScripts(const std::string& projectDirectory,
		const std::string& targetName, const std::string& configuration, const std::string& profile,
		const std::string& buildFolder, const std::vector<std::string>& configureOptions)
	{
		const std::filesystem::path buildDirectory = Path::FromUtf8(projectDirectory) / buildFolder;
		const auto cmake = ResolveCMakeExecutable();
		if (!cmake) {
			Process::Result result{};
			result.Output = "CMake was not found. Install the Visual Studio C++ CMake tools, add cmake to PATH, or set FUNKE_CMAKE_PATH.";
			return result;
		}
		Process::Result configureResult{};
		if (!configureOptions.empty() || NativeBuildNeedsConfigure(Path::FromUtf8(projectDirectory), buildDirectory)) {
			std::vector<std::string> command = {
				*cmake, "-B", Path::ToUtf8(buildDirectory), "-S", projectDirectory,
				"-DCMAKE_BUILD_TYPE=" + configuration, "-DFUNKE_BUILD_PROFILE=" + profile
			};
#ifdef FNK_PLATFORM_WINDOWS
			if (!std::filesystem::exists(buildDirectory / "CMakeCache.txt") && !std::getenv("CMAKE_GENERATOR")) {
				if (const char* programFiles = std::getenv("ProgramFiles(x86)")) {
					const auto vswhere = Path::FromUtf8(programFiles) / "Microsoft Visual Studio" / "Installer" / "vswhere.exe";
					if (std::filesystem::exists(vswhere)) {
						const auto visualStudio = Process::Run({ Path::ToUtf8(vswhere), "-latest", "-products", "*",
							"-version", "[17.0,18.0)", "-requires", "Microsoft.VisualStudio.Component.VC.Tools.x86.x64",
							"-property", "installationPath" }, {}, std::chrono::seconds(15));
						if (visualStudio.Succeeded() && !TrimWhitespace(visualStudio.Output).empty()) {
							command.insert(command.end(), { "-G", "Visual Studio 17 2022", "-T", "v143", "-A",
#if defined(_M_ARM64)
								"ARM64"
#else
								"x64"
#endif
							});
						}
					}
				}
			}
#endif
			command.insert(command.end(), configureOptions.begin(), configureOptions.end());
			configureResult = Process::Run(command, projectDirectory, std::chrono::minutes(5));
			if (!configureResult.Succeeded()) return configureResult;
		}
		std::vector<std::string> command = { *cmake, "--build", Path::ToUtf8(buildDirectory), "--config", configuration,
			"--parallel", std::to_string(std::clamp(std::thread::hardware_concurrency(), 1u, 12u)) };
		if (!targetName.empty()) {
			command.push_back("--target");
			command.push_back(targetName);
		}
		Process::Result result = Process::Run(command, projectDirectory, std::chrono::minutes(5));
		result.Output = configureResult.Output + result.Output;
		return result;
	}
} // namespace Funke
