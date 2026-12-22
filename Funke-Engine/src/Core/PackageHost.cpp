#include "pch.hpp"
#include "Core/PackageHost.hpp"

#include "Core/EngineModules.hpp"
#include "Core/Log.hpp"
#include "Core/Platform.hpp"
#include "Packages/PackageManifest.hpp"
#include "Packages/PackageResolver.hpp"
#include "Packages/StaticPackages.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#if FUNKE_WITH_APPLICATION
#include "Scene/SceneManager.hpp"
#endif
#include "Serialization/Path.hpp"
#include "Utils/Hash.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <unordered_map>
#include <unordered_set>

#ifdef FNK_PLATFORM_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(FNK_PLATFORM_LINUX) || defined(FNK_PLATFORM_MACOS)
#include <dlfcn.h>
#include <unistd.h>
#endif

// Desktop players load engine_cpp packages from disk; mobile and Web link package layers statically.
#if defined(FNK_PLATFORM_WINDOWS) || defined(FNK_PLATFORM_LINUX) || defined(FNK_PLATFORM_MACOS)
#define FNK_PACKAGE_HOST_ENGINE_FINGERPRINT 1
#else
#define FNK_PACKAGE_HOST_ENGINE_FINGERPRINT 0
#endif

namespace Funke {

	namespace {
		std::vector<LoadedPackage> s_LoadedPackages;
		std::vector<PackageLoadFailure> s_LoadFailures;
		bool s_LoadAllRan = false;
		std::unordered_set<std::string> s_PendingRebuild;

		void ClearLoadFailure(const std::string& name) {
			std::erase_if(s_LoadFailures, [&](const PackageLoadFailure& failure) { return failure.Name == name; });
		}

		void RecordLoadFailure(const std::string& name, std::string version, std::string reason, bool linked = false) {
			ClearLoadFailure(name);
			s_LoadFailures.push_back({ name, std::move(version), std::move(reason), linked });
		}
		uint32_t s_NextOwnerId = 1;
		constexpr std::string_view k_NativeAbiSchema = "1";
		constexpr std::string_view k_EngineCppBoundary = "engine_cpp";
		constexpr std::string_view k_StandaloneCBoundary = "standalone_c";

		std::string TrimAscii(std::string_view value) {
			auto isSpace = [](unsigned char c) { return std::isspace(c) != 0; };
			while (!value.empty() && isSpace(static_cast<unsigned char>(value.front()))) {
				value.remove_prefix(1);
			}
			while (!value.empty() && isSpace(static_cast<unsigned char>(value.back()))) {
				value.remove_suffix(1);
			}
			return std::string(value);
		}

		enum class BinaryFormat : uint8_t { Unknown, Pe, Elf, MachO };

		struct BinaryIdentity {
			BinaryFormat Format = BinaryFormat::Unknown;
			std::string Arch; // Empty when the header is truncated.
		};

		uint16_t ReadLe16(const unsigned char* bytes) {
			return static_cast<uint16_t>(bytes[0] | (bytes[1] << 8));
		}

		uint32_t ReadLe32(const unsigned char* bytes) {
			return static_cast<uint32_t>(bytes[0]) | (static_cast<uint32_t>(bytes[1]) << 8)
				| (static_cast<uint32_t>(bytes[2]) << 16) | (static_cast<uint32_t>(bytes[3]) << 24);
		}

		std::string UnknownMachine(uint32_t machine) {
			char text[32];
			std::snprintf(text, sizeof(text), "machine 0x%X", machine);
			return text;
		}

		BinaryIdentity ReadBinaryIdentity(const std::filesystem::path& path) {
			std::ifstream in(path, std::ios::binary);
			unsigned char header[64]{};
			in.read(reinterpret_cast<char*>(header), sizeof(header));
			const size_t size = static_cast<size_t>(in.gcount());
			BinaryIdentity identity;
			if (size >= sizeof(header) && header[0] == 'M' && header[1] == 'Z') {
				unsigned char signature[6]{};
				in.clear();
				in.seekg(ReadLe32(header + 0x3C));
				in.read(reinterpret_cast<char*>(signature), sizeof(signature));
				if (in.gcount() != sizeof(signature) || std::memcmp(signature, "PE\0\0", 4) != 0) {
					return identity;
				}
				identity.Format = BinaryFormat::Pe;
				switch (const uint16_t machine = ReadLe16(signature + 4)) {
				case 0x014C: identity.Arch = "x86"; break;
				case 0x8664: identity.Arch = "x64"; break;
				case 0xAA64: identity.Arch = "arm64"; break;
				case 0x01C4: identity.Arch = "arm"; break;
				default: identity.Arch = UnknownMachine(machine); break;
				}
				return identity;
			}
			if (size >= 20 && header[0] == 0x7F && header[1] == 'E' && header[2] == 'L' && header[3] == 'F') {
				identity.Format = BinaryFormat::Elf;
				if (header[5] != 1) { identity.Arch = "big-endian"; return identity; }
				switch (const uint16_t machine = ReadLe16(header + 18)) {
				case 3: identity.Arch = "x86"; break;
				case 62: identity.Arch = "x64"; break;
				case 183: identity.Arch = "arm64"; break;
				case 40: identity.Arch = "arm"; break;
				default: identity.Arch = UnknownMachine(machine); break;
				}
				return identity;
			}
			// Thin little-endian Mach-O only; a universal binary may contain this architecture.
			if (size >= 8 && (ReadLe32(header) == 0xFEEDFACFu || ReadLe32(header) == 0xFEEDFACEu)) {
				identity.Format = BinaryFormat::MachO;
				switch (const uint32_t cpu = ReadLe32(header + 4)) {
				case 0x01000007u: identity.Arch = "x64"; break;
				case 0x00000007u: identity.Arch = "x86"; break;
				case 0x0100000Cu: identity.Arch = "arm64"; break;
				case 0x0000000Cu: identity.Arch = "arm"; break;
				default: identity.Arch = UnknownMachine(cpu); break;
				}
			}
			return identity;
		}

		const char* DescribeBinaryFormat(BinaryFormat format) {
			switch (format) {
			case BinaryFormat::Pe: return "Windows (PE)";
			case BinaryFormat::Elf: return "Linux/Android (ELF)";
			case BinaryFormat::MachO: return "macOS/iOS (Mach-O)";
			default: return "unknown";
			}
		}

