#include "pch.hpp"
#include "Serialization/StreamText.hpp"
#include "Project/ProjectTooling.hpp"
#include "Project/FileCopyBatch.hpp"
#include "Build/GameBuilder.hpp"
#include "Build/DotNetRuntimeBundle.hpp"
#ifdef FNK_PLATFORM_WINDOWS
#include "Build/WindowsBoltAot.hpp"
#endif
#include "Assets/AssetBundle.hpp"
#include "Core/EngineModules.hpp"
#include "Core/PackageHost.hpp"
#include "Serialization/SceneSerializerStorage.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/ComponentRegistry.hpp"

#include "Core/Log.hpp"
#include "Editor/BuildAssetPruning.hpp"
#include "Editor/FunkePackageInstaller.hpp"
#include "Editor/PackageManifestIndex.hpp"
#include "Editor/PlatformBuilder.hpp"
#include "Graphics/ImageData.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Project/BuildOutputSafety.hpp"
#include "Project/BuildPlatformSupport.hpp"
#include "Project/SplashAssetResolve.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Scripting/ScriptSystem.hpp"
#include "Scripting/BoltScriptHost.hpp"
#include "Scripting/ScriptLanguageComponents.hpp"
#include "Scripting/ScriptType.hpp"
#include "Utils/Hash.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <memory>
#include <unordered_set>

#include <stb_image_write.h>

