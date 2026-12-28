#include "Build/DotNetRuntimeBundle.hpp"
#include "Core/PlatformDetection.hpp"
#include "Project/FileCopyBatch.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Hash.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <chrono>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <vector>

namespace Funke::DotNetRuntimeBundle {
	namespace {
		bool ParseVersion(std::string_view text, std::array<unsigned, 3>& parts) {
			for (size_t i = 0; i < parts.size(); ++i) {
				const size_t end = text.find('.');
				const auto part = text.substr(0, end);
				const auto parsed = std::from_chars(part.data(), part.data() + part.size(), parts[i]);
				if (part.empty() || parsed.ec != std::errc{} || parsed.ptr != part.data() + part.size()) return false;
				if (i == parts.size() - 1) return end == std::string_view::npos;
				if (end == std::string_view::npos) return false;
				text.remove_prefix(end + 1);
			}
			return false;
		}

		const char* HostFxrFilename() {
#if defined(FNK_PLATFORM_WINDOWS)
			return "hostfxr.dll";
#elif defined(FNK_PLATFORM_MACOS)
			return "libhostfxr.dylib";
#else
			return "libhostfxr.so";
#endif
		}

		const char* CoreClrFilename() {
#if defined(FNK_PLATFORM_WINDOWS)
			return "coreclr.dll";
#elif defined(FNK_PLATFORM_MACOS)
			return "libcoreclr.dylib";
#else
			return "libcoreclr.so";
#endif
		}

		const char* HostPolicyFilename() {
#if defined(FNK_PLATFORM_WINDOWS)
			return "hostpolicy.dll";
#elif defined(FNK_PLATFORM_MACOS)
			return "libhostpolicy.dylib";
#else
			return "libhostpolicy.so";
#endif
		}

		bool MatchesArchitecture(const std::filesystem::path& path) {
			std::ifstream input(path, std::ios::binary);
			std::array<unsigned char, 64> header{};
			if (!input.read(reinterpret_cast<char*>(header.data()), header.size())) return false;
			const auto u16 = [](const unsigned char* p) { return unsigned(p[0]) | (unsigned(p[1]) << 8); };
			const auto u32 = [&](const unsigned char* p) { return u16(p) | (u16(p + 2) << 16); };
#if defined(FNK_PLATFORM_WINDOWS)
			if (header[0] != 'M' || header[1] != 'Z') return false;
			input.seekg(u32(header.data() + 60));
			std::array<unsigned char, 6> pe{};
			if (!input.read(reinterpret_cast<char*>(pe.data()), pe.size())
				|| u32(pe.data()) != 0x4550) return false;
#if defined(_M_ARM64)
			return u16(pe.data() + 4) == 0xaa64;
#else
			return u16(pe.data() + 4) == 0x8664;
#endif
#elif defined(FNK_PLATFORM_MACOS)
			if (u32(header.data()) != 0xfeedfacf) return false;
#if defined(__aarch64__)
			return u32(header.data() + 4) == 0x0100000c;
#else
			return u32(header.data() + 4) == 0x01000007;
#endif
#else
			if (header[0] != 0x7f || header[1] != 'E' || header[2] != 'L' || header[3] != 'F'
				|| header[4] != 2 || header[5] != 1) return false;
#if defined(__aarch64__)
			return u16(header.data() + 18) == 183;
#else
			return u16(header.data() + 18) == 62;
#endif
#endif
		}
	}

	bool SelectRuntime(std::string_view installedRuntimes, std::string_view requiredVersion,
		Runtime& runtime, std::string& error) {
		runtime = {};
		error.clear();
		std::array<unsigned, 3> required{}, best{};
		if (!ParseVersion(requiredVersion, required)) {
			error = "Unsupported .NET runtime version: " + std::string(requiredVersion);
			return false;
		}
		std::istringstream lines{ std::string(installedRuntimes) };
		std::string line;
		while (std::getline(lines, line)) {
			std::istringstream fields(line);
			std::string name, version;
			fields >> name >> version;
			if (name != "Microsoft.NETCore.App") continue;
			std::array<unsigned, 3> candidate{};
			if (!ParseVersion(version, candidate) || candidate[0] != required[0]
				|| candidate[1] != required[1] || candidate[2] < required[2]
				|| (!runtime.Version.empty() && candidate <= best)) continue;
			const size_t begin = line.find('['), end = line.rfind(']');
			if (begin == std::string::npos || end == std::string::npos || end <= begin + 1) continue;
			const auto frameworkRoot = Path::FromUtf8(line.substr(begin + 1, end - begin - 1));
			if (!frameworkRoot.is_absolute() || frameworkRoot.filename() != "Microsoft.NETCore.App"
				|| frameworkRoot.parent_path().filename() != "shared") continue;
			best = candidate;
			runtime = { version, frameworkRoot.parent_path().parent_path(), frameworkRoot / version };
		}
		if (!runtime.Version.empty()) return true;
		error = "Install the .NET " + std::to_string(required[0]) + "." + std::to_string(required[1])
			+ " runtime for this editor's architecture, or disable Include .NET Runtime in the build profile.";
		return false;
	}

