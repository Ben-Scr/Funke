#include "pch.hpp"
#include "Commands.hpp"
#include "Commands/CommandHelpers.hpp"
#include "Commands/WorkerBuild.hpp"

#include "Build/GameBuilder.hpp"
#include "Core/Engine.hpp"
#include "Project/BuildPlatformSupport.hpp"
#include "Project/FunkeBuildProfile.hpp"
#include "Project/FunkeProject.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Process.hpp"

#include <filesystem>

namespace Funke::Cli {

	namespace {
		bool ParsePlatform(std::string_view value, BuildPlatform& outPlatform) {
			const std::string lower = ToLower(value);
			for (BuildPlatform platform : FunkeBuildProfile::AllPlatforms()) {
				if (lower == ToLower(FunkeBuildProfile::PlatformToString(platform))) {
					outPlatform = platform;
					return true;
				}
			}
			// PlatformFromString maps anything unknown to Windows, so only trust its aliases.
			if (lower == "win" || lower == "windowsdesktop" || lower == "osx" || lower == "mac" || lower == "html5"
				|| lower == "webassembly") {
				outPlatform = FunkeBuildProfile::PlatformFromString(value);
				return true;
			}
			return false;
		}
	}

	namespace {
		struct WorkerOptions {
			std::optional<std::string> Spec, Engine;
			bool AcceptOtherEngine = false;
			bool Verify = false;
		};

		int RunWorkerBuild(FunkeProject& project, const std::string& profileName, BuildPlatform platform, const std::string& configuration,
			const std::optional<std::string>& output, const WorkerOptions& options) {
			std::string error;
			const std::optional<WorkerBuild::Worker> worker = WorkerBuild::Parse(*options.Spec, error);
			if (!worker) return Fail(error, k_ExitUsage);
			if (platform != BuildPlatform::Linux) {
				return Fail(std::string("a WSL worker builds Linux games, not ") + FunkeBuildProfile::PlatformToString(platform)
					+ ". Choose the target with --platform Linux", k_ExitUsage);
			}
			WorkerBuild::Request request;
			request.Target = *worker;
			request.WorkerEngine = options.Engine.value_or("");
			request.ProjectRoot = Path::FromUtf8(project.RootDirectory);
			request.ProjectName = project.Name;
			request.ProfileName = profileName;
			request.Configuration = configuration;
			std::error_code ignored;
			request.OutputDirectory = std::filesystem::absolute(Path::FromUtf8(output ? *output : GameBuilder::DefaultOutputDirectory(project, profileName)), ignored);
			request.HostFunke = std::string(Engine::GetVersionLong());
			request.AcceptOtherEngine = options.AcceptOtherEngine;
			request.Verify = options.Verify;
			Note("Building " + project.Name + " (" + profileName + ", Linux" + (configuration == "default" ? std::string() : ", " + configuration) + ") on worker " + *options.Spec);
			const WorkerBuild::Result result = WorkerBuild::Run(request);
			if (Options().Json) {
				Out(std::string("{\"succeeded\":") + (result.Succeeded ? "true" : "false")
					+ ",\"blocked\":" + (result.Blocked ? "true" : "false")
					+ ",\"message\":" + JsonQuote(result.Message)
					+ ",\"archive\":" + JsonQuote(Path::ToUtf8(result.Archive))
					+ ",\"report\":" + JsonQuote(Path::ToUtf8(result.Report)) + "}");
			}
			if (!result.Succeeded) return Fail((result.Blocked ? "blocked: " : "build failed: ") + result.Message);
			if (!Options().Json) Out(Path::ToUtf8(result.Archive));
			return k_ExitOk;
		}
	}

