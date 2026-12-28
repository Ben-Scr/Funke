#include "pch.hpp"
#include "WorkerBuild.hpp"

#include "Serialization/Json.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Hash.hpp"
#include "Utils/Process.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <system_error>

namespace Funke::Cli::WorkerBuild {

	namespace {
		// Passed as a file: wsl.exe would expand $ in arguments through the login shell.
		constexpr std::string_view k_WorkerScript = R"SH(#!/usr/bin/env bash
# Written by `funke build --worker`. probe <engine> | build <engine> <stage> <project> <id> <profile> <configuration> <verify>
set -uo pipefail
mode=$1; engine=${2/#\~/$HOME}
funke=
for candidate in "$engine/bin/Release-linux-x86_64/Funke-CLI/funke" "$engine/funke"; do
  [ -x "$candidate" ] && { funke=$candidate; break; }
done
if [ "$mode" = probe ]; then
  echo "os=$(uname -s)"
  echo "arch=$(uname -m)"
  [ -n "$funke" ] && echo "funke=$("$funke" --version 2>/dev/null | head -n 1)"
  command -v dotnet >/dev/null && echo "dotnet=$(cd / && dotnet --version 2>/dev/null)"
  command -v c++ >/dev/null && echo "compiler=$(c++ --version | head -n 1)"
  exit 0
fi
stage=$3; source=$4; id=$5; profile=$6; configuration=$7; verify=$8
flag=; [ "$configuration" = default ] || flag=--$configuration
work=${XDG_CACHE_HOME:-$HOME/.cache}/funke-worker/$id
rm -rf "$work"; mkdir -p "$work/project" "$work/out" || exit 20
cut -c67- "$stage/project.sha256" | tar -C "$source" --verbatim-files-from -T - -cf - | tar -C "$work/project" -xf - || { echo "error: the project could not be copied"; exit 21; }
(cd "$work/project" && sha256sum --quiet --check "$stage/project.sha256") || { echo "error: the copy differs from the project"; exit 22; }
"$funke" package build --project "$work/project" || exit 23
"$funke" build --json --project "$work/project" --profile "$profile" $flag --output "$work/out" > "$stage/build.json" || exit 24
if [ "$verify" = 1 ]; then
  executable=$(find "$work/out" -maxdepth 1 -type f -perm -u+x ! -name '*.so*' | head -n 1)
  command -v xvfb-run >/dev/null || { echo "error: --verify needs xvfb-run on the worker"; exit 25; }
  unset WAYLAND_DISPLAY
  # A software driver, so the check does not depend on the worker's GPU access.
  for icd in /usr/share/vulkan/icd.d/lvp_icd*.json; do [ -f "$icd" ] && export VK_DRIVER_FILES=$icd; done
  FUNKE_USER_DATA_ROOT="$work/user" FUNKE_LOG_FILE="$work/run.log" timeout 120 xvfb-run -a "$executable" --background --mute --prefs-profile=worker-check \
    --screenshot-at=2s --screenshot-dir="$work/shots" --quit-at=3s >/dev/null 2>&1
  code=$?
  cp "$work/run.log" "$stage/verify.log" 2>/dev/null
  shot=$(find "$work/shots" -name '*.png' 2>/dev/null | head -n 1)
  [ -n "$shot" ] && cp "$shot" "$stage/verify.png"
  { [ $code = 0 ] && [ -n "$shot" ]; } || { echo "error: the game did not run on the worker (exit code $code)"; exit 26; }
fi
(cd "$work/out" && find . -type f -print0 | sort -z | xargs -0 sha256sum) > "$stage/artifact.sha256" || exit 27
tar -C "$work/out" -czf "$stage/artifact.tar.gz" . || exit 27
sha256sum < "$stage/artifact.tar.gz" | cut -c1-64 > "$stage/archive.sha256"
rm -rf "$work"
)SH";

		std::string FirstLine(std::string_view text) {
			const size_t end = text.find_first_of("\r\n");
			return std::string(text.substr(0, end));
		}

		// "Funke 2026.1.0+commit.dirty.x (Linux x64 Release)" without the part that names the system.
		std::string EngineIdentity(std::string_view versionLine) {
			std::string text = FirstLine(versionLine);
			if (const size_t system = text.find(" ("); system != std::string::npos) text.resize(system);
			return text;
		}

