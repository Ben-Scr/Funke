#include <doctest/doctest.h>

#include "Project/FunkeProject.hpp"
#include "Project/ProjectTooling.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"

#include <chrono>
#include <filesystem>

using namespace Funke;

TEST_CASE("New projects get an agent guide that names the lookup commands, and a user's file is kept") {
	const std::filesystem::path root = std::filesystem::temp_directory_path() / ("funke-agent-guide-" + std::to_string(
		std::chrono::steady_clock::now().time_since_epoch().count()));
	std::filesystem::create_directories(root);
	FunkeProject project;
	project.Name = "Guide Game";
	project.RootDirectory = Path::ToUtf8(root);
	const std::string path = Path::ToUtf8(root / "AGENTS.md");

	REQUIRE(ProjectTooling::WriteAgentGuide(project));
	const std::string guide = File::ReadAllText(path);
	CHECK(guide.starts_with("# Guide Game"));
	for (const char* command : { "funke api search", "funke api show", "funke schema", "funke validate", "funke test", "funke editor" }) {
		CHECK_MESSAGE(guide.find(command) != std::string::npos, command);
	}

	REQUIRE(File::WriteAllText(path, "mine"));
	CHECK(ProjectTooling::WriteAgentGuide(project));
	CHECK(File::ReadAllText(path) == "mine");

	std::error_code error;
	std::filesystem::remove_all(root, error);
}
