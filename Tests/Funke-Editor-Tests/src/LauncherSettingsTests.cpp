#include <doctest/doctest.h>
#include "Serialization/File.hpp"
#include "Serialization/Path.hpp"
#include "Systems/LauncherSettings.hpp"
#include <chrono>
#include <filesystem>
#include "Systems/LauncherProjectView.hpp"

using namespace Funke;

TEST_CASE("Launcher settings preserve directory naming conventions") {
	using Convention = LauncherSettings::DirectoryNameConvention;
	const std::string name = "my Game-demo_42";
	CHECK(LauncherSettings::ApplyDirectoryNameConvention(name, Convention::None) == name);
	CHECK(LauncherSettings::ApplyDirectoryNameConvention(name, Convention::TitleCase) == "MyGameDemo42");
	CHECK(LauncherSettings::ApplyDirectoryNameConvention(name, Convention::TitleDashCase) == "My-Game-Demo-42");
	CHECK(LauncherSettings::ApplyDirectoryNameConvention(name, Convention::TitleCamelCase) == "myGameDemo42");
	CHECK(LauncherSettings::ApplyDirectoryNameConvention(name, Convention::TitleSnakeCase) == "my_game_demo_42");
	CHECK(LauncherSettings::ApplyDirectoryNameConvention(name, Convention::TitleKebabCase) == "my-game-demo-42");
	CHECK(LauncherSettings::ApplyDirectoryNameConvention("myGame", Convention::TitleKebabCase) == "my-game");
	CHECK(LauncherSettings::ApplyDirectoryNameConvention(" --- ", Convention::TitleCase).empty());
}

TEST_CASE("Launcher project view reuses sort results and invalidates filtered pointers on registry edits") {
	LauncherRegistry registry;
	LauncherSettings settings;
	LauncherProjectView view;
	registry.AddProject("Beta", "folder/A");
	registry.AddProject("alpha", "folder/B");
	int reads = 0;
	auto sorted = [&]() -> const auto& {
		return view.Sorted(registry, settings, [&](const LauncherProjectEntry* entry) {
			++reads;
			return entry->Path == "folder/A" ? 1 : 2;
		});
	};
	settings.Sort = LauncherSettings::SortMode::CreatedAt;
	REQUIRE(sorted().size() == 2);
	CHECK(sorted().front()->Name == "alpha");
	const int firstReads = reads;
	REQUIRE(firstReads == 2);
	CHECK(sorted().back()->Name == "Beta");
	CHECK(reads == firstReads);
	settings.SortReverse = true;
	CHECK(sorted().front()->Name == "Beta");
	settings.Sort = LauncherSettings::SortMode::Name;
	settings.SortReverse = false;
	CHECK(sorted().front()->Name == "alpha");
	REQUIRE(view.Filter("FOLDER/a").size() == 1);
	CHECK(view.Filter("FOLDER/a").front()->Name == "Beta");
	CHECK(view.Filter("alpha").size() == 1);
	CHECK(registry.RenameProject("folder/B", "Gamma"));
	sorted();
	CHECK(view.Filter("alpha").empty());
	registry.AddProject("ALPHA", "folder/C");
	sorted();
	REQUIRE(view.Filter("alpha").size() == 1);
	CHECK(view.Filter("alpha").front()->Path == "folder/C");
	registry.RemoveProject("folder/C");
	sorted();
	CHECK(view.Filter("alpha").empty());
	CHECK(view.Filter("").size() == 2);
}

TEST_CASE("Launcher validation only invalidates project views when entries are removed") {
	LauncherRegistry registry;
	const auto version = registry.GetRevision();
	CHECK_FALSE(registry.ValidateAll());
	CHECK(registry.GetRevision() == version);
	registry.AddProject("Invalid", "missing/project/directory/for/launcher/validation");
	const auto added = registry.GetRevision();
	CHECK(registry.ValidateAll());
	CHECK(registry.GetProjects().empty());
	CHECK(registry.GetRevision() != added);
}

TEST_CASE("Launcher timestamps reuse parsed dates across relative time boundaries") {
	CHECK_FALSE(ParseProjectTime("").has_value());
	CHECK_FALSE(ParseProjectTime("invalid").has_value());
	const auto parsed = ParseProjectTime("2026-03-19T13:12:34");
	REQUIRE(parsed.has_value());
	const auto then = *parsed;
	CHECK(FormatRelativeTime(then, then - 1) == "Now");
	CHECK(FormatRelativeTime(then, then + 5) == "5s ago");
	CHECK(FormatRelativeTime(then, then + 60) == "1m ago");
	CHECK(FormatRelativeTime(then, then + 3600) == "1h ago");
	CHECK(FormatRelativeTime(then, then + 86400 * 31) == "1mo 1d ago");
	CHECK(FormatRelativeTime(then, then + 86400 * 390) == "1y 1mo ago");
}

TEST_CASE("Launcher registry refuses unreadable sources and detects concurrent changes") {
	struct RegistryFolder {
		std::filesystem::path Root = std::filesystem::temp_directory_path()
			/ ("FunkeRegistry-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
		~RegistryFolder() { std::error_code ec; std::filesystem::remove_all(Root, ec); }
	} temp;
	const auto path = Path::ToUtf8(temp.Root / "launcher.json");
	LauncherRegistry first, other;
	REQUIRE(first.Load(path));
	first.AddProject("A", "A");
	REQUIRE(first.Save());
	REQUIRE(other.Load(path));
	first.AddProject("B", "B");
	REQUIRE(first.Save());
	other.AddProject("C", "C");
	CHECK_FALSE(other.Save());
	CHECK_FALSE(other.GetError().empty());
	REQUIRE(other.Load(path));
	CHECK(other.GetProjects().size() == 2);
	other.AddProject("C", "C");
	REQUIRE(other.Save());
	REQUIRE(first.Load(path));
	REQUIRE(first.RenameProject("A", "Renamed"));
	first.RemoveProject("B");
	REQUIRE(first.Save());
	other.UpdateLastOpened("C");
	CHECK_FALSE(other.Save());
	REQUIRE(other.Load(path));
	REQUIRE(other.GetProjects().size() == 2);
	for (const auto& project : other.GetProjects()) {
		CHECK(project.Path != "B");
		if (project.Path == "A") CHECK(project.Name == "Renamed");
	}
	for (const auto* invalid : { "", R"([{"name":"old","path":"old"},)", "{}", "[false]", R"([{"path":"A"}])" }) {
		REQUIRE(File::WriteAllText(path, invalid));
		CHECK_FALSE(other.Load(path));
		CHECK_FALSE(other.GetError().empty());
		other.AddProject("D", "D");
		CHECK_FALSE(other.Save());
		CHECK(File::ReadAllText(path) == invalid);
	}
	REQUIRE(File::WriteAllText(path, "[]"));
	REQUIRE(other.Load(path));
	CHECK(other.GetProjects().empty());
}