	int RunBuild(Args& args) {
		std::string error;
		FunkeProject* project = OpenProject(args, error);
		const bool release = args.Flag("release");
		const bool development = args.Flag("development");
		const bool debug = args.Flag("debug");
		const std::optional<std::string> platformOption = args.Option("platform");
		const std::optional<std::string> profileOption = args.Option("profile");
		const std::optional<std::string> outputOption = args.Option("output", "o");
		const bool runAfter = args.Flag("run");
		const bool exactModules = args.Flag("exact-modules");
		WorkerOptions worker;
		worker.Spec = args.Option("worker");
		worker.Engine = args.Option("worker-engine");
		worker.AcceptOtherEngine = args.Flag("worker-accept-engine");
		worker.Verify = args.Flag("verify");
		if (!args.Finish(error)) return Fail(error, k_ExitUsage);
		if (!project) return Fail(error);
		if (int(release) + int(development) + int(debug) > 1) {
			return Fail("--debug, --development and --release are exclusive", k_ExitUsage);
		}

		if (!worker.Spec && (worker.Engine || worker.AcceptOtherEngine || worker.Verify)) {
			return Fail("--worker-engine, --worker-accept-engine and --verify belong to --worker", k_ExitUsage);
		}
		if (worker.Spec && (runAfter || exactModules)) return Fail("--run and --exact-modules do not work with --worker", k_ExitUsage);

		std::optional<BuildPlatform> platform;
		if (platformOption) {
			BuildPlatform parsed{};
			if (!ParsePlatform(*platformOption, parsed)) {
				return Fail("unknown platform '" + *platformOption + "' (Windows, Linux, MacOS, Android, iOS, visionOS, Web)", k_ExitUsage);
			}
			platform = parsed;
		}

		const std::string profileName = GameBuilder::ResolveProfileName(*project, profileOption.value_or(""), platform, error);
		if (profileName.empty()) return Fail(error);

		if (worker.Spec) {
			const FunkeBuildProfile profile = FunkeBuildProfile::Load(Path::ToUtf8(
				Path::FromUtf8(project->GetBuildProfilesDirectory()) / Path::FromUtf8(profileName + std::string(FunkeBuildProfile::FileExtension))));
			return RunWorkerBuild(*project, profileName, profile.Platform, release ? "release" : debug ? "debug" : development ? "development" : "default", outputOption, worker);
		}

		// Overrides live in the in-memory project only; GameBuilder stamps them into the shipped project.json.
		project->ActiveBuildProfileName = profileName;

		GameBuilder::Request request;
		request.RequireExactModules = exactModules;
		if (release) request.ConfigurationOverride = FunkeProject::BuildProfile::Release;
		if (development) request.ConfigurationOverride = FunkeProject::BuildProfile::Development;
		if (debug) request.ConfigurationOverride = FunkeProject::BuildProfile::Debug;
		if (!GameBuilder::Prepare(*project, request, error)) return Fail(error);
		std::error_code fsError;
		request.OutputDirectory = Path::ToUtf8(std::filesystem::absolute(Path::FromUtf8(outputOption
			? *outputOption : GameBuilder::DefaultOutputDirectory(*project, profileName)), fsError));

		const char* configuration = FunkeProject::BuildProfileToString(request.Project.ActiveBuildProfile);
		Note("Building " + project->Name + " (" + profileName + ", " + FunkeBuildProfile::PlatformToString(request.Platform)
			+ ", " + configuration + ")");
		int lastPercent = -1;
		std::string lastStage;
		const GameBuilder::Result result = GameBuilder::Build(std::move(request), [&](float progress, std::string_view stage) {
			const int percent = static_cast<int>(progress * 100.0f);
			if (percent == lastPercent && stage == lastStage && progress < 1.0f) return;
			lastPercent = percent;
			lastStage = stage;
			NoteProgress(progress, stage);
		});

		if (Options().Json) {
			Out(std::string("{\"succeeded\":") + (result.Succeeded ? "true" : "false")
				+ ",\"runtimeVariant\":" + JsonQuote(result.RuntimeVariant)
				+ ",\"fullRuntimeFallback\":" + (result.FullRuntimeFallback ? "true" : "false")
				+ ",\"dotNetTrimStatus\":" + JsonQuote(result.DotNetTrimStatus)
				+ ",\"dotNetTrimError\":" + JsonQuote(result.DotNetTrimError)
				+ ",\"frameworkBytesBefore\":" + std::to_string(result.FrameworkBytesBefore)
				+ ",\"frameworkBytesAfter\":" + std::to_string(result.FrameworkBytesAfter)
				+ ",\"stage\":" + JsonQuote(result.Stage)
				+ ",\"profile\":" + JsonQuote(profileName)
				+ ",\"configuration\":" + JsonQuote(configuration)
				+ ",\"output\":" + JsonQuote(result.OutputDirectory)
				+ ",\"executable\":" + JsonQuote(result.ExecutablePath) + "}");
		}
		if (!result.Succeeded) return Fail("build failed: " + result.Stage + " (run with --verbose for the full log)");
		if (!Options().Json) Out(result.ExecutablePath.empty() ? result.OutputDirectory : result.ExecutablePath);

		if (runAfter) {
			if (result.ExecutablePath.empty()) return Fail("--run only works for host desktop builds");
			const std::filesystem::path executable = Path::FromUtf8(result.ExecutablePath);
			unsigned long gamePid = 0;
			std::string loaderError;
			if (!Process::LaunchDetachedChecked({ result.ExecutablePath }, executable.parent_path(), gamePid, loaderError)) {
				return Fail("could not start " + result.ExecutablePath + (loaderError.empty() ? std::string() : ": " + loaderError));
			}
		}
		return k_ExitOk;
	}

} // namespace Funke::Cli
