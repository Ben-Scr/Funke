#include <doctest/doctest.h>

#include "Core/Log.hpp"
#include "Core/PackageHost.hpp"
#include "Core/Platform.hpp"
#include "Core/Version.hpp"
#include "Packages/PackageManifest.hpp"
#include "Packages/PackageResolver.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#ifdef FNK_PLATFORM_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif FNK_PLATFORM_DESKTOP
#include <dlfcn.h>
#endif

using namespace Funke;

// Executes Github-Docs/Documentation/Reference/Release-Compatibility-Matrix.json, so the release contract
// promises only directions that a fixture or a named test proves.
namespace {
	namespace fs = std::filesystem;

	constexpr std::string_view k_MatrixPath = "Github-Docs/Documentation/Reference/Release-Compatibility-Matrix.json";

	fs::path FindRepositoryRoot() {
		// gmake passes a relative __FILE__, so walk up from it and from the working directory.
		for (fs::path directory : { fs::absolute(fs::path(__FILE__)).parent_path(), fs::current_path() }) {
			while (!directory.empty()) {
				if (fs::is_regular_file(directory / k_MatrixPath)) return directory;
				const fs::path parent = directory.parent_path();
				if (parent == directory) break;
				directory = parent;
			}
		}
		return {};
	}

	struct TempDirectory {
		fs::path Path;
		explicit TempDirectory(std::string_view name) {
			Path = fs::temp_directory_path() / (std::string(name) + "-"
				+ std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
			fs::create_directories(Path);
		}
		~TempDirectory() { std::error_code error; fs::remove_all(Path, error); }
	};

	std::string Member(const Json::Value& value, std::string_view key) {
		const Json::Value* member = value.FindMember(key);
		return member ? member->AsStringOr() : std::string{};
	}

	std::vector<std::string> Strings(const Json::Value& value, std::string_view key) {
		std::vector<std::string> result;
		if (const Json::Value* array = value.FindMember(key); array && array->IsArray())
			for (const Json::Value& item : array->GetArray()) result.push_back(item.AsStringOr());
		return result;
	}

	std::string ReadBytes(const fs::path& path) {
		std::ifstream in(path, std::ios::binary);
		std::ostringstream bytes;
		bytes << in.rdbuf();
		return bytes.str();
	}

	bool Contains(const std::vector<std::string>& messages, std::string_view text) {
		return std::any_of(messages.begin(), messages.end(),
			[&](const std::string& message) { return message.find(text) != std::string::npos; });
	}

	void CheckProjectMigration(const fs::path& fixture, int fromFormat) {
		TempDirectory temp("funke-release-project");
		fs::create_directories(temp.Path / "Assets");
		const std::string original = ReadBytes(fixture / "project.json");
		fs::copy_file(fixture / "project.json", temp.Path / "project.json");
		Json::Value source;
		REQUIRE(Json::TryParse(original, source));

		// Runtime players read old data without rewriting the shipped file.
		FunkeProject readOnly;
		std::string error;
		REQUIRE_MESSAGE(FunkeProject::TryLoad(Path::ToUtf8(temp.Path), readOnly, &error, false), error);
		CHECK(readOnly.ProjectFormatVersion == fromFormat);
		CHECK(ReadBytes(temp.Path / "project.json") == original);

		FunkeProject migrated;
		REQUIRE_MESSAGE(FunkeProject::TryLoad(Path::ToUtf8(temp.Path), migrated, &error), error);
		CHECK(migrated.ProjectFormatVersion == FunkeProject::k_CurrentProjectFormatVersion);
		CHECK(migrated.Name == Member(source, "name"));
		CHECK(migrated.Packages == Strings(source, "packages"));
		CHECK(migrated.HasModule("Funke.2D"));
		CHECK(ReadBytes(temp.Path / ("project.json.pre-v" + std::to_string(fromFormat) + ".bak")) == original);
		Json::Value saved;
		REQUIRE(Json::TryParse(ReadBytes(temp.Path / "project.json"), saved));
		REQUIRE(saved.FindMember("projectFormatVersion"));
		CHECK(saved.FindMember("projectFormatVersion")->AsIntOr(-1) == FunkeProject::k_CurrentProjectFormatVersion);
	}