		constexpr BinaryFormat k_HostBinaryFormat =
#if defined(FNK_PLATFORM_WINDOWS)
			BinaryFormat::Pe;
#elif defined(FNK_PLATFORM_MACOS) || defined(FNK_PLATFORM_IOS)
			BinaryFormat::MachO;
#else
			BinaryFormat::Elf;
#endif

		bool IsSha256(std::string_view value) {
			if (value.size() != 64) return false;
			return std::all_of(value.begin(), value.end(), [](unsigned char c) {
				return std::isxdigit(c) != 0;
			});
		}

#if FNK_PACKAGE_HOST_ENGINE_FINGERPRINT
		std::filesystem::path FindRunningEngineLibrary(std::string& outError) {
#ifdef FNK_PLATFORM_WINDOWS
			const HMODULE engineModule = ::GetModuleHandleW(L"Funke-Engine.dll");
			if (!engineModule) {
				outError = "running Funke-Engine.dll module was not found";
				return {};
			}
			std::vector<wchar_t> pathBuffer(32768);
			const DWORD pathLength = ::GetModuleFileNameW(
				engineModule, pathBuffer.data(), static_cast<DWORD>(pathBuffer.size()));
			if (pathLength == 0 || pathLength >= pathBuffer.size()) {
				outError = "running Funke-Engine.dll path could not be resolved";
				return {};
			}
			return std::filesystem::path(pathBuffer.data(), pathBuffer.data() + pathLength);
#else
			// Any address inside this TU names the loaded engine image, wherever the rpath found it.
			Dl_info info{};
			if (::dladdr(reinterpret_cast<const void*>(&FindRunningEngineLibrary), &info) == 0
				|| !info.dli_fname || !*info.dli_fname) {
				outError = "running " + Platform::SharedLibraryFileName("Funke-Engine") + " path could not be resolved";
				return {};
			}
			std::error_code ec;
			std::filesystem::path enginePath = std::filesystem::canonical(info.dli_fname, ec);
			if (ec) {
				outError = std::string("running engine library '") + info.dli_fname + "' could not be resolved: " + ec.message();
				return {};
			}
			return enginePath;
#endif
		}

		struct EngineFingerprint {
			std::filesystem::path Library;
			std::string Sha256;
			std::string Error;
		};

		const EngineFingerprint& GetRunningEngineFingerprint() {
			static const EngineFingerprint fingerprint = [] {
				EngineFingerprint result;
				result.Library = FindRunningEngineLibrary(result.Error);
				if (result.Library.empty()) return result;
				const std::filesystem::path& enginePath = result.Library;
				// Hashing the ~20 MB library took 70-90 ms of every start; remember it per path, size and write time.
				std::error_code ec;
				const auto size = std::filesystem::file_size(enginePath, ec);
				const auto writeTime = ec ? std::filesystem::file_time_type{} : std::filesystem::last_write_time(enginePath, ec);
				std::string stamp;
				std::filesystem::path cacheFile;
				if (!ec) {
					stamp = Path::ToUtf8(enginePath) + '\t' + std::to_string(size) + '\t'
						+ std::to_string(static_cast<long long>(writeTime.time_since_epoch().count()));
					if (const std::string base = Path::GetSpecialFolderPath(SpecialFolder::LocalAppData); !base.empty())
						cacheFile = Path::FromUtf8(base) / "Funke" / "Cache" / "engine-sha256.txt";
				}
				if (!cacheFile.empty()) {
					std::ifstream in(cacheFile);
					std::string cachedStamp, cachedSha;
					if (std::getline(in, cachedStamp) && std::getline(in, cachedSha) && cachedStamp == stamp && IsSha256(cachedSha)) {
						result.Sha256 = cachedSha;
						return result;
					}
				}
				Hash::Sha256OfFile(enginePath, result.Sha256, result.Error);
				if (!cacheFile.empty() && !result.Sha256.empty()) {
					std::filesystem::create_directories(cacheFile.parent_path(), ec);
#ifdef FNK_PLATFORM_WINDOWS
					const unsigned long processId = ::GetCurrentProcessId();
#else
					const long processId = static_cast<long>(::getpid());
#endif
					std::filesystem::path temp = cacheFile;
					temp += "." + std::to_string(processId);
					{
						std::ofstream out(temp, std::ios::trunc);
						out << stamp << '\n' << result.Sha256 << '\n';
					}
					std::filesystem::rename(temp, cacheFile, ec);
					if (ec) std::filesystem::remove(temp, ec);
				}
				return result;
			}();
			return fingerprint;
		}

		bool GetRunningEngineSha256(std::string& outSha256, std::string& outError) {
			const EngineFingerprint& fingerprint = GetRunningEngineFingerprint();
			outSha256 = fingerprint.Sha256;
			outError = fingerprint.Error;
			return !outSha256.empty();
		}
#endif

		void* PlatformResolve(void* module, const char* symbol) {
#ifdef FNK_PLATFORM_WINDOWS
			return reinterpret_cast<void*>(::GetProcAddress(static_cast<HMODULE>(module), symbol));
#else
			return Platform::GetSharedLibrarySymbol(module, symbol);
#endif
		}

		void PlatformUnload(void* module) {
#ifdef FNK_PLATFORM_WINDOWS
			FreeLibrary(static_cast<HMODULE>(module));
#else
			Platform::UnloadSharedLibrary(module);
#endif
		}

#ifdef FNK_PLATFORM_WINDOWS
		// A bare native path keeps SEH valid while containing stale-ABI faults from DllMain/static initialization.
		void* LoadLibraryGuarded(const wchar_t* path) {
			__try {
				return reinterpret_cast<void*>(::LoadLibraryW(path));
			}
			__except (EXCEPTION_EXECUTE_HANDLER) {
				return nullptr;
			}
		}
#else
		void* LoadLibraryGuarded(const std::filesystem::path& path) {
			std::string error;
			void* module = Platform::LoadSharedLibrary(path, &error);
			if (!module) FNK_CORE_WARN_TAG("PackageHost", "Loading '{}' failed: {}", path.string(), error);
			return module;
		}
#endif

		std::string PathToUtf8(const std::filesystem::path& path) {
			const auto encoded = path.u8string();
			return std::string(reinterpret_cast<const char*>(encoded.data()), encoded.size());
		}

