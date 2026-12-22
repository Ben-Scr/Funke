#include <doctest/doctest.h>

#include "Editor/PackageUpdateTransaction.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <string_view>

namespace {
	namespace fs = std::filesystem;

	// Every file (bytes) and directory under a root, keyed by relative generic path.
	using TreeSnapshot = std::map<std::string, std::string>;

	class UpdateFixture {
	public:
		UpdateFixture() {
			const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
			Root = fs::temp_directory_path() / ("funke-package-update-tests-" + std::to_string(suffix));
			Packages = Root / "Packages";
			Backups = Root / ".funke" / "package-backup";
			Write("Packages/Probe/funke-package.lua", "return {\n    name = \"Probe.Rollback\",\n    version = \"1.0.0\",\n}\n");
			Write("Packages/Probe/CSharp/Probe.cs", "namespace Probe { public static class Api { public const int Version = 1; } }\n");
			Write("Packages/Probe/Docs/notes.txt", "release A");
			Write("Packages/FunkePackages.props", "<Project><!-- A --></Project>");
			Write("packages-lock.json", "{\"packages\":[{\"name\":\"Probe\",\"version\":\"1.0.0\"}]}");
			Write("project.json", "{\"packages\":[\"Probe\"]}");
			Write("Game.csproj", "<Project Sdk=\"Microsoft.NET.Sdk\" />");
		}

		~UpdateFixture() {
			std::error_code ec;
			fs::remove_all(Root, ec);
		}

		void Write(const fs::path& relativePath, std::string_view content) const {
			const fs::path path = Root / relativePath;
			fs::create_directories(path.parent_path());
			std::ofstream stream(path, std::ios::binary | std::ios::trunc);
			stream << content;
		}

		std::string Read(const fs::path& relativePath) const {
			std::ifstream stream(Root / relativePath, std::ios::binary);
			std::ostringstream content;
			content << stream.rdbuf();
			return content.str();
		}

		// The project as a user sees it; the backup area is checked separately.
		TreeSnapshot Snapshot() const {
			TreeSnapshot snapshot;
			for (const auto& entry : fs::recursive_directory_iterator(Root)) {
				const std::string relative = entry.path().lexically_relative(Root).generic_string();
				if (relative.rfind(".funke", 0) == 0) continue;
				snapshot[relative] = entry.is_directory() ? std::string("<dir>") : Read(entry.path().lexically_relative(Root));
			}
			return snapshot;
		}

		bool BackupsEmpty() const {
			std::error_code ec;
			return !fs::exists(Backups, ec) || fs::is_empty(Backups, ec);
		}

		void CaptureProjectFiles(Funke::PackageUpdateTransaction& transaction) const {
			transaction.CaptureFile(Root / "packages-lock.json");
			transaction.CaptureFile(Packages / "FunkePackages.props");
			transaction.CaptureFile(Root / "Game.csproj");
		}

		// What a registry archive would extract: one folder under Packages.
		void Extract(std::string_view folder, std::string_view name, std::string_view version) const {
			const std::string base = "Packages/" + std::string(folder);
			Write(base + "/funke-package.lua", "return { name = \"" + std::string(name) + "\", version = \"" + std::string(version) + "\" }\n");
			Write(base + "/CSharp/Probe.cs", "namespace Probe { public static class Api { public const int Version = 2; } }\n");
		}

		fs::path Root;
		fs::path Packages;
		fs::path Backups;
	};

	Funke::PackageInstallStep UpdateStep(std::string name = "Probe.Rollback", std::string version = "2.0.0") {
		Funke::PackageInstallStep step;
		step.Kind = Funke::PackageInstallStep::Action::Update;
		step.Name = std::move(name);
		step.Version = std::move(version);
		step.FromVersion = "1.0.0";
		step.DownloadUrl = "http://127.0.0.1/" + step.Name + "-" + step.Version + ".zip";
		step.Sha256 = std::string(64, 'a');
		return step;
	}

	Funke::PackageInstallStep InstallStep(std::string name, std::string version) {
		Funke::PackageInstallStep step = UpdateStep(std::move(name), std::move(version));
		step.Kind = Funke::PackageInstallStep::Action::Install;
		step.FromVersion.clear();
		return step;
	}