	void CheckProjectRejected(const fs::path& fixture, const std::string& reason) {
		TempDirectory temp("funke-release-project");
		fs::create_directories(temp.Path / "Assets");
		const std::string original = ReadBytes(fixture / "project.json");
		fs::copy_file(fixture / "project.json", temp.Path / "project.json");
		Json::Value source;
		REQUIRE(Json::TryParse(original, source));
		REQUIRE_MESSAGE(source.FindMember("projectFormatVersion")->AsIntOr(0) > FunkeProject::k_CurrentProjectFormatVersion,
			"raise the FutureFormat fixture above the current project format");
		FunkeProject project;
		std::string error;
		CHECK_FALSE(FunkeProject::TryLoad(Path::ToUtf8(temp.Path), project, &error));
		CHECK_MESSAGE(error.find(reason) != std::string::npos, error);
		CHECK(ReadBytes(temp.Path / "project.json") == original);
	}

	void CheckPackageResolution(const fs::path& fixture, const Json::Value& entry, bool allowed) {
		PackageManifest manifest;
		std::string error;
		REQUIRE_MESSAGE(PackageManifest::TryLoad(Path::ToUtf8(fixture), manifest, &error), error);
		const std::string package = Member(entry, "package");
		REQUIRE(manifest.Name == package);
		const std::string engine = Member(entry, "engine");
		SemanticVersion engineVersion = GetEngineCompatibilityVersion();
		if (engine != "current") {
			const auto parsed = SemanticVersion::Parse(engine);
			REQUIRE(parsed);
			engineVersion = parsed->WithoutPreRelease();
		}
		const PackageResolution resolution = ResolvePackages({ manifest }, { package }, engineVersion);
		if (allowed) {
			CHECK_FALSE(resolution.IsBlocked(package));
			CHECK(std::find(resolution.LoadOrder.begin(), resolution.LoadOrder.end(), package) != resolution.LoadOrder.end());
			return;
		}
		CHECK(resolution.IsBlocked(package));
		CHECK(Contains(resolution.GetMessages(package), Member(entry, "expectReason")));
	}

	void CheckPackageNotDiscovered(const fs::path& fixture) {
		REQUIRE_FALSE(fs::is_empty(fixture));
		PackageManifest manifest;
		std::string error;
		CHECK_FALSE(PackageManifest::TryLoad(Path::ToUtf8(fixture), manifest, &error));
		FunkeProject project;
		project.PackagesDirectory = Path::ToUtf8(fixture.parent_path());
		for (const PackageManifest& discovered : PackageHostDetail::DiscoverPackageManifests(project, {}))
			CHECK(Path::ToUtf8(fixture) != Path::ToUtf8(Path::FromUtf8(discovered.PackageDir)));
	}

#if FNK_PLATFORM_DESKTOP
	// A header-only library of this platform's format; the loader would reject it, so only a refusal before
	// loading passes the "before loading it" check.
	void WriteSyntheticLibrary(const fs::path& path, std::string_view arch) {
		std::vector<unsigned char> bytes(64, 0);
#ifdef FNK_PLATFORM_MACOS
		const uint32_t cpu = arch == "arm64" ? 0x0100000Cu : arch == "x64" ? 0x01000007u : 0x00000007u;
		const uint32_t magic = 0xFEEDFACFu;
		for (int i = 0; i < 4; ++i) {
			bytes[i] = static_cast<unsigned char>(magic >> (8 * i));
			bytes[4 + i] = static_cast<unsigned char>(cpu >> (8 * i));
		}
#else
		const uint16_t machine = arch == "arm64" ? 183 : arch == "x64" ? 62 : 3;
		bytes[0] = 0x7F; bytes[1] = 'E'; bytes[2] = 'L'; bytes[3] = 'F';
		bytes[4] = 2; bytes[5] = 1;
		bytes[18] = static_cast<unsigned char>(machine & 0xFF);
		bytes[19] = static_cast<unsigned char>(machine >> 8);
#endif
		std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
	}