		bool IsSkippedDirectory(const std::string& relative, const std::string& name) {
			static constexpr std::array<std::string_view, 10> k_AtRoot{
				"Library", "Builds", "bin", "obj", ".git", ".vs", ".funke", "Logs", "Temp", "Packages/Funke-ScriptCore" };
			if (std::ranges::find(k_AtRoot, relative) != k_AtRoot.end()) return true;
			// Build trees of packages and native scripts belong to the system that made them.
			const bool generated = relative.starts_with("Packages/") || relative.starts_with("NativeScripts/");
			return generated && (name == "bin" || name == "obj" || name == ".git" || name.starts_with("build"));
		}

		bool WriteText(const std::filesystem::path& path, std::string_view text) {
			return File::WriteAllText(Path::ToUtf8(path), std::string(text));
		}

		std::string ReadText(const std::filesystem::path& path) {
			std::ifstream in(path, std::ios::binary);
			return { std::istreambuf_iterator<char>(in), {} };
		}

		std::vector<std::string> Command(const Worker& worker, std::vector<std::string> arguments) {
			std::vector<std::string> command{ "wsl.exe" };
			if (!worker.Distribution.empty()) command.insert(command.end(), { "-d", worker.Distribution });
			command.push_back("--exec");
			command.insert(command.end(), std::make_move_iterator(arguments.begin()), std::make_move_iterator(arguments.end()));
			return command;
		}

		std::optional<std::string> WorkerPath(const Worker& worker, const std::filesystem::path& path) {
			// Forward slashes: WSL's argument handling eats backslashes.
			const Process::Result result = Process::Run(Command(worker, { "wslpath", "-a", Path::ToUtf8(path.generic_wstring()) }), {}, std::chrono::minutes(2));
			std::string line = FirstLine(result.Output);
			if (!result.Succeeded() || !line.starts_with('/')) return std::nullopt;
			return line;
		}

		std::string StepError(int exitCode) {
			switch (exitCode) {
			case 20: return "the worker could not create its work folder";
			case 21: case 22: return "the project did not arrive unchanged on the worker";
			case 23: return "the project's packages did not build on the worker";
			case 24: return "the build failed on the worker";
			case 25: return "--verify needs xvfb-run on the worker";
			case 26: return "the game was built but did not run on the worker";
			case 27: return "the worker could not pack the result";
			default: return "the worker stopped with exit code " + std::to_string(exitCode);
			}
		}

		struct TemporaryDirectory {
			std::filesystem::path Value;
			~TemporaryDirectory() {
				std::error_code ignored;
				if (!Value.empty()) std::filesystem::remove_all(Value, ignored);
			}
		};
	}

	std::optional<Worker> Parse(std::string_view spec, std::string& outError) {
		if (spec == "wsl") return Worker{};
		if (spec.starts_with("wsl:") && spec.size() > 4) return Worker{ std::string(spec.substr(4)) };
		outError = "unsupported worker '" + std::string(spec) + "'. The only one is wsl or wsl:<distribution>, which builds Linux games on Windows.";
		return std::nullopt;
	}

	Probe ParseProbe(std::string_view output) {
		Probe probe;
		while (!output.empty()) {
			const size_t end = output.find('\n');
			std::string_view line = output.substr(0, end);
			output.remove_prefix(end == std::string_view::npos ? output.size() : end + 1);
			if (line.ends_with('\r')) line.remove_suffix(1);
			const size_t equals = line.find('=');
			if (equals == std::string_view::npos) continue;
			const std::string_view key = line.substr(0, equals);
			const std::string value(line.substr(equals + 1));
			if (key == "os") probe.Os = value;
			else if (key == "arch") probe.Arch = value;
			else if (key == "funke") probe.Funke = value;
			else if (key == "dotnet") probe.Dotnet = value;
			else if (key == "compiler") probe.Compiler = value;
		}
		return probe;
	}