	bool Stage(const Runtime& runtime, const std::filesystem::path& destination, std::string& error) {
		error.clear();
		try {
			std::array<unsigned, 3> required{}, latestHost{};
			if (!ParseVersion(runtime.Version, required)) {
				error = "Invalid runtime version.";
				return false;
			}
			std::filesystem::path hostDirectory;
			const auto hostRoot = runtime.Root / "host" / "fxr";
			if (std::filesystem::is_directory(hostRoot)) {
				for (const auto& entry : std::filesystem::directory_iterator(hostRoot)) {
					std::array<unsigned, 3> version{};
					if (!entry.is_directory() || !ParseVersion(Path::ToUtf8(entry.path().filename()), version)
						|| version[0] != required[0] || version[1] != required[1]
						|| (!hostDirectory.empty() && version <= latestHost)) continue;
					hostDirectory = entry.path();
					latestHost = version;
				}
			}
			if (hostDirectory.empty()) {
				error = "The .NET installation has no compatible hostfxr in " + Path::ToUtf8(hostRoot);
				return false;
			}
			for (const auto& file : { runtime.FrameworkDirectory / CoreClrFilename(),
				runtime.FrameworkDirectory / HostPolicyFilename(), runtime.FrameworkDirectory / "Microsoft.NETCore.App.deps.json",
				runtime.FrameworkDirectory / "System.Private.CoreLib.dll", hostDirectory / HostFxrFilename(),
				runtime.Root / "LICENSE.txt", runtime.Root / "ThirdPartyNotices.txt" }) {
				if (!std::filesystem::is_regular_file(file)) {
					error = "Incomplete .NET runtime installation: " + Path::ToUtf8(file);
					return false;
				}
			}
			if (!MatchesArchitecture(runtime.FrameworkDirectory / CoreClrFilename())
				|| !MatchesArchitecture(hostDirectory / HostFxrFilename())) {
				error = "The installed .NET runtime does not match the editor's architecture.";
				return false;
			}
			FileCopyBatch::CopyDirectory(runtime.FrameworkDirectory,
				destination / "shared" / "Microsoft.NETCore.App" / runtime.Version);
			FileCopyBatch::CopyDirectory(hostDirectory, destination / "host" / "fxr" / hostDirectory.filename());
			for (const char* file : { "LICENSE.txt", "ThirdPartyNotices.txt" }) {
				std::filesystem::copy_file(runtime.Root / file, destination / file);
			}
			if (!File::WriteAllText(Path::ToUtf8(destination.parent_path() / ".funke-dotnet-runtime"), runtime.Version)) {
				error = "Could not write the bundled .NET runtime marker.";
				return false;
			}
			return true;
		} catch (const std::exception& exception) {
			error = exception.what();
			return false;
		}
	}

	bool StageInstalled(const std::filesystem::path& runtimeConfig,
		const std::filesystem::path& destination, std::string& error) {
		Json::Value config;
		if (!Json::TryParse(File::ReadAllText(Path::ToUtf8(runtimeConfig)), config, &error)) return false;
		const auto* options = config.FindMember("runtimeOptions");
		const auto* framework = options ? options->FindMember("framework") : nullptr;
		const auto* name = framework ? framework->FindMember("name") : nullptr;
		const auto* version = framework ? framework->FindMember("version") : nullptr;
		if (!name || name->AsStringOr() != "Microsoft.NETCore.App" || !version) {
			error = "ScriptCore runtimeconfig must declare Microsoft.NETCore.App.";
			return false;
		}
		const auto installed = Process::Run({ "dotnet", "--list-runtimes" }, {}, std::chrono::seconds(30));
		if (!installed.Succeeded()) {
			error = "Could not query installed .NET runtimes: " + installed.Output;
			return false;
		}
		Runtime runtime;
		return SelectRuntime(installed.Output, version->AsStringOr(), runtime, error)
			&& Stage(runtime, destination, error);
	}

