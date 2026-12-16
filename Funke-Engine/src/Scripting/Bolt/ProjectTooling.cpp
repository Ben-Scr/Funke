#include "pch.hpp"
#include "Scripting/BoltScriptHost.hpp"
#include "Scripting/Bolt/HostValidation.hpp"
#include "Scripting/Bolt/EmbeddedSources.hpp"
#include "Scripting/Bolt/EntityScriptSource.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Core/Platform.hpp"
#include "Core/Application.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Scripting/ScriptType.hpp"
#include <charconv>
#include <cstdlib>

namespace Funke::BoltScriptHost {
        CompilerMode CurrentCompilerMode() {
            if (Application::IsEditor()) return {};
            if (const auto* project = ProjectManager::GetCurrentProject()) {
                std::error_code ec;
                if (std::filesystem::equivalent(Path::FromUtf8(project->RootDirectory), Path::FromUtf8(Path::ExecutableDir()), ec)) {
                    if (project->ActiveBuildProfile == FunkeProject::BuildProfile::Release)
                        return {BOLT_HOST_RELEASE, Platform::GetExecutablePath().parent_path() / DesktopLlvmRelativePath()};
                    return {};
                }
            }
            const char* profile = std::getenv("FUNKE_BOLT_PROFILE");
            return {profile && std::string_view(profile) == "release" ? BOLT_HOST_RELEASE : BOLT_HOST_DEBUG, {}};
        }

    static void ConfigureBoltLanguageServer(const std::filesystem::path& root) {
        auto compiler=FindCompilerLibrary();
        if(compiler.empty())return;
#if defined(FNK_PLATFORM_WINDOWS)
        const auto executable="bolt.exe";
#else
        const auto executable="bolt";
#endif
        compiler=compiler.parent_path()/executable;
        std::error_code ec;
        if(!std::filesystem::is_regular_file(compiler,ec))return;
        const auto directory=root/".vscode";
        std::filesystem::create_directories(directory,ec);
        if(ec)return;
        const auto path=Path::ToUtf8(directory/"settings.json");
        auto body=File::Exists(path)?File::ReadAllText(path):std::string("{}");
        if(body.find("\"bolt.compilerPath\"")!=body.npos)return;
        std::string_view tokens=body;
        const auto open=NextBoltToken(tokens);
        if(open!="{")return;
        const bool empty=NextBoltToken(tokens)=="}";
        const auto pos=static_cast<size_t>(open.data()-body.data())+1;
        body.insert(pos,"\n    \"bolt.compilerPath\": "+Json::Stringify(Json::Value(Path::ToUtf8(compiler)))+(empty?"\n":","));
        (void)File::WriteAllText(path,body);
    }

    // MSBuild picks a lone *.proj over the game's .csproj, so a bare `dotnet build` would try to load the Bolt
    // manifest (TOML) as XML. The response file is read only when no project is named; naming one still works.
    static void EnsureMsBuildIgnoresManifest(const std::filesystem::path& root) {
        constexpr std::string_view k_Switch = "-ignoreprojectextensions:.proj";
        const auto path = Path::ToUtf8(root / "Directory.Build.rsp");
        std::string body = File::Exists(path) ? File::ReadAllText(path) : std::string();
        if (body.find("-ignoreprojectextensions") != std::string::npos
            || body.find("/ignoreprojectextensions") != std::string::npos) return;
        if (!body.empty() && body.back() != '\n') body += '\n';
        body += k_Switch;
        body += '\n';
        if (!File::WriteAllText(path, body))
            FNK_CORE_WARN_TAG("Bolt", "Could not write '{}'; run `dotnet build <Name>.csproj` instead of a bare `dotnet build`", path);
    }

    void EnsureEditorProject(const std::filesystem::path& root) {
		const auto directory = root / ".funke" / "Bolt";
		std::error_code ec;
		std::filesystem::create_directories(directory, ec);
		if (ec) {
			FNK_CORE_WARN_TAG("Bolt", "Could not create Bolt tooling directory '{}': {}", Path::ToUtf8(directory), ec.message());
			return;
		}
		const auto writeChanged = [](const std::filesystem::path& path, const std::string& contents) {
			const auto file = Path::ToUtf8(path);
			return (File::Exists(file) && File::ReadAllText(file) == contents) || File::WriteAllText(file, contents);
		};
		if (!writeChanged(directory / "ScriptCore.bolt", EmbeddedSources::EditorCore)
			|| !writeChanged(directory / "UI.bolt", EmbeddedSources::EditorUI)
			|| !writeChanged(directory / "Jobs.bolt", EmbeddedSources::EditorJobs)
			|| !writeChanged(directory / "Components.bolt", EmbeddedSources::EditorComponentNamespace)
			|| !writeChanged(directory / "Coroutines.bolt", EmbeddedSources::EditorCoroutines)) return;
		for (auto* module = EmbeddedSources::ExtraModules; module->Filename; ++module)
			if (!writeChanged(directory / module->Filename, module->Editor)) return;
		ConfigureBoltLanguageServer(root);
        const auto manifest = Path::ToUtf8(root / "bolt.proj");
		if (!File::Exists(manifest)) {
			(void)File::WriteAllText(manifest, R"(format = 1
[project]
name = "FunkeScripts"
kind = "static-library"
[sources]
roots = ["Assets", ".funke/Bolt"]
)");
		}
		EnsureMsBuildIgnoresManifest(root);
	}

	std::filesystem::path DesktopLlvmRelativePath() {
#ifdef FNK_PLATFORM_WINDOWS
        return "LLVM-C.dll";
#else
        return std::filesystem::path("llvm/lib") / Platform::SharedLibraryFileName("LLVM");
#endif
    }

    std::filesystem::path FindCompilerLibrary() {
		const auto name = Platform::SharedLibraryFileName("BoltCompiler");
		auto findIn = [&](const std::filesystem::path& root) -> std::filesystem::path {
			for (const auto& dir : {root / "libexec" / "Funke", root, root / "bin", root / "libexec"}) {
				std::error_code ec;
				if (std::filesystem::is_regular_file(dir / name, ec)) return dir / name;
			}
			return {};
		};
		const auto executable = Platform::GetExecutablePath();
		if (!executable.empty()) {
			if (auto bundled = findIn(executable.parent_path()); !bundled.empty()) return bundled;
		}
		if (const char* root = std::getenv("BOLT_SDK_ROOT"); root && *root) return findIn(Path::FromUtf8(root));
#if defined(FNK_PLATFORM_WINDOWS)
		if (const char* local = std::getenv("LOCALAPPDATA")) {
			const auto programs = Path::FromUtf8(local) / "Programs";
			if (auto sdk = findIn(programs / "Bolt-SDK"); !sdk.empty()) return sdk;
			return findIn(programs / "Bolt");
		}
#else
		if (const char* home = std::getenv("HOME")) {
			const auto share = Path::FromUtf8(home) / ".local/share";
			if (auto sdk = findIn(share / "bolt-sdk"); !sdk.empty()) return sdk;
			return findIn(share / "bolt");
		}
#endif
		return {};
	}

	std::string ResolveAsset(const std::string& identity) {
		uint64_t id = 0;
		const auto end = identity.data() + identity.size();
		const auto parsed = std::from_chars(identity.data(), end, id);
		if (!id || parsed.ec != std::errc{} || parsed.ptr != end) return {};
		const std::string path = AssetRegistry::ResolvePath(id);
		return ScriptTypeEqualsIgnoreCase(Path::FromUtf8(path).extension().string(), ".bolt") ? path : std::string{};
	}
} // namespace Funke::BoltScriptHost