		// Same SEH rationale as LoadLibraryGuarded: OnLoad calls back into the engine and a stale ABI would crash the editor on every launch. *outCrashed distinguishes a trapped fault from a clean OnLoad return of 0.
		int InvokeOnLoadGuarded(void* moduleHandle, bool* outCrashed, bool* outHadExport) {
			*outCrashed = false;
			*outHadExport = false;
			using OnLoadFn = int (*)();
#ifdef FNK_PLATFORM_WINDOWS
			OnLoadFn fn = reinterpret_cast<OnLoadFn>(
				::GetProcAddress(static_cast<HMODULE>(moduleHandle), "FunkePackage_OnLoad"));
			if (!fn) return 0;
			*outHadExport = true;
			__try {
				return fn();
			}
			__except (EXCEPTION_EXECUTE_HANDLER) {
				*outCrashed = true;
				return 0;
			}
#else
			OnLoadFn fn = reinterpret_cast<OnLoadFn>(PlatformResolve(moduleHandle, "FunkePackage_OnLoad"));
			if (!fn) return 0;
			*outHadExport = true;
			return fn();
#endif
		}

		void InvokeOnUnloadGuarded(void* moduleHandle, bool* outCrashed) {
			*outCrashed = false;
			using OnUnloadFn = void (*)();
#ifdef FNK_PLATFORM_WINDOWS
			OnUnloadFn fn = reinterpret_cast<OnUnloadFn>(
				::GetProcAddress(static_cast<HMODULE>(moduleHandle), "FunkePackage_OnUnload"));
			if (!fn) return;
			__try {
				fn();
			}
			__except (EXCEPTION_EXECUTE_HANDLER) {
				*outCrashed = true;
			}
#else
			OnUnloadFn fn = reinterpret_cast<OnUnloadFn>(PlatformResolve(moduleHandle, "FunkePackage_OnUnload"));
			if (fn) fn();
#endif
		}

		std::string PackageNameFromFilename(const std::string& filename) {
			// Pkg.Funke.Hello.Native.dll and libPkg.Funke.Hello.Native.so both identify Funke.Hello.
			std::string stem = filename;
			const auto dot = stem.find_last_of('.');
			if (dot != std::string::npos) {
				stem = stem.substr(0, dot);
			}
#ifdef FNK_PLATFORM_WINDOWS
			constexpr std::string_view k_Prefix = "Pkg.";
#else
			constexpr std::string_view k_Prefix = "libPkg.";
#endif
			constexpr std::string_view k_Suffix = ".Native";
			if (stem.rfind(k_Prefix, 0) == 0) {
				stem = stem.substr(k_Prefix.size());
			}
			if (stem.size() > k_Suffix.size() &&
				stem.compare(stem.size() - k_Suffix.size(), k_Suffix.size(), k_Suffix) == 0) {
				stem = stem.substr(0, stem.size() - k_Suffix.size());
			}
			return stem;
		}

		// Loading managed assemblies here would pin them against C# hot reload.
		bool LooksLikeNativePackageFolder(const std::string& folderName) {
			if (folderName.rfind("Pkg.", 0) != 0) return false;
			constexpr std::string_view k_NativeSuffix = ".Native";
			return folderName.size() > k_NativeSuffix.size()
				&& folderName.compare(folderName.size() - k_NativeSuffix.size(),
					k_NativeSuffix.size(), k_NativeSuffix) == 0;
		}

		void DiscoverIn(const std::filesystem::path& root, std::vector<std::filesystem::path>& outCandidates) {
			std::error_code ec;
			if (!std::filesystem::is_directory(root, ec) || ec) {
				return;
			}

			for (const auto& entry : std::filesystem::directory_iterator(root, std::filesystem::directory_options::skip_permission_denied, ec)) {
				if (ec) break;

				const auto& entryPath = entry.path();
				const std::string name = PathToUtf8(entryPath.filename());

				if (entry.is_directory(ec) && !ec) {
					if (LooksLikeNativePackageFolder(name)) {
						const std::filesystem::path candidate = entryPath / Platform::SharedLibraryFileName(name);
						if (std::filesystem::exists(candidate, ec) && !ec) {
							outCandidates.push_back(candidate);
						}
					}
				}
			}
		}
	}

	namespace PackageHostDetail {
		void* LoadNativeModule(const std::filesystem::path& path) {
#ifdef FNK_PLATFORM_WINDOWS
			return LoadLibraryGuarded(path.c_str());
#else
			return LoadLibraryGuarded(path);
#endif
		}

		void UnloadNativeModule(void* module) {
			if (module) PlatformUnload(module);
		}

		std::filesystem::path GetNativePackageAbiMetadataPath(
			const std::filesystem::path& packageLibrary) {
			std::filesystem::path metadataPath = packageLibrary;
			metadataPath += ".funkeabi";
			return metadataPath;
		}

		std::vector<std::filesystem::path> GetShippedPackageDirectories(const std::filesystem::path& executableDir) {
			std::filesystem::path exeDir = executableDir;
			if (exeDir.filename().empty()) exeDir = exeDir.parent_path();
			std::vector<std::filesystem::path> directories;
			const std::filesystem::path contents = exeDir.parent_path();
			if (exeDir.filename() == "MacOS" && contents.filename() == "Contents"
				&& contents.parent_path().extension() == ".app") {
				directories.push_back(contents / "Resources" / "Packages");
			}
			directories.push_back(exeDir / "Packages");
			return directories;
		}

		std::string DescribeNativeLibraryArchitectureMismatch(const std::filesystem::path& library) {
			const BinaryIdentity identity = ReadBinaryIdentity(library);
			if (identity.Format == BinaryFormat::Unknown) return {};
			const std::string host = std::string(FNK_PLATFORM_NAME) + " " + FNK_ARCH_NAME;
			if (identity.Format != k_HostBinaryFormat) {
				return std::string("package library is a ") + DescribeBinaryFormat(identity.Format)
					+ " binary, but this engine runs on " + host + "; install the package's " + FNK_PLATFORM_NAME
					+ "-" + FNK_ARCH_NAME + " build";
			}
			if (identity.Arch.empty() || identity.Arch == FNK_ARCH_NAME) return {};
			return "package library is built for " + identity.Arch + ", but this engine runs on " + host
				+ "; install the package's " + FNK_PLATFORM_NAME + "-" + FNK_ARCH_NAME + " build";
		}