	namespace {
		// Bump when the generated project or the file selection changes, so old cache entries are not reused.
		constexpr std::string_view k_TrimRecipeVersion = "3";

		std::string ToLower(std::string text) {
			std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return text;
		}

		std::string XmlEscape(std::string_view text) {
			std::string out;
			for (const char c : text) {
				switch (c) {
					case '&': out += "&amp;"; break;
					case '<': out += "&lt;"; break;
					case '>': out += "&gt;"; break;
					case '"': out += "&quot;"; break;
					default: out += c;
				}
			}
			return out;
		}

		uint64_t DirectorySize(const std::filesystem::path& directory) {
			uint64_t total = 0;
			std::error_code ec;
			for (std::filesystem::recursive_directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
				if (it->is_regular_file(ec)) total += it->file_size(ec);
			}
			return total;
		}

		// Debugger, dump and diagnostics-only natives, and runtime parts a game never selects: standalone GCs and
		// msquic (HTTP/3, which the trimmed framework turns off).
		bool IsDiagnosticsOnlyFile(const std::string& lowerName) {
			// Windows event tracing messages are only needed for diagnostics.
			if (lowerName == "clretwrc.dll") return true;
			for (const std::string_view prefix : { "createdump", "mscordbi", "libmscordbi", "mscordaccore", "libmscordaccore",
				"microsoft.diasymreader", "clrgc", "libclrgc", "msquic", "libmsquic" }) {
				if (lowerName.starts_with(prefix)) return true;
			}
			return false;
		}

		bool IsHostFxr(const std::string& lowerName) {
			return lowerName == "hostfxr.dll" || lowerName == "libhostfxr.so" || lowerName == "libhostfxr.dylib";
		}

		// Collection types the Inspector and serialization reach by reflection (Activator.CreateInstance, the
		// Dictionary comparer property); partial trimming would otherwise drop members only reflection uses.
		constexpr std::string_view k_KeepDescriptor = R"(<linker>
  <assembly fullname="System.Private.CoreLib">
    <type fullname="System.Collections.Generic.List`1" preserve="all" />
    <type fullname="System.Collections.Generic.Dictionary`2" preserve="all" />
    <type fullname="System.Collections.Generic.HashSet`1" preserve="all" />
    <type fullname="System.Collections.Generic.KeyValuePair`2" preserve="all" />
    <type fullname="System.Nullable`1" preserve="all" />
  </assembly>
  <assembly fullname="System.Collections">
    <type fullname="System.Collections.Generic.Queue`1" preserve="all" />
    <type fullname="System.Collections.Generic.Stack`1" preserve="all" />
    <type fullname="System.Collections.Generic.LinkedList`1" preserve="all" />
    <type fullname="System.Collections.Generic.SortedDictionary`2" preserve="all" />
  </assembly>
</linker>
)";

