#include <doctest/doctest.h>
#include "../../../Funke-CLI/src/Commands/WorkerBuild.hpp"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

// `funke build --worker` hands a project to a Funke in WSL; these parts run without one.
using namespace Funke::Cli;

TEST_CASE("Only a WSL worker is accepted, by name") {
	std::string error;
	REQUIRE(WorkerBuild::Parse("wsl", error));
	CHECK(WorkerBuild::Parse("wsl", error)->Distribution.empty());
	REQUIRE(WorkerBuild::Parse("wsl:Ubuntu", error));
	CHECK(WorkerBuild::Parse("wsl:Ubuntu", error)->Distribution == "Ubuntu");
	for (const char* spec : { "", "wsl:", "ssh:host", "docker", "Ubuntu" }) {
		CHECK_FALSE(WorkerBuild::Parse(spec, error));
		CHECK(error.find("unsupported worker") != std::string::npos);
	}
}

TEST_CASE("An unsuitable worker is refused with the missing part") {
	const std::string host = "Funke 2026.1.0+abc.dev (Windows x64 Release)";
	const std::string good = "noise\r\nos=Linux\r\narch=x86_64\nfunke=Funke 2026.1.0+abc.dev (Linux x64 Release)\ndotnet=10.0.115\ncompiler=g++ 15\n";
	CHECK(WorkerBuild::BlockedReason(WorkerBuild::ParseProbe(good), host, false).empty());

	const auto reason = [&](const std::string& remove, const std::string& insert, bool accept = false) {
		std::string text = good;
		text.replace(text.find(remove), remove.size(), insert);
		return WorkerBuild::BlockedReason(WorkerBuild::ParseProbe(text), host, accept);
	};
	CHECK(reason("os=Linux", "").find("Linux") != std::string::npos);
	CHECK(reason("x86_64", "aarch64").find("aarch64") != std::string::npos);
	CHECK(reason("dotnet=10.0.115", "").find(".NET SDK") != std::string::npos);
	CHECK(reason("compiler=g++ 15", "").find("compiler") != std::string::npos);
	CHECK(reason("funke=Funke 2026.1.0+abc.dev (Linux x64 Release)", "").find("--worker-engine") != std::string::npos);
	CHECK(reason("+abc", "+def").find("another engine build") != std::string::npos);
	CHECK(reason("+abc", "+def", true).empty());
}

TEST_CASE("The project manifest holds sources with their hashes and no build outputs") {
	const std::filesystem::path root = std::filesystem::temp_directory_path() / "funke-worker-manifest-test";
	std::filesystem::remove_all(root);
	const auto write = [&](const char8_t* relative) {
		const std::filesystem::path path = root / relative;
		std::filesystem::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary) << "abc";
	};
	const char8_t* kept[] = { u8"project.json", u8"Assets/Gr\u00FC\u00DFe 1.txt", u8"Assets/bin/keep.txt", u8"Packages/My.Package/Source/A.cs",
		u8"NativeScripts/Source/A.cpp" };
	for (const char8_t* path : kept) write(path);
	for (const char8_t* path : { u8"Library/x", u8"Builds/Linux/x", u8"bin/x", u8"obj/x", u8".git/x", u8"Packages/Funke-ScriptCore/x.dll",
		u8"Packages/My.Package/bin/x.dll", u8"NativeScripts/build-export/x" }) write(path);

	std::vector<WorkerBuild::ProjectFile> files;
	std::string error;
	REQUIRE(WorkerBuild::CollectProject(root, files, error));
	CHECK(files.size() == std::size(kept));
	for (const char8_t* path : kept) {
		const std::string expected(reinterpret_cast<const char*>(path));
		CHECK_MESSAGE(std::ranges::any_of(files, [&](const auto& file) { return file.RelativePath == expected; }), expected);
	}
	const std::string manifest = WorkerBuild::FormatManifest({ files.front() });
	CHECK(manifest == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  " + files.front().RelativePath + "\n");
	std::filesystem::remove_all(root);
}