		std::filesystem::path GetRunningEngineLibraryPath(std::string* outSha256, std::string* outError) {
#if FNK_PACKAGE_HOST_ENGINE_FINGERPRINT
			const EngineFingerprint& fingerprint = GetRunningEngineFingerprint();
			if (outSha256) *outSha256 = fingerprint.Sha256;
			if (outError) *outError = fingerprint.Error;
			return fingerprint.Library;
#else
			if (outSha256) outSha256->clear();
			if (outError) *outError = std::string("native packages link statically on ") + FNK_PLATFORM_NAME;
			return {};
#endif
		}

		bool ValidateNativePackageCompatibility(
			const std::filesystem::path& packageLibrary,
			std::string_view runningEngineSha256,
			std::string& outReason) {
			outReason = DescribeNativeLibraryArchitectureMismatch(packageLibrary);
			if (!outReason.empty()) return false;
			const std::filesystem::path metadataPath =
				GetNativePackageAbiMetadataPath(packageLibrary);
			std::ifstream metadata(metadataPath, std::ios::binary);
			if (!metadata.is_open()) {
				outReason = "missing " + PathToUtf8(metadataPath.filename());
				return false;
			}

			std::unordered_map<std::string, std::string> values;
			std::string line;
			while (std::getline(metadata, line)) {
				if (line.empty()) continue;
				const size_t separator = line.find('=');
				if (separator == std::string::npos) {
					outReason = "malformed ABI metadata line";
					return false;
				}
				const std::string key = TrimAscii(std::string_view(line).substr(0, separator));
				const std::string value = TrimAscii(std::string_view(line).substr(separator + 1));
				if (key.empty() || !values.emplace(key, value).second) {
					outReason = "malformed or duplicate ABI metadata key";
					return false;
				}
			}

			if (values["schema"] != k_NativeAbiSchema) {
				outReason = "unsupported native package ABI metadata schema";
				return false;
			}

			const std::string& boundary = values["boundary"];
			if (boundary == k_StandaloneCBoundary) return true;
			if (boundary != k_EngineCppBoundary) {
				outReason = "unknown native package ABI boundary";
				return false;
			}

			const std::string packageEngineSha256 = Hash::ToLowerHex(values["engine_sha256"]);
			if (!IsSha256(packageEngineSha256)) {
				outReason = "missing or invalid engine_sha256";
				return false;
			}
			if (!IsSha256(runningEngineSha256)) {
				outReason = "running engine fingerprint is unavailable";
				return false;
			}
			if (packageEngineSha256 != Hash::ToLowerHex(runningEngineSha256)) {
				outReason = "package was built against a different Funke-Engine binary";
				return false;
			}
			return true;
		}

		void AppendProjectNativeCandidates(const FunkeProject& project,
			std::string_view configuration,
			std::vector<std::filesystem::path>& outCandidates) {
			AppendProjectNativeCandidates(project, configuration, project.Packages, outCandidates);
		}

		std::vector<PackageManifest> DiscoverPackageManifests(const FunkeProject& project) {
			const std::string engineRoot = FunkeProject::GetEngineRootDir();
			return DiscoverPackageManifests(project, engineRoot.empty()
				? std::filesystem::path{} : Path::FromUtf8(engineRoot) / "packages");
		}

		std::vector<PackageManifest> DiscoverPackageManifests(const FunkeProject& project,
			const std::filesystem::path& enginePackagesRoot) {
			std::vector<PackageManifest> manifests;
			std::unordered_set<std::string> projectPackageNames;
			auto scan = [&](const std::filesystem::path& root, bool asFallback) {
				std::error_code ec;
				if (root.empty() || !std::filesystem::is_directory(root, ec)) return;
				std::vector<std::filesystem::path> folders;
				for (const auto& entry : std::filesystem::directory_iterator(root, std::filesystem::directory_options::skip_permission_denied, ec)) {
					if (entry.is_directory(ec) && std::filesystem::exists(entry.path() / std::string(PackageManifest::k_FileName), ec)) {
						folders.push_back(entry.path());
					}
				}
				std::sort(folders.begin(), folders.end());
				std::unordered_set<std::string> namesInRoot;
				for (const auto& folder : folders) {
					PackageManifest manifest;
					std::string error;
					if (PackageManifest::TryLoad(PathToUtf8(folder), manifest, &error)) {
						if (!namesInRoot.insert(manifest.Name).second) {
							FNK_CORE_WARN_TAG("PackageHost", "Duplicate package '{}' in {}", manifest.Name, PathToUtf8(root));
						}
						if (asFallback && projectPackageNames.contains(manifest.Name)) continue;
						manifests.push_back(std::move(manifest));
					}
					else {
						FNK_CORE_WARN_TAG("PackageHost", "Ignoring unreadable package manifest: {}", error);
					}
				}
			};
			if (!project.PackagesDirectory.empty()) scan(Path::FromUtf8(project.PackagesDirectory), false);
			for (const PackageManifest& manifest : manifests) projectPackageNames.insert(manifest.Name);
			if (!enginePackagesRoot.empty()) scan(enginePackagesRoot, true);
			return manifests;
		}

