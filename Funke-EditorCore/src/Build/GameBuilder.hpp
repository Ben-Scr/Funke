#pragma once
#include "Project/FunkeBuildProfile.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/EngineSdk.hpp"
#include "Project/PlatformPackages.hpp"
#include "Serialization/SceneSerializer.hpp"

#include <chrono>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Funke::GameBuilder {

	// The game build pipeline shared by the editor's Build panel and the `funke` CLI. Pure filesystem and
	// process work: no ImGui, no GPU, no loaded scenes — callers save their own dirty state first.

	using ProgressCallback = std::function<void(float progress, std::string_view stage)>;

	struct BuildStep {
		std::string Stage;
		double Seconds = 0.0;
	};

	// Passes progress on without ever letting it fall, and measures how long each stage took.
	class ProgressTracker {
	public:
		explicit ProgressTracker(ProgressCallback callback) : m_Callback(std::move(callback)) {}

		void Report(float progress, std::string_view stage);
		float Current() const { return m_Progress; }
		// Ends the running stage; later calls change nothing until the next Report.
		const std::vector<BuildStep>& Finish();

	private:
		ProgressCallback m_Callback;
		std::vector<BuildStep> m_Steps;
		std::chrono::steady_clock::time_point m_StageStart{};
		float m_Progress = 0.0f;
		bool m_Running = false;
	};

	struct Request {
		// Snapshot; its StartupScene, ActiveBuildProfile and ActiveRenderBackend are written into the
		// shipped project.json, so the on-disk file needs no save for one-off overrides.
		FunkeProject Project;
		std::string OutputDirectory;
		BuildPlatform Platform = BuildPlatform::Windows;
		std::optional<PlatformPackageInfo> PlatformPackage;
		std::vector<std::pair<std::string, std::string>> PlatformOptions;
		bool BundleDotNetRuntime = true;
		bool TrimDotNetRuntime = true;
		bool RequireExactModules = false;
		bool BundleAssets = false;
		bool CompressAssetBundles = false;
		AssetBundleCompression BundleCompression = AssetBundleCompression::LZ4;
		// Set before Prepare (CLI --debug/--development/--release); wins over the profile's "configuration".
		std::optional<FunkeProject::BuildProfile> ConfigurationOverride;
	};

	struct Result {
		bool Succeeded = false;
		bool FullRuntimeFallback = false;
		std::string RuntimeVariant;
		std::string DotNetTrimStatus = "notRequested";
		std::string DotNetTrimError;
		uint64_t FrameworkBytesBefore = 0;
		uint64_t FrameworkBytesAfter = 0;
		// Failure reason, or "Build complete".
		std::string Stage;
		std::string OutputDirectory;
		// Host-desktop builds only.
		std::string ExecutablePath;
		std::string WebEntryPath;
		std::string WebPreviewScript;
		std::vector<BuildStep> Steps;
	};

	// Every .build profile of the project, sorted by name.
	std::vector<FunkeBuildProfile> LoadProfiles(const FunkeProject& project);

	// Empty `requested` picks the project's active profile, else the first profile for `platform`
	// (host desktop when unset). With both set the profile must target `platform`. Empty on failure.
	std::string ResolveProfileName(const FunkeProject& project, std::string_view requested,
		std::optional<BuildPlatform> platform, std::string& outError);

	// Validates the project's active profile and build scenes and fills `outRequest` (output directory
	// excluded). Sets project.StartupScene; never saves or changes the editor's rendering backend.
	// The profile's rendering backend, configuration, defines and test switches land in outRequest.Project only.
	bool Prepare(FunkeProject& project, Request& outRequest, std::string& outError);

	Result Build(Request request, const ProgressCallback& onProgress = {});
	bool BundleStagedAssets(const std::filesystem::path& contentDirectory, AssetBundleCompression compression, std::string& error);

	// Replaces engine_sha256 = fromSha256 with toSha256 in every engine_cpp .funkeabi sidecar under packagesDir.
	// Sidecars naming another engine keep their hash so the runtime still refuses them. -1 on a write failure.
	int RestampNativePackageEngineHash(const std::filesystem::path& packagesDir, std::string_view fromSha256,
		std::string_view toSha256, std::string& outError);

	// Runs codesign with the given arguments (no "codesign" prefix); false + output on failure.
	using CodesignRunner = std::function<bool(const std::vector<std::string>& arguments, std::string& outOutput)>;

	// Ad-hoc signs a macOS bundle without breaking the packages' engine fingerprint: --deep signing rewrites
	// Contents/MacOS/libFunke-Engine.dylib, so the Contents/Resources/Packages sidecars are restamped with the signed
	// engine's hash afterwards and a shallow re-sign seals them without touching nested code again.
	// Signing failures are warnings (the bundle still runs on Intel); false only when a sidecar can't be written.
	bool SignMacBundleAndStampPackages(const std::filesystem::path& bundle, const CodesignRunner& codesign,
		std::string& outError);

	struct InstalledRuntime {
		std::filesystem::path Directory;
		std::string Variant;
		std::string Error;
		bool Succeeded() const { return !Directory.empty() && Error.empty(); }
	};

	InstalledRuntime SelectInstalledRuntime(const EngineSdk::Installation& installation,
		FunkeProject::BuildProfile profile, std::string_view preferredVariant = {}, bool requireExactModules = false);

	// Default output folder: <project>/Builds/<profile>.
	std::string DefaultOutputDirectory(const FunkeProject& project, std::string_view profileName);

	bool IsSerializedAssetPath(const std::filesystem::path& path);
	SceneSerializationFormat ToSceneSerializationFormat(FunkeProject::ProjectAssetSerializationFormat format);

	// Rewrites every .scene/.prefab/.dataasset under rootDir in `format`. onProgress(done, total, fileName)
	// runs before each file and once at the end with done == total. Returns the converted count.
	int ConvertSerializedAssets(const std::filesystem::path& rootDir, SceneSerializationFormat format,
		const std::function<void(int, int, const std::string&)>& onProgress = {},
		std::string* failureMessage = nullptr, std::vector<std::string>* completed = nullptr);

} // namespace Funke::GameBuilder