#ifdef FNK_PLATFORM_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Funke::GameBuilder {
	namespace {
		// Edits only the shipped project.json; the live project keeps its own values.
		bool PatchStagedProjectMember(const std::filesystem::path& projectJson, const char* name, const Json::Value& value) {
			Json::Value root;
			std::string parseError;
			if (!Json::TryParse(File::ReadAllText(Path::ToUtf8(projectJson)), root, &parseError) || !root.IsObject()) {
				FNK_ERROR_TAG("Build", "Staged project.json is not valid JSON: {}", parseError);
				return false;
			}
			if (Json::Value* existing = root.FindMember(name)) *existing = value;
			else root.AddMember(name, value);
			if (!File::WriteAllText(Path::ToUtf8(projectJson), Json::Stringify(root, true))) {
				FNK_ERROR_TAG("Build", "Could not write the staged project.json.");
				return false;
			}
			return true;
		}

		std::filesystem::path FindBoltLlvm(const std::filesystem::path& compiler) {
			std::vector<std::filesystem::path> directories;
			auto addSdk = [&](const std::filesystem::path& root) {
				for (const auto& dir : {root, root / "bin", root / "libexec", root / "libexec/Funke"}) {
					directories.push_back(dir);
					directories.push_back(dir / "llvm/lib");
				}
			};
			const auto host = compiler.parent_path();
			addSdk(host);
			if (host.parent_path().filename() == "libexec") addSdk(host.parent_path().parent_path());
			if (const char* sdk = std::getenv("BOLT_SDK_ROOT"); sdk && *sdk) addSdk(Path::FromUtf8(sdk));
#if defined(FNK_PLATFORM_WINDOWS)
			if (const char* local = std::getenv("LOCALAPPDATA")) addSdk(Path::FromUtf8(local) / "Programs/Bolt");
			if (const char* programs = std::getenv("ProgramFiles")) directories.push_back(Path::FromUtf8(programs) / "LLVM/bin");
			const std::vector<std::string> names{"LLVM-C.dll"};
#else
			if (const char* home = std::getenv("HOME")) addSdk(Path::FromUtf8(home) / ".local/share/bolt");
#if defined(FNK_PLATFORM_MACOS)
			const std::vector<std::string> names{"libLLVM.19.1.dylib", "libLLVM.dylib"};
#else
			std::vector<std::string> names{"libLLVM.so"};
			for (int version = 23; version >= 19; --version) {
				const auto number = std::to_string(version);
				names.push_back("libLLVM.so." + number + ".1");
				names.push_back("libLLVM-" + number + ".so");
				directories.emplace_back("/usr/lib/llvm-" + number + "/lib");
			}
			directories.emplace_back("/usr/lib64");
			directories.emplace_back("/usr/lib");
#if defined(__x86_64__)
			directories.emplace_back("/usr/lib/x86_64-linux-gnu");
#elif defined(__aarch64__)
			directories.emplace_back("/usr/lib/aarch64-linux-gnu");
#endif
#endif
#endif
			std::error_code ec;
			for (const auto& dir : directories)
				for (const auto& name : names)
					if (std::filesystem::is_regular_file(dir / name, ec)) return std::filesystem::absolute(dir / name);
			return {};
		}

		// Share of the icon's width the Funke logo keeps on phones: it then sits inside the launcher's safe zone
		// (a circle of 66 of the 72 visible dp).
		constexpr float k_MobileDefaultIconScale = 0.66f;

		// Same-size square with the image scaled down around the centre and a transparent margin.
		std::unique_ptr<ImageData> PadIcon(const ImageData& square, float scale) {
			const int size = square.Width;
			const int inner = std::clamp(static_cast<int>(std::lround(size * scale)), 1, size);
			std::unique_ptr<ImageData> scaled = ImageProcessing::FitSquare(square, inner);
			if (!scaled) return nullptr;
			std::vector<unsigned char> canvas(static_cast<size_t>(size) * size * 4, 0);
			const int offset = (size - inner) / 2;
			for (int y = 0; y < inner; ++y) {
				std::memcpy(&canvas[(static_cast<size_t>(y + offset) * size + offset) * 4],
					scaled->Pixels + static_cast<size_t>(y) * inner * 4, static_cast<size_t>(inner) * 4);
			}
			return std::make_unique<ImageData>(size, size, std::move(canvas));
		}

		bool WritePng(const std::filesystem::path& path, const ImageData& image) {
			std::vector<std::uint8_t> bytes;
			const auto append = [](void* context, void* data, int length) {
				auto* out = static_cast<std::vector<std::uint8_t>*>(context);
				out->insert(out->end(), static_cast<std::uint8_t*>(data), static_cast<std::uint8_t*>(data) + length);
			};
			if (!stbi_write_png_to_func(append, &bytes, image.Width, image.Height, 4, image.Pixels, image.Width * 4)) return false;
			std::ofstream out(path, std::ios::binary | std::ios::trunc);
			out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
			return static_cast<bool>(out);
		}

		// Dawn's license tree alone nests past MAX_PATH under ordinary project folders; the \\?\ form lifts the 260-char limit.
		std::filesystem::path ToExtendedLengthPath(const std::filesystem::path& path) {
#ifdef FNK_PLATFORM_WINDOWS
			std::error_code error;
			const std::filesystem::path absolute = std::filesystem::absolute(path, error);
			if (error) return path;
			const std::wstring native = absolute.lexically_normal().make_preferred().native();
			if (native.rfind(L"\\\\?\\", 0) == 0) return path;
			if (native.rfind(L"\\\\", 0) == 0) return std::filesystem::path(L"\\\\?\\UNC\\" + native.substr(2));
			return std::filesystem::path(L"\\\\?\\" + native);
#else
			return path;
#endif
		}

		bool NeedsCopy(const std::filesystem::path& src, const std::filesystem::path& dest) {
			if (!std::filesystem::exists(dest)) return true;
			try {
				return std::filesystem::last_write_time(src) > std::filesystem::last_write_time(dest);
			}
			catch (...) {
				return true;
			}
		}

		bool Differs(const std::filesystem::path& src, const std::filesystem::path& dest) {
			std::error_code error;
			return !std::filesystem::exists(dest, error)
				|| std::filesystem::last_write_time(src) != std::filesystem::last_write_time(dest)
				|| std::filesystem::file_size(src) != std::filesystem::file_size(dest);
		}

		struct DirectoryCopyResult {
			int Copied = 0;
			std::string Error;

			bool Succeeded() const { return Error.empty(); }
		};

		DirectoryCopyResult CopyDirIncremental(const std::filesystem::path& srcDirInput,
			const std::filesystem::path& destDirInput, bool replaceOlder = false)
		{
			DirectoryCopyResult result;
			const std::filesystem::path srcDir = ToExtendedLengthPath(srcDirInput);
			const std::filesystem::path destDir = ToExtendedLengthPath(destDirInput);
			try {
				FileCopyBatch copies;
				std::filesystem::create_directories(destDir);
				for (auto& entry : std::filesystem::recursive_directory_iterator(srcDir)) {
					const auto status = entry.symlink_status();
					if (std::filesystem::is_symlink(status)) {
						result.Error = "symbolic links are not supported in build inputs: " + entry.path().string();
						return result;
					}
					auto rel = entry.path().lexically_relative(srcDir);
					if (!BuildOutputSafety::IsSafeRelativePath(rel)) {
						result.Error = "unsafe relative build-input path: " + entry.path().string();
						return result;
					}
					auto dest = destDir / rel;
					if (std::filesystem::is_directory(status)) {
						std::filesystem::create_directories(dest);
					}
					else if (std::filesystem::is_regular_file(status) && (replaceOlder ? Differs(entry.path(), dest) : NeedsCopy(entry.path(), dest))) {
						copies.Add(entry.path(), dest);
						result.Copied++;
					}
					else if (!std::filesystem::is_regular_file(status)) {
						result.Error = "unsupported build-input entry: " + entry.path().string();
						return result;
					}
				}
				copies.Flush();
			}
			catch (const std::exception& e) {
				result.Error = e.what();
			}
			return result;
		}

		struct FilteredCopyResult : DirectoryCopyResult {
			int Skipped = 0;
			std::uintmax_t SkippedBytes = 0;
		};

		// Folders are created only for files that pass, so a fully filtered folder leaves no empty shell.
		FilteredCopyResult CopyDirIncrementalFiltered(const std::filesystem::path& srcDirInput,
			const std::filesystem::path& destDirInput,
			const std::function<bool(const std::filesystem::path& rel)>& includeFile, bool replaceOlder = false)
		{
			FilteredCopyResult result;
			const std::filesystem::path srcDir = ToExtendedLengthPath(srcDirInput);
			const std::filesystem::path destDir = ToExtendedLengthPath(destDirInput);
			try {
				FileCopyBatch copies;
				std::filesystem::create_directories(destDir);
				std::filesystem::path lastParent;
				for (auto it = std::filesystem::recursive_directory_iterator(srcDir);
					it != std::filesystem::recursive_directory_iterator(); ++it)
				{
					const auto status = it->symlink_status();
					if (std::filesystem::is_symlink(status)) {
						result.Error = "symbolic links are not supported in build inputs: " + it->path().string();
						return result;
					}
					auto rel = it->path().lexically_relative(srcDir);
					if (!BuildOutputSafety::IsSafeRelativePath(rel)) {
						result.Error = "unsafe relative build-input path: " + it->path().string();
						return result;
					}
					if (std::filesystem::is_directory(status)) continue;
					if (std::filesystem::is_regular_file(status) && !includeFile(rel)) {
						std::error_code sizeError;
						const std::uintmax_t size = std::filesystem::file_size(it->path(), sizeError);
						if (!sizeError) result.SkippedBytes += size;
						result.Skipped++;
						continue;
					}
					auto dest = destDir / rel;
					if (std::filesystem::is_regular_file(status) && (replaceOlder ? Differs(it->path(), dest) : NeedsCopy(it->path(), dest))) {
						const auto parent = dest.parent_path();
						if (parent != lastParent) {
							std::filesystem::create_directories(parent);
							lastParent = parent;
						}
						copies.Add(it->path(), dest);
						result.Copied++;
					}
					else if (!std::filesystem::is_regular_file(status)) {
						result.Error = "unsupported build-input entry: " + it->path().string();
						return result;
					}
				}
				copies.Flush();
			}
			catch (const std::exception& e) {
				result.Error = e.what();
			}
			return result;
		}

		class BuildStagingDirectory {
		public:
			explicit BuildStagingDirectory(std::filesystem::path finalPath)
				: m_FinalPath(std::move(finalPath)) {}

			~BuildStagingDirectory() {
				if (m_StagingPath.empty()) return;
				std::error_code error;
				std::filesystem::remove_all(ToExtendedLengthPath(m_StagingPath), error);
			}

			bool Prepare(std::string& errorMessage) {
				std::error_code error;
				std::filesystem::create_directories(m_FinalPath.parent_path(), error);
				if (error) {
					errorMessage = error.message();
					return false;
				}

				m_StagingPath = MakeUniqueSibling("staging");
				std::filesystem::create_directories(m_StagingPath, error);
				if (error) {
					errorMessage = error.message();
					return false;
				}
				std::ofstream marker(m_StagingPath /
					std::string(BuildOutputSafety::OwnershipMarkerFilename), std::ios::trunc);
				marker << "Funke build output\n";
				if (!marker) {
					errorMessage = "failed to create the build ownership marker";
					return false;
				}
				return true;
			}

			bool Publish(std::string& errorMessage) {
				const BuildOutputSafety::OutputPathError ownershipError =
					BuildOutputSafety::ValidateExistingOutput(m_FinalPath);
				if (ownershipError != BuildOutputSafety::OutputPathError::None
					&& !(ownershipError == BuildOutputSafety::OutputPathError::UnownedExistingDirectory
						&& BuildOutputSafety::LooksLikeLegacyFunkeBuildOutput(m_FinalPath))) {
					errorMessage = BuildOutputSafety::GetErrorMessage(ownershipError);
					return false;
				}

				std::error_code error;
				std::filesystem::path backupPath;
				const bool hadExistingOutput = std::filesystem::exists(m_FinalPath, error);
				if (error) {
					errorMessage = error.message();
					return false;
				}

				if (hadExistingOutput) {
					backupPath = MakeUniqueSibling("backup");
					std::filesystem::rename(m_FinalPath, backupPath, error);
					if (error) {
						errorMessage = error.message();
						return false;
					}
				}

				std::filesystem::rename(m_StagingPath, m_FinalPath, error);
				if (error) {
					errorMessage = error.message();
					if (!backupPath.empty()) {
						std::error_code restoreError;
						std::filesystem::rename(backupPath, m_FinalPath, restoreError);
						if (restoreError) {
							errorMessage += "; previous output remains at " + backupPath.string();
						}
					}
					return false;
				}

				m_StagingPath.clear();
				if (!backupPath.empty()) {
					std::filesystem::remove_all(ToExtendedLengthPath(backupPath), error);
					if (error) {
						FNK_WARN_TAG("Build", "Could not remove previous build backup '{}': {}",
							backupPath.string(), error.message());
					}
				}
				return true;
			}

			const std::filesystem::path& GetPath() const { return m_StagingPath; }

		private:
			std::filesystem::path MakeUniqueSibling(std::string_view role) const {
				const auto token = std::chrono::steady_clock::now().time_since_epoch().count();
				const std::string prefix = "." + m_FinalPath.filename().string() + "." + std::string(role)
					+ "-" + std::to_string(token);
				std::filesystem::path candidate = m_FinalPath.parent_path() / prefix;
				for (int suffix = 1; std::filesystem::exists(candidate); ++suffix) {
					candidate = m_FinalPath.parent_path() / (prefix + "-" + std::to_string(suffix));
				}
				return candidate;
			}

			std::filesystem::path m_FinalPath;
			std::filesystem::path m_StagingPath;
		};

		std::string GetRuntimeExecutableFilename() {
#if defined(FNK_PLATFORM_WINDOWS)
			return "Funke-Runtime.exe";
#else
			return "Funke-Runtime";
#endif
		}

		// premake's bin/<cfg>-<system>-<arch> folder (premake/architecture.lua).
		std::string GetRuntimeOutputFolderName(std::string_view configuration) {
#if defined(_M_ARM64) || defined(__aarch64__)
			constexpr std::string_view k_Architecture = "arm64";
#else
			constexpr std::string_view k_Architecture = "x86_64";
#endif
#if defined(FNK_PLATFORM_WINDOWS)
			constexpr std::string_view k_System = "windows";
#elif defined(FNK_PLATFORM_MACOS)
			constexpr std::string_view k_System = "macosx";
#else
			constexpr std::string_view k_System = "linux";
#endif
			return std::string(configuration) + "-" + std::string(k_System) + "-" + std::string(k_Architecture);
		}

		// Prebuilt package binaries live under Bin/<platform>-<arch>, the folder PackageHost probes.
		std::string GetPackageBinaryFolderName() {
			return std::string(FNK_PLATFORM_NAME) + "-" + FNK_ARCH_NAME;
		}

		// A premake --without-<module> workspace that compiles the runtime without the engine modules the
		// project does not use (Funke-Engine/EngineModules.json).
		struct RuntimeVariant {
			std::string Id;
			std::vector<std::string> PremakeOptions;
		};

		// Same id as premake5.lua ResolveFunkeEngineVariant: v2-<world modules> when one is left out, else v2-all,
		// then -no<option> for each script language or runtime feature the project does not use (v2-2d-nobolt-notextshaping).
		std::optional<RuntimeVariant> ResolveRuntimeVariant(const FunkeProject& project) {
			RuntimeVariant variant;
			std::string included;
			std::string languageSuffix;
			bool excludedWorldModule = false;
			for (EngineModule module : k_AllEngineModules) {
				const std::string option(EngineModules::GetOption(module));
				const bool used = project.HasModule(EngineModules::GetId(module));
				if (!used) variant.PremakeOptions.push_back("--without-" + option);
				if (EngineModules::IsVariantSuffixModule(module)) {
					if (!used) languageSuffix += "-no" + option;
				}
				else if (used) included += (included.empty() ? "" : "-") + option;
				else excludedWorldModule = true;
			}
			if (variant.PremakeOptions.empty()) return std::nullopt;
			variant.Id = excludedWorldModule ? "v2-" + (included.empty() ? std::string("nomodules") : included) : "v2-all";
			variant.Id += languageSuffix;
			return variant;
		}

		// The variant id without its script language and feature suffixes; empty when that leaves the full runtime (v2-all).
		std::string WorldVariantId(std::string_view id) {
			std::string world(id);
			for (const std::string_view suffix : { "-nocsharp", "-nobolt", "-notextshaping" }) {
				if (const size_t at = world.find(suffix); at != std::string::npos) world.erase(at, suffix.size());
			}
			return world == "v2-all" ? std::string{} : world;
		}

		// The shipped runtime has no code for modules the project leaves out, so their components would load
		// as nothing; the build refuses instead of shipping a silently broken scene.
		std::vector<std::string> FindDisabledModuleComponents(const std::filesystem::path& assetsDirectory,
			const FunkeProject& project) {
			constexpr size_t k_MaxReported = 20;
			std::vector<std::string> findings;
			const ComponentRegistry& registry = SceneManager::GetComponentRegistryOrBuiltIn();
			std::error_code ec;
			for (std::filesystem::recursive_directory_iterator it(assetsDirectory, ec), end; !ec && it != end; it.increment(ec)) {
				if (!it->is_regular_file(ec)) continue;
				const std::string extension = it->path().extension().string();
				if (extension != ".scene" && extension != ".prefab") continue;

				Json::Value root;
				if (!SceneSerializerStorage::ReadRootFromFile(Path::ToUtf8(it->path()), root)) continue;
				const Json::Value* entities = root.FindMember("entities");
				if (!entities) entities = root.FindMember("Entities");
				if (!entities || !entities->IsArray()) continue;

				for (const Json::Value& entity : entities->GetArray()) {
					if (!entity.IsObject()) continue;
					for (const auto& [memberName, memberValue] : entity.GetObject()) {
						(void)memberValue;
						const ComponentInfo* info = registry.FindBySerializedName(memberName);
						const auto module = info ? info->engineModule : EngineModules::GetSerializedPhysicsModule(memberName);
						if (!module) continue;
						const std::string_view moduleId = EngineModules::GetId(*module);
						if (project.HasModule(moduleId)) continue;
						const Json::Value* name = entity.FindMember("name");
						findings.push_back(Path::ToGenericUtf8(std::filesystem::relative(it->path(), assetsDirectory, ec))
							+ ": entity '" + (name ? name->AsStringOr() : std::string{}) + "' uses " + memberName
							+ " (" + std::string(moduleId) + ")");
						if (findings.size() >= k_MaxReported) return findings;
					}
				}
			}
			return findings;
		}

		std::filesystem::path GetRuntimeVariantWorkspace(const std::filesystem::path& engineRoot, const RuntimeVariant& variant) {
			return engineRoot / "premake" / "generated" / ("variant-" + variant.Id);
		}

		// What premake reads: its options, every *.lua, and the directories its globs walk (a directory's write time
		// changes when a file inside is added, removed or renamed). Equal stamps mean regenerating would change nothing.
		std::string ComputeVariantWorkspaceStamp(const std::filesystem::path& engineRoot, const RuntimeVariant& variant) {
			std::string stamp = variant.Id;
			for (const std::string& option : variant.PremakeOptions) stamp += '|' + option;
			std::error_code ec;
			auto addTime = [&](const std::filesystem::path& path) {
				const auto time = std::filesystem::last_write_time(path, ec);
				stamp += '\n' + Path::ToUtf8(path) + '=' + std::to_string(ec ? 0ll : static_cast<long long>(time.time_since_epoch().count()));
				ec.clear();
			};
			static constexpr std::string_view k_Skipped[] = { "bin", "bin-int", "obj", "generated", ".git", ".vs" };
			auto walk = [&](const std::filesystem::path& root, bool directoriesToo) {
				if (!std::filesystem::is_directory(root, ec)) { ec.clear(); return; }
				if (directoriesToo) addTime(root);
				std::filesystem::recursive_directory_iterator it(root, std::filesystem::directory_options::skip_permission_denied, ec), end;
				for (; !ec && it != end; it.increment(ec)) {
					const std::string name = Path::ToUtf8(it->path().filename());
					if (it->is_directory(ec)) {
						if (std::find(std::begin(k_Skipped), std::end(k_Skipped), name) != std::end(k_Skipped)) { it.disable_recursion_pending(); continue; }
						if (directoriesToo) addTime(it->path());
					}
					else if (it->path().extension() == ".lua") addTime(it->path());
				}
				ec.clear();
			};
			for (std::filesystem::directory_iterator it(engineRoot, ec), end; !ec && it != end; it.increment(ec)) {
				if (it->path().extension() == ".lua") addTime(it->path());
				// Each premake project lives in a top-level folder with its own premake5.lua.
				else if (it->is_directory(ec) && std::filesystem::exists(it->path() / "premake5.lua", ec)) walk(it->path(), true);
				ec.clear();
			}
			walk(engineRoot / "premake", false);
			return stamp;
		}

		// Skipped when nothing premake reads changed since the last generation (it cost ~2.5 s of every build).
		bool GenerateRuntimeVariantWorkspace(const std::filesystem::path& engineRoot, const RuntimeVariant& variant) {
			const std::filesystem::path workspace = GetRuntimeVariantWorkspace(engineRoot, variant);
			const std::filesystem::path stampFile = workspace / "funke-variant.stamp";
			const std::string stamp = ComputeVariantWorkspaceStamp(engineRoot, variant);
			{
				std::error_code ec;
				std::ifstream in(stampFile, std::ios::binary);
				const std::string previous = ReadStreamText(in);
				if (!previous.empty() && previous == stamp
					&& std::filesystem::exists(workspace / "Funke-Runtime" / "Funke-Runtime.vcxproj", ec)) return true;
			}
			const std::string premakePath = ProjectTooling::GetPremakePath();
			if (premakePath.empty()) {
				FNK_WARN_TAG("Build", "premake5 was not found; cannot generate the '{}' runtime variant.", variant.Id);
				return false;
			}
			std::vector<std::string> command{ premakePath };
			command.insert(command.end(), variant.PremakeOptions.begin(), variant.PremakeOptions.end());
#if defined(FNK_PLATFORM_WINDOWS)
			command.push_back("vs2022");
#else
			command.push_back("gmake");
#endif
			const Process::Result generation = Process::Run(command, engineRoot.string(), std::chrono::minutes(2));
			if (!generation.Succeeded()) {
				FNK_WARN_TAG("Build", "Generating the '{}' runtime variant failed (exit code {}): {}",
					variant.Id, generation.ExitCode, generation.Output);
				return false;
			}
			std::ofstream(stampFile, std::ios::binary | std::ios::trunc) << stamp;
			return true;
		}

#if !defined(FNK_PLATFORM_WINDOWS)
		// The engine's own gmake workspace (premake5 gmake), or a runtime variant's; config names are lower case there.
		Process::Result RunEngineMake(const std::filesystem::path& makeDirectory, std::string_view configuration,
			const std::vector<std::string>& targets) {
			std::string config(configuration);
			std::transform(config.begin(), config.end(), config.begin(),
				[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			std::vector<std::string> command{ ProjectTooling::GetMakeProgram(), "-C", Path::ToUtf8(makeDirectory), "config=" + config,
				"-j" + std::to_string(std::max(1u, std::thread::hardware_concurrency() / 2)) };
			command.insert(command.end(), targets.begin(), targets.end());
			return Process::Run(command, makeDirectory, std::chrono::minutes(30));
		}

		bool HasEngineMakefile(const std::filesystem::path& makeDirectory) {
			std::error_code ec;
			return !makeDirectory.empty() && std::filesystem::is_regular_file(makeDirectory / "Makefile", ec);
		}
#endif

#if defined(FNK_PLATFORM_MACOS)
		std::string XmlEscape(std::string_view text) {
			std::string out;
			for (char c : text) {
				switch (c) {
					case '&': out += "&amp;"; break;
					case '<': out += "&lt;"; break;
					case '>': out += "&gt;"; break;
					case '"': out += "&quot;"; break;
					default: out += c; break;
				}
			}
			return out;
		}

		// AppIcon.icns from the staged icon through iconutil; false leaves the bundle with the default icon.
		bool WriteIcns(const ImageData& icon, const std::filesystem::path& workDirectory, const std::filesystem::path& icnsPath) {
			const std::filesystem::path iconset = workDirectory / "AppIcon.iconset";
			std::error_code ec;
			std::filesystem::remove_all(iconset, ec);
			std::filesystem::create_directories(iconset, ec);
			for (const int size : { 16, 32, 128, 256, 512 }) {
				for (const int scale : { 1, 2 }) {
					std::unique_ptr<ImageData> image = ImageProcessing::FitSquare(icon, size * scale);
					const std::string name = "icon_" + std::to_string(size) + "x" + std::to_string(size)
						+ (scale == 2 ? "@2x" : "") + ".png";
					if (!image || !WritePng(iconset / name, *image)) return false;
				}
			}
			const Process::Result result = Process::Run({ "iconutil", "-c", "icns", Path::ToUtf8(iconset),
				"-o", Path::ToUtf8(icnsPath) }, {}, std::chrono::seconds(60));
			std::filesystem::remove_all(iconset, ec);
			return result.Succeeded();
		}

		// Moves the flat desktop output into <Name>.app: executable and dylibs in Contents/MacOS (the
		// runtime's @executable_path rpath), everything else in Contents/Resources, which
		// SDL_GetBasePath reports as the content root inside a bundle.
		bool CreateMacAppBundle(const std::filesystem::path& outDir, const std::string& executableName,
			const FunkeProject& project, const ImageData* icon, std::filesystem::path& outBundleExecutable,
			std::string& outError) {
			const std::filesystem::path bundle = outDir / (executableName + ".app");
			const std::filesystem::path macosDir = bundle / "Contents" / "MacOS";
			const std::filesystem::path resourcesDir = bundle / "Contents" / "Resources";
			std::error_code ec;
			std::filesystem::create_directories(macosDir, ec);
			if (!ec) std::filesystem::create_directories(resourcesDir, ec);
			if (ec) {
				outError = "cannot create " + Path::ToUtf8(bundle) + ": " + ec.message();
				return false;
			}

			std::vector<std::filesystem::path> entries;
			for (const auto& entry : std::filesystem::directory_iterator(outDir, ec)) {
				if (entry.path() != bundle) entries.push_back(entry.path());
			}
			if (ec) {
				outError = "cannot list " + Path::ToUtf8(outDir) + ": " + ec.message();
				return false;
			}
			for (const std::filesystem::path& entry : entries) {
				const std::string name = Path::ToUtf8(entry.filename());
				const bool isBinary = name == executableName || entry.extension() == ".dylib" || name == "llvm";
				std::filesystem::rename(entry, (isBinary ? macosDir : resourcesDir) / entry.filename(), ec);
				if (ec) {
					outError = "cannot move " + name + " into the app bundle: " + ec.message();
					return false;
				}
			}

			const bool hasIcon = icon && WriteIcns(*icon, outDir, resourcesDir / "AppIcon.icns");
			if (icon && !hasIcon) FNK_WARN_TAG("Build", "Could not create AppIcon.icns (iconutil); the app keeps the default icon.");

			const std::string version = project.BuildVersion.empty() ? std::string("1.0.0") : project.BuildVersion;
			std::string plist =
				"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
				"<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" \"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n"
				"<plist version=\"1.0\">\n<dict>\n"
				"\t<key>CFBundleDevelopmentRegion</key><string>en</string>\n"
				"\t<key>CFBundleExecutable</key><string>" + XmlEscape(executableName) + "</string>\n"
				"\t<key>CFBundleIdentifier</key><string>" + XmlEscape(project.GetApplicationIdentifier()) + "</string>\n"
				"\t<key>CFBundleInfoDictionaryVersion</key><string>6.0</string>\n"
				"\t<key>CFBundleName</key><string>" + XmlEscape(project.DisplayName()) + "</string>\n"
				"\t<key>CFBundleDisplayName</key><string>" + XmlEscape(project.DisplayName()) + "</string>\n"
				"\t<key>CFBundlePackageType</key><string>APPL</string>\n"
				"\t<key>CFBundleShortVersionString</key><string>" + XmlEscape(version) + "</string>\n"
				"\t<key>CFBundleVersion</key><string>" + XmlEscape(version) + "</string>\n"
				"\t<key>LSApplicationCategoryType</key><string>public.app-category.games</string>\n"
				"\t<key>LSMinimumSystemVersion</key><string>11.0</string>\n"
				"\t<key>NSHighResolutionCapable</key><true/>\n"
				"\t<key>NSPrincipalClass</key><string>NSApplication</string>\n";
			if (hasIcon) plist += "\t<key>CFBundleIconFile</key><string>AppIcon</string>\n";
			plist += "</dict>\n</plist>\n";
			if (!File::WriteAllText(Path::ToUtf8(bundle / "Contents" / "Info.plist"), plist)) {
				outError = "cannot write Info.plist";
				return false;
			}

			// An ad-hoc signature seals the bundle after the moves; package sidecars follow the signed engine.
			const CodesignRunner codesign = [](const std::vector<std::string>& arguments, std::string& outOutput) {
				std::vector<std::string> command{ "codesign" };
				command.insert(command.end(), arguments.begin(), arguments.end());
				const Process::Result result = Process::Run(command, {}, std::chrono::minutes(2));
				outOutput = result.Output;
				return result.Succeeded();
			};
			if (!SignMacBundleAndStampPackages(bundle, codesign, outError)) return false;

			outBundleExecutable = macosDir / executableName;
			return true;
		}
#endif

#ifdef FNK_PLATFORM_WINDOWS
		// Multi-size ICO so Explorer, taskbar and title bar each get a crisp image instead of scaling one.
		// Entries below 256 are 32-bit DIBs ([BITMAPINFOHEADER, biHeight=2*H][BGRA bottom-up][zero AND mask]); 256 is PNG-compressed.
		std::string BuildIcoBytesFromImage(const ImageData& source, std::vector<std::uint8_t>& outIcoBytes)
		{
#pragma pack(push, 1)
			struct IconDirHdr {
				std::uint16_t Reserved;
				std::uint16_t Type;
				std::uint16_t Count;
			};
			struct IcoEntryHdr {
				std::uint8_t Width;
				std::uint8_t Height;
				std::uint8_t ColorCount;
				std::uint8_t Reserved;
				std::uint16_t Planes;
				std::uint16_t BitCount;
				std::uint32_t BytesInRes;
				std::uint32_t ImageOffset;
			};
			struct BitmapInfoHdr {
				std::uint32_t biSize;
				std::int32_t  biWidth;
				std::int32_t  biHeight;
				std::uint16_t biPlanes;
				std::uint16_t biBitCount;
				std::uint32_t biCompression;
				std::uint32_t biSizeImage;
				std::int32_t  biXPelsPerMeter;
				std::int32_t  biYPelsPerMeter;
				std::uint32_t biClrUsed;
				std::uint32_t biClrImportant;
			};
#pragma pack(pop)
			constexpr int k_Sizes[] = { 16, 20, 24, 32, 40, 48, 64, 96, 128, 256 };

			std::vector<std::vector<std::uint8_t>> payloads;
			for (int size : k_Sizes) {
				std::unique_ptr<ImageData> image = ImageProcessing::FitSquare(source, size);
				if (!image) return "failed to resample icon to " + std::to_string(size) + "px";

				std::vector<std::uint8_t> payload;
				if (size == 256) {
					const auto append = [](void* context, void* data, int length) {
						auto* out = static_cast<std::vector<std::uint8_t>*>(context);
						out->insert(out->end(), static_cast<std::uint8_t*>(data), static_cast<std::uint8_t*>(data) + length);
					};
					if (!stbi_write_png_to_func(append, &payload, size, size, 4, image->Pixels, size * 4)) {
						return "failed to encode 256px icon";
					}
				}
				else {
					const std::uint32_t pixelBytes = static_cast<std::uint32_t>(size) * size * 4u;
					// AND mask: 1 bit per pixel, rows padded to 4 bytes; all zero = "use the alpha channel".
					const std::uint32_t maskBytes = ((static_cast<std::uint32_t>(size) + 31u) / 32u) * 4u * size;
					payload.assign(sizeof(BitmapInfoHdr) + pixelBytes + maskBytes, 0);
					BitmapInfoHdr bih{};
					bih.biSize = sizeof(BitmapInfoHdr);
					bih.biWidth = size;
					bih.biHeight = size * 2;
					bih.biPlanes = 1;
					bih.biBitCount = 32;
					bih.biSizeImage = pixelBytes + maskBytes;
					std::memcpy(payload.data(), &bih, sizeof(bih));
					std::uint8_t* dst = payload.data() + sizeof(BitmapInfoHdr);
					for (int y = 0; y < size; ++y) {
						const std::uint8_t* srcRow = image->Pixels + static_cast<size_t>(size - 1 - y) * size * 4;
						std::uint8_t* dstRow = dst + static_cast<size_t>(y) * size * 4;
						for (int x = 0; x < size; ++x) {
							dstRow[x * 4 + 0] = srcRow[x * 4 + 2];
							dstRow[x * 4 + 1] = srcRow[x * 4 + 1];
							dstRow[x * 4 + 2] = srcRow[x * 4 + 0];
							dstRow[x * 4 + 3] = srcRow[x * 4 + 3];
						}
					}
				}
				payloads.push_back(std::move(payload));
			}

			const std::size_t headerBytes = sizeof(IconDirHdr) + payloads.size() * sizeof(IcoEntryHdr);
			outIcoBytes.assign(headerBytes, 0);
			IconDirHdr dir{ 0, 1, static_cast<std::uint16_t>(payloads.size()) };
			std::memcpy(outIcoBytes.data(), &dir, sizeof(dir));
			for (std::size_t i = 0; i < payloads.size(); ++i) {
				IcoEntryHdr entry{};
				entry.Width = static_cast<std::uint8_t>(k_Sizes[i] == 256 ? 0 : k_Sizes[i]);
				entry.Height = entry.Width;
				entry.Planes = 1;
				entry.BitCount = 32;
				entry.BytesInRes = static_cast<std::uint32_t>(payloads[i].size());
				entry.ImageOffset = static_cast<std::uint32_t>(outIcoBytes.size());
				std::memcpy(outIcoBytes.data() + sizeof(IconDirHdr) + i * sizeof(IcoEntryHdr), &entry, sizeof(entry));
				outIcoBytes.insert(outIcoBytes.end(), payloads[i].begin(), payloads[i].end());
			}
			return std::string{};
		}

		// Read an existing .ico file straight into a byte vector. Used when
		// the user supplied a real .ico (no decode/re-encode needed).
		std::string ReadIcoFileBytes(const std::filesystem::path& icoPath,
			std::vector<std::uint8_t>& outIcoBytes)
		{
			std::ifstream in(icoPath, std::ios::binary);
			if (!in) return "open .ico failed";
			outIcoBytes.assign((std::istreambuf_iterator<char>(in)),
				std::istreambuf_iterator<char>());
			return std::string{};
		}

		struct ExistingResName {
			bool IsNumeric = false;
			WORD NumericId = 0;
			std::string StringName;
		};

		std::vector<ExistingResName> EnumerateExistingResources(
			const std::string& exePath, WORD resType, std::string& outError)
		{
			std::vector<ExistingResName> out;
			HMODULE hMod = ::LoadLibraryExA(exePath.c_str(), nullptr,
				LOAD_LIBRARY_AS_DATAFILE);
			if (!hMod) {
				const DWORD err = ::GetLastError();
				outError = "LoadLibraryEx failed (error " +
					std::to_string(err) + ")";
				return out;
			}
			struct Ctx { std::vector<ExistingResName>* List; };
			Ctx ctx{ &out };
			auto cb = [](HMODULE, LPCSTR, LPSTR lpName, LONG_PTR lParam) -> BOOL {
				auto* c = reinterpret_cast<Ctx*>(lParam);
				ExistingResName r{};
				if ((reinterpret_cast<ULONG_PTR>(lpName) >> 16) == 0) {
					r.IsNumeric = true;
					r.NumericId = static_cast<WORD>(reinterpret_cast<ULONG_PTR>(lpName) & 0xFFFF);
				}
				else {
					r.IsNumeric = false;
					r.StringName = lpName;
				}
				c->List->push_back(std::move(r));
				return TRUE;
			};
			if (!::EnumResourceNamesA(hMod, MAKEINTRESOURCEA(resType),
				cb, reinterpret_cast<LONG_PTR>(&ctx)))
			{
				const DWORD err = ::GetLastError();
				// ERROR_RESOURCE_TYPE_NOT_FOUND (1813) just means the .exe
				// has no resources of this type — return an empty list.
				if (err != ERROR_RESOURCE_TYPE_NOT_FOUND
					&& err != ERROR_RESOURCE_DATA_NOT_FOUND)
				{
					outError = "EnumResourceNames failed (error " +
						std::to_string(err) + ")";
				}
			}
			::FreeLibrary(hMod);
			return out;
		}

		// Retries up to 6 times on error 1359/32/33 and BeginUpdateResource failures — AV/Explorer hold the
		// freshly copied exe open transiently; polling fixes the race without permanently failing the Build.
		std::string EmbedIconIntoExecutableOnce(const std::string& exePath,
			const std::vector<std::uint8_t>& icoBytes);

		std::string EmbedIconIntoExecutable(const std::string& exePath,
			const std::vector<std::uint8_t>& icoBytes)
		{
			constexpr int k_MaxAttempts = 6;
			constexpr int k_BaseDelayMs = 150;
			std::string lastErr;
			for (int attempt = 0; attempt < k_MaxAttempts; ++attempt) {
				lastErr = EmbedIconIntoExecutableOnce(exePath, icoBytes);
				if (lastErr.empty()) return {};
				// Only retry on the well-known transient failure modes;
				// other errors (malformed .ico, ico-out-of-bounds, etc.)
				// won't fix themselves with a delay.
				const bool transient = lastErr.find("error 1359") != std::string::npos
					|| lastErr.find("error 32") != std::string::npos       // ERROR_SHARING_VIOLATION
					|| lastErr.find("error 33") != std::string::npos       // ERROR_LOCK_VIOLATION
					|| lastErr.find("BeginUpdateResource") != std::string::npos;
				if (!transient) return lastErr;
				::Sleep(static_cast<DWORD>(k_BaseDelayMs * (attempt + 1)));
			}
			return lastErr.empty() ? std::string("icon embed retry exhausted") : lastErr;
		}

		std::string EmbedIconIntoExecutableOnce(const std::string& exePath,
			const std::vector<std::uint8_t>& icoBytes)
		{
#pragma pack(push, 1)
			struct IconDir {
				std::uint16_t Reserved;
				std::uint16_t Type;
				std::uint16_t Count;
			};
			struct IcoEntry {
				std::uint8_t Width;
				std::uint8_t Height;
				std::uint8_t ColorCount;
				std::uint8_t Reserved;
				std::uint16_t Planes;
				std::uint16_t BitCount;
				std::uint32_t BytesInRes;
				std::uint32_t ImageOffset;
			};
			// RT_GROUP_ICON wire format: trailing field is a 16-bit resource ID (not a 32-bit offset), so 14 bytes/entry; pack to avoid loader-rejected padding.
			struct GroupEntry {
				std::uint8_t Width;
				std::uint8_t Height;
				std::uint8_t ColorCount;
				std::uint8_t Reserved;
				std::uint16_t Planes;
				std::uint16_t BitCount;
				std::uint32_t BytesInRes;
				std::uint16_t Id;
			};
#pragma pack(pop)

			if (icoBytes.size() < sizeof(IconDir)) return "ico too small";

			IconDir dir{};
			std::memcpy(&dir, icoBytes.data(), sizeof(dir));
			if (dir.Type != 1 || dir.Count == 0) return "not a .ico";

			const std::size_t entriesEnd = sizeof(IconDir)
				+ static_cast<std::size_t>(dir.Count) * sizeof(IcoEntry);
			if (icoBytes.size() < entriesEnd) return "ico header truncated";

			std::vector<IcoEntry> entries(dir.Count);
			std::memcpy(entries.data(), icoBytes.data() + sizeof(IconDir),
				entries.size() * sizeof(IcoEntry));

			// Snapshot pre-existing icon ids BEFORE opening the update handle
			// (LoadLibraryEx + UpdateResource on the same file have to be
			// sequential). We only need these to choose fresh RT_ICON ids.
			std::string enumErr;
			std::vector<ExistingResName> existingIcons =
				EnumerateExistingResources(exePath, 3 /*RT_ICON*/, enumErr);
			if (!enumErr.empty()) return enumErr;

			HANDLE hUpdate = ::BeginUpdateResourceA(exePath.c_str(), FALSE);
			if (!hUpdate) {
				return "BeginUpdateResource failed (error " +
					std::to_string(::GetLastError()) + ")";
			}

			// Avoid the delete-then-add pattern: updating without deleting is more reliable on freshly copied exes.
			std::unordered_set<WORD> usedIconIds;
			for (const ExistingResName& r : existingIcons) {
				if (r.IsNumeric) usedIconIds.insert(r.NumericId);
			}
			std::uint32_t nextIconId = 256;
			std::vector<GroupEntry> groupEntries(dir.Count);
			for (std::size_t i = 0; i < entries.size(); ++i) {
				const IcoEntry& e = entries[i];
				if (static_cast<std::uint64_t>(e.ImageOffset) + e.BytesInRes > icoBytes.size()) {
					::EndUpdateResourceA(hUpdate, TRUE);
					return "ico entry out of bounds";
				}
				while (nextIconId <= 0xFFFFu
					&& usedIconIds.find(static_cast<WORD>(nextIconId)) != usedIconIds.end())
				{
					++nextIconId;
				}
				if (nextIconId > 0xFFFFu) {
					::EndUpdateResourceA(hUpdate, TRUE);
					return "too many icon resources";
				}
				const WORD iconId = static_cast<WORD>(nextIconId++);
				usedIconIds.insert(iconId);
				// Use MAKEINTRESOURCEA (not RT_ICON macro): RT_ICON expands to WIDE under UNICODE, mismatching UpdateResourceA's LPCSTR.
				if (!::UpdateResourceA(hUpdate,
					MAKEINTRESOURCEA(3),
					MAKEINTRESOURCEA(iconId),
					MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
					const_cast<std::uint8_t*>(icoBytes.data()) + e.ImageOffset,
					e.BytesInRes))
				{
					const DWORD err = ::GetLastError();
					::EndUpdateResourceA(hUpdate, TRUE);
					return "UpdateResource(RT_ICON) failed (error " +
						std::to_string(err) + ")";
				}
				groupEntries[i] = GroupEntry{
					e.Width, e.Height, e.ColorCount, e.Reserved,
					e.Planes, e.BitCount, e.BytesInRes, iconId,
				};
			}

			std::vector<std::uint8_t> groupBlob(sizeof(IconDir)
				+ groupEntries.size() * sizeof(GroupEntry));
			std::memcpy(groupBlob.data(), &dir, sizeof(IconDir));
			std::memcpy(groupBlob.data() + sizeof(IconDir),
				groupEntries.data(),
				groupEntries.size() * sizeof(GroupEntry));

			// Group ID 1 matches Funke-Runtime/icon.rc. Overwriting that group
			// makes the runtime point at the fresh icon resources above.
			if (!::UpdateResourceA(hUpdate,
				MAKEINTRESOURCEA(14),
				MAKEINTRESOURCEA(1),
				MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL),
				groupBlob.data(),
				static_cast<DWORD>(groupBlob.size())))
			{
				const DWORD err = ::GetLastError();
				::EndUpdateResourceA(hUpdate, TRUE);
				return "UpdateResource(RT_GROUP_ICON) failed (error " +
					std::to_string(err) + ")";
			}

			if (!::EndUpdateResourceA(hUpdate, FALSE)) {
				return "EndUpdateResource failed (error " +
					std::to_string(::GetLastError()) + ")";
			}
			return std::string{};
		}
#endif

		std::string GetEngineRuntimeFilename() {
#if defined(FNK_PLATFORM_WINDOWS)
			return "Funke-Engine.dll";
#elif defined(__APPLE__)
			return "libFunke-Engine.dylib";
#else
			return "libFunke-Engine.so";
#endif
		}

#if defined(FNK_PLATFORM_WINDOWS) || defined(FNK_PLATFORM_MACOS)
		std::string GetNetHostRuntimeFilename() {
#if defined(FNK_PLATFORM_MACOS)
			return "libnethost.dylib";
#else
			return "nethost.dll";
#endif
		}
#endif

		// Filename of a premake `kind "SharedLib"` target on the current platform.
		// Windows: <Name>.dll, Linux: lib<Name>.so, macOS: lib<Name>.dylib.
		// Matches the SONAME / install name the runtime links against (see premake/dependencies/sdl3.lua).
		std::string SDL3SharedLibraryFilename() {
#if defined(FNK_PLATFORM_WINDOWS)
			return "SDL3.dll";
#elif defined(FNK_PLATFORM_MACOS)
			return "libSDL3.0.dylib";
#else
			return "libSDL3.so.0";
#endif
		}

		std::string SharedLibraryFilename(std::string_view projectName) {
#if defined(FNK_PLATFORM_WINDOWS)
			return std::string(projectName) + ".dll";
#elif defined(__APPLE__)
			return "lib" + std::string(projectName) + ".dylib";
#else
			return "lib" + std::string(projectName) + ".so";
#endif
		}

		std::string BuildManagedDefinesForSnapshot(
			const FunkeProject& project,
			std::string_view primarySymbol,
			std::string_view configuration,
			BuildPlatform targetPlatform)
		{
			std::string defines(primarySymbol);
			const auto append = [&](std::string_view value) {
				if (value.empty()) return;
				if (!defines.empty()) defines += "%3B";
				defines.append(value);
			};
			if (configuration == "Debug") append("FNK_DEBUG");
			else if (configuration == "Release") append("FNK_RELEASE");
			else if (configuration == "Dist") append("FNK_DIST");
			append(project.GetActiveBuildProfileDefine());
			append(FunkeProject::GetManagedPlatformDefine(targetPlatform));
			std::string customDefinesError;
			if (FunkeProject::ValidateCustomDefines(project.CustomDefines, &customDefinesError)) {
				for (const std::string& customDefine : project.CustomDefines) append(customDefine);
			}
			else {
				FNK_ERROR_TAG("Build", "Refusing to emit invalid custom defines: {}", customDefinesError);
			}
			return defines;
		}
	}

	InstalledRuntime SelectInstalledRuntime(const EngineSdk::Installation& installation,
		FunkeProject::BuildProfile profile, std::string_view preferredVariant, bool requireExactModules) {
		InstalledRuntime result;
		if (!installation.IsValid() || !installation.ManifestPresent) {
			result.Error = installation.Error.empty() ? "A valid installed Funke SDK is required." : installation.Error;
			return result;
		}
		const std::string profileName = FunkeProject::BuildProfileToString(profile);
		const auto findVariant = [&](std::string_view id) {
			const auto variant = installation.RuntimeVariants.find(std::string(id));
			if (variant == installation.RuntimeVariants.end()) return false;
			const auto runtime = variant->second.find(profileName);
			if (runtime == variant->second.end()) return false;
			result.Directory = runtime->second;
			result.Variant = id;
			return true;
		};
		// Without a language-free runtime, one with the language only skips loading it, as exports did before
		// script languages had variants; that still counts as exact.
		const std::string worldVariant = WorldVariantId(preferredVariant);
		if (!preferredVariant.empty() && !findVariant(preferredVariant)) {
			preferredVariant = worldVariant;
			if (!preferredVariant.empty()) findVariant(preferredVariant);
		}
		if (result.Directory.empty()) {
			if (requireExactModules && !preferredVariant.empty()) {
				result.Error = "Exact module export unavailable: this SDK does not include " + std::string(preferredVariant)
					+ " for " + profileName + ". A full runtime would retain disabled modules.";
				return result;
			}
			const auto runtime = installation.Runtimes.find(profileName);
			if (runtime == installation.Runtimes.end()) {
				result.Error = "This Funke installation does not include a " + profileName + " runtime. Install that runtime or choose an included configuration.";
				return result;
			}
			result.Directory = runtime->second;
		}
		std::vector<std::string> requiredFiles{ GetRuntimeExecutableFilename(), GetEngineRuntimeFilename(),
			SDL3SharedLibraryFilename() };
		// Without the C# component no runtime profile has ScriptCore; CheckPrerequisites stops C# projects first.
		if (installation.ManagedProjects && result.Variant.find("-nocsharp") == std::string::npos) {
			requiredFiles.insert(requiredFiles.end(), { "Funke-ScriptCore.dll", "Funke-ScriptCore.runtimeconfig.json",
				"Funke-ScriptCore.deps.json" });
#if defined(FNK_PLATFORM_WINDOWS)
			requiredFiles.push_back("nethost.dll");
#endif
		}
#if !defined(FNK_PLATFORM_WINDOWS)
		requiredFiles.push_back(SharedLibraryFilename("webgpu_dawn"));
#endif
#if defined(FNK_PLATFORM_MACOS)
		requiredFiles.push_back(GetNetHostRuntimeFilename());
#endif
		for (const auto& file : requiredFiles) {
			std::error_code error;
			if (!std::filesystem::is_regular_file(result.Directory / file, error)) {
				result.Error = "Installed " + profileName + " runtime is incomplete: " + Path::ToUtf8(result.Directory / file);
				result.Directory.clear();
				return result;
			}
		}
		for (const auto* directory : { "FunkeAssets", "Licenses" }) {
			std::error_code error;
			if (!std::filesystem::is_directory(result.Directory / directory, error)) {
				result.Error = "Installed " + profileName + " runtime is incomplete: " + Path::ToUtf8(result.Directory / directory);
				result.Directory.clear();
				return result;
			}
		}
		return result;
	}

	std::vector<FunkeBuildProfile> LoadProfiles(const FunkeProject& project) {
		std::vector<FunkeBuildProfile> profiles;
		const std::string extension(FunkeBuildProfile::FileExtension);
		std::error_code ec;
		for (const auto& entry : std::filesystem::directory_iterator(Path::FromUtf8(project.GetBuildProfilesDirectory()),
				 std::filesystem::directory_options::skip_permission_denied, ec)) {
			if (!entry.is_regular_file(ec) || ec || entry.path().extension().string() != extension) {
				ec.clear();
				continue;
			}
			FunkeBuildProfile profile = FunkeBuildProfile::Load(Path::ToUtf8(entry.path()));
			// The file name, not the "name" field, is what ActiveBuildProfileName refers to.
			profile.Name = Path::ToUtf8(entry.path().stem());
			profiles.push_back(std::move(profile));
		}
		std::sort(profiles.begin(), profiles.end(),
			[](const FunkeBuildProfile& a, const FunkeBuildProfile& b) { return a.Name < b.Name; });
		return profiles;
	}

	std::string ResolveProfileName(const FunkeProject& project, std::string_view requested,
		std::optional<BuildPlatform> platform, std::string& outError)
	{
		const std::vector<FunkeBuildProfile> profiles = LoadProfiles(project);
		const auto findByName = [&](std::string_view name) -> const FunkeBuildProfile* {
			for (const FunkeBuildProfile& profile : profiles) {
				if (profile.Name == name) return &profile;
			}
			return nullptr;
		};

		if (!requested.empty()) {
			const FunkeBuildProfile* profile = findByName(requested);
			if (!profile) {
				outError = "Build profile '" + std::string(requested) + "' not found in " + project.GetBuildProfilesDirectory() + ".";
				return {};
			}
			if (platform && profile->Platform != *platform) {
				outError = "Build profile '" + profile->Name + "' targets "
					+ FunkeBuildProfile::PlatformToString(profile->Platform) + ", not "
					+ FunkeBuildProfile::PlatformToString(*platform) + ".";
				return {};
			}
			return profile->Name;
		}

		if (const FunkeBuildProfile* active = findByName(project.ActiveBuildProfileName);
			active && (!platform || active->Platform == *platform)) {
			return active->Name;
		}

		for (const FunkeBuildProfile& profile : profiles) {
			const bool matches = platform ? profile.Platform == *platform : BuildPlatformSupport::IsHostDesktop(profile.Platform);
			if (matches) return profile.Name;
		}
		outError = std::string("No ") + (platform ? FunkeBuildProfile::PlatformToString(*platform) : "host desktop")
			+ " build profile in " + project.GetBuildProfilesDirectory() + ".";
		return {};
	}

	bool Prepare(FunkeProject& project, Request& outRequest, std::string& outError) {
		const std::filesystem::path activeProfilePath =
			Path::FromUtf8(project.GetBuildProfilesDirectory()) /
			Path::FromUtf8(project.ActiveBuildProfileName + std::string(FunkeBuildProfile::FileExtension));
		std::error_code existsError;
		if (project.ActiveBuildProfileName.empty() || !std::filesystem::is_regular_file(activeProfilePath, existsError)) {
			outError = "The active build profile is missing.";
			return false;
		}
		const FunkeBuildProfile activeProfile = FunkeBuildProfile::Load(Path::ToUtf8(activeProfilePath));
		if (!BuildPlatformSupport::IsAvailable(activeProfile.Platform)) {
			outError = "Target platform is unavailable: " + BuildPlatformSupport::UnavailableReason(activeProfile.Platform);
			return false;
		}
		const std::vector<std::string> buildScenes = project.GetEnabledBuildScenes();
		if (buildScenes.empty()) {
			outError = "No scenes are selected for the build.";
			return false;
		}
		std::unordered_set<std::string> uniqueSceneNames;
		for (const std::string& sceneName : buildScenes) {
			if (!BuildOutputSafety::IsSafePathSegment(sceneName)) {
				outError = "Build scene '" + sceneName + "' is not a safe scene name.";
				return false;
			}
			std::string uniquenessKey = sceneName;
#if defined(FNK_PLATFORM_WINDOWS) || defined(FNK_PLATFORM_MACOS)
			std::transform(uniquenessKey.begin(), uniquenessKey.end(), uniquenessKey.begin(),
				[](unsigned char character) { return static_cast<char>(std::tolower(character)); });
#endif
			if (!uniqueSceneNames.insert(std::move(uniquenessKey)).second) {
				outError = "Build scene '" + sceneName + "' is listed more than once.";
				return false;
			}
			const std::filesystem::path scenePath = Path::FromUtf8(project.GetSceneFilePath(sceneName));
			std::error_code sceneError;
			std::ifstream sceneInput(scenePath, std::ios::binary);
			if (!std::filesystem::is_regular_file(scenePath, sceneError) || sceneError || !sceneInput.good()) {
				outError = "Build scene '" + sceneName + "' is missing or unreadable at " + Path::ToUtf8(scenePath) + ".";
				return false;
			}
		}
		project.StartupScene = buildScenes.front();

		outRequest.Project = project;
		// The profile's backend belongs to the exported game, not the live editor project.
		outRequest.Project.ActiveRenderBackend = activeProfile.RenderBackend;
		activeProfile.ApplyTo(outRequest.Project);
		std::string customDefinesError;
		if (!FunkeProject::ValidateCustomDefines(outRequest.Project.CustomDefines, &customDefinesError)) {
			outError = "The project or active build profile has invalid custom defines: " + customDefinesError;
			return false;
		}
		if (outRequest.ConfigurationOverride) outRequest.Project.ActiveBuildProfile = *outRequest.ConfigurationOverride;
		outRequest.Platform = activeProfile.Platform;
		outRequest.PlatformPackage = BuildPlatformSupport::GetPackage(activeProfile.Platform);
		outRequest.PlatformOptions = activeProfile.PlatformOptions;
		outRequest.BundleDotNetRuntime = activeProfile.BundleDotNetRuntime;
		outRequest.TrimDotNetRuntime = activeProfile.TrimDotNetRuntime;
		outRequest.BundleAssets = activeProfile.BundleAssets;
		outRequest.CompressAssetBundles = activeProfile.BundleAssets && activeProfile.CompressAssetBundles;
		outRequest.BundleCompression = activeProfile.BundleCompression;
		return true;
	}

	std::string DefaultOutputDirectory(const FunkeProject& project, std::string_view profileName) {
		return Path::Combine(project.RootDirectory, "Builds", std::string(profileName));
	}

	int RestampNativePackageEngineHash(const std::filesystem::path& packagesDir, std::string_view fromSha256,
		std::string_view toSha256, std::string& outError) {
		outError.clear();
		const std::string from = Hash::ToLowerHex(fromSha256);
		const std::string to = Hash::ToLowerHex(toSha256);
		if (!Hash::IsSha256Hex(from) || !Hash::IsSha256Hex(to)) {
			outError = "invalid engine hash";
			return -1;
		}
		std::error_code ec;
		if (!std::filesystem::is_directory(packagesDir, ec)) return 0;

		const auto trim = [](std::string_view value) {
			while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.remove_prefix(1);
			while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.remove_suffix(1);
			return std::string(value);
		};
		int restamped = 0;
		for (const auto& entry : std::filesystem::recursive_directory_iterator(packagesDir, ec)) {
			if (!entry.is_regular_file() || entry.path().extension() != ".funkeabi") continue;
			std::string text;
			{
				std::ifstream in(entry.path(), std::ios::binary);
				if (!in) {
					outError = "cannot read " + Path::ToUtf8(entry.path());
					return -1;
				}
				text = ReadStreamText(in);
			}
			bool isEngineCpp = false;
			bool matches = false;
			size_t hashBegin = std::string::npos;
			size_t hashEnd = std::string::npos;
			for (size_t lineBegin = 0; lineBegin < text.size();) {
				size_t lineEnd = text.find('\n', lineBegin);
				if (lineEnd == std::string::npos) lineEnd = text.size();
				const std::string_view line(text.data() + lineBegin, lineEnd - lineBegin);
				const size_t separator = line.find('=');
				if (separator != std::string_view::npos) {
					const std::string key = trim(line.substr(0, separator));
					const std::string value = trim(line.substr(separator + 1));
					if (key == "boundary") isEngineCpp = value == "engine_cpp";
					if (key == "engine_sha256") {
						matches = Hash::ToLowerHex(value) == from;
						hashBegin = lineBegin + separator + 1;
						hashEnd = lineBegin + line.size() - (line.ends_with('\r') ? 1 : 0);
					}
				}
				lineBegin = lineEnd + 1;
			}
			if (!isEngineCpp || hashBegin == std::string::npos) continue;
			if (!matches) {
				FNK_WARN_TAG("Build", "{} names another Funke-Engine build; left as is, the game will refuse that package.",
					Path::ToUtf8(entry.path().filename()));
				continue;
			}
			if (from == to) continue;
			text.replace(hashBegin, hashEnd - hashBegin, to);
			// Temp + rename: a half-written sidecar would turn into a refused package.
			std::filesystem::path temp = entry.path();
			temp += ".tmp";
			{
				std::ofstream out(temp, std::ios::binary | std::ios::trunc);
				out.write(text.data(), static_cast<std::streamsize>(text.size()));
				if (!out) {
					outError = "cannot write " + Path::ToUtf8(temp);
					return -1;
				}
			}
			std::filesystem::rename(temp, entry.path(), ec);
			if (ec) {
				outError = "cannot replace " + Path::ToUtf8(entry.path()) + ": " + ec.message();
				return -1;
			}
			++restamped;
		}
		if (ec) {
			outError = "cannot list " + Path::ToUtf8(packagesDir) + ": " + ec.message();
			return -1;
		}
		return restamped;
	}

	bool SignMacBundleAndStampPackages(const std::filesystem::path& bundle, const CodesignRunner& codesign,
		std::string& outError) {
		outError.clear();
		const std::filesystem::path engineLibrary = bundle / "Contents" / "MacOS" / "libFunke-Engine.dylib";
		const std::filesystem::path packagesDir = bundle / "Contents" / "Resources" / "Packages";
		std::string unsignedSha256;
		std::string hashError;
		const bool hasEngine = std::filesystem::exists(engineLibrary)
			&& Hash::Sha256OfFile(engineLibrary, unsignedSha256, hashError);

		// Apple Silicon refuses unsigned code; --deep signs the nested dylibs, the engine included.
		std::string output;
		if (!codesign({ "--force", "--deep", "--sign", "-", Path::ToUtf8(bundle) }, output)) {
			FNK_WARN_TAG("Build", "Ad-hoc code signing failed: {}", output);
		}
		if (!hasEngine) return true;

		std::string signedSha256;
		if (!Hash::Sha256OfFile(engineLibrary, signedSha256, hashError)) {
			outError = "cannot hash the signed engine: " + hashError;
			return false;
		}
		const int restamped = RestampNativePackageEngineHash(packagesDir, unsignedSha256, signedSha256, outError);
		if (restamped < 0) return false;
		if (restamped == 0) return true;

		// The sidecars are sealed resources: re-seal without --deep so the signed engine keeps its bytes.
		FNK_INFO_TAG("Build", "Restamped {} native package sidecar(s) with the signed engine's hash.", restamped);
		if (!codesign({ "--force", "--sign", "-", Path::ToUtf8(bundle) }, output)) {
			FNK_WARN_TAG("Build", "Ad-hoc re-signing after the package restamp failed: {}", output);
		}
		return true;
	}

	bool BundleStagedAssets(const std::filesystem::path& contentDirectory, AssetBundleCompression compression, std::string& error) {
		error.clear();
		try {
			for (const char* folder : { "Assets", "FunkeAssets" }) {
				const auto root = contentDirectory / folder;
				if (!std::filesystem::is_directory(root)) continue;
				std::vector<std::filesystem::path> files;
				const bool projectAssets = std::string_view(folder) == "Assets";
				for (std::filesystem::recursive_directory_iterator it(root), end; it != end; ++it) {
					if (projectAssets && it.depth() == 0) {
						std::string first = Path::ToUtf8(it->path().filename());
						std::transform(first.begin(), first.end(), first.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
						if (first == "streamingassets" || first == "streamingassets.meta") {
							it.disable_recursion_pending();
							continue;
						}
					}
					if (it->is_regular_file()) files.push_back(it->path().lexically_relative(root));
				}
				const auto destination = contentDirectory / (std::string(folder) + ".fbundle");
				if (!AssetBundle::Write(root, destination, files, compression, error)) return false;
				for (const auto& file : files) std::filesystem::remove(root / file);
				FNK_INFO_TAG("Build", "{}: bundled {} files ({:.1f} MB, compression {})", destination.filename().string(),
					files.size(), static_cast<double>(std::filesystem::file_size(destination)) / (1024.0 * 1024.0), AssetBundle::CompressionName(compression));
			}
			return true;
		} catch (const std::exception& ex) {
			error = ex.what();
			return false;
		}
	}


	SceneSerializationFormat ToSceneSerializationFormat(FunkeProject::ProjectAssetSerializationFormat format) {
		return format == FunkeProject::ProjectAssetSerializationFormat::Binary
			? SceneSerializationFormat::Binary
			: SceneSerializationFormat::Json;
	}


	void ProgressTracker::Report(float progress, std::string_view stage) {
		const auto now = std::chrono::steady_clock::now();
		if (!m_Running || m_Steps.back().Stage != stage) {
			if (m_Running) m_Steps.back().Seconds = std::chrono::duration<double>(now - m_StageStart).count();
			m_Steps.push_back({ std::string(stage), 0.0 });
			m_StageStart = now;
			m_Running = true;
		}
		m_Progress = std::max(m_Progress, std::clamp(progress, 0.0f, 1.0f));
		if (m_Callback) m_Callback(m_Progress, stage);
	}

	const std::vector<BuildStep>& ProgressTracker::Finish() {
		if (std::exchange(m_Running, false)) {
			m_Steps.back().Seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_StageStart).count();
		}
		return m_Steps;
	}

	namespace {
		// State the build phases below share; each phase reads what earlier phases filled in.
		struct BuildContext {
			BuildContext(Request& input, Result& outcome, const ProgressCallback& onProgress)
				: Input(input), Outcome(outcome), Progress(onProgress), Project(&input.Project),
				TargetPlatform(input.Platform), PlatformPackage(input.PlatformPackage) {}

			Request& Input;
			Result& Outcome;
			ProgressTracker Progress;
			FunkeProject* Project;
			const BuildPlatform TargetPlatform;
			std::optional<PlatformPackageInfo>& PlatformPackage;

			// Output: the final folder, its staging sibling, and where platform-neutral content goes.
			std::filesystem::path FinalOutDir;
			std::optional<BuildStagingDirectory> Staging;
			std::filesystem::path OutDir;
			bool PlatformPackageBuild = false;
			std::filesystem::path ContentDir;

			bool HasNativeScripts = false;
			EngineSdk::Installation Installation;
			BuildOutputSafety::DirectoryFingerprint AssetInputFingerprint;
			std::filesystem::path StagedProjectJson;
			std::filesystem::path AppIconSource;
			std::unique_ptr<ImageData> AppIcon;
			std::filesystem::path StagedAppIcon;
			bool HasStagedAppIcon = false;
			std::string FunkeAssetsSource;
			std::string FunkeAssetsOverrides;
			BuildAssetPruning::Plan AssetPlan;
			std::vector<std::string> BoltSources;
			FilteredCopyResult InitialAssetsCopy;

			std::filesystem::path ExeDir;
			std::string Configuration;
			std::string RuntimeOutputFolder;
			std::filesystem::path EngineRoot;
			PackageManifestIndex PackageManifests;
			std::vector<std::string> EngineNativePackageTargets;
			std::vector<const FunkePackageManifest*> ProjectLocalPackageManifests;
			bool ManagedScripting = false;
			bool HasManagedPackages = false;
			bool HasNativePackages = false;
			bool HasManagedProject = false;

			std::optional<RuntimeVariant> Variant;
			std::filesystem::path InstalledRuntimeDirectory;
			std::filesystem::path RuntimeOutputDirectory;
			std::filesystem::path NativeScriptArtifact;
			bool WindowsAot = false;
			std::filesystem::path ReleaseLlvm;
			std::string RuntimeExecutableFilename;
			std::string OutputExecutableStem;
			std::filesystem::path ScriptCoreDir;

			void Report(float progress, std::string_view stage) { Progress.Report(progress, stage); }

			// The first build of a runtime compiles the whole engine; without this line it looks like a hang.
			void ReportRuntimeBuild(const std::filesystem::path& outputDirectory) {
				std::error_code ec;
				const std::string runtime = Configuration + (Variant ? ", " + Variant->Id : std::string{});
				Report(0.45f, std::filesystem::exists(outputDirectory / GetRuntimeExecutableFilename(), ec)
					? "Updating engine runtime (" + runtime + ")"
					: "Compiling engine runtime (" + runtime + "); the first export with these modules takes several minutes");
			}

			void Fail(std::string_view stage) {
				Outcome.Succeeded = false;
				Outcome.Stage.assign(stage);
				Report(1.0f, stage);
			}

			bool Copy(const std::filesystem::path& src, const std::filesystem::path& dest,
				const std::string& name, bool required) const
			{
				try {
					if (!std::filesystem::exists(src)) {
						if (required) FNK_ERROR_TAG("Build", "Required {} not found at {}", name, src.string());
						else FNK_WARN_TAG("Build", "{} not found at {}", name, src.string());
						return false;
					}
					auto canonical = std::filesystem::canonical(src);
					if (NeedsCopy(canonical, dest)) {
						std::filesystem::create_directories(dest.parent_path());
						std::filesystem::copy_file(canonical, dest, std::filesystem::copy_options::overwrite_existing);
						FNK_INFO_TAG("Build", "Copied {}", name);
					}
					return true;
				}
				catch (const std::exception& e) {
					if (required) FNK_ERROR_TAG("Build", "Failed to copy {}: {}", name, e.what());
					else FNK_WARN_TAG("Build", "Failed to copy {}: {}", name, e.what());
					return false;
				}
			}
			bool CopyRequired(const std::filesystem::path& src,
				const std::filesystem::path& dest, const std::string& name)
			{
				if (Copy(src, dest, name, true)) return true;
				Fail("Required artifact staging failed");
				return false;
			}
		};

		bool PrepareOutputDirectory(BuildContext& c) {
			c.Outcome.OutputDirectory = std::move(c.Input.OutputDirectory);
			if (c.Outcome.OutputDirectory.empty()) {
				FNK_ERROR_TAG("Build", "No output directory specified.");
				c.Fail("No output directory");
				return false;
			}

			const BuildOutputSafety::OutputPathValidation outputValidation =
				BuildOutputSafety::ValidateOutputPath(
					c.Project->RootDirectory, c.Project->AssetsDirectory, c.Outcome.OutputDirectory);
			if (!outputValidation.IsValid()) {
				FNK_ERROR_TAG("Build", "Unsafe output directory '{}': {}",
					c.Outcome.OutputDirectory, BuildOutputSafety::GetErrorMessage(outputValidation.Error));
				c.Fail("Unsafe output directory");
				return false;
			}

			c.FinalOutDir = outputValidation.CanonicalOutput;
			c.Outcome.OutputDirectory = c.FinalOutDir.string();
			c.Staging.emplace(c.FinalOutDir);
			std::string stagingError;
			if (!c.Staging->Prepare(stagingError)) {
				FNK_ERROR_TAG("Build", "Failed to prepare build staging directory: {}", stagingError);
				c.Fail("Output staging failed");
				return false;
			}
			c.OutDir = c.Staging->GetPath();
			// Platform packages get the platform-neutral content in a subfolder and write their artifact next to it.
			c.PlatformPackageBuild = c.PlatformPackage.has_value();
			c.ContentDir = c.PlatformPackageBuild ? c.OutDir / ".funke-content" : c.OutDir;
			if (c.PlatformPackageBuild) {
				std::error_code contentError;
				std::filesystem::create_directories(c.ContentDir, contentError);
				FNK_INFO_TAG("Build", "Target {} via {} {}", FunkeBuildProfile::PlatformDisplayName(c.TargetPlatform),
					c.PlatformPackage->Name, c.PlatformPackage->Version);
			}
			return true;
		}

		bool CheckPrerequisites(BuildContext& c) {
			if (!std::filesystem::exists(c.Project->AssetsDirectory)) {
				FNK_ERROR_TAG("Build", "Project Assets directory not found at {}", c.Project->AssetsDirectory);
				c.Fail("Project Assets missing");
				return false;
			}
			for (const EngineModule language : { EngineModule::CSharp, EngineModule::Bolt }) {
				if (const std::string problem = ScriptLanguageComponents::GetProjectProblem(*c.Project, language); !problem.empty()) {
					FNK_ERROR_TAG("Build", "{}", problem);
					c.Fail(problem);
					return false;
				}
			}
			c.HasNativeScripts = c.Project->HasNativeScriptSources();
			c.Installation = FunkeProject::GetEngineInstallation();
			if (c.Installation.ManifestPresent && !c.Installation.IsValid()) {
				FNK_ERROR_TAG("Build", "Invalid Funke installation: {}", c.Installation.Error);
				c.Fail("Invalid Funke installation");
				return false;
			}
			if (c.Installation.ManifestPresent && c.PlatformPackageBuild && !c.Installation.SourceBuild) {
				FNK_ERROR_TAG("Build", "This platform builder needs a complete Funke source checkout and its target toolchain. This installation includes desktop runtimes only.");
				c.Fail("Platform export requires the Source SDK");
				return false;
			}
			if (c.Installation.ManifestPresent && c.HasNativeScripts && !c.PlatformPackageBuild && !c.Installation.NativeDevelopment) {
				FNK_ERROR_TAG("Build", "C++ scripts require the matching Funke Native SDK and a native compiler.");
				c.Fail("C++ scripts require the Native SDK");
				return false;
			}
			// A user-installed older package can shadow the source checkout's matching builder.
			if (c.HasNativeScripts && c.PlatformPackageBuild && !c.PlatformPackage->NativeScripts
				&& !c.PlatformPackage->Directory.empty()
				&& c.PlatformPackage->Directory.parent_path() == PlatformPackages::GetUserInstallRoot()) {
				const auto engine = FunkeProject::GetEngineRootDir();
				if (!engine.empty()) {
					const auto bundled = PlatformPackages::ReadManifest(Path::FromUtf8(engine) / "platforms" / c.PlatformPackage->Directory.filename());
					if (bundled && bundled->NativeScripts && bundled->Name == c.PlatformPackage->Name
						&& bundled->Platform == c.TargetPlatform && bundled->Protocol == PlatformPackages::k_SupportedProtocol
						&& bundled->SupportsHost(PlatformPackages::CurrentHostName())) {
						FNK_INFO_TAG("Build", "Using the source SDK's {} builder for C++ scripts", bundled->Name);
						c.PlatformPackage = bundled;
					}
				}
			}
			if (c.HasNativeScripts && c.PlatformPackageBuild && !c.PlatformPackage->NativeScripts) {
				FNK_ERROR_TAG("Build", "Update {} to a version that links C++ scripts.", c.PlatformPackage->Name);
				c.Fail("Platform builder lacks C++ script support");
				return false;
			}
			if (c.HasNativeScripts) {
				if (!c.PlatformPackageBuild && BuildPlatformSupport::HostDesktopPlatform() != c.TargetPlatform) {
					FNK_ERROR_TAG("Build", "Native C++ scripts currently require a build for the host desktop platform.");
					c.Fail("Native scripts need a host desktop target");
					return false;
				}
				c.Project->EnsureNativeScriptProjectFiles();
			}
			c.AssetInputFingerprint =
				BuildOutputSafety::CaptureDirectoryFingerprint(c.Project->AssetsDirectory);
			if (!c.AssetInputFingerprint.Succeeded()) {
				FNK_ERROR_TAG("Build", "Failed to snapshot project Assets: {}", c.AssetInputFingerprint.Error);
				c.Fail("Project asset snapshot failed");
				return false;
			}
			return true;
		}

		bool SnapshotProjectFile(BuildContext& c) {
			try {
				std::filesystem::copy_file(c.Project->ProjectFilePath, c.ContentDir / "project.json",
					std::filesystem::copy_options::overwrite_existing);
			}
			catch (const std::exception& error) {
				FNK_ERROR_TAG("Build", "Failed to snapshot project.json: {}", error.what());
				c.Fail("Project snapshot failed");
				return false;
			}
			// The snapshot decides these, not the file on disk: the CLI overrides them without saving.
			c.StagedProjectJson = c.ContentDir / "project.json";
			if (!PatchStagedProjectMember(c.StagedProjectJson, "startupScene", c.Project->StartupScene)
				|| !PatchStagedProjectMember(c.StagedProjectJson, "buildProfile",
					FunkeProject::BuildProfileToString(c.Project->ActiveBuildProfile))
				|| !PatchStagedProjectMember(c.StagedProjectJson, "renderBackend",
					FunkeProject::RenderBackendToString(c.Project->ActiveRenderBackend))
				|| (c.Project->ShowRuntimeStats && !PatchStagedProjectMember(c.StagedProjectJson, "showRuntimeStats", *c.Project->ShowRuntimeStats))
				|| (c.Project->ShowRuntimeLogs && !PatchStagedProjectMember(c.StagedProjectJson, "showRuntimeLogs", *c.Project->ShowRuntimeLogs))
				|| (c.Project->DevConsole && !PatchStagedProjectMember(c.StagedProjectJson, "devConsole", *c.Project->DevConsole))
				|| (!c.Project->PrefsProfile.empty() && !PatchStagedProjectMember(c.StagedProjectJson, "prefsProfile", c.Project->PrefsProfile))) {
				c.Fail("Project snapshot failed");
				return false;
			}
			return true;
		}

		bool StageAppIcon(BuildContext& c) {
			// Every target ships the icon as one normalised PNG next to project.json, so the runtime finds it
			// wherever the source lived (outside Assets, funke:, absolute) and in any format (.ico included).
			bool usesDefaultIcon = false;
			{
				std::string resolved = SplashAssetResolve::Resolve(c.Project->AppIconPath, &*c.Project);
				if (resolved.empty() && !c.Project->AppIconPath.empty()) {
					FNK_WARN_TAG("Build", "App icon not found: {}", c.Project->AppIconPath);
				}
				// Windows keeps the runtime's embedded Funke icon; packaged platforms and macOS bundles would otherwise ship none.
#if defined(FNK_PLATFORM_WINDOWS)
				const bool needsDefaultIcon = c.PlatformPackageBuild;
#else
				const bool needsDefaultIcon = true;
#endif
				if (resolved.empty() && needsDefaultIcon) {
					resolved = SplashAssetResolve::DefaultLogoPath();
					usesDefaultIcon = !resolved.empty();
				}
				if (!resolved.empty()) {
					c.AppIconSource = std::filesystem::path(resolved);
					c.AppIcon = ImageProcessing::LoadFile(c.AppIconSource);
					if (!c.AppIcon) FNK_WARN_TAG("Build", "App icon could not be decoded: {}", resolved);
				}
			}
			c.StagedAppIcon = c.ContentDir / "AppIcon.png";
			c.HasStagedAppIcon = false;
			if (c.AppIcon) {
				// 1024 covers the largest store/dock size; smaller sources are not upscaled.
				const int size = std::min(1024, std::max(c.AppIcon->Width, c.AppIcon->Height));
				std::unique_ptr<ImageData> square = ImageProcessing::FitSquare(*c.AppIcon, size);
				// The Funke logo reaches the edge of its image; phone launchers mask icons to a circle or squircle and
				// would cut its ears and muzzle. A game's own icon is staged as drawn.
				const bool mobileTarget = c.TargetPlatform == BuildPlatform::Android || c.TargetPlatform == BuildPlatform::IOS;
				if (square && usesDefaultIcon && mobileTarget) square = PadIcon(*square, k_MobileDefaultIconScale);
				c.HasStagedAppIcon = square && WritePng(c.StagedAppIcon, *square)
					&& PatchStagedProjectMember(c.ContentDir / "project.json", "appIcon", "AppIcon.png");
				if (!c.HasStagedAppIcon) FNK_WARN_TAG("Build", "Failed to stage the app icon.");
			}
			return true;
		}

		bool SnapshotAssets(BuildContext& c) {
			// The engine's built-in assets are staged first; the project's FunkeAssets copy (a snapshot taken when the
			// project was created) only overrides files that are newer than the engine's. Shipping the snapshot as is
			// kept old projects on outdated built-ins, e.g. the previous engine icon on the splash screen.
			c.FunkeAssetsSource = Path::ResolveFunkeAssets("");
			{
				std::error_code funkeAssetsError;
				const bool hasProjectCopy = std::filesystem::exists(c.Project->FunkeAssetsDirectory)
					&& !std::filesystem::is_empty(c.Project->FunkeAssetsDirectory, funkeAssetsError);
				if (c.FunkeAssetsSource.empty()) {
					if (hasProjectCopy) c.FunkeAssetsSource = c.Project->FunkeAssetsDirectory;
				}
				else if (hasProjectCopy
					&& !std::filesystem::equivalent(Path::FromUtf8(c.FunkeAssetsSource), Path::FromUtf8(c.Project->FunkeAssetsDirectory), funkeAssetsError)) {
					c.FunkeAssetsOverrides = c.Project->FunkeAssetsDirectory;
				}
			}

			// Planned between the two fingerprints so an edit during the scan also fails the snapshot check.
			c.AssetPlan = BuildAssetPruning::ComputeShippedAssets({
				Path::FromUtf8(c.Project->RootDirectory),
				Path::FromUtf8(c.Project->AssetsDirectory),
				Path::FromUtf8(c.FunkeAssetsSource),
				c.Project->GetEnabledBuildScenes(),
				{ c.OutDir, c.FinalOutDir },
			});
			if (!c.AssetPlan.Valid) {
				FNK_WARN_TAG("Build", "Unused-asset stripping disabled, shipping all assets: {}", c.AssetPlan.Error);
			}
			c.InitialAssetsCopy = CopyDirIncrementalFiltered(
				c.Project->AssetsDirectory, c.ContentDir / "Assets",
				[&](const std::filesystem::path& rel) {
					if (BuildOutputSafety::IsNativeScriptInput(rel) || BuildOutputSafety::IsManagedScriptSource(rel)) return false;
					if (c.AssetPlan.Valid && !c.AssetPlan.KeepsProjectFile(rel)) return false;
					if (ScriptTypeEqualsIgnoreCase(rel.extension().string(), ".bolt"))
						c.BoltSources.push_back(Path::ToUtf8(c.ContentDir / "Assets" / rel));
					return true;
				});
			if (!c.InitialAssetsCopy.Succeeded()) {
				FNK_ERROR_TAG("Build", "Failed to snapshot project Assets: {}", c.InitialAssetsCopy.Error);
				c.Fail("Project asset snapshot failed");
				return false;
			}
			if (!c.BoltSources.empty() && c.PlatformPackageBuild && !c.PlatformPackage->BoltAot) {
				c.Fail("Update the platform package to a version supporting Bolt AOT");
				return false;
			}
			if (const std::vector<std::string> disabledModuleUse = FindDisabledModuleComponents(c.ContentDir / "Assets", *c.Project);
				!disabledModuleUse.empty()) {
				FNK_ERROR_TAG("Build", "Shipped scenes use components of engine modules the project does not enable. "
					"Enable the module (Project Settings > Build > Engine Modules) or remove the components:");
				for (const std::string& finding : disabledModuleUse) {
					FNK_ERROR_TAG("Build", "  {}", finding);
				}
				c.Fail("Scenes use disabled engine modules");
				return false;
			}
			// Scripts of a language the project switched off would be attached but never run.
			if (const std::vector<std::string> disabledScripts = c.Project->FindDisabledLanguageScripts(); !disabledScripts.empty()) {
				FNK_ERROR_TAG("Build", "The project has scripts of a language it does not enable. Enable {} or {} "
					"(Package Manager > Engine Modules) or remove the scripts:", EngineModules::k_IdCSharp, EngineModules::k_IdBolt);
				for (const std::string& script : disabledScripts) {
					FNK_ERROR_TAG("Build", "  {}", script);
				}
				c.Fail("Scripts of a disabled language");
				return false;
			}
			const BuildOutputSafety::DirectoryFingerprint postCopyFingerprint =
				BuildOutputSafety::CaptureDirectoryFingerprint(c.Project->AssetsDirectory);
			if (!(c.AssetInputFingerprint == postCopyFingerprint)) {
				const std::string changes = BuildOutputSafety::DescribeDirectoryChanges(c.AssetInputFingerprint, postCopyFingerprint);
				FNK_ERROR_TAG("Build", "Project Assets changed while the build snapshot was being captured: {}", changes);
				c.Fail("Project assets changed during snapshot: " + changes);
				return false;
			}
			return true;
		}

		bool ResolvePackages(BuildContext& c) {
			FNK_INFO_TAG("Build", "Starting build for '{}'...", c.Project->Name);
			c.Report(0.05f, "Preparing build");

			c.ExeDir = Path::ExecutableDir();
			c.Configuration = FunkeProject::GetBuildConfigurationFor(c.Project->ActiveBuildProfile);
			c.RuntimeOutputFolder = GetRuntimeOutputFolderName(c.Configuration);
			c.EngineRoot = FunkeProject::GetEngineRootDir();
			c.PackageManifests.Reset(FunkePackageInstaller::EnumerateAll(c.Project->RootDirectory));
			// Off: nothing of the C# runtime is compiled, staged or bundled.
			c.ManagedScripting = c.Project->HasModule(EngineModules::k_IdCSharp);
			c.HasManagedPackages = false;
			c.HasNativePackages = false;
			for (const std::string& packageName : c.Project->Packages) {
				if (!BuildOutputSafety::IsSafePathSegment(packageName)) {
					FNK_ERROR_TAG("Build", "Unsafe package identifier '{}'.", packageName);
					c.Fail("Invalid package identifier");
					return false;
				}

				const auto* manifest = c.PackageManifests.Find(packageName);
				if (!manifest) {
					FNK_ERROR_TAG("Build", "Package '{}' has no readable funke-package.lua.", packageName);
					c.Fail("Package manifest missing");
					return false;
				}
				if (!manifest->IsEngine) {
					c.ProjectLocalPackageManifests.push_back(manifest);
				}
				c.HasManagedPackages = c.HasManagedPackages || manifest->HasCSharpLayer;
				c.HasNativePackages = c.HasNativePackages || manifest->HasNativeLayer || manifest->HasNativeStandaloneLayer;
				if (manifest->IsEngine && (manifest->HasNativeLayer || manifest->HasNativeStandaloneLayer)) {
					c.EngineNativePackageTargets.push_back("Pkg." + packageName + ".Native");
				}
			}
			// The runtime would refuse to load such a package; project.json edited by hand can get here.
			{
				bool missingModule = false;
				for (const std::string& packageName : c.Project->Packages) {
					for (const std::string& module : c.PackageManifests.RequiredModules(packageName)) {
						if (c.Project->HasModule(module)) continue;
						FNK_ERROR_TAG("Build", "Package '{}' needs the engine module {}, which the project does not enable "
							"(Package Manager > Engine Modules).", packageName, module);
						missingModule = true;
					}
				}
				if (missingModule) {
					c.Fail("Packages need disabled engine modules");
					return false;
				}
			}
			return true;
		}

		bool BuildScriptCore([[maybe_unused]] BuildContext& c) {
#if FUNKE_WITH_SCRIPTING
			if (c.ManagedScripting && !c.EngineRoot.empty() && c.Installation.SourceBuild) {
				const std::filesystem::path scriptCoreProject =
					c.EngineRoot / "Funke-ScriptCore" / "Funke-ScriptCore.csproj";
				const std::filesystem::path scriptCoreSources = c.EngineRoot / "Funke-ScriptCore" / "Source";
				if (std::filesystem::is_regular_file(scriptCoreProject)
					&& std::filesystem::is_directory(scriptCoreSources)) {
					c.Report(0.08f, "Building scripting runtime");
					std::vector<std::string> scriptCoreCommand{
						"dotnet", "build", scriptCoreProject.string(),
						"-c", c.Configuration,
						"--nologo", "-v", "q", "-nodeReuse:false",
						"-p:UseSharedCompilation=false"
					};
#if !defined(FNK_PLATFORM_WINDOWS)
					// The checked-in project names Windows output folders; land next to this host's runtime instead.
					const std::filesystem::path scriptCoreOutput = c.EngineRoot / "bin" / c.RuntimeOutputFolder / "Funke-ScriptCore";
					const std::filesystem::path scriptCoreObjects = c.EngineRoot / "bin-int" / c.RuntimeOutputFolder / "Funke-ScriptCore";
					scriptCoreCommand.push_back("-p:Platform=x64");
					scriptCoreCommand.push_back("-p:OutputPath=" + Path::ToUtf8(scriptCoreOutput) + "/");
					scriptCoreCommand.push_back("-p:IntermediateOutputPath=" + Path::ToUtf8(scriptCoreObjects) + "/");
#if defined(__aarch64__)
					scriptCoreCommand.push_back("-p:PlatformTarget=AnyCPU");
#endif
#endif
					const Process::Result scriptCoreBuild = Process::Run(scriptCoreCommand, c.EngineRoot.string(), std::chrono::minutes(5));
					if (!scriptCoreBuild.Succeeded()) {
						FNK_ERROR_TAG("Build", "Funke-ScriptCore build failed (exit code {}).",
							scriptCoreBuild.ExitCode);
						if (!scriptCoreBuild.Output.empty()) FNK_ERROR_TAG("Build", "{}", scriptCoreBuild.Output);
						c.Fail("Scripting runtime build failed");
						return false;
					}
				}
			}
#endif
			return true;
		}

		bool BuildProjectPackages(BuildContext& c) {
			// Bundled C# packages also need workspace outputs for the export's configuration.
			if (!c.ProjectLocalPackageManifests.empty() || c.HasManagedPackages) {
				c.Report(0.09f, "Compiling project packages");
				const ProjectTooling::RegenerateResult packageGeneration =
					ProjectTooling::RegeneratePackageWorkspaceForProject(c.Project->RootDirectory);
				if (!packageGeneration.Succeeded) {
					FNK_ERROR_TAG("Build", "Project package generation failed: {}", packageGeneration.Output);
					c.Fail("Project package generation failed");
					return false;
				}

				// Only a desktop export runs the host's native package layers; Web, Android and iOS build theirs for the
				// target later, so they need just the C# layers here (and a busy engine rebuild cannot fail them).
				const bool hostNative = c.TargetPlatform == BuildPlatform::Windows || c.TargetPlatform == BuildPlatform::Linux
					|| c.TargetPlatform == BuildPlatform::MacOS;
				const ProjectTooling::BuildResult packageBuild =
					ProjectTooling::BuildProjectPackages(c.Project->RootDirectory, c.Configuration, "x64", {}, !hostNative);
				if (!packageBuild.Succeeded) {
					FNK_ERROR_TAG("Build", "Project package compilation failed: {}", packageBuild.Output);
					c.Fail("Project package compilation failed");
					return false;
				}

				for (const FunkePackageManifest* manifest : c.ProjectLocalPackageManifests) {
					if (!manifest->HasCSharpLayer) continue;

					const std::string targetName = "Pkg." + manifest->Name;
					const std::filesystem::path sourceDirectory =
						FunkeProject::GetProjectPackageOutputDirectory(
							c.Project->RootDirectory, targetName, c.Configuration);
					const std::filesystem::path assemblyPath = sourceDirectory / (targetName + ".dll");
					std::error_code assemblyError;
					if (!std::filesystem::is_regular_file(assemblyPath, assemblyError) || assemblyError) {
						FNK_ERROR_TAG("Build", "Managed project package artifact is missing: {}",
							assemblyPath.string());
						c.Fail("Project package artifact missing");
						return false;
					}

					const std::filesystem::path destinationDirectory =
						std::filesystem::path(manifest->PackageDir) / "Bin" / GetPackageBinaryFolderName();
					// The folder is shared by all configurations, so a newer file there may come from another one.
					const DirectoryCopyResult packageCopy =
						CopyDirIncremental(sourceDirectory, destinationDirectory, true);
					if (!packageCopy.Succeeded()) {
						FNK_ERROR_TAG("Build", "Failed to stage managed project package '{}': {}",
							manifest->Name, packageCopy.Error);
						c.Fail("Project package staging failed");
						return false;
					}
				}
				FunkePackageInstaller::RegeneratePackageReferences(*c.Project);
			}
			return true;
		}

		bool CompileCSharpScripts(BuildContext& c) {
			c.HasManagedProject = c.ManagedScripting && std::filesystem::exists(c.Project->CsprojPath);
			if (c.ManagedScripting && !c.HasManagedPackages && !c.Project->HasScriptSources(".cs")) {
				FNK_WARN_TAG("Build", "{} is enabled, but the project has no C# scripts and no package with a C# layer. "
					"Disable it (Package Manager > Engine Modules) to leave the .NET runtime out of the export.", EngineModules::k_IdCSharp);
			}
			if (c.Project->HasModule(EngineModules::k_IdBolt) && c.BoltSources.empty()) {
				// Desktop exports only skip loading the host; a platform package compiles it into the game.
				if (c.PlatformPackageBuild) {
					FNK_WARN_TAG("Build", "{} is enabled, but the export contains no Bolt scripts. Disable it "
						"(Package Manager > Engine Modules) to compile the Bolt host out of this build.", EngineModules::k_IdBolt);
				}
				else {
					FNK_INFO_TAG("Build", "{} is enabled, but the export contains no Bolt scripts.", EngineModules::k_IdBolt);
				}
			}
			if (c.HasManagedProject) {
				c.Report(0.10f, "Compiling C# scripts");
				FNK_INFO_TAG("Build", "Compiling C# scripts...");
				Process::Result buildResult = Process::Run({
					"dotnet",
					"build",
					c.Project->CsprojPath,
					"-c", c.Configuration,
					"--nologo",
					"-v", "q",
					"-nodeReuse:false",
					"-p:UseSharedCompilation=false",
					"-p:DefineConstants=" + BuildManagedDefinesForSnapshot(
						*c.Project, "FUNKE_BUILD", c.Configuration, c.TargetPlatform)
				}, {}, std::chrono::minutes(5));
				if (!buildResult.Succeeded()) {
					FNK_ERROR_TAG("Build", "C# script compilation failed (exit code {}).", buildResult.ExitCode);
					if (!buildResult.Output.empty()) {
						FNK_ERROR_TAG("Build", "{}", buildResult.Output);
					}
					c.Fail("C# compilation failed");
					return false;
				}
				FNK_INFO_TAG("Build", "C# scripts compiled.");
				c.Report(0.30f, "C# scripts compiled");
			}
			return true;
		}

		bool BuildEngineNativePackages(BuildContext& c) {
			// Platform packages (Android, iOS, Web) compile native package layers into the player themselves.
			if (!c.PlatformPackageBuild && c.Installation.SourceBuild && !c.EngineNativePackageTargets.empty()) {
#if defined(FNK_PLATFORM_WINDOWS)
				const std::filesystem::path solutionPath =
					std::filesystem::path(FunkeProject::GetEngineRootDir()) / "Funke.sln";
				if (!ProjectTooling::GetMSBuildPath().empty() && std::filesystem::exists(solutionPath)) {
					c.Report(0.40f, "Compiling native packages");
					const ProjectTooling::BuildResult packageBuild = ProjectTooling::BuildSolutionTargets(
						c.EngineNativePackageTargets, c.Configuration, "x64");
					if (!packageBuild.Succeeded) {
						FNK_ERROR_TAG("Build", "Native package compilation failed: {}", packageBuild.Output);
						c.Fail("Native package compilation failed");
						return false;
					}
				}
				else {
					FNK_WARN_TAG("Build", "MSBuild is unavailable; staging existing native package binaries.");
				}
#else
				if (HasEngineMakefile(c.EngineRoot)) {
					c.Report(0.40f, "Compiling native packages");
					const Process::Result packageBuild = RunEngineMake(c.EngineRoot, c.Configuration, c.EngineNativePackageTargets);
					if (!packageBuild.Succeeded()) {
						FNK_ERROR_TAG("Build", "Native package compilation failed: {}", packageBuild.Output);
						c.Fail("Native package compilation failed");
						return false;
					}
				}
				else {
					FNK_WARN_TAG("Build", "No engine Makefile (premake5 gmake); staging existing native package binaries.");
				}
#endif
			}
			return true;
		}

		bool SelectRuntimeVariant(BuildContext& c) {
			// Desktop builds compile a runtime without the engine modules the project does not use.
			if (!c.PlatformPackageBuild && c.Installation.ManifestPresent) {
				c.Variant = ResolveRuntimeVariant(*c.Project);
				if (c.HasNativePackages || c.HasNativeScripts) c.Variant.reset();
				const auto selected = SelectInstalledRuntime(c.Installation, c.Project->ActiveBuildProfile,
					c.Variant ? c.Variant->Id : std::string{}, c.Input.RequireExactModules);
				if (!selected.Succeeded()) {
					FNK_ERROR_TAG("Build", "{}", selected.Error);
					c.Fail(selected.Error);
					return false;
				}
				c.InstalledRuntimeDirectory = selected.Directory;
				if (selected.Variant.empty()) c.Variant.reset();
				else if (c.Variant) c.Variant->Id = selected.Variant;
				FNK_INFO_TAG("Build", "Using installed {} runtime{} from {}", FunkeProject::BuildProfileToString(c.Project->ActiveBuildProfile),
					selected.Variant.empty() ? " (full engine)" : " (" + selected.Variant + ")", Path::ToUtf8(selected.Directory));
			}
			else if (!c.PlatformPackageBuild && !c.EngineRoot.empty() && c.Installation.SourceBuild) {
				c.Variant = ResolveRuntimeVariant(*c.Project);
				if (c.Variant && (!c.EngineNativePackageTargets.empty() || c.HasNativeScripts)) {
					// Native packages are linked against the full engine binary; PackageHost would reject them.
					FNK_WARN_TAG("Build", "The project uses native scripts or engine-linked packages, so the build ships the full engine instead of "
						"the '{}' runtime variant.", c.Variant->Id);
					c.Variant.reset();
				}
				if (c.Variant) {
					c.Report(0.43f, "Preparing runtime variant (" + c.Variant->Id + ")");
					if (!GenerateRuntimeVariantWorkspace(c.EngineRoot, *c.Variant)) {
						FNK_WARN_TAG("Build", "Shipping the full engine instead of the '{}' runtime variant.", c.Variant->Id);
						c.Variant.reset();
					}
				}
			}
			if (!c.PlatformPackageBuild) {
				// A full runtime that only keeps an unused script language skips loading it; that is no fallback.
				const auto wanted = ResolveRuntimeVariant(*c.Project);
				c.Outcome.FullRuntimeFallback = !c.Variant && wanted && !WorldVariantId(wanted->Id).empty();
				c.Outcome.RuntimeVariant = c.Variant ? c.Variant->Id : "full";
				if (c.Outcome.FullRuntimeFallback) {
					if (c.Input.RequireExactModules) {
						c.Fail("Exact module export unavailable: the required runtime variant cannot be used. A full runtime would retain disabled backends.");
						return false;
					}
					FNK_WARN_TAG("Build", "Full runtime fallback: inactive modules stay compiled into the shipped binary. This export does not remove their physics backends.");
				}
			}
			return true;
		}

		bool ProvideRuntimeBinaries(BuildContext& c) {
			const std::filesystem::path runtimeWorkspace = c.Variant
				? GetRuntimeVariantWorkspace(c.EngineRoot, *c.Variant)
				: c.EngineRoot;
			const std::string runtimeVariantFolder = c.Variant
				? c.RuntimeOutputFolder + "-" + c.Variant->Id
				: c.RuntimeOutputFolder;

			const std::filesystem::path developmentRuntimeDirectory = c.EngineRoot.empty()
				? std::filesystem::path{}
				: c.EngineRoot / "bin" / runtimeVariantFolder / "Funke-Runtime";
			c.RuntimeOutputDirectory = c.InstalledRuntimeDirectory;
			if (c.PlatformPackageBuild) {
				// The package compiles its own runtime; this directory only serves the ScriptCore / license lookups.
				c.RuntimeOutputDirectory = developmentRuntimeDirectory;
			}
			else if (c.RuntimeOutputDirectory.empty()) {
				const std::filesystem::path runtimeProject = c.EngineRoot.empty()
					? std::filesystem::path{}
					: runtimeWorkspace / "Funke-Runtime" / "Funke-Runtime.vcxproj";
				const std::string msbuildPath = ProjectTooling::GetNativeMSBuildPath();
#if defined(FNK_PLATFORM_WINDOWS)
				if (!runtimeProject.empty() && std::filesystem::exists(runtimeProject)) {
					if (msbuildPath.empty()) {
						FNK_ERROR_TAG("Build", "MSBuild is required to produce a fresh runtime artifact.");
						c.Fail("MSBuild unavailable");
						return false;
					}
					c.ReportRuntimeBuild(developmentRuntimeDirectory);
					FNK_INFO_TAG("Build", "Building Funke-Runtime ({}{}) via {}...", c.Configuration,
						c.Variant ? ", modules variant " + c.Variant->Id : std::string{}, msbuildPath);
					std::vector<std::string> runtimeBuildCommand{
						msbuildPath, runtimeProject.string(),
						"/p:Configuration=" + c.Configuration, "/p:Platform=x64",
						"/nr:false", "/v:minimal", "/nologo",
						// Dist defaults to a build id over the whole repository, which relinks the engine after any edit.
						"/p:FunkeBuildMetadataScope=engine"
					};
					if (c.Variant) {
						// A variant's first build compiles the whole engine; serial compilation would take most of an hour.
						runtimeBuildCommand.push_back("/m");
					}
					else {
						runtimeBuildCommand.insert(runtimeBuildCommand.end(), { "/p:CL_MPCount=1", "/p:UseMultiToolTask=false", "/m:1" });
					}
					const Process::Result runtimeBuild = Process::Run(runtimeBuildCommand, c.EngineRoot.string(),
						std::chrono::minutes(c.Variant ? 60 : 15));
					if (!runtimeBuild.Succeeded()) {
						FNK_ERROR_TAG("Build", "Runtime build ({}) failed (exit code {}).", c.Configuration, runtimeBuild.ExitCode);
						if (!runtimeBuild.Output.empty()) FNK_ERROR_TAG("Build", "{}", runtimeBuild.Output);
						c.Fail("Runtime build failed");
						return false;
					}
					c.RuntimeOutputDirectory = developmentRuntimeDirectory;
					FNK_INFO_TAG("Build", "Runtime ({}) ready; staging from {}", c.Configuration,
						c.RuntimeOutputDirectory.string());
				}
#else
				(void)runtimeProject;
				(void)msbuildPath;
				if (HasEngineMakefile(runtimeWorkspace)) {
					c.ReportRuntimeBuild(developmentRuntimeDirectory);
					FNK_INFO_TAG("Build", "Building Funke-Runtime ({}{})...", c.Configuration,
						c.Variant ? ", modules variant " + c.Variant->Id : std::string{});
					const Process::Result runtimeBuild = RunEngineMake(runtimeWorkspace, c.Configuration, { "Funke-Runtime" });
					if (!runtimeBuild.Succeeded()) {
						FNK_ERROR_TAG("Build", "Runtime build ({}) failed (exit code {}).", c.Configuration, runtimeBuild.ExitCode);
						if (!runtimeBuild.Output.empty()) FNK_ERROR_TAG("Build", "{}", runtimeBuild.Output);
						c.Fail("Runtime build failed");
						return false;
					}
					c.RuntimeOutputDirectory = developmentRuntimeDirectory;
					FNK_INFO_TAG("Build", "Runtime ({}) ready; staging from {}", c.Configuration,
						c.RuntimeOutputDirectory.string());
				}
#endif
				if (c.RuntimeOutputDirectory.empty()) {
					const std::string runtimeExecutable = GetRuntimeExecutableFilename();
					const std::string engineLibrary = GetEngineRuntimeFilename();
					const std::string bundledRuntimeName =
						c.Project->ActiveBuildProfile == FunkeProject::BuildProfile::Release ? "Runtime-Dist"
						: c.Project->ActiveBuildProfile == FunkeProject::BuildProfile::Debug ? "Runtime-Debug"
						: "Runtime-Development";
					// A Debug build must not silently ship optimized binaries from the Dist fallbacks below.
					if (c.Project->ActiveBuildProfile == FunkeProject::BuildProfile::Debug || c.HasNativeScripts) {
						c.RuntimeOutputDirectory = BuildOutputSafety::FindFirstCompleteArtifactDirectory({
							developmentRuntimeDirectory,
							c.EngineRoot.empty() ? std::filesystem::path{} : c.EngineRoot / bundledRuntimeName,
							c.ExeDir / bundledRuntimeName,
						}, { runtimeExecutable, engineLibrary });
						if (c.RuntimeOutputDirectory.empty()) {
							FNK_ERROR_TAG("Build", "This build needs matching {} runtime artifacts; none were found.", c.Configuration);
							c.Fail("Matching runtime unavailable");
							return false;
						}
					}
					if (c.RuntimeOutputDirectory.empty()) c.RuntimeOutputDirectory = BuildOutputSafety::FindFirstCompleteArtifactDirectory({
						developmentRuntimeDirectory,
						c.EngineRoot.empty() ? std::filesystem::path{} : c.EngineRoot / bundledRuntimeName,
						c.EngineRoot.empty() ? std::filesystem::path{} : c.EngineRoot / "Runtime-Dist",
						c.ExeDir / bundledRuntimeName,
						c.ExeDir / "Runtime-Dist",
						c.ExeDir,
						c.ExeDir.parent_path() / "Funke-Runtime",
					}, { runtimeExecutable, engineLibrary });
					if (c.RuntimeOutputDirectory.empty()) {
						FNK_ERROR_TAG("Build", "No complete runtime artifact set is available for {}.",
							c.Configuration);
						c.Fail("Runtime artifacts unavailable");
						return false;
					}
					FNK_INFO_TAG("Build", "Using prebuilt runtime artifacts from {}",
						c.RuntimeOutputDirectory.string());
				}
			}
			return true;
		}

		bool CompileNativeScripts(BuildContext& c) {
			if (c.HasNativeScripts && !c.PlatformPackageBuild) {
				c.Report(0.52f, "Compiling C++ scripts");
				const std::filesystem::path nativeOutputRoot = Path::FromUtf8(c.Project->NativeScriptsDir) / "build-export" / "artifacts";
				std::vector<std::string> options = {
					"-DFUNKE_NATIVE_OUTPUT_ROOT=" + Path::ToUtf8(nativeOutputRoot),
					std::string("-DFUNKE_WITH_2D=") + (!c.Variant || c.Project->HasModule("Funke.2D") ? "ON" : "OFF"),
					std::string("-DFUNKE_WITH_3D=") + (!c.Variant || c.Project->HasModule("Funke.3D") ? "ON" : "OFF"),
					std::string("-DFUNKE_WITH_PHYSICS2D=") + (!c.Variant || c.Project->HasModule("Funke.Physics2D") ? "ON" : "OFF"),
					std::string("-DFUNKE_WITH_PHYSICS3D=") + (!c.Variant || c.Project->HasModule("Funke.Physics3D") ? "ON" : "OFF")
				};
				const auto engineLinkDirectory = c.RuntimeOutputDirectory.parent_path() / "Funke-Engine";
				if (std::filesystem::is_directory(engineLinkDirectory)) {
					options.push_back("-DFUNKE_ENGINE_LIBRARY_DIR=" + Path::ToUtf8(engineLinkDirectory));
				}
				const std::string nativeTarget = c.Project->GetNativeScriptTargetName();
				const Process::Result nativeBuild = ScriptSystem::BuildNativeScripts(
					c.Project->NativeScriptsDir, nativeTarget, c.Configuration,
					c.Configuration == "Dist" ? "RELEASE" : "DEVELOPMENT", "build-export", options);
				if (!nativeBuild.Succeeded()) {
					FNK_ERROR_TAG("Build", "C++ script compilation failed: {}", nativeBuild.Output);
					c.Fail("C++ compilation failed");
					return false;
				}
				c.NativeScriptArtifact = nativeOutputRoot / c.RuntimeOutputFolder / nativeTarget / SharedLibraryFilename(nativeTarget);
			}
			return true;
		}

		bool StageBoltRuntime(BuildContext& c) {
			c.Report(0.55f, "Copying runtime binaries");

			c.WindowsAot = !c.PlatformPackageBuild && c.TargetPlatform == BuildPlatform::Windows
	            && c.Project->ActiveBuildProfile == FunkeProject::BuildProfile::Release;
			if (!c.BoltSources.empty()) {
				const auto library = BoltScriptHost::FindCompilerLibrary();
				if (!c.PlatformPackageBuild && !c.WindowsAot && !c.CopyRequired(library, c.ContentDir / library.filename(), "Bolt compiler host")) return false;
				if (!c.PlatformPackageBuild && c.Project->ActiveBuildProfile == FunkeProject::BuildProfile::Release) {
					c.ReleaseLlvm = FindBoltLlvm(library);
					if (c.ReleaseLlvm.empty()) {
						c.Fail("Bolt LLVM Release requires the platform LLVM shared library in the desktop Bolt SDK or LLVM installation");
						return false;
					}
				}
	            if (!c.ReleaseLlvm.empty() && !c.WindowsAot) {
					const auto stagedBoltLlvm = c.ContentDir / BoltScriptHost::DesktopLlvmRelativePath();
					if (!c.CopyRequired(c.ReleaseLlvm, stagedBoltLlvm, "Bolt LLVM Release library")) return false;
					const auto libDir = c.ReleaseLlvm.parent_path();
					if (libDir.filename() == "lib" && libDir.parent_path().filename() == "llvm") {
						for (const auto& entry : std::filesystem::directory_iterator(libDir)) {
							const auto name = Path::ToUtf8(entry.path().filename());
							if (!entry.is_regular_file() || name.starts_with("libLLVM")) continue;
							if (entry.path().extension() != ".dylib" && name.find(".so") == std::string::npos) continue;
							if (!c.CopyRequired(entry.path(), stagedBoltLlvm.parent_path() / entry.path().filename(), name)) return false;
						}
						const auto share = libDir.parent_path() / "share";
						for (const auto* folder : {"licenses", "sources"}) {
							if (!std::filesystem::is_directory(share / folder)) continue;
							const auto copied = CopyDirIncremental(share / folder, c.ContentDir / "Licenses/Bolt/LLVM" / folder);
							if (!copied.Succeeded()) { c.Fail(copied.Error); return false; }
						}
					}
					FNK_INFO_TAG("Build", "Staged Bolt LLVM Release library from {}", Path::ToUtf8(c.ReleaseLlvm));
				}
				const auto sdk = library.parent_path().parent_path();
				const auto notices = BuildOutputSafety::FindFirstCompleteArtifactDirectory({
					library.parent_path() / "Licenses/Bolt", sdk / "share/bolt", sdk / "share", sdk
				}, { "LICENSE" });
				if (notices.empty()) { c.Fail("Bolt SDK license missing"); return false; }
				if (!c.CopyRequired(notices / "LICENSE", c.ContentDir / "Licenses/Bolt/LICENSE", "Bolt license")) return false;
				for (const auto& thirdParty : {notices / "THIRD_PARTY_NOTICES.md", sdk / "THIRD_PARTY_NOTICES.md"}) {
					if (!std::filesystem::is_regular_file(thirdParty)) continue;
					if (!c.CopyRequired(thirdParty, c.ContentDir / "Licenses/Bolt/THIRD_PARTY_NOTICES.md", "Bolt third-party notices")) return false;
					break;
				}
				for (const auto& licenses : {sdk / "docs/licenses", notices / "docs/licenses", notices / "licenses"}) {
					if (!std::filesystem::is_directory(licenses)) continue;
					const auto copied = CopyDirIncremental(licenses, c.ContentDir / "Licenses/Bolt/licenses");
					if (!copied.Succeeded()) { c.Fail(copied.Error); return false; }
					break;
				}
			}
			return true;
		}

		bool StageRuntimeBinaries(BuildContext& c) {
			if (c.HasNativeScripts && !c.PlatformPackageBuild) {
				const std::string nativeTarget = c.Project->GetNativeScriptTargetName();
				const auto destination = c.ContentDir / "bin" / c.RuntimeOutputFolder / nativeTarget / c.NativeScriptArtifact.filename();
				if (!c.CopyRequired(c.NativeScriptArtifact, destination, "C++ script library")) return false;
#if defined(FNK_PLATFORM_WINDOWS)
				if (c.Configuration == "Debug") {
					auto pdb = c.NativeScriptArtifact;
					pdb.replace_extension(".pdb");
					c.Copy(pdb, destination.parent_path() / pdb.filename(), "C++ script symbols", false);
				}
#endif
			}

			c.RuntimeExecutableFilename = GetRuntimeExecutableFilename();
			c.OutputExecutableStem = c.Project->ExecutableName.empty()
				? c.Project->Name : c.Project->ExecutableName;
			if (!BuildOutputSafety::IsSafePathSegment(c.OutputExecutableStem)) {
				FNK_ERROR_TAG("Build", "Unsafe executable name '{}'.", c.OutputExecutableStem);
				c.Fail("Invalid executable name");
				return false;
			}
			if (!c.PlatformPackageBuild) {
			c.Outcome.ExecutablePath = (c.FinalOutDir /
				(c.OutputExecutableStem + std::filesystem::path(c.RuntimeExecutableFilename).extension().string())).string();
			if (!c.CopyRequired(c.RuntimeOutputDirectory / c.RuntimeExecutableFilename,
				c.OutDir / (c.OutputExecutableStem + std::filesystem::path(c.RuntimeExecutableFilename).extension().string()),
				"runtime executable")) return false;
#if !defined(FNK_PLATFORM_WINDOWS)
			{
				std::error_code permissionError;
				std::filesystem::permissions(c.OutDir / c.OutputExecutableStem,
					std::filesystem::perms::owner_exec | std::filesystem::perms::group_exec | std::filesystem::perms::others_exec,
					std::filesystem::perm_options::add, permissionError);
			}
#endif
			if (!c.CopyRequired(c.RuntimeOutputDirectory / GetEngineRuntimeFilename(),
				c.OutDir / GetEngineRuntimeFilename(),
				GetEngineRuntimeFilename())) return false;

			{
				const std::string sdlFilename = SDL3SharedLibraryFilename();
				if (!c.CopyRequired(c.RuntimeOutputDirectory / sdlFilename,
					c.OutDir / sdlFilename, sdlFilename)) return false;
			}
			if (c.Configuration != "Dist") {
				const std::string tracyFilename = SharedLibraryFilename("Tracy");
				const std::filesystem::path tracySource = c.RuntimeOutputDirectory / tracyFilename;
#if FUNKE_PROFILER_ENABLED
				if (!c.CopyRequired(tracySource, c.OutDir / tracyFilename, tracyFilename)) return false;
#else
				if (std::filesystem::exists(tracySource)) {
					c.Copy(tracySource, c.OutDir / tracyFilename, tracyFilename, false);
				}
#endif
			}

#if FUNKE_WITH_RENDER && !defined(FNK_PLATFORM_WINDOWS)
			{
				const std::string dawnFilename = SharedLibraryFilename("webgpu_dawn");
				if (!c.CopyRequired(c.RuntimeOutputDirectory / dawnFilename,
					c.OutDir / dawnFilename, dawnFilename)) return false;
			}
#endif
#if defined(FNK_PLATFORM_WINDOWS)
			// Debuggers look up the PDB by its link-time name next to the module, so the renamed exe keeps Funke-Runtime.pdb.
			if (c.Configuration == "Debug") {
				c.Copy(c.RuntimeOutputDirectory / "Funke-Runtime.pdb", c.OutDir / "Funke-Runtime.pdb", "Funke-Runtime.pdb", false);
				// The runtime's post-build copies only the engine DLL; its PDB stays in the engine's own output folder.
				const std::filesystem::path enginePdb = std::filesystem::exists(c.RuntimeOutputDirectory / "Funke-Engine.pdb")
					? c.RuntimeOutputDirectory / "Funke-Engine.pdb"
					: c.RuntimeOutputDirectory.parent_path() / "Funke-Engine" / "Funke-Engine.pdb";
				c.Copy(enginePdb, c.OutDir / "Funke-Engine.pdb", "Funke-Engine.pdb", false);
			}
#endif
			}
			return true;
		}

		bool StageScriptingRuntime(BuildContext& c) {
#if FUNKE_WITH_SCRIPTING
			// Package builds do not rebuild Funke-Runtime, so its ScriptCore copy can predate the one this build just
			// compiled; staging that copy breaks the interop layout check against the engine compiled from source.
			const std::filesystem::path freshScriptCoreDir = c.RuntimeOutputDirectory.parent_path() / "Funke-ScriptCore";
			c.ScriptCoreDir = !c.ManagedScripting ? std::filesystem::path{} :
				BuildOutputSafety::FindFirstCompleteArtifactDirectory({
					c.PlatformPackageBuild ? freshScriptCoreDir : c.RuntimeOutputDirectory,
					c.PlatformPackageBuild ? c.RuntimeOutputDirectory : freshScriptCoreDir,
					c.EngineRoot.empty() ? std::filesystem::path{} : c.EngineRoot / "Funke-ScriptCore",
				}, {
					"Funke-ScriptCore.dll",
					"Funke-ScriptCore.runtimeconfig.json",
					"Funke-ScriptCore.deps.json",
				});
			if (!c.ManagedScripting) {
				FNK_INFO_TAG("Build", "C# scripting is off: the export carries no .NET runtime files.");
			}
			else if (c.ScriptCoreDir.empty()) {
				FNK_ERROR_TAG("Build", "No complete Funke-ScriptCore artifact set is available.");
				c.Fail("Scripting runtime artifacts unavailable");
				return false;
			}
			if (c.ManagedScripting) {
			if (!c.CopyRequired(c.ScriptCoreDir / "Funke-ScriptCore.dll",
				c.ContentDir / "Funke-ScriptCore.dll", "Funke-ScriptCore.dll")) return false;
			if (!c.CopyRequired(c.ScriptCoreDir / "Funke-ScriptCore.runtimeconfig.json",
				c.ContentDir / "Funke-ScriptCore.runtimeconfig.json", "ScriptCore config")) return false;
			if (!c.CopyRequired(c.ScriptCoreDir / "Funke-ScriptCore.deps.json",
				c.ContentDir / "Funke-ScriptCore.deps.json", "ScriptCore deps")) return false;
			if (c.Configuration == "Debug") {
				c.Copy(c.ScriptCoreDir / "Funke-ScriptCore.pdb", c.ContentDir / "Funke-ScriptCore.pdb", "Funke-ScriptCore.pdb", false);
			}
			}
			if (c.ManagedScripting && !c.PlatformPackageBuild && c.Input.BundleDotNetRuntime) {
				c.Report(0.68f, "Including .NET runtime");
				std::string runtimeError;
				if (!DotNetRuntimeBundle::StageInstalled(c.ContentDir / "Funke-ScriptCore.runtimeconfig.json",
					c.ContentDir / "dotnet", runtimeError)) {
					FNK_ERROR_TAG("Build", "Cannot include .NET runtime: {}", runtimeError);
					c.Fail("Bundled .NET runtime unavailable");
					return false;
				}
			}
#if defined(FNK_PLATFORM_WINDOWS) || defined(FNK_PLATFORM_MACOS)
			// Windows delay-loads nethost.dll; the macOS engine library links libnethost.dylib and cannot start without it.
#if defined(FNK_PLATFORM_WINDOWS)
			if (c.ManagedScripting && !c.PlatformPackageBuild) {
#else
			if (!c.PlatformPackageBuild) {
#endif
				const std::string netHostFilename = GetNetHostRuntimeFilename();
				const std::filesystem::path netHostSource = c.RuntimeOutputDirectory / netHostFilename;
				if (!c.CopyRequired(netHostSource, c.OutDir / netHostFilename, netHostFilename)) return false;
			}
#endif
#endif
			return true;
		}

		bool StageLicenses(BuildContext& c) {
			const std::filesystem::path licenseSource =
				BuildOutputSafety::FindFirstCompleteArtifactDirectory({
					c.RuntimeOutputDirectory / "Licenses",
					c.EngineRoot.empty() ? std::filesystem::path{} : c.EngineRoot / "Licenses",
					c.ExeDir / "EngineSDK" / "Licenses",
					c.ExeDir.parent_path() / "Funke-Launcher" / "EngineSDK" / "Licenses",
				}, {
					std::filesystem::path("Funke") / "LICENSE.txt",
					std::filesystem::path("Funke") / "THIRD_PARTY_LICENSES.md",
					std::filesystem::path("DotNet") / "ThirdPartyNotices.txt",
				});
			if (licenseSource.empty()) {
				FNK_ERROR_TAG("Build", "A complete redistribution license payload is unavailable.");
				c.Fail("Redistribution licenses unavailable");
				return false;
			}
			const DirectoryCopyResult licenseCopy = CopyDirIncremental(licenseSource, c.ContentDir / "Licenses");
			if (!licenseCopy.Succeeded()) {
				FNK_ERROR_TAG("Build", "Failed to stage redistribution licenses: {}", licenseCopy.Error);
				c.Fail("License staging failed");
				return false;
			}
			if (!c.ManagedScripting) {
				// No .NET file ships, so its notices do not either.
				std::error_code noticeError;
				std::filesystem::remove_all(c.ContentDir / "Licenses" / "DotNet", noticeError);
			}
			const auto lz4License = !c.EngineRoot.empty() && std::filesystem::is_regular_file(c.EngineRoot / "vendor/lz4/LICENSE")
				? c.EngineRoot / "vendor/lz4/LICENSE" : licenseSource / "LZ4/LICENSE";
			if (!c.CopyRequired(lz4License, c.ContentDir / "Licenses/LZ4/LICENSE", "LZ4 license")) return false;
			const auto zstdLicense = !c.EngineRoot.empty() && std::filesystem::is_regular_file(c.EngineRoot / "vendor/zstd/LICENSE")
				? c.EngineRoot / "vendor/zstd/LICENSE" : licenseSource / "Zstandard/LICENSE";
			if (!c.CopyRequired(zstdLicense, c.ContentDir / "Licenses/Zstandard/LICENSE", "Zstandard license")) return false;
			return true;
		}

		bool OptimizeSerializedAssets(BuildContext& c) {
			c.Report(0.75f, "Optimizing project assets");
			{
				FNK_INFO_TAG("Build", "Assets: {} file(s) snapshotted, {} unused skipped ({:.1f} MB)",
					c.InitialAssetsCopy.Copied, c.InitialAssetsCopy.Skipped,
					static_cast<double>(c.InitialAssetsCopy.SkippedBytes) / (1024.0 * 1024.0));
				c.Report(0.78f, "Optimizing scene assets");
				std::string conversionError;
				const int convertedFiles = ConvertSerializedAssets(
					c.ContentDir / "Assets", SceneSerializationFormat::Binary, {}, &conversionError);
				if (!conversionError.empty()) {
					FNK_ERROR_TAG("Build", "Failed to optimize serialized assets: {}", conversionError);
					if (!c.AssetPlan.Valid) conversionError += "; asset pruning disabled: " + c.AssetPlan.Error;
					c.Fail("Asset export failed: " + conversionError);
					return false;
				}
				FNK_INFO_TAG("Build", "Serialized assets optimized to binary: {} file(s)", convertedFiles);
			}

			// Ship the asset-registry manifest (<project>/.funke/asset-registry.cache) so the runtime
			// trusts it and skips the cold ~9k-.meta directory scan on launch. Copy-only — no registry
			// calls from this build worker thread; a stale/absent manifest self-heals on first launch.
			{
				const std::filesystem::path manifestSrc =
					std::filesystem::path(c.Project->AssetsDirectory).parent_path() / ".funke" / "asset-registry.cache";
				if (std::filesystem::exists(manifestSrc)) {
					try {
						const std::filesystem::path manifestDest = c.ContentDir / ".funke" / "asset-registry.cache";
						std::filesystem::create_directories(manifestDest.parent_path());
						std::ifstream manifestIn(manifestSrc, std::ios::binary);
						const std::string manifest = ReadStreamText(manifestIn);
						std::ofstream manifestOut(manifestDest, std::ios::binary | std::ios::trunc);
						manifestOut << BuildAssetPruning::FilterRegistryManifest(manifest, c.AssetPlan);
						if (!manifestIn.is_open() || !manifestOut) throw std::runtime_error("could not copy the manifest");
						FNK_INFO_TAG("Build", "Shipped asset-registry manifest");
					}
					catch (const std::exception& e) {
						FNK_WARN_TAG("Build", "Failed to ship asset-registry manifest: {}", e.what());
					}
				}
				else {
					FNK_WARN_TAG("Build", "Asset-registry manifest not found at {}; runtime cold-scans on first launch", manifestSrc.string());
				}
			}
			return true;
		}

		bool StageFunkeAssets(BuildContext& c) {
			{
				if (!c.FunkeAssetsSource.empty() && std::filesystem::exists(c.FunkeAssetsSource)) {
					const auto shipsBuiltIn = [&](const std::filesystem::path& rel) {
						return c.AssetPlan.KeepsBuiltInFile(rel);
					};
					const FilteredCopyResult funkeAssetsCopy = CopyDirIncrementalFiltered(c.FunkeAssetsSource, c.ContentDir / "FunkeAssets", shipsBuiltIn);
					if (!funkeAssetsCopy.Succeeded()) {
						FNK_ERROR_TAG("Build", "Failed to copy FunkeAssets: {}", funkeAssetsCopy.Error);
						c.Fail("FunkeAssets staging failed");
						return false;
					}
					FNK_INFO_TAG("Build", "FunkeAssets: {} file(s) copied, {} unused skipped ({:.1f} MB)",
						funkeAssetsCopy.Copied, funkeAssetsCopy.Skipped,
						static_cast<double>(funkeAssetsCopy.SkippedBytes) / (1024.0 * 1024.0));
					// A project file replaces the engine's only when it is newer (edited). Compared with the engine's own file:
					// outside Windows the staged copy carries the time of this build and would always win.
					if (!c.FunkeAssetsOverrides.empty()) {
						const FilteredCopyResult overrideCopy = CopyDirIncrementalFiltered(c.FunkeAssetsOverrides, c.ContentDir / "FunkeAssets",
							[&](const std::filesystem::path& rel) {
								return shipsBuiltIn(rel) && NeedsCopy(Path::FromUtf8(c.FunkeAssetsOverrides) / rel, Path::FromUtf8(c.FunkeAssetsSource) / rel);
							}, true);
						if (!overrideCopy.Succeeded()) {
							FNK_ERROR_TAG("Build", "Failed to copy the project's FunkeAssets overrides: {}", overrideCopy.Error);
							c.Fail("FunkeAssets staging failed");
							return false;
						}
						if (overrideCopy.Copied > 0) FNK_INFO_TAG("Build", "FunkeAssets: {} project override(s)", overrideCopy.Copied);
					}
				}
				else {
					FNK_ERROR_TAG("Build", "FunkeAssets not found; build cannot be completed");
					c.Fail("FunkeAssets missing");
					return false;
				}
			}
			return true;
		}

		bool StageUserAssemblies(BuildContext& c) {
			if (c.HasManagedProject) {
				auto userBinDir = std::filesystem::path(
					c.Project->GetUserAssemblyOutputPath(c.Configuration)).parent_path();
				const std::filesystem::path userAssemblyPath =
					c.Project->GetUserAssemblyOutputPath(c.Configuration);
				if (!std::filesystem::exists(userAssemblyPath)) {
					FNK_ERROR_TAG("Build", "Compiled user assembly not found at {}", userAssemblyPath.string());
					c.Fail("User assembly missing");
					return false;
				}
				auto destBinDir = c.ContentDir / "bin" / c.Configuration;
				int copied = 0;
				try {
					for (const auto& entry : std::filesystem::directory_iterator(userBinDir)) {
						if (!entry.is_regular_file()) continue;
						if (BuildOutputSafety::ShouldStageUserAssemblyArtifact(entry.path(), c.Configuration == "Debug")) {
							if (!c.CopyRequired(entry.path(), destBinDir / entry.path().filename(),
								entry.path().filename().string())) return false;
							copied++;
						}
					}
				}
				catch (const std::exception& e) {
					FNK_ERROR_TAG("Build", "Failed to enumerate user assemblies: {}", e.what());
					c.Fail("User assembly staging failed");
					return false;
				}
				FNK_INFO_TAG("Build", "User assemblies: {} file(s) copied", copied);
			}
			return true;
		}

		bool CompileBoltScripts(BuildContext& c) {
			if (!c.BoltSources.empty()) {
				std::string error;
				const auto aotDirectory = (c.PlatformPackageBuild || c.WindowsAot) ? c.OutDir / ".funke-bolt" : std::filesystem::path{};
				const std::filesystem::path assembly = c.HasManagedProject
					? Path::FromUtf8(c.Project->GetUserAssemblyOutputPath(c.Configuration)) : std::filesystem::path{};
				const bool valid = BoltScriptHost::ValidateBuildFiles(c.BoltSources, c.ScriptCoreDir / "Funke-ScriptCore.dll",
					assembly, aotDirectory, c.ReleaseLlvm, error);
#ifdef FNK_PLATFORM_WINDOWS
	            if (valid && c.WindowsAot) {
	                if (!WindowsBoltAot::Build(aotDirectory, c.ContentDir, c.ReleaseLlvm, error)) {
	                    c.Fail("Windows Bolt AOT export failed: " + error);
	                    return false;
	                }
	                if (!PatchStagedProjectMember(c.StagedProjectJson, "windowsBoltAot", true)) {
	                    c.Fail("Cannot record Windows Bolt AOT in the exported project");
	                    return false;
	                }
	            }
#endif
				if (!valid) {
					FNK_ERROR_TAG("Build", "Bolt compilation failed: {}", error);
					c.Fail("Bolt compilation failed: " + error);
					return false;
				}
			}
			return true;
		}

		// Runs after the game and package assemblies are staged: they are what the framework is trimmed for.
		bool TrimBundledDotNetRuntime(BuildContext& c) {
			if (!c.ManagedScripting || c.PlatformPackageBuild || !c.Input.BundleDotNetRuntime || !c.Input.TrimDotNetRuntime) return true;
			if (!std::filesystem::is_directory(c.ContentDir / "dotnet")) return true;
			c.Report(0.85f, "Trimming .NET runtime");
			DotNetRuntimeBundle::TrimOptions options;
			options.KeepDiagnostics = c.Configuration == "Debug";
			DotNetRuntimeBundle::TrimResult trim;
			std::string error;
			const std::filesystem::path workDirectory = Path::FromUtf8(c.Project->RootDirectory) / ".funke" / "build" / "dotnet-trim";
			if (!DotNetRuntimeBundle::TrimFramework(c.ContentDir, c.ContentDir / "dotnet", workDirectory, options, trim, error)) {
				FNK_WARN_TAG("Build", "Shipping the full .NET runtime; trimming it failed: {}", error);
				return true;
			}
			FNK_INFO_TAG("Build", "Trimmed the .NET runtime for {} assemblies{}: {:.1f} MB -> {:.1f} MB", trim.RootAssemblies,
				trim.FromCache ? " (cached)" : "", trim.BytesBefore / 1048576.0, trim.BytesAfter / 1048576.0);
			return true;
		}

		bool StageNativePackages(BuildContext& c) {
			// Native siblings must be staged explicitly for managed P/Invoke package bridges.
			if (!c.PlatformPackageBuild) {
				int copiedPackages = 0;
				for (const std::string& packageName : c.Project->Packages) {
					if (packageName.empty()) continue;
					if (!BuildOutputSafety::IsSafePathSegment(packageName)) {
						FNK_ERROR_TAG("Build", "Unsafe package identifier '{}'.", packageName);
						c.Fail("Invalid package identifier");
						return false;
					}
					const auto* manifest = c.PackageManifests.Find(packageName);
					if (!manifest) {
						FNK_ERROR_TAG("Build", "Package '{}' has no readable funke-package.lua.", packageName);
						c.Fail("Package manifest missing");
						return false;
					}
					if (!manifest->HasNativeLayer && !manifest->HasNativeStandaloneLayer) {
						FNK_INFO_TAG("Build", "Package '{}' is managed-only.", packageName);
						continue;
					}
					const std::string nativeFolderName = "Pkg." + packageName + ".Native";
					const std::string nativeFileName = SharedLibraryFilename(nativeFolderName);
					const std::string nativeAbiFileName = nativeFileName + ".funkeabi";
					std::vector<std::filesystem::path> candidateDirectories;
					if (!manifest->IsEngine) {
						candidateDirectories.emplace_back(
							FunkeProject::GetProjectPackageOutputDirectory(
								c.Project->RootDirectory, nativeFolderName, c.Configuration));
					}
					else {
						candidateDirectories.emplace_back(
							c.RuntimeOutputDirectory.parent_path() / nativeFolderName);
					}
					candidateDirectories.emplace_back(
						std::filesystem::path(manifest->PackageDir) / "Bin" / GetPackageBinaryFolderName());
					const std::filesystem::path sourceDirectory =
						BuildOutputSafety::FindFirstCompleteArtifactDirectory(
							candidateDirectories, { nativeFileName, nativeAbiFileName });
					const std::filesystem::path src = sourceDirectory / nativeFileName;
					const std::filesystem::path dst = c.OutDir / "Packages" / nativeFolderName / nativeFileName;
					if (!c.CopyRequired(src, dst, nativeFileName)) return false;
					if (!c.CopyRequired(sourceDirectory / nativeAbiFileName,
						dst.parent_path() / nativeAbiFileName, nativeAbiFileName)) return false;
					// The player would skip the package at start, and the game would run without it.
					std::string engineSha256;
					std::string mismatch;
					if (!Hash::Sha256OfFile(c.RuntimeOutputDirectory / GetEngineRuntimeFilename(), engineSha256, mismatch)
						|| !PackageHostDetail::ValidateNativePackageCompatibility(src, engineSha256, mismatch)) {
						FNK_ERROR_TAG("Build", "Native package '{}' does not fit the exported engine: {}. Build again; if engine "
							"sources changed during this build, wait until those changes are finished.", packageName, mismatch);
						c.Fail("Native package does not match the engine");
						return false;
					}
					copiedPackages++;

#if defined(FNK_PLATFORM_WINDOWS)
					const std::filesystem::path pdbSrc = sourceDirectory / (nativeFolderName + ".pdb");
					if (std::filesystem::exists(pdbSrc)) {
						c.Copy(pdbSrc, dst.parent_path() / pdbSrc.filename(), pdbSrc.filename().string(), false);
					}
#endif
				}
				if (copiedPackages > 0) {
					FNK_INFO_TAG("Build", "Native packages: {} library file(s) staged under Packages/.", copiedPackages);
				}
			}
			return true;
		}

		bool EmbedWindowsIcon([[maybe_unused]] BuildContext& c) {
#ifdef FNK_PLATFORM_WINDOWS
			if (!c.PlatformPackageBuild && c.AppIcon) {
				std::string iconExtLower = c.AppIconSource.extension().string();
				std::transform(iconExtLower.begin(), iconExtLower.end(),
					iconExtLower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
				const std::filesystem::path embedTargetExe = c.OutDir
					/ (c.OutputExecutableStem + std::filesystem::path(c.RuntimeExecutableFilename).extension().string());
				if (!std::filesystem::exists(embedTargetExe)) {
					FNK_WARN_TAG("Build", "Cannot embed icon — built executable not found at {}",
						embedTargetExe.string());
				}
				else {
					std::vector<std::uint8_t> icoBytes;
					std::string buildErr;
					// An authored .ico already carries hand-tuned sizes; embed it verbatim.
					if (iconExtLower == ".ico") {
						buildErr = ReadIcoFileBytes(c.AppIconSource, icoBytes);
					}
					else {
						buildErr = BuildIcoBytesFromImage(*c.AppIcon, icoBytes);
					}
					if (!buildErr.empty()) {
						FNK_WARN_TAG("Build", "Failed to prepare icon ({}): {}",
							c.AppIconSource.filename().string(), buildErr);
					}
					else {
						const std::string err = EmbedIconIntoExecutable(
							embedTargetExe.string(), icoBytes);
						if (err.empty()) {
							FNK_INFO_TAG("Build", "Embedded icon: {}", c.AppIconSource.filename().string());
						}
						else {
							FNK_WARN_TAG("Build", "Failed to embed icon: {}", err);
						}
					}
				}
			}
#endif
			return true;
		}

		bool FinishStaging(BuildContext& c) {
			if (c.Input.BundleAssets) {
				c.Report(0.90f, c.Input.CompressAssetBundles ? "Compressing asset bundles" : "Bundling assets");
				std::string bundleError;
				const auto compression = c.Input.CompressAssetBundles ? c.Input.BundleCompression : AssetBundleCompression::None;
				if (!BundleStagedAssets(c.ContentDir, compression, bundleError)) {
					FNK_ERROR_TAG("Build", "Asset bundling failed: {}", bundleError);
					c.Fail("Asset bundling failed");
					return false;
				}
			}

#if defined(FNK_PLATFORM_MACOS)
			if (!c.PlatformPackageBuild) {
				c.Report(0.92f, "Creating app bundle");
				std::filesystem::path bundleExecutable;
				std::string bundleError;
				if (!CreateMacAppBundle(c.OutDir, c.OutputExecutableStem, *c.Project, c.AppIcon.get(), bundleExecutable, bundleError)) {
					FNK_ERROR_TAG("Build", "Failed to create the app bundle: {}", bundleError);
					c.Fail("App bundle creation failed");
					return false;
				}
				c.Outcome.ExecutablePath = Path::ToUtf8(c.FinalOutDir / bundleExecutable.lexically_relative(c.OutDir));
			}
#endif

			const BuildOutputSafety::DirectoryFingerprint finalAssetFingerprint =
				BuildOutputSafety::CaptureDirectoryFingerprint(c.Project->AssetsDirectory);
			if (!(c.AssetInputFingerprint == finalAssetFingerprint)) {
				const std::string changes = BuildOutputSafety::DescribeDirectoryChanges(c.AssetInputFingerprint, finalAssetFingerprint);
				FNK_ERROR_TAG("Build", "Project Assets changed during the build; discarding mixed-version output: {}", changes);
				c.Fail("Project assets changed during build: " + changes);
				return false;
			}
			return true;
		}

		bool RunPlatformBuilder(BuildContext& c) {
			if (c.PlatformPackageBuild) {
				c.Report(0.80f, "Building with " + c.PlatformPackage->Name);
				const float builderStart = c.Progress.Current();
				PlatformBuilder::BuildRequest platformRequest;
				platformRequest.EngineRoot = c.EngineRoot;
				platformRequest.ProjectRoot = Path::FromUtf8(c.Project->RootDirectory);
				platformRequest.ProjectName = c.Project->Name;
				platformRequest.ContentDir = c.ContentDir;
				platformRequest.OutputDir = c.OutDir;
				platformRequest.Configuration = c.Project->ActiveBuildProfile == FunkeProject::BuildProfile::Release ? "Release" : "Development";
				if (c.Project->ActiveBuildProfile == FunkeProject::BuildProfile::Debug) {
					// Platform runtimes have no debug engine build; scripts still compile as Debug.
					FNK_INFO_TAG("Build", "{} has no Debug runtime; packaging the Development runtime with Debug scripts.",
						FunkeBuildProfile::PlatformDisplayName(c.Input.Platform));
				}
				platformRequest.AppName = c.Project->DisplayName();
				platformRequest.Version = c.Project->BuildVersion.empty() ? std::string("1.0.0") : c.Project->BuildVersion;
				platformRequest.Company = c.Project->BuildCompany;
				platformRequest.EntityBits = c.Project->EntityBits;
				for (const std::string& id : EngineModules::Resolve(c.Project->Modules)) {
					const std::optional<EngineModule> module = EngineModules::FromId(id);
					if (!module || !EngineModules::IsVariantSuffixModule(*module)) platformRequest.Modules.push_back(id);
				}
				if (c.ManagedScripting) platformRequest.Scripting.emplace_back("csharp");
				if (c.Project->HasModule(EngineModules::k_IdBolt)) platformRequest.Scripting.emplace_back("bolt");
				platformRequest.NativeScripts = c.HasNativeScripts;
				platformRequest.NativeDefines = c.Project->CustomDefines;
				platformRequest.TextShaping = c.Project->HasModule(EngineModules::k_IdTextShaping);
				platformRequest.Options = std::move(c.Input.PlatformOptions);
				platformRequest.AppId = c.Project->GetApplicationIdentifier();
				if (c.HasStagedAppIcon) platformRequest.IconPath = c.StagedAppIcon;
				const PlatformBuilder::BuildResult platformResult = PlatformBuilder::Build(*c.PlatformPackage, platformRequest,
					[&](float progress, std::string_view stage) {
						c.Report(builderStart + (0.95f - builderStart) * progress, stage);
					});
				if (!platformResult.Succeeded) {
					FNK_ERROR_TAG("Build", "{} build failed: {}", FunkeBuildProfile::PlatformDisplayName(c.TargetPlatform),
						platformResult.Error);
					const auto summary = platformResult.Error.substr(0, platformResult.Error.find_first_of("\r\n"));
	                c.Fail(std::string(FunkeBuildProfile::PlatformDisplayName(c.TargetPlatform)) + " build failed"
	                    + (summary.empty() ? "" : ": " + summary));
					return false;
				}
				std::error_code contentError;
				std::filesystem::remove_all(ToExtendedLengthPath(c.ContentDir), contentError);
				if (contentError) {
					c.Fail("Could not remove the staged game content: " + contentError.message());
					return false;
				}
				if (!c.BoltSources.empty()) {
	                std::filesystem::remove_all(ToExtendedLengthPath(c.OutDir / ".funke-bolt"), contentError);
	                if (contentError) {
	                    c.Fail("Could not remove staged Bolt compiler inputs: " + contentError.message());
	                    return false;
	                }
	            }
				std::filesystem::path artifactRelative = platformResult.Artifact.lexically_relative(c.OutDir);
				if (artifactRelative.empty() || *artifactRelative.begin() == "..") artifactRelative = platformResult.Artifact.filename();
				if (c.TargetPlatform == BuildPlatform::Web) {
					c.Outcome.WebEntryPath = Path::ToUtf8(c.FinalOutDir / artifactRelative);
					c.Outcome.WebPreviewScript = Path::ToUtf8(c.PlatformPackage->Builder.parent_path() / "preview.py");
				}
				FNK_INFO_TAG("Build", "{} artifact: {}", FunkeBuildProfile::PlatformDisplayName(c.TargetPlatform),
					Path::ToUtf8(c.FinalOutDir / artifactRelative));
			}
			return true;
		}
	}

	Result Build(Request request, const ProgressCallback& onProgress) {
		const auto buildStart = std::chrono::steady_clock::now();
		Result result;
		BuildContext c(request, result, onProgress);
		const bool staged = PrepareOutputDirectory(c)
			&& CheckPrerequisites(c)
			&& SnapshotProjectFile(c)
			&& StageAppIcon(c)
			&& SnapshotAssets(c)
			&& ResolvePackages(c)
			&& BuildScriptCore(c)
			&& BuildProjectPackages(c)
			&& CompileCSharpScripts(c)
			&& BuildEngineNativePackages(c)
			&& SelectRuntimeVariant(c)
			&& ProvideRuntimeBinaries(c)
			&& CompileNativeScripts(c)
			&& StageBoltRuntime(c)
			&& StageRuntimeBinaries(c)
			&& StageScriptingRuntime(c)
			&& StageLicenses(c)
			&& OptimizeSerializedAssets(c)
			&& StageFunkeAssets(c)
			&& StageUserAssemblies(c)
			&& CompileBoltScripts(c)
			&& StageNativePackages(c)
			&& TrimBundledDotNetRuntime(c)
			&& EmbedWindowsIcon(c)
			&& FinishStaging(c)
			&& RunPlatformBuilder(c);
		const auto finishSteps = [&] {
			result.Steps = c.Progress.Finish();
			for (const BuildStep& step : result.Steps) FNK_INFO_TAG("Build", "Step {:7.1f} s  {}", step.Seconds, step.Stage);
		};
		if (!staged) {
			finishSteps();
			return result;
		}

		c.Report(0.95f, "Finalizing");
		std::string publishError;
		if (!c.Staging->Publish(publishError)) {
			FNK_ERROR_TAG("Build", "Failed to publish staged output: {}", publishError);
			c.Fail("Build publish failed");
			finishSteps();
			return result;
		}
		float elapsed = std::chrono::duration<float>(std::chrono::steady_clock::now() - buildStart).count();
		FNK_INFO_TAG("Build", "Build completed in {:.2f}s -> {}", elapsed, result.OutputDirectory);
		c.Report(1.0f, "Build complete");
		finishSteps();

		result.Succeeded = true;
		result.Stage = "Build complete";
		return result;
	}

} // namespace Funke::GameBuilder