		std::vector<std::string> FindStaleProjectNativePackages(const FunkeProject& project,
			std::string_view configuration, std::string_view runningEngineSha256) {
			std::vector<std::string> stale;
			if (project.Packages.empty() || project.PackagesDirectory.empty()) return stale;

			const std::vector<PackageManifest> manifests = DiscoverPackageManifests(project);
			const PackageResolution resolution =
				ResolvePackages(manifests, project.Packages, GetEngineCompatibilityVersion());
			const std::filesystem::path stampPath = GetProjectPackageBuildStampPath(project.RootDirectory, configuration);
			for (const std::string& name : resolution.LoadOrder) {
				const auto manifest = std::find_if(manifests.begin(), manifests.end(),
					[&](const PackageManifest& candidate) { return candidate.Name == name; });
				if (manifest == manifests.end()
					|| !(manifest->HasNativeLayer || manifest->HasNativeStandaloneLayer)) {
					continue;
				}
				// The project workspace builds every resolved package with sources, engine packages (Funke.UI) included;
				// prebuilt-only packages cannot be rebuilt here.
				const std::filesystem::path packageDir = Path::FromUtf8(manifest->PackageDir);
				std::ifstream manifestFile(packageDir / std::string(PackageManifest::k_FileName), std::ios::binary);
				const std::string manifestText((std::istreambuf_iterator<char>(manifestFile)), std::istreambuf_iterator<char>());
				if (!PackageManifest::HasLocalBuildInputs(manifestText)) continue;

				std::vector<std::filesystem::path> candidates;
				AppendProjectNativeCandidates(project, configuration, { name }, candidates);
				const std::filesystem::path workspaceBuild = Path::FromUtf8(
					FunkeProject::GetProjectNativePackageLibraryPath(project.RootDirectory, name, std::string(configuration)));
				std::error_code ec;
				const bool hasWorkspaceBuild = !workspaceBuild.empty() && std::filesystem::exists(workspaceBuild, ec) && !ec;
				// The engine's own build of an engine package (bin/<config>/Pkg.<Name>.Native/) loads when the project
				// never built one; a stale workspace build is rebuilt rather than shadowed by it.
				const std::filesystem::path engineBuild = Path::FromUtf8(Path::ExecutableDir()).parent_path()
					/ ("Pkg." + name + ".Native") / Platform::SharedLibraryFileName("Pkg." + name + ".Native");
				if (!hasWorkspaceBuild && std::filesystem::exists(engineBuild, ec) && !ec) candidates.push_back(engineBuild);
				const auto isLoadable = [&](const std::filesystem::path& candidate) {
					if (runningEngineSha256.empty()) return true;
					std::string reason;
					return ValidateNativePackageCompatibility(candidate, runningEngineSha256, reason);
				};
				if (!std::any_of(candidates.begin(), candidates.end(), isLoadable)) {
					stale.push_back(name);
					continue;
				}

				// The workspace build loads first, so edited sources must rebuild it even while it still loads.
				if (!hasWorkspaceBuild || !isLoadable(workspaceBuild)) continue;
				std::filesystem::file_time_type built = std::filesystem::last_write_time(workspaceBuild, ec);
				if (ec) continue;
				const std::filesystem::file_time_type stamp = std::filesystem::last_write_time(stampPath, ec);
				if (!ec && stamp > built) built = stamp;
				if (GetNewestPackageSourceTime(packageDir, false) > built) stale.push_back(name);
			}
			return stale;
		}

		std::filesystem::path GetProjectPackageBuildStampPath(const std::string& projectRootDir,
			std::string_view configuration) {
			if (projectRootDir.empty()) return {};
			return Path::FromUtf8(projectRootDir) / ".funke" / "build" / "packages"
				/ ("last-build-" + std::string(configuration) + ".stamp");
		}

		std::filesystem::file_time_type GetNewestPackageSourceTime(const std::filesystem::path& packageDir, bool managed) {
			static constexpr std::string_view k_NativeExtensions[] = {
				".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inl", ".ipp", ".lua" };
			static constexpr std::string_view k_ManagedExtensions[] = { ".cs", ".csproj", ".props", ".lua" };
			std::filesystem::file_time_type newest = std::filesystem::file_time_type::min();
			std::error_code ec;
			for (std::filesystem::recursive_directory_iterator it(packageDir,
					std::filesystem::directory_options::skip_permission_denied, ec), end;
				!ec && it != end; it.increment(ec)) {
				const std::string fileName = PathToUtf8(it->path().filename());
				std::error_code entryError;
				if (it->is_directory(entryError)) {
					// Build outputs, prebuilt binaries and test projects are not package inputs.
					std::string lower = fileName;
					std::transform(lower.begin(), lower.end(), lower.begin(),
						[](unsigned char character) { return static_cast<char>(std::tolower(character)); });
					if (lower == "bin" || lower == "obj" || lower == "tests" || lower == "examples" || lower == "generated"
						|| (!lower.empty() && lower.front() == '.')) {
						it.disable_recursion_pending();
					}
					continue;
				}
				std::string extension = PathToUtf8(it->path().extension());
				std::transform(extension.begin(), extension.end(), extension.begin(),
					[](unsigned char character) { return static_cast<char>(std::tolower(character)); });
				const auto matches = [&](std::string_view candidate) { return extension == candidate; };
				const bool input = managed
					? std::any_of(std::begin(k_ManagedExtensions), std::end(k_ManagedExtensions), matches)
					: std::any_of(std::begin(k_NativeExtensions), std::end(k_NativeExtensions), matches);
				if (!input) continue;
				const std::filesystem::file_time_type time = it->last_write_time(entryError);
				if (!entryError && time > newest) newest = time;
			}
			return newest;
		}

		std::vector<std::string> BuildNativeLoadOrder(const PackageResolution& resolution,
			const std::vector<std::string>& requested, const std::vector<PackageManifest>& manifests) {
			std::vector<std::string> order = resolution.LoadOrder;
			for (const std::string& name : requested) {
				const bool hasManifest = std::any_of(manifests.begin(), manifests.end(),
					[&](const PackageManifest& manifest) { return manifest.Name == name; });
				if (!hasManifest && std::find(order.begin(), order.end(), name) == order.end()) {
					order.push_back(name);
				}
			}
			return order;
		}

		void AppendProjectNativeCandidates(const FunkeProject& project,
			std::string_view configuration,
			const std::vector<std::string>& packageNames,
			std::vector<std::filesystem::path>& outCandidates) {
			const std::filesystem::path projectPackages(project.PackagesDirectory);
			for (const std::string& packageName : packageNames) {
				const std::filesystem::path workspaceCandidate =
					FunkeProject::GetProjectNativePackageLibraryPath(
						project.RootDirectory, packageName, std::string(configuration));
				std::error_code ec;
				if (!workspaceCandidate.empty()
					&& std::filesystem::exists(workspaceCandidate, ec) && !ec) {
					outCandidates.push_back(workspaceCandidate);
				}

				// Prebuilt binaries ship per platform: Bin/Windows-x64, Bin/macOS-arm64, Bin/Linux-x64, ...
				const std::filesystem::path prebuiltCandidate = projectPackages
					/ packageName
					/ "Bin" / (std::string(FNK_PLATFORM_NAME) + "-" + FNK_ARCH_NAME)
					/ Platform::SharedLibraryFileName("Pkg." + packageName + ".Native");
				ec.clear();
				if (std::filesystem::exists(prebuiltCandidate, ec) && !ec) {
					outCandidates.push_back(prebuiltCandidate);
				}
			}
		}
	}