		bool WriteTrimProject(const std::filesystem::path& projectDirectory, const std::string& version,
			const std::vector<std::filesystem::path>& roots, std::string& error) {
			std::error_code ec;
			std::filesystem::remove_all(projectDirectory, ec);
			std::filesystem::create_directories(projectDirectory, ec);
			if (ec) {
				error = "Could not create " + Path::ToUtf8(projectDirectory) + ": " + ec.message();
				return false;
			}
			const size_t minorEnd = version.find('.', version.find('.') + 1);
			const std::string targetFramework = "net" + version.substr(0, minorEnd);
			std::string project = "<Project Sdk=\"Microsoft.NET.Sdk\">\n  <PropertyGroup>\n"
				"    <OutputType>Exe</OutputType>\n"
				"    <TargetFramework>" + targetFramework + "</TargetFramework>\n"
				"    <RuntimeIdentifier>" + HostRuntimeIdentifier() + "</RuntimeIdentifier>\n"
				"    <SelfContained>true</SelfContained>\n"
				"    <RuntimeFrameworkVersion>" + XmlEscape(version) + "</RuntimeFrameworkVersion>\n"
				"    <PublishTrimmed>true</PublishTrimmed>\n"
				"    <TrimMode>partial</TrimMode>\n"
				"    <SuppressTrimAnalysisWarnings>true</SuppressTrimAnalysisWarnings>\n"
				// The engine starts .NET through hostfxr and load_assembly_and_get_function_pointer.
				"    <_EnableConsumingManagedCodeFromNativeHosting>true</_EnableConsumingManagedCodeFromNativeHosting>\n"
				// SaveData, PlayerPrefs and game scripts serialize their own types with System.Text.Json.
				"    <JsonSerializerIsReflectionEnabledByDefault>true</JsonSerializerIsReflectionEnabledByDefault>\n"
				"    <SatelliteResourceLanguages>en</SatelliteResourceLanguages>\n"
				"    <ImplicitUsings>disable</ImplicitUsings>\n"
				"    <NuGetAudit>false</NuGetAudit>\n"
				"  </PropertyGroup>\n  <ItemGroup>\n"
				"    <TrimmerRootDescriptor Include=\"Keep.xml\" />\n";
			for (const auto& root : roots) {
				const std::string name = Path::ToUtf8(root.stem());
				project += "    <Reference Include=\"" + XmlEscape(name) + "\"><HintPath>" + XmlEscape(Path::ToUtf8(root))
					+ "</HintPath></Reference>\n    <TrimmerRootAssembly Include=\"" + XmlEscape(name) + "\" />\n";
			}
			project += "  </ItemGroup>\n</Project>\n";
			// Empty Directory.Build files stop MSBuild from importing ones further up the project folder.
			if (!File::WriteAllText(Path::ToUtf8(projectDirectory / "TrimRoot.csproj"), project)
				|| !File::WriteAllText(Path::ToUtf8(projectDirectory / "Program.cs"), "static class TrimRoot { static void Main() { } }\n")
				|| !File::WriteAllText(Path::ToUtf8(projectDirectory / "Keep.xml"), std::string(k_KeepDescriptor))
				|| !File::WriteAllText(Path::ToUtf8(projectDirectory / "Directory.Build.props"), "<Project />\n")
				|| !File::WriteAllText(Path::ToUtf8(projectDirectory / "Directory.Build.targets"), "<Project />\n")) {
				error = "Could not write the .NET trimming project in " + Path::ToUtf8(projectDirectory);
				return false;
			}
			return true;
		}

		// The trimmed files come from the NuGet runtime pack, whose license differs from the installed runtime's.
		bool CopyRuntimePackNotices(const std::filesystem::path& projectDirectory, const std::string& version,
			const std::filesystem::path& destination, std::string& error) {
			Json::Value assets;
			if (!Json::TryParse(File::ReadAllText(Path::ToUtf8(projectDirectory / "obj" / "project.assets.json")), assets, &error)) return false;
			const std::filesystem::path pack = std::filesystem::path("microsoft.netcore.app.runtime." + HostRuntimeIdentifier()) / version;
			if (const Json::Value* folders = assets.FindMember("packageFolders"); folders && folders->IsObject()) {
				for (const auto& [folder, unused] : folders->GetMembers()) {
					const std::filesystem::path source = Path::FromUtf8(folder) / pack;
					if (!std::filesystem::is_regular_file(source / "LICENSE.TXT")
						|| !std::filesystem::is_regular_file(source / "THIRD-PARTY-NOTICES.TXT")) continue;
					for (const char* file : { "LICENSE.TXT", "THIRD-PARTY-NOTICES.TXT" })
						std::filesystem::copy_file(source / file, destination / file);
					return true;
				}
			}
			error = "The .NET runtime pack " + Path::ToUtf8(pack) + " has no license files.";
			return false;
		}

