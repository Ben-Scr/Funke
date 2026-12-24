#include <doctest/doctest.h>

#include "Packages/PackageLock.hpp"
#include "Packages/PackageLockRestore.hpp"
#include "Packages/PackageManifest.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Utils/Process.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

using namespace Funke;

namespace {

	struct TempRoot {
		std::filesystem::path Root;
		TempRoot() {
			Root = std::filesystem::temp_directory_path()
				/ ("funke-lock-restore-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			std::filesystem::create_directories(Root);
		}
		~TempRoot() { std::error_code ec; std::filesystem::remove_all(Root, ec); }
	};

	void WriteText(const std::filesystem::path& path, const std::string& text) {
		std::filesystem::create_directories(path.parent_path());
		std::ofstream file(path, std::ios::binary);
		file << text;
	}

	std::string ManifestText(const char* name, const char* version) {
		return std::string("return { name = \"") + name + "\", version = \"" + version + "\" }\n";
	}

	Process::Result Git(const std::filesystem::path& directory, std::vector<std::string> args) {
		std::vector<std::string> command{ "git", "-c", "user.name=Funke Test", "-c", "user.email=test@example.invalid",
			"-c", "init.defaultBranch=main", "-c", "core.autocrlf=false", "-C", Path::ToUtf8(directory) };
		command.insert(command.end(), args.begin(), args.end());
		return Process::Run(command, {}, std::chrono::minutes(1));
	}

	std::string Head(const std::filesystem::path& directory) {
		std::string commit;
		std::string ref;
		PackageLockSources::ReadGitCheckout(directory, commit, ref);
		return commit;
	}

	std::string FileUrl(const std::filesystem::path& path) {
		std::string text = Path::ToUtf8(path.generic_u8string());
		return text.starts_with("/") ? "file://" + text : "file:///" + text;
	}

	// A bare repository whose main branch holds Probe.Git 1.0.0 (FirstCommit), then 1.1.0 (HeadCommit).
	struct GitFixture {
		TempRoot Temp;
		std::filesystem::path Bare = Temp.Root / "remote" / "probe.git";
		std::filesystem::path Work = Temp.Root / "work";
		std::filesystem::path Project = Temp.Root / "project";
		std::filesystem::path Packages = Project / "Packages";
		std::string Url;
		std::string FirstCommit;
		std::string HeadCommit;
		std::string Failure = "unexpected commit ids";
		bool Ready = false;
		bool HasGit = false;

		GitFixture() {
			// An Application shut down by an earlier test case leaves Process cancelled, so git would never run.
			Process::ResetCancellation();
			std::filesystem::create_directories(Packages);
			HasGit = Process::Run({ "git", "--version" }, {}, std::chrono::seconds(30)).Succeeded();
			if (!HasGit) return;
			std::filesystem::create_directories(Bare);
			std::filesystem::create_directories(Work);
			if (!Step(Bare, { "init", "-q", "--bare" }) || !Step(Work, { "init", "-q" })) return;
			Url = FileUrl(Bare);
			WriteText(Work / "funke-package.lua", ManifestText("Probe.Git", "1.0.0"));
			WriteText(Work / "Scripts" / "Probe.cs", "// v1\n");
			if (!Commit("v1")) return;
			FirstCommit = Head(Work);
			WriteText(Work / "funke-package.lua", ManifestText("Probe.Git", "1.1.0"));
			WriteText(Work / "Scripts" / "Probe.cs", "// v2\n");
			if (!Commit("v2")) return;
			HeadCommit = Head(Work);
			Ready = PackageLockSources::IsCommitId(FirstCommit) && PackageLockSources::IsCommitId(HeadCommit) && FirstCommit != HeadCommit;
		}

		bool Step(const std::filesystem::path& directory, const std::vector<std::string>& args) {
			const Process::Result result = Git(directory, args);
			if (!result.Succeeded())
				Failure = "git " + args.front() + " exited with " + std::to_string(result.ExitCode) + (result.TimedOut ? " (timed out)" : "")
					+ (result.Cancelled ? " (cancelled)" : "") + ": " + result.Output;
			return result.Succeeded();
		}

		bool Commit(const char* message) {
			return Step(Work, { "add", "-A" }) && Step(Work, { "commit", "-q", "-m", message })
				&& Step(Work, { "push", "-q", "--force", Url, "HEAD:refs/heads/main" });
		}

		PackageLockEntry Locked(const std::string& commit, const char* version = "1.0.0") const {
			PackageLockEntry entry;
			entry.Name = "Probe.Git";
			entry.Version = version;
			entry.Source = "git";
			entry.Url = Url;
			entry.Commit = commit;
			entry.Ref = "main";
			return entry;
		}