	// The writes the editor makes after a verified download (lock, references, csproj import).
	void SimulatePostInstallWrites(const UpdateFixture& fixture) {
		fixture.Write("packages-lock.json", "{\"packages\":[{\"name\":\"Probe\",\"version\":\"2.0.0\"}]}");
		fixture.Write("Packages/FunkePackages.props", "<Project><!-- B --></Project>");
		fixture.Write("Game.csproj", "<Project Sdk=\"Microsoft.NET.Sdk\"><Import Project=\"Packages/FunkePackages.props\" /></Project>");
	}
}

TEST_CASE("Package update rollback after a failed build restores the earlier release byte for byte") {
	UpdateFixture fixture;
	const TreeSnapshot before = fixture.Snapshot();

	Funke::PackageUpdateTransaction transaction(fixture.Packages, fixture.Backups);
	fixture.CaptureProjectFiles(transaction);
	const auto result = Funke::RunRegistryInstallSteps({ UpdateStep() }, fixture.Packages, transaction,
		[&](const Funke::PackageInstallStep&, std::string&) {
			fixture.Extract("Probe", "Probe.Rollback", "2.0.0");
			return true;
		});
	REQUIRE(result.Success);
	REQUIRE(result.LockHints.size() == 1);
	CHECK(result.LockHints[0].Version == "2.0.0");
	CHECK(fixture.Read("Packages/Probe/CSharp/Probe.cs").find("Version = 2") != std::string::npos);
	CHECK_FALSE(fs::exists(fixture.Packages / "Probe" / "Docs"));
	CHECK(transaction.ReplacedPackages());

	// The package build of release B fails: the editor rolls the whole operation back.
	SimulatePostInstallWrites(fixture);
	std::string error;
	REQUIRE(transaction.Rollback(error));
	CHECK(fixture.Snapshot() == before);
	CHECK(fixture.BackupsEmpty());
	CHECK_FALSE(transaction.IsOpen());
}

TEST_CASE("Package update download and extraction failures leave the installed release untouched") {
	UpdateFixture fixture;
	const TreeSnapshot before = fixture.Snapshot();

	SUBCASE("download fails before anything is extracted") {
		Funke::PackageUpdateTransaction transaction(fixture.Packages, fixture.Backups);
		fixture.CaptureProjectFiles(transaction);
		const auto result = Funke::RunRegistryInstallSteps({ UpdateStep() }, fixture.Packages, transaction,
			[](const Funke::PackageInstallStep&, std::string& outError) {
				outError = "SHA-256 mismatch";
				return false;
			});
		CHECK_FALSE(result.Success);
		CHECK(result.Error.find("SHA-256 mismatch") != std::string::npos);
	}
	SUBCASE("extraction fails and leaves a partial folder") {
		Funke::PackageUpdateTransaction transaction(fixture.Packages, fixture.Backups);
		fixture.CaptureProjectFiles(transaction);
		const auto result = Funke::RunRegistryInstallSteps({ UpdateStep() }, fixture.Packages, transaction,
			[&](const Funke::PackageInstallStep&, std::string& outError) {
				fixture.Write("Packages/.registry-abc.extract.tmp/Probe/partial.bin", "half");
				outError = "CRC-32 mismatch";
				return false;
			});
		CHECK_FALSE(result.Success);
	}
	SUBCASE("the archive holds a differently named package") {
		Funke::PackageUpdateTransaction transaction(fixture.Packages, fixture.Backups);
		fixture.CaptureProjectFiles(transaction);
		const auto result = Funke::RunRegistryInstallSteps({ UpdateStep() }, fixture.Packages, transaction,
			[&](const Funke::PackageInstallStep&, std::string&) {
				fixture.Extract("Impostor", "Probe.Impostor", "2.0.0");
				return true;
			});
		CHECK_FALSE(result.Success);
		CHECK(result.Error.find("does not contain a valid Probe.Rollback package") != std::string::npos);
	}
	SUBCASE("the archive holds a different version") {
		Funke::PackageUpdateTransaction transaction(fixture.Packages, fixture.Backups);
		fixture.CaptureProjectFiles(transaction);
		const auto result = Funke::RunRegistryInstallSteps({ UpdateStep() }, fixture.Packages, transaction,
			[&](const Funke::PackageInstallStep&, std::string&) {
				fixture.Extract("Probe", "Probe.Rollback", "3.0.0");
				return true;
			});
		CHECK_FALSE(result.Success);
		CHECK(result.Error.find("archive contains 3.0.0") != std::string::npos);
	}
	SUBCASE("a later step fails after a new dependency was installed") {
		Funke::PackageUpdateTransaction transaction(fixture.Packages, fixture.Backups);
		fixture.CaptureProjectFiles(transaction);
		const auto result = Funke::RunRegistryInstallSteps({ InstallStep("Probe.Dependency", "1.0.0"), UpdateStep() },
			fixture.Packages, transaction,
			[&](const Funke::PackageInstallStep& step, std::string& outError) {
				if (step.Name == "Probe.Dependency") {
					fixture.Extract("Probe.Dependency", "Probe.Dependency", "1.0.0");
					return true;
				}
				outError = "download timed out.";
				return false;
			});
		CHECK_FALSE(result.Success);
	}

	CHECK(fixture.Snapshot() == before);
	CHECK(fixture.BackupsEmpty());
}