	namespace {
		void LogResolutionIssues(const PackageResolution& resolution, const std::vector<std::string>& requested,
			const std::vector<PackageManifest>& manifests) {
			for (const PackageIssue& issue : resolution.Issues) {
				const bool hasManifest = std::any_of(manifests.begin(), manifests.end(),
					[&](const PackageManifest& manifest) { return manifest.Name == issue.Package; });
				const bool isRequested = std::find(requested.begin(), requested.end(), issue.Package) != requested.end();
				// Shipped games stage DLLs without manifests; those load in project order, not as errors.
				if (!hasManifest && isRequested) continue;
				if (issue.Level == PackageIssue::Severity::Error) {
					FNK_CORE_ERROR_TAG("PackageHost", "Package '{}' {}", issue.Package, issue.Message);
				}
				else {
					FNK_CORE_WARN_TAG("PackageHost", "Package '{}' {}", issue.Package, issue.Message);
				}
			}
			if (!resolution.AutoIncluded.empty()) {
				std::string names;
				for (const std::string& name : resolution.AutoIncluded) names += (names.empty() ? "" : ", ") + name;
				FNK_CORE_INFO_TAG("PackageHost", "Also loading dependencies not listed in project.json: {}", names);
			}
		}

		// Native layers the platform builder linked into the player; the builder already resolved and ordered them.
		size_t LoadStaticPackages() {
			size_t loadedCount = 0;
			for (const StaticPackage& package : StaticPackages::GetAll()) {
				if (!package.Name || PackageHost::IsPackageLoaded(package.Name)) continue;

				const uint32_t ownerId = s_NextOwnerId++;
				int onLoadResult = 0;
				if (package.OnLoad) {
#if FUNKE_WITH_APPLICATION
					struct OwnerScope {
						explicit OwnerScope(uint32_t owner) { SceneManager::SetRegistrationOwner(owner); }
						~OwnerScope() { SceneManager::SetRegistrationOwner(0); }
					} ownerScope(ownerId);
#endif
					onLoadResult = package.OnLoad();
				}
				if (onLoadResult != 0) {
					// A failed initialization must not count as loaded: OnUnload may release what OnLoad set up so far.
					FNK_CORE_ERROR_TAG("PackageHost", "Package '{}' FunkePackage_OnLoad returned {}; the package is not loaded.",
						package.Name, onLoadResult);
					if (package.OnUnload) package.OnUnload();
#if FUNKE_WITH_APPLICATION
					SceneManager::UnregisterOwner(ownerId);
#endif
					RecordLoadFailure(package.Name, package.Version ? package.Version : "",
						"FunkePackage_OnLoad returned " + std::to_string(onLoadResult), true);
					continue;
				}
				ClearLoadFailure(package.Name);

				LoadedPackage loaded;
				loaded.Name = package.Name;
				loaded.Version = package.Version ? package.Version : "";
				loaded.OwnerId = ownerId;
				s_LoadedPackages.push_back(std::move(loaded));
				++loadedCount;
			}
			return loadedCount;
		}

