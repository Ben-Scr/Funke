#include "pch.hpp"
#include "Commands.hpp"
#include "Commands/SchemaCatalog.hpp"
#include "Commands/SceneSchema.hpp"
#include "Commands/ProjectPackages.hpp"

#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"

#include <filesystem>
#include <memory>

namespace Funke::Cli {

	namespace {
		std::string KindList() {
			std::string kinds;
			for (const SchemaCatalog::Entry& entry : SchemaCatalog::k_Entries) kinds += (kinds.empty() ? "" : ", ") + std::string(entry.Kind);
			for (const SchemaCatalog::Entry& entry : SchemaCatalog::k_GeneratedEntries) kinds += ", " + std::string(entry.Kind);
			return kinds;
		}

		int Emit(const std::optional<std::string>& output, const std::string& text) {
			if (output) {
				std::error_code ec;
				const std::filesystem::path target = std::filesystem::absolute(Path::FromUtf8(*output), ec);
				if (target.has_parent_path()) std::filesystem::create_directories(target.parent_path(), ec);
				if (!File::WriteAllText(Path::ToUtf8(target), text)) return Fail("could not write " + Path::ToUtf8(target));
				Note("Wrote " + Path::ToUtf8(target));
				return k_ExitOk;
			}
			Out(std::string_view(text).substr(0, text.find_last_not_of("\r\n") + 1));
			return k_ExitOk;
		}
	}

	int RunSchema(Args& args) {
		const std::optional<std::string> output = args.Option("output", "o");
		const std::optional<std::string> kind = args.Positional();
		std::string error;
		if (!args.Finish(error)) return Fail(error, k_ExitUsage);
		if (!kind) return Fail("usage: funke schema list | funke schema <kind> [--output <file>]   kinds: " + KindList(), k_ExitUsage);

		const std::filesystem::path exeDir = Path::FromUtf8(Path::ExecutableDir());
		if (*kind == "list") {
			if (output) return Fail("--output needs a schema kind", k_ExitUsage);
			if (Options().Json) {
				Json::Value list = Json::Value::MakeArray();
				for (const SchemaCatalog::Entry& entry : SchemaCatalog::k_Entries) {
					Json::Value& item = list.Append(Json::Value::MakeObject());
					item.AddMember("kind", std::string(entry.Kind));
					item.AddMember("summary", std::string(entry.Summary));
					item.AddMember("file", Path::ToUtf8(SchemaCatalog::Locate(exeDir, entry.Kind)));
				}
				for (const SchemaCatalog::Entry& entry : SchemaCatalog::k_GeneratedEntries) {
					Json::Value& item = list.Append(Json::Value::MakeObject());
					item.AddMember("kind", std::string(entry.Kind));
					item.AddMember("summary", std::string(entry.Summary));
					item.AddMember("generated", true);
				}
				Out(Json::Stringify(list, true));
				return k_ExitOk;
			}
			std::string text;
			const auto addLine = [&text](const SchemaCatalog::Entry& entry) {
				std::string name(entry.Kind);
				name.resize(14, ' ');
				text += name + std::string(entry.Summary) + "\n";
			};
			for (const SchemaCatalog::Entry& entry : SchemaCatalog::k_Entries) addLine(entry);
			for (const SchemaCatalog::Entry& entry : SchemaCatalog::k_GeneratedEntries) addLine(entry);
			text += "`funke schema <kind>` prints the JSON Schema (draft 2020-12).";
			Out(text);
			return k_ExitOk;
		}

		if (SchemaCatalog::IsGenerated(*kind)) {
			// Only an explicit --project adds package components: the schema of a bare call never depends on the cwd.
			std::unique_ptr<ProjectPackages> packages;
			if (Options().ProjectRoot) {
				const FunkeProject* project = OpenProject(args, error, false);
				if (!project) return Fail(error);
				packages = std::make_unique<ProjectPackages>(*project);
				packages->NoteSkipped();
			}
			return Emit(output, Json::Stringify(SceneSchema::Build(*kind), true) + "\n");
		}
		if (!SchemaCatalog::Find(*kind)) return Fail("unknown schema '" + *kind + "'; kinds: " + KindList(), k_ExitUsage);
		const std::filesystem::path path = SchemaCatalog::Locate(exeDir, *kind);
		if (path.empty()) {
			std::string message = SchemaCatalog::FileName(*kind) + " was not found. It ships in a 'schemas' folder next to funke "
				"(source: Funke-CLI/schemas in the engine repository). Looked in:";
			for (const std::filesystem::path& directory : SchemaCatalog::Directories(exeDir)) message += "\n  " + Path::ToUtf8(directory.lexically_normal());
			return Fail(message);
		}
		const std::string text = File::ReadAllText(Path::ToUtf8(path));
		if (text.empty()) return Fail("could not read " + Path::ToUtf8(path));

		if (output) {
			std::error_code ec;
			const std::filesystem::path target = std::filesystem::absolute(Path::FromUtf8(*output), ec);
			if (target.has_parent_path()) std::filesystem::create_directories(target.parent_path(), ec);
			if (!File::WriteAllText(Path::ToUtf8(target), text)) return Fail("could not write " + Path::ToUtf8(target));
			Note("Wrote " + Path::ToUtf8(target));
			return k_ExitOk;
		}
		// The file ends with a newline of its own.
		Out(std::string_view(text).substr(0, text.find_last_not_of("\r\n") + 1));
		return k_ExitOk;
	}

} // namespace Funke::Cli