TEST_CASE("Package update commit keeps the new release and drops the backup") {
	UpdateFixture fixture;
	{
		Funke::PackageUpdateTransaction transaction(fixture.Packages, fixture.Backups);
		fixture.CaptureProjectFiles(transaction);
		const auto result = Funke::RunRegistryInstallSteps({ UpdateStep() }, fixture.Packages, transaction,
			[&](const Funke::PackageInstallStep&, std::string&) {
				fixture.Extract("Probe", "Probe.Rollback", "2.0.0");
				return true;
			});
		REQUIRE(result.Success);
		CHECK_FALSE(fixture.BackupsEmpty());
		SimulatePostInstallWrites(fixture);
		transaction.Commit();
	}
	CHECK(fixture.Read("Packages/Probe/funke-package.lua").find("2.0.0") != std::string::npos);
	CHECK(fixture.Read("packages-lock.json").find("2.0.0") != std::string::npos);
	CHECK(fixture.BackupsEmpty());
}

TEST_CASE("An unfinished package update rolls back when it is abandoned") {
	UpdateFixture fixture;
	const TreeSnapshot before = fixture.Snapshot();
	{
		Funke::PackageUpdateTransaction transaction(fixture.Packages, fixture.Backups);
		fixture.CaptureProjectFiles(transaction);
		REQUIRE(Funke::RunRegistryInstallSteps({ UpdateStep() }, fixture.Packages, transaction,
			[&](const Funke::PackageInstallStep&, std::string&) {
				fixture.Extract("Probe", "Probe.Rollback", "2.0.0");
				return true;
			}).Success);
		SimulatePostInstallWrites(fixture);
	}
	CHECK(fixture.Snapshot() == before);
	CHECK(fixture.BackupsEmpty());
}

TEST_CASE("Package update refuses packages outside the project's Packages folder without changes") {
	UpdateFixture fixture;
	const TreeSnapshot before = fixture.Snapshot();
	Funke::PackageUpdateTransaction transaction(fixture.Packages, fixture.Backups);
	bool downloaded = false;
	const auto result = Funke::RunRegistryInstallSteps({ UpdateStep("Funke.EnginePackage") }, fixture.Packages, transaction,
		[&](const Funke::PackageInstallStep&, std::string&) {
			downloaded = true;
			return true;
		});
	CHECK_FALSE(result.Success);
	CHECK_FALSE(downloaded);
	CHECK(result.Error.find("not in this project's Packages folder") != std::string::npos);
	CHECK(fixture.Snapshot() == before);
}

