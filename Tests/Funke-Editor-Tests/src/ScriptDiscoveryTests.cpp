// Tests for Funke::EditorScriptDiscovery — the editor's script scanner that
// classifies project .cs / native .cpp files into the "Add Component" /
// script pickers. The pure string + token helpers and the file-parsing
// helpers are exercised directly. Catalog tests use temporary projects.

#include <doctest/doctest.h>

#include "Assets/AssetRegistry.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scripting/ScriptDiscovery.hpp"
#include "Serialization/Path.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Funke;
using namespace Funke::EditorScriptDiscovery;

namespace {
	// Unique temp directory torn down on scope exit, so file-parsing cases
	// don't collide between runs.
	struct ScopedTempDir {
		std::filesystem::path Root;
		ScopedTempDir() {
			const auto suffix = std::chrono::steady_clock::now().time_since_epoch().count();
			Root = std::filesystem::temp_directory_path() / ("FunkeScriptDiscovery_" + std::to_string(suffix));
			std::filesystem::create_directories(Root);
		}
		~ScopedTempDir() {
			std::error_code ec;
			std::filesystem::remove_all(Root, ec);
		}
		std::filesystem::path Write(const std::string& name, const std::string& contents) const {
			const std::filesystem::path p = Root / name;
			std::ofstream out(p, std::ios::binary);
			out << contents;
			out.close();
			return p;
		}
	};
}

TEST_CASE("Bolt IComponent declarations appear as native components in script discovery") {
	ScopedTempDir dir;
	const auto assets = dir.Root / "Assets";
	std::filesystem::create_directories(assets);
	auto path = dir.Write("Assets/Movement.bolt",
		"namespace Game; public struct Move : Funke.Components.IComponent { public float Speed; } "
		"public struct Target : IComponent { public int Value; }");
	struct RestoreProject {
		std::unique_ptr<FunkeProject> Previous;
		~RestoreProject() { ProjectManager::SetCurrentProject(std::move(Previous)); }
	} restore;
	if (auto* current = ProjectManager::GetCurrentProject()) restore.Previous = std::make_unique<FunkeProject>(*current);
	auto project = std::make_unique<FunkeProject>();
	project->Name = "BoltDiscovery";
	project->RootDirectory = Path::ToUtf8(dir.Root);
	project->AssetsDirectory = Path::ToUtf8(assets);
	ProjectManager::SetCurrentProject(std::move(project));
	REQUIRE(AssetRegistry::GetGUID(Path::ToUtf8(path)) != 0);
	std::vector<ScriptEntry> entries;
	CollectScriptFile(path, entries);
	REQUIRE(entries.size() == 2);
	CHECK(entries[0].ClassName == "bolt:Game.Move");
	CHECK(entries[1].ClassName == "bolt:Game.Target");
	for (const auto& entry : entries) {
		CHECK(entry.IsNativeComponent);
		CHECK(entry.Type == ScriptType::Bolt);
	}
}

TEST_CASE("EditorScriptDiscovery revisions survive a catalog refresh by another panel") {
	ScopedTempDir dir;
	struct RestoreProject {
		std::unique_ptr<FunkeProject> Previous;
		~RestoreProject() {
			ProjectManager::SetCurrentProject(std::move(Previous));
			MarkDirty();
		}
	} restore;
	if (auto* current = ProjectManager::GetCurrentProject()) restore.Previous = std::make_unique<FunkeProject>(*current);
	auto project = std::make_unique<FunkeProject>();
	project->RootDirectory = Path::ToUtf8(dir.Root);
	project->AssetsDirectory = Path::ToUtf8(dir.Root / "Assets");
	std::filesystem::create_directory(dir.Root / "Assets");
	ProjectManager::SetCurrentProject(std::move(project));
	const auto refresh = [] {
		const auto previous = GetSourceRevision();
		MarkDirty();
		std::vector<ScriptEntry> entries;
		CollectProjectScriptEntries(entries);
		CHECK(GetSourceRevision() != previous);
		return entries;
	};
	const auto path = dir.Write("Assets/Player.cpp", "REGISTER_SCRIPT(Player)");
	CHECK(ContainsScriptEntry(refresh(), "Player", ScriptType::Native));
	dir.Write("Assets/Player.cpp", "REGISTER_SCRIPT(Hero)");
	const auto renamed = refresh();
	CHECK_FALSE(ContainsScriptEntry(renamed, "Player", ScriptType::Native));
	CHECK(ContainsScriptEntry(renamed, "Hero", ScriptType::Native));
	REQUIRE(std::filesystem::remove(path));
	CHECK_FALSE(ContainsScriptEntry(refresh(), "Hero", ScriptType::Native));
}