		size_t LoadInternal(bool isInitialLoadAll) {
			// Every unloaded library is tried again below; a package that no longer fails (or no longer has one) drops out.
			std::erase_if(s_LoadFailures, [](const PackageLoadFailure& failure) { return !failure.Linked; });
			std::vector<std::filesystem::path> candidates;
			const FunkeProject* activeProject = ProjectManager::GetCurrentProject();

			// Dependencies first; packages outside this list (and blocked ones) never load.
			std::vector<std::string> loadOrder;
			auto deferred = s_PendingRebuild;
			std::unordered_map<std::string, std::string> manifestVersions;
			if (activeProject && !activeProject->Packages.empty()) {
				const std::vector<PackageManifest> manifests = PackageHostDetail::DiscoverPackageManifests(*activeProject);
				// Against the active modules: a package registering 2D components can't load without Funke.2D.
				const std::vector<std::string> activeModules = EngineModules::GetActiveIds();
				const PackageResolution resolution = ResolvePackages(manifests, activeProject->Packages,
					GetEngineCompatibilityVersion(), &activeModules);
				loadOrder = PackageHostDetail::BuildNativeLoadOrder(resolution, activeProject->Packages, manifests);
				if (!deferred.empty()) {
					// Dependency order lets a single pass defer transitive dependents. Linked packages are already live.
					for (const auto& loaded : s_LoadedPackages) deferred.erase(loaded.Name);
					for (const auto& name : resolution.LoadOrder) {
						const auto manifest = std::find_if(manifests.begin(), manifests.end(),
							[&](const auto& item) { return item.Name == name; });
						if (manifest != manifests.end() && std::any_of(manifest->Dependencies.begin(), manifest->Dependencies.end(),
							[&](const auto& dep) { return deferred.contains(dep.Name); })) deferred.insert(name);
					}
				}
				for (const PackageManifest& manifest : manifests) manifestVersions.emplace(manifest.Name, manifest.VersionText);
				if (isInitialLoadAll) {
					LogResolutionIssues(resolution, activeProject->Packages, manifests);
				}
			}

			if (activeProject && !activeProject->PackagesDirectory.empty()) {
				PackageHostDetail::AppendProjectNativeCandidates(
					*activeProject, FunkeProject::GetActiveBuildConfiguration(), loadOrder, candidates);
			}

			const std::filesystem::path exeDir(Path::ExecutableDir());
			// Dev / build layout: bin/<config>/<Consumer>/<exe>; package DLLs are siblings in
			// bin/<config>/Pkg.<Name>.Native/. Scan one level up from the exe directory.
			std::filesystem::path searchRoot = exeDir.parent_path();
			DiscoverIn(searchRoot, candidates);

			// Shipped games: Packages/ next to the exe, or Contents/Resources/Packages in a macOS bundle.
			for (const std::filesystem::path& directory : PackageHostDetail::GetShippedPackageDirectories(exeDir)) {
				DiscoverIn(directory, candidates);
			}

			// FUNKE_LOAD_ALL_PACKAGES is an engine-development escape hatch for the project allow-list.
			std::unordered_map<std::string, size_t> allowList;
			for (size_t i = 0; i < loadOrder.size(); ++i) {
				allowList.emplace(loadOrder[i], i);
			}

			bool loadEverything = false;
			if (const char* env = std::getenv("FUNKE_LOAD_ALL_PACKAGES")) {
				if (env[0] == '1' || env[0] == 't' || env[0] == 'T') {
					loadEverything = true;
					if (isInitialLoadAll) {
						FNK_CORE_INFO_TAG("PackageHost",
							"FUNKE_LOAD_ALL_PACKAGES is set — overriding the project's `packages` allow-list and loading every discovered package.");
					}
				}
			}

			if (!loadEverything && allowList.empty()) {
				// Listed packages that all failed resolution were already reported above.
				if (isInitialLoadAll && !(activeProject && !activeProject->Packages.empty())) {
					if (activeProject) {
						FNK_CORE_INFO_TAG("PackageHost",
							"No packages installed for project '{}' — skipping all {} discovered package DLL(s). Add entries to project.json's `packages` array to install them.",
							activeProject->Name, candidates.size());
					}
					else {
						FNK_CORE_INFO_TAG("PackageHost",
							"No project loaded — skipping all {} discovered package DLL(s). Pass --project=<path> or set FUNKE_LOAD_ALL_PACKAGES=1 to load packages.",
							candidates.size());
					}
				}
				return 0;
			}

#if FNK_PACKAGE_HOST_ENGINE_FINGERPRINT
			std::string runningEngineSha256;
			std::string engineFingerprintError;
			GetRunningEngineSha256(runningEngineSha256, engineFingerprintError);
#endif

			std::unordered_set<std::string> alreadyLoadedByName;
			std::unordered_set<std::string> alreadyLoadedByPath;
			for (const LoadedPackage& existing : s_LoadedPackages) {
				alreadyLoadedByName.insert(existing.Name);
				alreadyLoadedByPath.insert(existing.ModulePath);
			}

			// A dependency's OnLoad registers what its dependents' OnLoad looks up.
			if (!loadEverything) {
				std::stable_sort(candidates.begin(), candidates.end(), [&](const auto& a, const auto& b) {
					auto rank = [&](const std::filesystem::path& candidate) {
						const auto it = allowList.find(PackageNameFromFilename(PathToUtf8(candidate.filename())));
						return it == allowList.end() ? allowList.size() : it->second;
					};
					return rank(a) < rank(b);
				});
			}

			size_t newlyLoaded = 0;
			for (const auto& candidate : candidates) {
				const std::string pathStr = PathToUtf8(candidate);
				const std::string fileName = PathToUtf8(candidate.filename());
				const std::string packageName = PackageNameFromFilename(fileName);

				if (!loadEverything && allowList.find(packageName) == allowList.end()) {
					if (isInitialLoadAll) {
						FNK_CORE_INFO_TAG("PackageHost",
							"Skipping package '{}' — not in project's `packages` allow-list.", packageName);
					}
					continue;
				}

				if (deferred.contains(packageName)) continue;
				if (alreadyLoadedByName.count(packageName) || alreadyLoadedByPath.count(pathStr)) {
					// Quietly skip — common during LoadInstalled() rescans.
					continue;
				}

#if FNK_PACKAGE_HOST_ENGINE_FINGERPRINT
				std::string compatibilityReason;
				if (!PackageHostDetail::ValidateNativePackageCompatibility(
					candidate, runningEngineSha256, compatibilityReason)) {
					if (compatibilityReason == "running engine fingerprint is unavailable"
						&& !engineFingerprintError.empty()) {
						compatibilityReason += ": " + engineFingerprintError;
					}
					// The editor, Launcher and `funke run` rebuild project workspace builds on their own; say how by hand.
					const std::string rebuildHint = activeProject && pathStr.find(".funke") != std::string::npos
						? " (funke package build --project \"" + activeProject->RootDirectory + "\")" : std::string();
					FNK_CORE_WARN_TAG("PackageHost",
						"Skipping native package '{}' from '{}' before loading it: {}. Rebuild the package against "
						"this engine version{}.", packageName, pathStr, compatibilityReason, rebuildHint);
					continue;
				}
#else
				// Static package layers have no engine library to fingerprint; a foreign binary is still refused unloaded.
				if (const std::string mismatch = PackageHostDetail::DescribeNativeLibraryArchitectureMismatch(candidate);
					!mismatch.empty()) {
					FNK_CORE_WARN_TAG("PackageHost", "Skipping native package '{}' from '{}' before loading it: {}.",
						packageName, pathStr, mismatch);
					continue;
				}
#endif

				void* module = PackageHostDetail::LoadNativeModule(candidate);
				if (!module) {
					FNK_CORE_WARN_TAG("PackageHost",
						"Failed to load package '{}' from '{}' (the OS loader returned null — likely binary "
						"incompatibility with the running engine, or a static-init crash). Skipping.",
						packageName, pathStr);
					const auto version = manifestVersions.find(packageName);
					RecordLoadFailure(packageName, version != manifestVersions.end() ? version->second : std::string(),
						"the library did not load (the OS loader refused it)");
					continue;
				}

				const uint32_t ownerId = s_NextOwnerId++;
				bool onLoadCrashed = false;
				bool onLoadHadExport = false;
				int onLoadResult = 0;
				{
#if FUNKE_WITH_APPLICATION
					struct OwnerScope {
						explicit OwnerScope(uint32_t owner) { SceneManager::SetRegistrationOwner(owner); }
						~OwnerScope() { SceneManager::SetRegistrationOwner(0); }
					} ownerScope(ownerId);
#endif
					onLoadResult = InvokeOnLoadGuarded(module, &onLoadCrashed, &onLoadHadExport);
				}
				const auto manifestVersion = manifestVersions.find(packageName);
				const std::string version = manifestVersion != manifestVersions.end() ? manifestVersion->second : std::string();
				if (onLoadCrashed) {
					FNK_CORE_ERROR_TAG("PackageHost",
						"Package '{}' crashed during FunkePackage_OnLoad (likely binary incompatibility "
						"with the running engine — try uninstalling and reinstalling). Unloaded; editor continues.",
						packageName);
#if FUNKE_WITH_APPLICATION
					SceneManager::UnregisterOwner(ownerId);
#endif
					PlatformUnload(module);
					RecordLoadFailure(packageName, version, "FunkePackage_OnLoad crashed");
					continue;
				}
				if (onLoadHadExport && onLoadResult != 0) {
					// A failed initialization must not count as loaded, or an update transaction would commit it.
					// OnUnload may release what OnLoad set up so far; the owner's registrations go with the module.
					FNK_CORE_ERROR_TAG("PackageHost",
						"Package '{}' FunkePackage_OnLoad returned {}; the package is not loaded.",
						packageName, onLoadResult);
					bool onUnloadCrashed = false;
					InvokeOnUnloadGuarded(module, &onUnloadCrashed);
					if (onUnloadCrashed) {
						FNK_CORE_ERROR_TAG("PackageHost", "Package '{}' crashed during FunkePackage_OnUnload after the failed load.", packageName);
					}
#if FUNKE_WITH_APPLICATION
					SceneManager::UnregisterOwner(ownerId);
#endif
					PlatformUnload(module);
					RecordLoadFailure(packageName, version, "FunkePackage_OnLoad returned " + std::to_string(onLoadResult));
					continue;
				}
				if (!onLoadHadExport) {
					FNK_CORE_INFO_TAG("PackageHost", "Loaded package '{}' (no FunkePackage_OnLoad export).", packageName);
				}
				ClearLoadFailure(packageName);

				LoadedPackage loaded;
				loaded.Name = packageName;
				loaded.Version = version;
				loaded.ModulePath = pathStr;
				loaded.ModuleHandle = module;
				loaded.OwnerId = ownerId;
				s_LoadedPackages.push_back(std::move(loaded));
				alreadyLoadedByName.insert(packageName);
				alreadyLoadedByPath.insert(pathStr);
				++newlyLoaded;
			}

			return newlyLoaded;
		}
	} // namespace