	std::string BlockedReason(const Probe& probe, std::string_view hostFunke, bool acceptOtherEngine) {
		if (probe.Os != "Linux") return "the worker did not answer as a Linux system";
		if (probe.Arch != "x86_64") return "the worker is " + probe.Arch + ", but Funke builds Linux games for x86_64 only";
		if (probe.Funke.empty()) return "there is no built Funke on the worker. Name its folder with --worker-engine <path>";
		if (probe.Dotnet.empty()) return "the worker has no .NET SDK (dotnet)";
		if (probe.Compiler.empty()) return "the worker has no C++ compiler (c++)";
		const std::string host = EngineIdentity(hostFunke), worker = EngineIdentity(probe.Funke);
		if (host != worker && !acceptOtherEngine) {
			return "the worker runs another engine build.\n  here:   " + host + "\n  worker: " + worker
				+ "\nBuild the same sources there, or pass --worker-accept-engine to use it anyway";
		}
		return {};
	}

	bool CollectProject(const std::filesystem::path& root, std::vector<ProjectFile>& outFiles, std::string& outError) {
		outFiles.clear();
		std::error_code error;
		std::filesystem::recursive_directory_iterator iterator(root, error), end;
		for (; !error && iterator != end; iterator.increment(error)) {
			const std::string relative = Path::ToUtf8(iterator->path().lexically_relative(root).generic_wstring());
			if (iterator->is_directory(error)) {
				if (IsSkippedDirectory(relative, Path::ToUtf8(iterator->path().filename()))) iterator.disable_recursion_pending();
				continue;
			}
			if (!iterator->is_regular_file(error)) continue;
			if (relative.find_first_of("\n\r") != std::string::npos) {
				outError = "a file name contains a line break: " + relative;
				return false;
			}
			std::string hash, hashError;
			if (!Hash::Sha256OfFile(iterator->path(), hash, hashError)) {
				outError = "cannot read " + relative + ": " + hashError;
				return false;
			}
			outFiles.push_back({ relative, hash });
		}
		if (error) {
			outError = "cannot list the project: " + error.message();
			return false;
		}
		std::ranges::sort(outFiles, {}, &ProjectFile::RelativePath);
		return true;
	}

	std::string FormatManifest(const std::vector<ProjectFile>& files) {
		std::string text;
		for (const ProjectFile& file : files) text += file.Sha256 + "  " + file.RelativePath + "\n";
		return text;
	}