TEST_CASE("EditorScriptDiscovery extension predicates are case-insensitive") {
	CHECK(IsCSharpScriptExtension(".cs"));
	CHECK(IsCSharpScriptExtension(".CS"));
	CHECK_FALSE(IsCSharpScriptExtension(".cpp"));
	CHECK_FALSE(IsCSharpScriptExtension("cs"));   // missing dot

	CHECK(IsNativeScriptSourceExtension(".cpp"));
	CHECK(IsNativeScriptSourceExtension(".CC"));
	CHECK(IsNativeScriptSourceExtension(".cxx"));
	CHECK_FALSE(IsNativeScriptSourceExtension(".cs"));
	CHECK_FALSE(IsNativeScriptSourceExtension(".h"));
}

TEST_CASE("EditorScriptDiscovery::IsNativeScriptBootstrapFile matches only the exports TU") {
	CHECK(IsNativeScriptBootstrapFile("NativeScriptExports.cpp"));
	CHECK(IsNativeScriptBootstrapFile(std::filesystem::path("some/dir/NativeScriptExports.cpp")));
	CHECK_FALSE(IsNativeScriptBootstrapFile("PlayerController.cpp"));
}

TEST_CASE("EditorScriptDiscovery::IsValidRegisteredScriptToken accepts identifiers and :: qualifiers") {
	CHECK(IsValidRegisteredScriptToken("PlayerController"));
	CHECK(IsValidRegisteredScriptToken("My::Namespaced::Script"));
	CHECK(IsValidRegisteredScriptToken("_underscore9"));
	CHECK(IsValidRegisteredScriptToken("::Game::Player"));
	CHECK_FALSE(IsValidRegisteredScriptToken(""));
	CHECK_FALSE(IsValidRegisteredScriptToken("9Player"));
	CHECK_FALSE(IsValidRegisteredScriptToken("Game:"));
	CHECK_FALSE(IsValidRegisteredScriptToken("Game::"));
	CHECK_FALSE(IsValidRegisteredScriptToken("Game:::Player"));
	CHECK_FALSE(IsValidRegisteredScriptToken("has space"));
	CHECK_FALSE(IsValidRegisteredScriptToken("has-dash"));
}

TEST_CASE("EditorScriptDiscovery::SanitizeIdentifier keeps identifier chars, guards leading digit, falls back") {
	CHECK(SanitizeIdentifier("Hello World!", "Fallback") == "HelloWorld");
	CHECK(SanitizeIdentifier("9Lives", "Fallback") == "_9Lives");   // leading digit -> prefix _
	CHECK(SanitizeIdentifier("keep_this_1", "Fallback") == "keep_this_1");
	CHECK(SanitizeIdentifier("@#$%", "Fallback") == "Fallback");    // nothing usable -> fallback
	CHECK(SanitizeIdentifier("", "Default") == "Default");
}

TEST_CASE("EditorScriptDiscovery::SourceHasBaseClass matches short, qualified, and global forms") {
	CHECK(SourceHasBaseClass("classFoo:Component{}", "Component"));
	CHECK(SourceHasBaseClass("classFoo:Funke.Component{}", "Component"));
	CHECK(SourceHasBaseClass("classFoo:global::Funke.Component{}", "Component"));
	CHECK_FALSE(SourceHasBaseClass("classFoo:Componentish{}", "ComponentX"));
	CHECK_FALSE(SourceHasBaseClass("classFoo{}", "Component"));
}

TEST_CASE("EditorScriptDiscovery::ReadSourceWithoutWhitespace concatenates non-space bytes") {
	ScopedTempDir dir;
	const auto path = dir.Write("Sample.cs", "public class Foo\n{\n\tint x;\n}\n");
	CHECK(ReadSourceWithoutWhitespace(path) == "publicclassFoo{intx;}");

	// Missing file returns empty, never throws.
	CHECK(ReadSourceWithoutWhitespace(dir.Root / "DoesNotExist.cs").empty());
}