		// The framework manifest lists every file; hostfxr only accepts a framework folder that has one.
		bool WriteFilteredDeps(const std::filesystem::path& sourceDeps, const std::filesystem::path& frameworkDirectory,
			std::string& error) {
			Json::Value deps;
			if (!Json::TryParse(File::ReadAllText(Path::ToUtf8(sourceDeps)), deps, &error)) return false;
			std::set<std::string> present;
			for (const auto& entry : std::filesystem::directory_iterator(frameworkDirectory)) {
				present.insert(ToLower(Path::ToUtf8(entry.path().filename())));
			}
			if (Json::Value* targets = deps.FindMember("targets"); targets && targets->IsObject()) {
				for (auto& [targetName, target] : targets->GetMembers()) {
					if (!target.IsObject()) continue;
					for (auto& [libraryName, library] : target.GetMembers()) {
						if (!library.IsObject()) continue;
						for (const char* kind : { "runtime", "native" }) {
							Json::Value* assets = library.FindMember(kind);
							if (!assets || !assets->IsObject()) continue;
							std::erase_if(assets->GetMembers(), [&](const auto& asset) {
								return !present.contains(ToLower(Path::ToUtf8(Path::FromUtf8(asset.first).filename())));
							});
						}
					}
				}
			}
			if (!File::WriteAllText(Path::ToUtf8(frameworkDirectory / "Microsoft.NETCore.App.deps.json"), Json::Stringify(deps, true))) {
				error = "Could not write the trimmed framework manifest.";
				return false;
			}
			return true;
		}
	}

	std::string HostRuntimeIdentifier() {
#if defined(FNK_PLATFORM_WINDOWS)
		std::string os = "win";
#elif defined(FNK_PLATFORM_MACOS)
		std::string os = "osx";
#else
		std::string os = "linux";
#endif
#if defined(_M_ARM64) || defined(__aarch64__)
		return os + "-arm64";
#else
		return os + "-x64";
#endif
	}

	bool IsManagedAssembly(const std::filesystem::path& path) {
		std::ifstream input(path, std::ios::binary);
		std::array<unsigned char, 64> dos{};
		if (!input.read(reinterpret_cast<char*>(dos.data()), dos.size()) || dos[0] != 'M' || dos[1] != 'Z') return false;
		const auto u16 = [](const unsigned char* p) { return unsigned(p[0]) | (unsigned(p[1]) << 8); };
		const auto u32 = [&](const unsigned char* p) { return u16(p) | (u16(p + 2) << 16); };
		input.seekg(u32(dos.data() + 60));
		// "PE\0\0", the 20-byte COFF header, then the optional header with its data directories.
		std::array<unsigned char, 24 + 240> headers{};
		if (!input.read(reinterpret_cast<char*>(headers.data()), headers.size()) || u32(headers.data()) != 0x4550) return false;
		const unsigned char* optional = headers.data() + 24;
		const unsigned magic = u16(optional);
		const size_t directories = magic == 0x20b ? 112 : magic == 0x10b ? 96 : 0;
		if (directories == 0) return false;
		// Directory 14: the CLI (COR20) header.
		return u32(optional + directories + 14 * 8) != 0;
	}

	bool TrimFramework(const std::filesystem::path& contentDirectory, const std::filesystem::path& dotnetRoot,
		const std::filesystem::path& workDirectory, const TrimOptions& options, TrimResult& result, std::string& error) {
		result = {};
		error.clear();
		try {
			const std::filesystem::path frameworksRoot = dotnetRoot / "shared" / "Microsoft.NETCore.App";
			std::vector<std::filesystem::path> versions;
			if (std::filesystem::is_directory(frameworksRoot)) {
				for (const auto& entry : std::filesystem::directory_iterator(frameworksRoot)) {
					if (entry.is_directory()) versions.push_back(entry.path());
				}
			}
			if (versions.size() != 1) {
				error = "Expected one bundled framework in " + Path::ToUtf8(frameworksRoot);
				return false;
			}
			const std::filesystem::path frameworkDirectory = versions.front();
			const std::string version = Path::ToUtf8(frameworkDirectory.filename());
			std::array<unsigned, 3> parsed{};
			if (!ParseVersion(version, parsed)) {
				error = "Unexpected framework version " + version;
				return false;
			}

			// Roots: every managed assembly the export ships outside the runtime (ScriptCore, game, packages).
			std::map<std::string, std::filesystem::path> roots;
			const std::filesystem::path runtimeRoot = std::filesystem::weakly_canonical(dotnetRoot);
			for (std::filesystem::recursive_directory_iterator it(contentDirectory), end; it != end; ++it) {
				if (it->is_directory() && std::filesystem::weakly_canonical(it->path()) == runtimeRoot) {
					it.disable_recursion_pending();
					continue;
				}
				if (!it->is_regular_file() || ToLower(Path::ToUtf8(it->path().extension())) != ".dll") continue;
				if (!IsManagedAssembly(it->path())) continue;
				roots.emplace(ToLower(Path::ToUtf8(it->path().filename())), it->path());
			}
			if (roots.empty()) {
				error = "The export contains no .NET assemblies to trim for.";
				return false;
			}
			std::vector<std::filesystem::path> rootPaths;
			std::string key = std::string(k_TrimRecipeVersion) + "|" + version + "|" + HostRuntimeIdentifier()
				+ "|" + (options.KeepDiagnostics ? "diag" : "ship");
			for (const auto& [name, path] : roots) {
				std::string hash, hashError;
				if (!Hash::Sha256OfFile(path, hash, hashError)) {
					error = hashError;
					return false;
				}
				key += "|" + name + ":" + hash;
				rootPaths.push_back(path);
			}
			result.RootAssemblies = rootPaths.size();
			result.BytesBefore = DirectorySize(frameworkDirectory);

			const std::filesystem::path cached = workDirectory / ("framework-" + Hash::Sha256OfBytes(key.data(), key.size()).substr(0, 16));
			result.FromCache = std::filesystem::is_regular_file(cached / "System.Private.CoreLib.dll")
				&& std::filesystem::is_regular_file(cached / "Microsoft.NETCore.App.deps.json");
			if (!result.FromCache) {
				const std::filesystem::path projectDirectory = workDirectory / "project";
				if (!WriteTrimProject(projectDirectory, version, rootPaths, error)) return false;
				const std::filesystem::path publishDirectory = projectDirectory / "publish";
				const auto publish = Process::Run({ "dotnet", "publish", "TrimRoot.csproj", "-c", "Release", "-o",
					Path::ToUtf8(publishDirectory), "--nologo", "-v:q" }, projectDirectory, std::chrono::minutes(10));
				if (!publish.Succeeded()) {
					const std::string output = publish.Output.size() > 1500 ? publish.Output.substr(publish.Output.size() - 1500) : publish.Output;
					error = "dotnet publish failed (" + std::to_string(publish.ExitCode) + "): " + output;
					return false;
				}
				std::set<std::string> rootNames;
				for (const auto& path : rootPaths) rootNames.insert(ToLower(Path::ToUtf8(path.filename())));
				const std::filesystem::path staging = workDirectory / "framework-staging";
				std::filesystem::remove_all(staging);
				std::filesystem::create_directories(staging);
				for (const auto& entry : std::filesystem::directory_iterator(publishDirectory)) {
					if (!entry.is_regular_file()) continue;
					const std::string name = ToLower(Path::ToUtf8(entry.path().filename()));
					if (name.starts_with("trimroot.") || rootNames.contains(name) || name.ends_with(".pdb") || IsHostFxr(name)) continue;
					if (!options.KeepDiagnostics && IsDiagnosticsOnlyFile(name)) continue;
					std::filesystem::copy_file(entry.path(), staging / entry.path().filename());
				}
				for (const char* required : { "System.Private.CoreLib.dll", CoreClrFilename(), HostPolicyFilename() }) {
					if (!std::filesystem::is_regular_file(staging / required)) {
						error = std::string("The trimmed runtime lacks ") + required;
						return false;
					}
				}
				if (!WriteFilteredDeps(frameworkDirectory / "Microsoft.NETCore.App.deps.json", staging, error)) return false;
				if (!CopyRuntimePackNotices(projectDirectory, version, staging, error)) return false;
				std::filesystem::remove_all(cached);
				std::filesystem::rename(staging, cached);
				std::filesystem::remove_all(projectDirectory);
				// Every script change makes a new entry; keep this one and the newest other (a profile switch back).
				std::vector<std::filesystem::directory_entry> entries;
				for (const auto& entry : std::filesystem::directory_iterator(workDirectory)) {
					if (entry.is_directory() && entry.path() != cached
						&& Path::ToUtf8(entry.path().filename()).starts_with("framework-")) entries.push_back(entry);
				}
				std::sort(entries.begin(), entries.end(), [](const auto& a, const auto& b) {
					return a.last_write_time() > b.last_write_time();
				});
				for (size_t i = 1; i < entries.size(); ++i) {
					std::error_code ec;
					std::filesystem::remove_all(entries[i].path(), ec);
				}
			}

			// Copied beside the full framework first: when the copy fails, the caller ships the full one.
			std::filesystem::path trimmed = frameworkDirectory;
			trimmed += ".trimmed";
			std::filesystem::remove_all(trimmed);
			try {
				FileCopyBatch::CopyDirectory(cached, trimmed);
			}
			catch (...) {
				std::error_code cleanupError;
				std::filesystem::remove_all(trimmed, cleanupError);
				throw;
			}
			std::filesystem::remove_all(frameworkDirectory);
			std::filesystem::rename(trimmed, frameworkDirectory);
			result.BytesAfter = DirectorySize(frameworkDirectory);
			return true;
		} catch (const std::exception& exception) {
			error = exception.what();
			return false;
		}
	}
}