	void PackageHost::SetPendingRebuild(const std::vector<std::string>& names) {
		s_PendingRebuild.clear();
		s_PendingRebuild.insert(names.begin(), names.end());
	}

	void PackageHost::LoadAll() {
		if (s_LoadAllRan) {
			return;
		}

		// Linked packages first, so a DLL of the same package is skipped by name. The operands of + run in either order:
		// MSVC loaded the DLL first, and the app's linked copy never got its OnLoad.
		const size_t linked = LoadStaticPackages();
		const size_t loaded = linked + LoadInternal(/*isInitialLoadAll=*/true);
		FNK_CORE_INFO_TAG("PackageHost", "Loaded {} package(s).", loaded);

		// Set the guard AFTER the load loop so a partial init (exception
		// thrown out of an OnLoad, etc.) leaves LoadAll callable again.
		s_LoadAllRan = true;
	}

	size_t PackageHost::LoadInstalled() {
		// No s_LoadAllRan check — this is the path that exists *because*
		// LoadAll already ran but didn't see the just-built DLL.
		const size_t loaded = LoadInternal(/*isInitialLoadAll=*/false);
		if (loaded > 0) {
			FNK_CORE_INFO_TAG("PackageHost",
				"LoadInstalled: loaded {} new package(s) (total now {}).",
				loaded, s_LoadedPackages.size());
		}
		return loaded;
	}

	// Safe order (Application::Shutdown): SceneManager is destroyed first, taking scenes, EnTT pools and the registry with it.
	// If it is still alive, registry entries are dropped here, but live entities of package types keep EnTT storage whose code is in the module.
	void PackageHost::UnloadAll() {
#if FUNKE_WITH_APPLICATION
		if (!s_LoadedPackages.empty() && SceneManager::GetLoadedSceneCount() > 0) {
			FNK_CORE_WARN_TAG("PackageHost",
				"Unloading {} package(s) while {} scene(s) are loaded; unload scenes first so package component storage is released.",
				s_LoadedPackages.size(), SceneManager::GetLoadedSceneCount());
		}
#endif
		for (auto it = s_LoadedPackages.rbegin(); it != s_LoadedPackages.rend(); ++it) {
			if (!it->ModuleHandle) {
				// Statically linked: nothing to free, only the unload hook to run.
				const StaticPackage* linked = StaticPackages::Find(it->Name.c_str());
				if (linked && linked->OnUnload) linked->OnUnload();
#if FUNKE_WITH_APPLICATION
				SceneManager::UnregisterOwner(it->OwnerId);
#endif
				continue;
			}
			bool onUnloadCrashed = false;
			InvokeOnUnloadGuarded(it->ModuleHandle, &onUnloadCrashed);
			if (onUnloadCrashed) {
				FNK_CORE_ERROR_TAG("PackageHost",
					"Package '{}' crashed during FunkePackage_OnUnload; continuing teardown.",
					it->Name);
			}
#if FUNKE_WITH_APPLICATION
			SceneManager::UnregisterOwner(it->OwnerId);
#endif
			PlatformUnload(it->ModuleHandle);
		}
		s_LoadedPackages.clear();
		s_PendingRebuild.clear();
		s_LoadFailures.clear();
		s_LoadAllRan = false;
	}

	const std::vector<LoadedPackage>& PackageHost::GetLoaded() {
		return s_LoadedPackages;
	}

	const std::vector<PackageLoadFailure>& PackageHost::GetLoadFailures() {
		return s_LoadFailures;
	}

	const PackageLoadFailure* PackageHost::FindLoadFailure(const std::string& packageName) {
		for (const PackageLoadFailure& failure : s_LoadFailures) {
			if (failure.Name == packageName) return &failure;
		}
		return nullptr;
	}

	bool PackageHost::IsPackageLoaded(const std::string& packageName) {
		for (const LoadedPackage& loaded : s_LoadedPackages) {
			if (loaded.Name == packageName) return true;
		}
		return false;
	}

	std::vector<std::string> PackageHost::FindStaleProjectNativePackages() {
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) return {};
		std::string runningEngineSha256;
#if FNK_PACKAGE_HOST_ENGINE_FINGERPRINT
		std::string fingerprintError;
		GetRunningEngineSha256(runningEngineSha256, fingerprintError);
#endif
		return PackageHostDetail::FindStaleProjectNativePackages(
			*project, FunkeProject::GetActiveBuildConfiguration(), runningEngineSha256);
	}

}