TEST_CASE("EditorScriptDiscovery::ContainsScriptEntry / AppendScriptEntry dedupe on (name,type)") {
	std::vector<ScriptEntry> entries;

	AppendScriptEntry(entries, "Player", "Player.cs", ".cs", ScriptType::Managed);
	CHECK(entries.size() == 1);
	CHECK(ContainsScriptEntry(entries, "Player", ScriptType::Managed));
	CHECK_FALSE(ContainsScriptEntry(entries, "Player", ScriptType::Native));

	// Same (name,type) is ignored; an empty name or Unknown type is ignored.
	AppendScriptEntry(entries, "Player", "Player.cs", ".cs", ScriptType::Managed);
	AppendScriptEntry(entries, "", "Empty.cs", ".cs", ScriptType::Managed);
	AppendScriptEntry(entries, "Ignored", "Ignored.cs", ".cs", ScriptType::Unknown);
	CHECK(entries.size() == 1);

	// Same name but a different type IS a distinct entry.
	AppendScriptEntry(entries, "Player", "Player.cpp", ".cpp", ScriptType::Native);
	CHECK(entries.size() == 2);
	CHECK(ContainsScriptEntry(entries, "Player", ScriptType::Native));
}

TEST_CASE("EditorScriptDiscovery::ExtractRegisteredNativeScriptClasses pulls REGISTER_SCRIPT names") {
	ScopedTempDir dir;
	const auto path = dir.Write("Scripts.cpp",
		"REGISTER_SCRIPT(PlayerController)\n"
		"REGISTER_SCRIPT( EnemyAI )\n"        // surrounding whitespace trimmed
		"REGISTER_SCRIPT(PlayerController)\n" // duplicate dropped
		"REGISTER_SCRIPT(Game::Boss)\n");     // qualified name kept

	const std::vector<std::string> classes = ExtractRegisteredNativeScriptClasses(path);
	REQUIRE(classes.size() == 3);
	CHECK(classes[0] == "PlayerController");
	CHECK(classes[1] == "EnemyAI");
	CHECK(classes[2] == "Game::Boss");
}

TEST_CASE("EditorScriptDiscovery native registration ignores comments literals and unrelated identifiers") {
	ScopedTempDir dir;
	const auto path = dir.Write("Player.cpp", R"test(
// REGISTER_SCRIPT(CommentedOut)
/* REGISTER_SCRIPT(BlockComment) */
const char* text = "REGISTER_SCRIPT(InString)";
const char* raw = R"doc(quote " REGISTER_SCRIPT(InRawString))doc";
#define REGISTER_SCRIPT(ClassName) Register(ClassName)
PREFIX_REGISTER_SCRIPT(NotTheMacro)
REGISTER_SCRIPT_SUFFIX(NotTheMacroEither)
int count = 1'000;
REGISTER_SCRIPT /* comment */ (Player)
REGISTER_SCRIPT(Game::Enemy)
)test");
	const auto classes = ExtractRegisteredNativeScriptClasses(path);
	REQUIRE(classes.size() == 2);
	CHECK(classes[0] == "Player");
	CHECK(classes[1] == "Game::Enemy");
}

TEST_CASE("EditorScriptDiscovery uses the chosen name in every C# template") {
	using Kind = CSharpTemplate;
	CHECK(BuildCSharpScriptSource("Pilot", Kind::Entity).find("class Pilot : EntityScript") != std::string::npos);
	CHECK(BuildCSharpScriptSource("Pilot", Kind::SceneSystem).find("class Pilot : SceneSystem") != std::string::npos);
	CHECK(BuildCSharpScriptSource("Pilot", Kind::GlobalSystem).find("class Pilot : GlobalSystem") != std::string::npos);
	CHECK(BuildCSharpScriptSource("Pilot", Kind::Empty).find("class Pilot\n{") != std::string::npos);
	CHECK(BuildCSharpScriptSource("Pilot", Kind::Component).find("class Pilot : Component") != std::string::npos);
	CHECK(BuildCSharpScriptSource("Pilot", Kind::NativeComponent).find("struct Pilot : IComponent") != std::string::npos);
	const auto source = BuildCSharpScriptSource("Pilot", Kind::DataAsset);
	CHECK(source.find("[CreateDataAsset(\"Pilot\")]") != std::string::npos);
	CHECK(source.find("class Pilot : DataAsset") != std::string::npos);
}