	bool IsModuleLoaded(const fs::path& library) {
#ifdef FNK_PLATFORM_WINDOWS
		return ::GetModuleHandleW(library.c_str()) != nullptr;
#else
		void* handle = ::dlopen(library.c_str(), RTLD_LAZY | RTLD_NOLOAD);
		if (handle) ::dlclose(handle);
		return handle != nullptr;
#endif
	}

	// Goes through PackageHost::LoadInstalled so the refusal is proven on the real load path, not only the validator.
	void CheckNativeRejectedBeforeLoad(const fs::path& root, const Json::Value& entry) {
		const std::string package = Member(entry, "package");
		const std::string fixture = Member(entry, "fixture");
		const std::string reason = Member(entry, "expectReason");
		TempDirectory temp("funke-release-native");
		const fs::path binDirectory = temp.Path / "Packages" / package / "Bin" / (std::string(FNK_PLATFORM_NAME) + "-" + FNK_ARCH_NAME);
		const fs::path library = binDirectory / Platform::SharedLibraryFileName("Pkg." + package + ".Native");
		fs::create_directories(binDirectory);
		if (fixture.starts_with("synthetic:")) {
			WriteSyntheticLibrary(library, fixture.substr(10));
			std::ofstream sidecar(PackageHostDetail::GetNativePackageAbiMetadataPath(library), std::ios::binary);
			for (const std::string& line : Strings(entry, "sidecar")) sidecar << line << '\n';
		}
#ifdef FNK_PLATFORM_WINDOWS
		else if (fixture.starts_with("system:")) {
			wchar_t windows[MAX_PATH]{};
			REQUIRE(::GetWindowsDirectoryW(windows, MAX_PATH) > 0);
			const fs::path source = fs::path(windows) / fixture.substr(7);
			if (!fs::exists(source)) { MESSAGE("No ", Path::ToUtf8(source), " on this machine"); return; }
			fs::copy_file(source, library);
			std::ofstream(PackageHostDetail::GetNativePackageAbiMetadataPath(library), std::ios::binary)
				<< "schema=1\nboundary=standalone_c\n";
		}
#endif
		else {
			// Stored without the Bin/ level, which .gitignore excludes.
			const fs::path prebuilt = root / fixture / (std::string(FNK_PLATFORM_NAME) + "-" + FNK_ARCH_NAME);
			for (const auto& file : fs::directory_iterator(prebuilt)) fs::copy_file(file.path(), binDirectory / file.path().filename());
		}

		std::string validatorReason;
		CHECK_FALSE(PackageHostDetail::ValidateNativePackageCompatibility(library, std::string(64, '0'), validatorReason));

		struct RestoreProject {
			std::unique_ptr<FunkeProject> Project = ProjectManager::GetCurrentProject()
				? std::make_unique<FunkeProject>(*ProjectManager::GetCurrentProject()) : nullptr;
			~RestoreProject() { ProjectManager::SetCurrentProject(std::move(Project)); }
		} restore;
		auto project = std::make_unique<FunkeProject>();
		project->Name = "ReleaseCompatibility";
		project->RootDirectory = Path::ToUtf8(temp.Path);
		project->PackagesDirectory = Path::ToUtf8(temp.Path / "Packages");
		project->Packages = { package };
		ProjectManager::SetCurrentProject(std::move(project));

		std::vector<std::string> warnings;
		const auto listener = Log::OnLog.Add([&](const Log::Entry& log) {
			if (log.Message.find("Pkg." + package + ".Native") != std::string::npos) warnings.push_back(log.Message);
		});
		struct Unsubscribe { EventId Id; ~Unsubscribe() { Log::OnLog.Remove(Id); } } unsubscribe{ listener };

		CHECK(PackageHost::LoadInstalled() == 0);
		CHECK_FALSE(PackageHost::IsPackageLoaded(package));
		CHECK_FALSE(IsModuleLoaded(library));
		REQUIRE_MESSAGE(warnings.size() == 1, "expected one refusal for ", Path::ToUtf8(library));
		CHECK(warnings[0].find("before loading it") != std::string::npos);
		CHECK_MESSAGE(warnings[0].find(reason) != std::string::npos, warnings[0]);
	}
#endif