	Result Run(const Request& request) {
		Result result;
		const auto blocked = [&](std::string message) {
			result.Blocked = true;
			result.Message = std::move(message);
			return result;
		};
		const auto failed = [&](std::string message) {
			result.Message = std::move(message);
			return result;
		};
#if !defined(FNK_PLATFORM_WINDOWS)
		return blocked("a WSL worker needs a Windows host");
#else
		_putenv_s("WSL_UTF8", "1"); // its own messages are UTF-16 otherwise

		std::error_code error;
		TemporaryDirectory stage{ std::filesystem::temp_directory_path(error)
			/ ("funke-worker-" + std::to_string(std::chrono::system_clock::now().time_since_epoch().count())) };
		if (!std::filesystem::create_directories(stage.Value, error)) return failed("cannot create " + Path::ToUtf8(stage.Value));
		if (!WriteText(stage.Value / "worker.sh", k_WorkerScript)) return failed("cannot write to " + Path::ToUtf8(stage.Value));

		const std::optional<std::string> workerStage = WorkerPath(request.Target, stage.Value);
		const std::optional<std::string> workerProject = WorkerPath(request.Target, request.ProjectRoot);
		if (!workerStage || !workerProject) {
			return blocked("WSL" + (request.Target.Distribution.empty() ? std::string() : " distribution '" + request.Target.Distribution + "'")
				+ " is not available. `wsl -l -v` lists the installed ones");
		}
		const std::string engine = request.WorkerEngine.empty() ? "~/Funke" : request.WorkerEngine;
		const std::string script = *workerStage + "/worker.sh";
		const Process::Result probed = Process::Run(Command(request.Target, { "bash", script, "probe", engine }), {}, std::chrono::minutes(2));
		const Probe probe = ParseProbe(probed.Output);
		if (const std::string reason = BlockedReason(probe, request.HostFunke, request.AcceptOtherEngine); !reason.empty()) return blocked(reason);

		std::vector<ProjectFile> files;
		std::string collectError;
		if (!CollectProject(request.ProjectRoot, files, collectError)) return failed(collectError);
		const std::string manifest = FormatManifest(files);
		const std::string projectHash = Hash::Sha256OfBytes(manifest.data(), manifest.size());
		if (!WriteText(stage.Value / "project.sha256", manifest)) return failed("cannot write the project manifest");

		const auto start = std::chrono::steady_clock::now();
		const std::string id = projectHash.substr(0, 16) + "-" + Path::ToUtf8(stage.Value.filename());
		// The build log goes to stderr, so --json output stays parseable.
		const Process::Result built = Process::Run(Command(request.Target, { "bash", script, "build", engine, *workerStage, *workerProject, id,
			request.ProfileName, request.Configuration, request.Verify ? "1" : "0" }), {}, std::chrono::hours(2),
			[](std::string_view chunk) { std::fwrite(chunk.data(), 1, chunk.size(), stderr); });
		const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		std::filesystem::create_directories(request.OutputDirectory, error);
		if (request.Verify) {
			for (const char* name : { "verify.log", "verify.png" })
				std::filesystem::copy_file(stage.Value / name, request.OutputDirectory / name, std::filesystem::copy_options::overwrite_existing, error);
		}
		Json::Value build;
		const bool hasReport = Json::TryParse(ReadText(stage.Value / "build.json"), build) && build.IsObject();
		if (!built.Succeeded()) {
			if (hasReport && built.ExitCode == 24) {
				const auto* reason = build.FindMember("stage");
				if (reason) return failed(StepError(24) + ": " + reason->AsStringOr());
			}
			return failed(built.TimedOut ? "the worker did not finish within two hours" : StepError(built.ExitCode));
		}

		std::string archiveHash, hashError;
		if (!Hash::Sha256OfFile(stage.Value / "artifact.tar.gz", archiveHash, hashError)
			|| archiveHash != FirstLine(ReadText(stage.Value / "archive.sha256"))) return failed("the result did not arrive unchanged from the worker");

		// Kept packed: Windows drives cannot hold the execute permission of the game's binary.
		const std::filesystem::path archive = request.OutputDirectory / Path::FromUtf8(request.ProjectName + "-linux-x86_64.tar.gz");
		const std::filesystem::path report = request.OutputDirectory / "worker-build.json";
		std::filesystem::copy_file(stage.Value / "artifact.tar.gz", archive, std::filesystem::copy_options::overwrite_existing, error);
		if (error) return failed("cannot write " + Path::ToUtf8(archive) + ": " + error.message());

		Json::Value root = Json::Value::MakeObject();
		root.AddMember("schemaVersion", 1);
		if (hasReport) root.AddMember("build", std::move(build));
		Json::Value target = Json::Value::MakeObject();
		target.AddMember("os", std::string("linux"));
		target.AddMember("architecture", std::string("x86_64"));
		target.AddMember("profile", request.ProfileName);
		target.AddMember("configuration", request.Configuration);
		root.AddMember("target", std::move(target));
		Json::Value worker = Json::Value::MakeObject();
		worker.AddMember("kind", std::string("wsl"));
		worker.AddMember("distribution", request.Target.Distribution.empty() ? std::string("(default)") : request.Target.Distribution);
		worker.AddMember("engine", FirstLine(probe.Funke));
		worker.AddMember("dotnet", probe.Dotnet);
		worker.AddMember("compiler", probe.Compiler);
		root.AddMember("worker", std::move(worker));
		root.AddMember("hostEngine", FirstLine(request.HostFunke));
		root.AddMember("sameEngine", EngineIdentity(request.HostFunke) == EngineIdentity(probe.Funke));
		root.AddMember("projectFiles", static_cast<int>(files.size()));
		root.AddMember("projectSha256", projectHash);
		root.AddMember("archive", Path::ToUtf8(archive.filename()));
		root.AddMember("archiveSha256", archiveHash);
		root.AddMember("ranOnTarget", request.Verify);
		root.AddMember("seconds", seconds);
		// One line per shipped file, as `sha256sum --check` reads them after unpacking.
		if (!WriteText(report, Json::Stringify(root, true) + "\n")
			|| !WriteText(request.OutputDirectory / "artifact.sha256", ReadText(stage.Value / "artifact.sha256"))) return failed("cannot write the build report");
		result.Succeeded = true;
		result.Archive = archive;
		result.Report = report;
		return result;
#endif
	}

} // namespace Funke::Cli::WorkerBuild