TEST_CASE("EditorScriptDiscovery separates native systems and data assets from entity attachments") {
	ScopedTempDir dir;
	dir.Write("Zone.cpp", BuildNativeScriptSource("Zone", NativeTemplate::SceneSystem));
	dir.Write("Game.cpp", BuildNativeScriptSource("Game", NativeTemplate::GlobalSystem));
	const auto stats = dir.Write("Stats.cpp", BuildNativeScriptSource("Stats", NativeTemplate::DataAsset));
	CHECK(ExtractRegisteredNativeDataAssets(stats) == std::vector<std::string>{"Stats"});
	dir.Write("Health.cpp", BuildNativeScriptSource("Health", NativeTemplate::Component));
	dir.Write("Empty.cpp", BuildNativeScriptSource("Empty", NativeTemplate::Empty));
	std::vector<ScriptEntry> entries;
	CollectScriptFiles(dir.Root, entries);
	REQUIRE(entries.size() == 3);
	for (const auto& entry : entries) {
		CHECK(entry.Type == ScriptType::Native);
		CHECK(ClassDisplayName(entry.ClassName) == entry.Path.stem().string());
		CHECK(entry.IsSceneSystem == (entry.ClassName == "cpp:scene:Zone"));
		CHECK(entry.IsGlobalSystem == (entry.ClassName == "cpp:global:Game"));
	}
	CHECK(ContainsScriptEntry(entries, "cpp:scene:Zone", ScriptType::Native));
	CHECK(ContainsScriptEntry(entries, "cpp:global:Game", ScriptType::Native));
	CHECK(ContainsScriptEntry(entries, "Health", ScriptType::Native));
}

TEST_CASE("EditorScriptDiscovery native asset rename preserves registered script identity") {
	ScopedTempDir dir;
	const auto source = dir.Write("Player.cpp", BuildNativeScriptSource("Player"));
	const auto renamed = dir.Root / "Movement.cpp";
	std::filesystem::rename(source, renamed);
	std::vector<ScriptEntry> entries;
	CollectScriptFiles(dir.Root, entries);
	REQUIRE(entries.size() == 1);
	CHECK(entries[0].Type == ScriptType::Native);
	CHECK(entries[0].ClassName == "Player");
	CHECK(entries[0].Path == renamed);
	std::filesystem::remove(renamed);
	entries.clear();
	CollectScriptFiles(dir.Root, entries);
	CHECK(entries.empty());
}

TEST_CASE("EditorScriptDiscovery native scripts sharing a translation unit have unique menu ids") {
	ScopedTempDir dir;
	const auto source = dir.Write("Actors.cxx", "REGISTER_SCRIPT(Player)\nREGISTER_SCRIPT(Enemy)\n");
	std::vector<ScriptEntry> entries;
	CollectScriptFile(source, entries);
	REQUIRE(entries.size() == 2);
	CHECK(entries[0].Type == ScriptType::Native);
	CHECK(entries[1].Type == ScriptType::Native);
	CHECK(EntryId(entries[0]) != EntryId(entries[1]));
}

TEST_CASE("EditorScriptDiscovery::ExtractNativeComponentAttributeName reads the attribute string literal") {
	ScopedTempDir dir;

	const auto withAttr = dir.Write("Enemy.cs",
		"[NativeComponent(\"Cool Enemy\")]\n"
		"public class Enemy : IComponent { }\n");
	CHECK(ExtractNativeComponentAttributeName(withAttr) == "Cool Enemy");

	// The bare ":IComponent" token must NOT be mistaken for the attribute.
	const auto noAttr = dir.Write("Plain.cs", "public class Plain : IComponent { }\n");
	CHECK(ExtractNativeComponentAttributeName(noAttr).empty());
}

TEST_CASE("EditorScriptDiscovery consumes compiled managed types without guessing from filenames") {
    ScopedTempDir dir;
    std::vector<ScriptEntry> entries;
    const auto source = dir.Write("Misleading.cs", "// EntityScript\npublic class Helper { }\n");
    CollectScriptFile(source, entries);
    CHECK(entries.empty());
    AppendCompiledProjectScriptEntries(R"([{"name":"type:Game.Movement","kind":"component","path":"Shared.cs"},
        {"name":"type:UI.Movement","kind":"script","path":"Shared.cs"},
        {"name":"type:Game.Health","kind":"nativeComponent","nativeName":"Health Bar","path":""}])", entries);
    REQUIRE(entries.size() == 3);
    CHECK(entries[0].ClassName == "type:Game.Movement");
    CHECK(entries[0].IsManagedComponent);
    CHECK_FALSE(entries[0].IsNativeComponent);
    CHECK(entries[1].ClassName == "type:UI.Movement");
    CHECK_FALSE(entries[1].IsManagedComponent);
    CHECK(EntryId(entries[0]) != EntryId(entries[1]));
    CHECK(MenuLabel(entries[0]) == "Game.Movement  .cs");
    CHECK(entries[2].IsNativeComponent);
    CHECK(entries[2].NativeName == "Health Bar");
    CHECK(entries[2].Path.empty());
}