	bool TestExists(const fs::path& root, const std::string& name) {
		for (const auto& file : fs::recursive_directory_iterator(root / "Tests", fs::directory_options::skip_permission_denied)) {
			const std::string extension = file.path().extension().string();
			if (extension != ".cpp" && extension != ".cs") continue;
			const std::string text = ReadBytes(file.path());
			if (text.find(extension == ".cpp" ? "\"" + name + "\"" : " " + name + "(") != std::string::npos) return true;
		}
		return false;
	}
}

TEST_CASE("Release compatibility matrix cases hold") {
	const fs::path root = FindRepositoryRoot();
	REQUIRE_MESSAGE(!root.empty(), "Repository root with ", k_MatrixPath, " not found");
	Json::Value matrix;
	std::string error;
	REQUIRE_MESSAGE(Json::TryParse(ReadBytes(root / k_MatrixPath), matrix, &error), error);
	REQUIRE(matrix.FindMember("schema"));
	CHECK(matrix.FindMember("schema")->AsIntOr(0) == 1);
	if (std::string_view(FNK_VERSION) != "0.0.0-dev") {
		// A version bump must revisit the promised directions.
		CHECK_MESSAGE(Member(matrix, "engineVersion") == FNK_VERSION, "Review the release compatibility matrix for ", FNK_VERSION);
	}

	const Json::Value* cases = matrix.FindMember("cases");
	REQUIRE(cases);
	REQUIRE(cases->IsArray());
	bool hasAllowedMigration = false, hasForbidden = false;
	const std::string hostPlatform = std::string(FNK_PLATFORM_NAME) + "-" + FNK_ARCH_NAME;
	int nativeCasesOnHost = 0;
	for (const Json::Value& entry : cases->GetArray()) {
		const std::string id = Member(entry, "id");
		const std::string check = Member(entry, "check");
		const std::string direction = Member(entry, "direction");
		const fs::path fixture = root / Member(entry, "fixture");
		CAPTURE(id);
		REQUIRE((direction == "allowed" || direction == "forbidden"));
		const bool allowed = direction == "allowed";
		hasForbidden |= !allowed;
		if (check == "project-migrate") {
			REQUIRE(allowed);
			const Json::Value* from = entry.FindMember("fromFormat");
			REQUIRE(from);
			CheckProjectMigration(fixture, from->AsIntOr(-1));
			hasAllowedMigration = true;
		}
		else if (check == "project-reject") {
			REQUIRE_FALSE(allowed);
			CheckProjectRejected(fixture, Member(entry, "expectReason"));
		}
		else if (check == "package-resolve") {
			CheckPackageResolution(fixture, entry, allowed);
		}
		else if (check == "package-not-discovered") {
			REQUIRE_FALSE(allowed);
			CheckPackageNotDiscovered(fixture);
		}
		else if (check == "native-reject-before-load") {
			REQUIRE_FALSE(allowed);
#if FNK_PLATFORM_DESKTOP
			if (Member(entry, "platform") == hostPlatform) {
				CheckNativeRejectedBeforeLoad(root, entry);
				++nativeCasesOnHost;
			}
			else MESSAGE("Case ", id, " targets ", Member(entry, "platform"));
#else
			MESSAGE("Case ", id, " needs a desktop native package load path");
#endif
		}
		else if (check == "existing-test") {
			const std::vector<std::string> tests = Strings(entry, "tests");
			REQUIRE_FALSE(tests.empty());
			for (const std::string& test : tests) CHECK_MESSAGE(TestExists(root, test), "missing test: ", test);
		}
		else {
			FAIL("unknown check '", check, "'");
		}
	}
	CHECK(hasAllowedMigration);
	CHECK(hasForbidden);
	// The CI desktop lanes must each prove a fingerprint and an architecture refusal on their own load path.
	if (hostPlatform == "Windows-x64" || hostPlatform == "Linux-x64" || hostPlatform == "macOS-arm64")
		CHECK_MESSAGE(nativeCasesOnHost >= 2, "no native-reject-before-load cases for ", hostPlatform);

	const Json::Value* separate = matrix.FindMember("separateContracts");
	REQUIRE(separate);
	for (const Json::Value& contract : separate->GetArray())
		for (const std::string& test : Strings(contract, "tests")) CHECK_MESSAGE(TestExists(root, test), "missing test: ", test);
}

TEST_CASE("Native package architecture is read from the binary header before loading") {
	TempDirectory temp("funke-release-arch");
	auto write = [&](std::string_view name, const std::vector<unsigned char>& bytes) {
		const fs::path path = temp.Path / name;
		std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
		return path;
	};
	auto pe = [](uint16_t machine) {
		std::vector<unsigned char> bytes(0x100, 0);
		bytes[0] = 'M'; bytes[1] = 'Z';
		bytes[0x3C] = 0x80;
		bytes[0x80] = 'P'; bytes[0x81] = 'E';
		bytes[0x84] = static_cast<unsigned char>(machine & 0xFF);
		bytes[0x85] = static_cast<unsigned char>(machine >> 8);
		return bytes;
	};
	auto elf = [](uint16_t machine) {
		std::vector<unsigned char> bytes(64, 0);
		bytes[0] = 0x7F; bytes[1] = 'E'; bytes[2] = 'L'; bytes[3] = 'F';
		bytes[4] = 2; bytes[5] = 1;
		bytes[18] = static_cast<unsigned char>(machine & 0xFF);
		bytes[19] = static_cast<unsigned char>(machine >> 8);
		return bytes;
	};
	const std::string_view host = FNK_ARCH_NAME;
	const uint16_t hostPe = host == "arm64" ? 0xAA64 : host == "x64" ? 0x8664 : 0x014C;
	const uint16_t hostElf = host == "arm64" ? 183 : host == "x64" ? 62 : 3;
	const uint16_t otherPe = host == "x86" ? 0x8664 : 0x014C;

	CHECK(PackageHostDetail::DescribeNativeLibraryArchitectureMismatch(write("unknown.bin", { 1, 2, 3 })).empty());
	CHECK(PackageHostDetail::DescribeNativeLibraryArchitectureMismatch(write("truncated.dll", { 'M', 'Z', 0 })).empty());
	CHECK(PackageHostDetail::DescribeNativeLibraryArchitectureMismatch(write("truncated.so", { 0x7F, 'E', 'L', 'F' })).empty());
#if defined(FNK_PLATFORM_WINDOWS)
	CHECK(PackageHostDetail::DescribeNativeLibraryArchitectureMismatch(write("host.dll", pe(hostPe))).empty());
	const std::string other = PackageHostDetail::DescribeNativeLibraryArchitectureMismatch(write("other.dll", pe(otherPe)));
	CHECK(other.find(host == "x86" ? "built for x64" : "built for x86") != std::string::npos);
	const std::string elfMismatch = PackageHostDetail::DescribeNativeLibraryArchitectureMismatch(write("linux.dll", elf(hostElf)));
	CHECK(elfMismatch.find("Linux/Android (ELF)") != std::string::npos);

	// The sidecar is never consulted for a binary that cannot load here.
	const fs::path library = write("Pkg.Game.Wrong.Native.dll", pe(otherPe));
	std::ofstream(PackageHostDetail::GetNativePackageAbiMetadataPath(library), std::ios::binary) << "schema=1\nboundary=standalone_c\n";
	std::string reason;
	CHECK_FALSE(PackageHostDetail::ValidateNativePackageCompatibility(library, {}, reason));
	CHECK(reason.find("install the package's Windows-") != std::string::npos);
	const fs::path matching = write("Pkg.Game.Right.Native.dll", pe(hostPe));
	std::ofstream(PackageHostDetail::GetNativePackageAbiMetadataPath(matching), std::ios::binary) << "schema=1\nboundary=standalone_c\n";
	CHECK(PackageHostDetail::ValidateNativePackageCompatibility(matching, {}, reason));
#else
	CHECK(PackageHostDetail::DescribeNativeLibraryArchitectureMismatch(write("windows.so", pe(hostPe))).find("Windows (PE)") != std::string::npos);
	(void)hostElf; (void)otherPe;
#endif
}