		bool NothingInstalled() const {
			std::error_code ec;
			const bool packagesEmpty = std::filesystem::is_empty(Packages, ec);
			const bool noStaging = !std::filesystem::exists(Project / ".funke" / "restore-staging", ec)
				|| std::filesystem::is_empty(Project / ".funke" / "restore-staging", ec);
			return packagesEmpty && noStaging;
		}
	};

	PackageManifest InstalledManifest(const std::filesystem::path& directory) {
		PackageManifest manifest;
		PackageManifest::TryLoad(Path::ToUtf8(directory), manifest);
		return manifest;
	}

}

TEST_CASE("Package lock keeps git commits and local hashes and never stores URL credentials") {
	TempRoot temp;
	PackageLock lock;
	PackageLockEntry git{ "Probe.Git", "1.0.0", "git", "https://user:s3cret@example.invalid/owner/probe.git", "", {} };
	git.Commit = std::string(40, 'a');
	git.Ref = "main";
	PackageLockEntry local{ "Probe.Local", "2.0.0", "local", "", "", {} };
	local.Path = "../Shared/Probe.Local";
	local.ContentSha256 = std::string(64, 'b');
	lock.Upsert(git);
	lock.Upsert(local);
	REQUIRE(lock.Save(Path::ToUtf8(temp.Root)));

	const std::string text = File::ReadAllText(PackageLock::GetPath(Path::ToUtf8(temp.Root)));
	CHECK(text.find("s3cret") == std::string::npos);
	CHECK(text.find("user@") == std::string::npos);

	PackageLock loaded;
	std::string error;
	REQUIRE_MESSAGE(PackageLock::TryLoad(Path::ToUtf8(temp.Root), loaded, &error), error);
	CHECK(loaded.Find("Probe.Git")->Url == "https://example.invalid/owner/probe.git");
	CHECK(loaded.Find("Probe.Git")->Commit == std::string(40, 'a'));
	CHECK(loaded.Find("Probe.Git")->Ref == "main");
	CHECK(loaded.Find("Probe.Local")->Path == "../Shared/Probe.Local");
	CHECK(loaded.Find("Probe.Local")->ContentSha256 == std::string(64, 'b'));

	CHECK(PackageLockSources::StripCredentials("https://ghp_token@github.com/o/r.git") == "https://github.com/o/r.git");
	CHECK(PackageLockSources::StripCredentials("git@github.com:o/r.git") == "git@github.com:o/r.git");
	CHECK(PackageLockSources::StripCredentials("ssh://git@host/o/r.git") == "ssh://git@host/o/r.git");
	CHECK(PackageLockSources::StripCredentials("ssh://git:pw@host/o/r.git") == "ssh://host/o/r.git");
	CHECK_FALSE(PackageLockSources::IsAllowedGitUrl("ext::sh -c touch% /tmp/x"));
	CHECK_FALSE(PackageLockSources::IsAllowedGitUrl("--upload-pack=evil"));

	// A version-1 lock written before commits were recorded still loads; its git entry is reported, not guessed.
	WriteText(temp.Root / "packages-lock.json",
		"{ \"lockVersion\": 1, \"engineVersion\": \"2026.1.0\", \"packages\": { \"Probe.Old\": "
		"{ \"version\": \"1.0.0\", \"source\": \"git\", \"url\": \"https://example.invalid/o/old.git\", \"dependencies\": [] },"
		" \"Probe.OldLocal\": { \"version\": \"1.0.0\", \"source\": \"local\", \"dependencies\": [] } } }\n");
	REQUIRE_MESSAGE(PackageLock::TryLoad(Path::ToUtf8(temp.Root), loaded, &error), error);
	const auto oldGit = PackageLockSources::Describe(*loaded.Find("Probe.Old"), temp.Root);
	CHECK_FALSE(oldGit.Restorable);
	CHECK(oldGit.Text.find("names no commit") != std::string::npos);
	const auto oldLocal = PackageLockSources::Describe(*loaded.Find("Probe.OldLocal"), temp.Root);
	CHECK_FALSE(oldLocal.Restorable);
	CHECK(oldLocal.Text.find("Packages/Probe.OldLocal") != std::string::npos);
}

TEST_CASE("Locked git package restores the pinned commit in a fresh checkout") {
	GitFixture fixture;
	if (!fixture.HasGit) {
		MESSAGE("skipped: git is not on PATH for this test process");
		return;
	}
	REQUIRE_MESSAGE(fixture.Ready, "could not create the local git fixture repository: ", fixture.Failure);

	const PackageLockEntry locked = fixture.Locked(fixture.FirstCommit);
	CHECK(PackageLockSources::Describe(locked, fixture.Project).Restorable);
	const LockedSourceRestoreResult result = RestoreLockedSources({ locked }, fixture.Project, fixture.Packages);
	REQUIRE_MESSAGE(result.Success, result.Error);
	REQUIRE(result.InstalledFolders.size() == 1);

	// The branch moved on to 1.1.0; the restore still lands on the locked commit and version.
	const std::filesystem::path installed = fixture.Packages / "Probe.Git";
	CHECK(Head(installed) == fixture.FirstCommit);
	CHECK(InstalledManifest(installed).VersionText == "1.0.0");
	// The machine's core.autocrlf may turn the line ending into CRLF on checkout.
	CHECK(File::ReadAllText(Path::ToUtf8(installed / "Scripts" / "Probe.cs")).starts_with("// v1"));
	REQUIRE(result.LockHints.size() == 1);
	CHECK(result.LockHints[0].Commit == fixture.FirstCommit);

	// Recording the restored package pins the same commit again, so lock -> restore -> lock is stable.
	PackageLockEntry recorded;
	REQUIRE(PackageLockSources::MakeGitEntry("Probe.Git", "1.0.0", fixture.Url, installed, recorded));
	CHECK(recorded.Commit == fixture.FirstCommit);

	// A second fresh checkout gets byte-identical contents.
	const std::filesystem::path otherProject = fixture.Temp.Root / "project2";
	const LockedSourceRestoreResult again = RestoreLockedSources({ locked }, otherProject, otherProject / "Packages");
	REQUIRE_MESSAGE(again.Success, again.Error);
	std::string first;
	std::string second;
	REQUIRE(PackageLockSources::ComputeContentSha256(installed, first));
	REQUIRE(PackageLockSources::ComputeContentSha256(otherProject / "Packages" / "Probe.Git", second));
	CHECK(first == second);
	CHECK_FALSE(std::filesystem::exists(fixture.Project / ".funke" / "restore-staging" / "Probe.Git"));

	// The installed checkout keeps the lock honest: a refresh reads its HEAD.
	PackageLock lock;
	PackageLockEntry stale = locked;
	stale.Commit = std::string(40, '0');
	lock.Upsert(stale);
	PackageManifest manifest = InstalledManifest(installed);
	PackageLockSources::RefreshFromDisk(lock, { manifest });
	CHECK(lock.Find("Probe.Git")->Commit == fixture.FirstCommit);
}

TEST_CASE("Locked git restore fails cleanly for a vanished commit, a wrong version and an unreachable remote") {
	GitFixture fixture;
	if (!fixture.HasGit) {
		MESSAGE("skipped: git is not on PATH for this test process");
		return;
	}
	REQUIRE_MESSAGE(fixture.Ready, "could not create the local git fixture repository: ", fixture.Failure);

	SUBCASE("a commit rewritten out of history") {
		// Commit 1.2.0, then force the branch back and prune it from the remote.
		WriteText(fixture.Work / "funke-package.lua", ManifestText("Probe.Git", "1.2.0"));
		REQUIRE(fixture.Commit("v3"));
		const std::string vanished = Head(fixture.Work);
		REQUIRE(Git(fixture.Work, { "push", "-q", "--force", fixture.Url, fixture.HeadCommit + ":refs/heads/main" }).Succeeded());
		REQUIRE(Git(fixture.Bare, { "reflog", "expire", "--expire=now", "--all" }).Succeeded());
		REQUIRE(Git(fixture.Bare, { "gc", "-q", "--prune=now" }).Succeeded());

		const LockedSourceRestoreResult result = RestoreLockedSources({ fixture.Locked(vanished, "1.2.0") }, fixture.Project, fixture.Packages);
		CHECK_FALSE(result.Success);
		CHECK_MESSAGE(result.Error.find("no longer exists") != std::string::npos, result.Error);
		CHECK(result.InstalledFolders.empty());
		CHECK(fixture.NothingInstalled());
	}
	SUBCASE("a commit id that never existed") {
		const LockedSourceRestoreResult result = RestoreLockedSources({ fixture.Locked(std::string(40, '1')) }, fixture.Project, fixture.Packages);
		CHECK_FALSE(result.Success);
		CHECK_MESSAGE(result.Error.find("no longer exists") != std::string::npos, result.Error);
		CHECK(fixture.NothingInstalled());
	}
	SUBCASE("the locked version does not match the commit") {
		const LockedSourceRestoreResult result = RestoreLockedSources({ fixture.Locked(fixture.HeadCommit, "1.0.0") }, fixture.Project, fixture.Packages);
		CHECK_FALSE(result.Success);
		CHECK_MESSAGE(result.Error.find("instead of the locked 1.0.0") != std::string::npos, result.Error);
		CHECK(fixture.NothingInstalled());
	}
	SUBCASE("offline: the remote cannot be reached") {
		for (const std::string& url : { FileUrl(fixture.Temp.Root / "remote" / "gone.git"), std::string("https://127.0.0.1:9/probe.git") }) {
			PackageLockEntry entry = fixture.Locked(fixture.FirstCommit);
			entry.Url = url;
			LockedSourceRestoreOptions options;
			options.GitTimeout = std::chrono::seconds(30);
			const LockedSourceRestoreResult result = RestoreLockedSources({ entry }, fixture.Project, fixture.Packages, options);
			CHECK_FALSE(result.Success);
			CHECK_MESSAGE(result.Error.find("could not reach") != std::string::npos, result.Error);
			CHECK(fixture.NothingInstalled());
		}
	}
	SUBCASE("an occupied target folder is not overwritten") {
		WriteText(fixture.Packages / "Probe.Git" / "notes.txt", "user data\n");
		const LockedSourceRestoreResult result = RestoreLockedSources({ fixture.Locked(fixture.FirstCommit) }, fixture.Project, fixture.Packages);
		CHECK_FALSE(result.Success);
		CHECK(File::ReadAllText(Path::ToUtf8(fixture.Packages / "Probe.Git" / "notes.txt")) == "user data\n");
	}
}

TEST_CASE("Locked local packages restore only with matching contents, all-or-nothing") {
	GitFixture fixture;
	const std::filesystem::path source = fixture.Project / "LocalSources" / "Probe.Local";
	WriteText(source / "funke-package.lua", ManifestText("Probe.Local", "2.0.0"));
	WriteText(source / "Scripts" / "Local.cs", "// local\n");
	WriteText(source / "obj" / "cache.bin", "ignored build state\n");

	PackageLockEntry locked;
	REQUIRE(PackageLockSources::MakeLocalEntry("Probe.Local", "2.0.0", source, fixture.Project, locked));
	CHECK(locked.Path == "LocalSources/Probe.Local");
	REQUIRE(PackageLockSources::Describe(locked, fixture.Project).Restorable);

	SUBCASE("unchanged contents are restored") {
		// Build leftovers are not part of the contract.
		WriteText(source / "obj" / "cache.bin", "different build state\n");
		const LockedSourceRestoreResult result = RestoreLockedSources({ locked }, fixture.Project, fixture.Packages);
		REQUIRE_MESSAGE(result.Success, result.Error);
		std::string restored;
		REQUIRE(PackageLockSources::ComputeContentSha256(fixture.Packages / "Probe.Local", restored));
		CHECK(restored == locked.ContentSha256);
		CHECK(InstalledManifest(fixture.Packages / "Probe.Local").VersionText == "2.0.0");
	}
	SUBCASE("changed contents are refused with the action to take") {
		WriteText(source / "Scripts" / "Local.cs", "// edited\n");
		const LockedSourceRestoreResult result = RestoreLockedSources({ locked }, fixture.Project, fixture.Packages);
		CHECK_FALSE(result.Success);
		CHECK_MESSAGE(result.Error.find("changed since the lock was written") != std::string::npos, result.Error);
		CHECK(fixture.NothingInstalled());
	}
	SUBCASE("a missing folder is named, not replaced") {
		std::error_code ec;
		std::filesystem::remove_all(source, ec);
		const PackageLockSources::Availability availability = PackageLockSources::Describe(locked, fixture.Project);
		CHECK_FALSE(availability.Restorable);
		CHECK(availability.Text.find("is not on this machine") != std::string::npos);
		CHECK(availability.Text.find("Packages/Probe.Local") != std::string::npos);
		const LockedSourceRestoreResult result = RestoreLockedSources({ locked }, fixture.Project, fixture.Packages);
		CHECK_FALSE(result.Success);
		CHECK(fixture.NothingInstalled());
	}
	SUBCASE("one failing package leaves the whole set uninstalled") {
		if (!fixture.HasGit) {
			MESSAGE("skipped: git is not on PATH for this test process");
			return;
		}
		REQUIRE_MESSAGE(fixture.Ready, "could not create the local git fixture repository: ", fixture.Failure);
		WriteText(source / "Scripts" / "Local.cs", "// edited\n");
		const LockedSourceRestoreResult result = RestoreLockedSources({ fixture.Locked(fixture.FirstCommit), locked },
			fixture.Project, fixture.Packages);
		CHECK_FALSE(result.Success);
		CHECK(result.InstalledFolders.empty());
		CHECK_FALSE(std::filesystem::exists(fixture.Packages / "Probe.Git"));
		CHECK(fixture.NothingInstalled());
	}
}