TEST_CASE("EditorScriptDiscovery::CollectScriptFile skips the native exports bootstrap TU") {
	ScopedTempDir dir;
	std::vector<ScriptEntry> entries;

	const auto exports = dir.Write("NativeScriptExports.cpp", "REGISTER_SCRIPT(ShouldBeIgnored)\n");
	CollectScriptFile(exports, entries);
	CHECK(entries.empty());
}

TEST_CASE("EditorScriptDiscovery::CollectScriptFiles walks a directory tree and SortScriptEntries orders by name") {
	ScopedTempDir dir;
	dir.Write("Zebra.cpp", "REGISTER_SCRIPT(Zebra)\n");
	dir.Write("Alpha.cpp", "REGISTER_SCRIPT(Alpha)\n");

	std::vector<ScriptEntry> entries;
	CollectScriptFiles(dir.Root, entries);
	REQUIRE(entries.size() == 2);

	SortScriptEntries(entries);
	CHECK(entries[0].ClassName == "Alpha");
	CHECK(entries[1].ClassName == "Zebra");

	// A non-existent directory is a clean no-op.
	std::vector<ScriptEntry> none;
	CollectScriptFiles(dir.Root / "missing", none);
	CHECK(none.empty());
}

TEST_CASE("EditorScriptDiscovery::AppendPackageScriptEntries classifies package types and keeps project entries") {
	std::vector<ScriptEntry> entries;
	AppendScriptEntry(entries, "Funke.Networking.NetworkTransform2D", "Mine.cs", ".cs", ScriptType::Managed);

	AppendPackageScriptEntries(R"([
		{"name":"Funke.Networking.NetworkObject","kind":"script","assembly":"Pkg.Funke.Networking"},
		{"name":"Funke.Networking.NetworkTransform2D","kind":"script","assembly":"Pkg.Funke.Networking"},
		{"name":"Inventory","kind":"component","assembly":"Pkg.Shop"},
		{"name":"Shop.Spawner","kind":"sceneSystem","assembly":"Pkg.Shop"},
		{"name":"Shop.Economy","kind":"globalSystem","assembly":"Pkg.Shop"},
		{"name":"Shop.Unknown","kind":"dataAsset","assembly":"Pkg.Shop"},
		{"name":"Shop.NoAssembly","kind":"script"},
		{"kind":"script","assembly":"Pkg.Shop"}
	])", entries);

	REQUIRE(entries.size() == 5);
	CHECK_FALSE(entries[0].IsPackage()); // the project's own file wins over the package type of that name

	const ScriptEntry& script = entries[1];
	CHECK(script.ClassName == "Funke.Networking.NetworkObject");
	CHECK(script.Package == "Pkg.Funke.Networking");
	CHECK(script.Type == ScriptType::Managed);
	CHECK(script.Path.empty());
	CHECK_FALSE(script.IsManagedComponent);
	CHECK_FALSE(script.IsSceneSystem);
	CHECK_FALSE(script.IsGlobalSystem);

	CHECK(entries[2].IsManagedComponent);
	CHECK(entries[3].IsSceneSystem);
	CHECK(entries[4].IsGlobalSystem);

	std::vector<ScriptEntry> untouched;
	AppendPackageScriptEntries("not json", untouched);
	AppendPackageScriptEntries("{}", untouched);
	CHECK(untouched.empty());
}

TEST_CASE("EditorScriptDiscovery labels and ids work for entries without a file") {
	std::vector<ScriptEntry> entries;
	AppendScriptEntry(entries, "Player", "Assets/Player.cs", ".cs", ScriptType::Managed);
	AppendPackageScriptEntries(R"([{"name":"Funke.Networking.NetworkObject","kind":"script","assembly":"Pkg.Funke.Networking"}])", entries);
	REQUIRE(entries.size() == 2);

	CHECK(MenuLabel(entries[0]) == "Player  .cs");
	CHECK(MenuLabel(entries[1]) == "Funke.Networking.NetworkObject");
	CHECK(EntryId(entries[0]) == std::filesystem::path("Assets/Player.cs").string() + ":Player");
	CHECK(EntryId(entries[1]) == "Pkg.Funke.Networking:Funke.Networking.NetworkObject");

	CHECK(ShortClassName("Funke.Networking.NetworkObject") == "NetworkObject");
	CHECK(ShortClassName("Player") == "Player");
	CHECK(PackageDisplayName("Pkg.Funke.Networking") == "Funke.Networking");
	CHECK(PackageDisplayName("Other") == "Other");
}