TEST_CASE("Package update leaves an earlier interrupted backup alone") {
	UpdateFixture fixture;
	fixture.Write(".funke/package-backup/Probe/funke-package.lua", "return { name = \"Probe.Rollback\", version = \"0.9.0\" }");
	const TreeSnapshot before = fixture.Snapshot();
	{
		Funke::PackageUpdateTransaction transaction(fixture.Packages, fixture.Backups);
		REQUIRE(Funke::RunRegistryInstallSteps({ UpdateStep() }, fixture.Packages, transaction,
			[&](const Funke::PackageInstallStep&, std::string&) {
				fixture.Extract("Probe", "Probe.Rollback", "2.0.0");
				return true;
			}).Success);
		std::string error;
		REQUIRE(transaction.Rollback(error));
	}
	CHECK(fixture.Snapshot() == before);
	CHECK(fixture.Read(".funke/package-backup/Probe/funke-package.lua").find("0.9.0") != std::string::npos);
}

TEST_CASE("Package update rollback restores build outputs and removes binaries of the failed release") {
	UpdateFixture fixture;
	const fs::path outputs = fixture.Root / ".funke" / "build" / "packages" / "bin" / "Release-windows-x86_64";
	fixture.Write(".funke/build/packages/bin/Release-windows-x86_64/Pkg.Probe.Rollback/Pkg.Probe.Rollback.dll", "assembly A");
	const fs::path managed = outputs / "Pkg.Probe.Rollback";
	const fs::path native = outputs / "Pkg.Probe.Rollback.Native";

	Funke::PackageUpdateTransaction transaction(fixture.Packages, fixture.Backups);
	const std::string reference = ".funke/build/packages/bin-int/Release-windows-x86_64/Pkg.Probe.Rollback/ref/Pkg.Probe.Rollback.dll";
	fixture.Write(reference, "reference A");
	REQUIRE(transaction.CaptureBuildOutput(managed, 1024));
	REQUIRE(transaction.CaptureBuildOutput(native, 1024));
	fixture.Write(reference, "reference B");
	// The release B build replaced the assembly and added a native library that then failed to load.
	fixture.Write(".funke/build/packages/bin/Release-windows-x86_64/Pkg.Probe.Rollback/Pkg.Probe.Rollback.dll", "assembly B");
	fixture.Write(".funke/build/packages/bin/Release-windows-x86_64/Pkg.Probe.Rollback/Pkg.Probe.Rollback.deps.json", "{}");
	fixture.Write(".funke/build/packages/bin/Release-windows-x86_64/Pkg.Probe.Rollback.Native/Pkg.Probe.Rollback.Native.dll", "native B");

	std::string error;
	REQUIRE(transaction.Rollback(error));
	CHECK(fixture.Read(".funke/build/packages/bin/Release-windows-x86_64/Pkg.Probe.Rollback/Pkg.Probe.Rollback.dll") == "assembly A");
	CHECK(fixture.Read(reference) == "reference A");
	CHECK_FALSE(fs::exists(managed / "Pkg.Probe.Rollback.deps.json"));
	CHECK_FALSE(fs::exists(native));
}

TEST_CASE("Package update skips keeping build outputs over the size limit") {
	UpdateFixture fixture;
	fixture.Write(".funke/build/out/large.bin", std::string(64, 'x'));
	Funke::PackageUpdateTransaction transaction(fixture.Packages, fixture.Backups);
	CHECK_FALSE(transaction.CaptureDirectory(fixture.Root / ".funke/build/out", 16));
	fixture.Write(".funke/build/out/large.bin", "changed");
	std::string error;
	REQUIRE(transaction.Rollback(error));
	CHECK(fixture.Read(".funke/build/out/large.bin") == "changed");
}

TEST_CASE("Package rollback distinguishes identical filenames in different output directories") {
	UpdateFixture fixture;
	fixture.Write("out/first/library.dat", "one");
	fixture.Write("out/second/library.dat", "two");
	Funke::PackageUpdateTransaction transaction(fixture.Packages, fixture.Backups);
	REQUIRE(transaction.CaptureDirectory(fixture.Root / "out", 1024));
	fs::remove(fixture.Root / "out/first/library.dat");
	fixture.Write("out/second/library.dat", "changed");
	fixture.Write("out/third/library.dat", "new");
	std::string error;
	REQUIRE(transaction.Rollback(error));
	CHECK(fixture.Read("out/first/library.dat") == "one");
	CHECK(fixture.Read("out/second/library.dat") == "two");
	CHECK_FALSE(fs::exists(fixture.Root / "out/third/library.dat"));
}
