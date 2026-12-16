#include "pch.hpp"
#include "Commands.hpp"
#include "Commands/ApiIndex.hpp"

#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"

#include <array>
#include <charconv>
#include <filesystem>

namespace Funke::Cli {

	namespace {
		// Member groups in the order `show` prints them.
		constexpr std::array<std::pair<std::string_view, std::string_view>, 7> k_MemberGroups{ {
			{ "value", "Values" }, { "constructor", "Constructors" }, { "field", "Fields" }, { "property", "Properties" },
			{ "method", "Methods" }, { "event", "Events" }, { "operator", "Operators" } } };

		// Next to the exe (SDK bundle and repo builds), the SDK's ScriptCore folder, the repo's ScriptCore
		// output, then the copy a project keeps beside its ScriptCore reference.
		std::vector<std::filesystem::path> IndexCandidates() {
			const std::filesystem::path exeDir = Path::FromUtf8(Path::ExecutableDir());
			const std::string fileName(ApiIndex::k_FileName);
			std::vector<std::filesystem::path> candidates{
				exeDir / fileName,
				exeDir / "EngineSDK" / "Funke-ScriptCore" / fileName,
				exeDir.parent_path() / "Funke-ScriptCore" / fileName };
			std::error_code error;
			const std::filesystem::path start = Options().ProjectRoot ? Path::FromUtf8(*Options().ProjectRoot)
				: std::filesystem::current_path(error);
			if (const std::filesystem::path projectRoot = FindProjectRoot(start); !projectRoot.empty()) {
				candidates.push_back(projectRoot / "Packages" / "Funke-ScriptCore" / fileName);
			}
			return candidates;
		}

		bool LoadIndex(const std::optional<std::string>& explicitPath, ApiIndex::Index& outIndex, std::string& outError) {
			std::filesystem::path found;
			std::error_code error;
			if (explicitPath) {
				found = Path::FromUtf8(*explicitPath);
				if (!std::filesystem::is_regular_file(found, error)) {
					outError = "API index not found: " + *explicitPath;
					return false;
				}
			}
			else {
				const std::vector<std::filesystem::path> candidates = IndexCandidates();
				for (const std::filesystem::path& candidate : candidates) {
					if (std::filesystem::is_regular_file(candidate, error)) {
						found = candidate;
						break;
					}
				}
				if (found.empty()) {
					outError = std::string(ApiIndex::k_FileName) + " was not found. It is written whenever Funke-ScriptCore is built "
						"(engine checkout: scripts\\dev\\Build.ps1 ScriptCore; installed SDKs ship it next to funke). "
						"Pass --index <file> to use one elsewhere. Looked in:";
					for (const std::filesystem::path& candidate : candidates) outError += "\n  " + Path::ToUtf8(candidate.lexically_normal());
					return false;
				}
			}

			const std::string text = File::ReadAllText(Path::ToUtf8(found));
			std::string parseError;
			if (!ApiIndex::Parse(text, outIndex, parseError)) {
				outError = Path::ToUtf8(found) + ": " + parseError;
				return false;
			}
			return true;
		}

		void AddText(Json::Value& object, std::string key, const std::string& value) {
			if (!value.empty()) object.AddMember(std::move(key), value);
		}

		Json::Value MemberJson(const ApiIndex::Member& member) {
			Json::Value object = Json::Value::MakeObject();
			object.AddMember("name", member.Name);
			object.AddMember("kind", member.Kind);
			object.AddMember("signature", member.Signature);
			if (member.Static) object.AddMember("static", true);
			AddText(object, "summary", member.Summary);
			AddText(object, "remarks", member.Remarks);
			AddText(object, "returns", member.Returns);
			if (!member.Params.empty()) {
				Json::Value& params = object.AddMember("params", Json::Value::MakeObject());
				for (const auto& [name, text] : member.Params) params.AddMember(name, text);
			}
			AddText(object, "obsolete", member.Obsolete);
			return object;
		}

		Json::Value TypeHeaderJson(const ApiIndex::Type& type) {
			Json::Value object = Json::Value::MakeObject();
			object.AddMember("name", type.Name);
			object.AddMember("fullName", type.FullName);
			object.AddMember("namespace", type.Namespace);
			object.AddMember("kind", type.Kind);
			object.AddMember("signature", type.Signature);
			AddText(object, "base", type.Base);
			AddText(object, "summary", type.Summary);
			AddText(object, "remarks", type.Remarks);
			AddText(object, "obsolete", type.Obsolete);
			return object;
		}

		void AppendDocs(std::string& text, std::string_view indent, const std::string& summary, const std::string& obsolete) {
			if (!obsolete.empty()) text += std::string(indent) + "OBSOLETE: " + obsolete + "\n";
			if (!summary.empty()) text += std::string(indent) + summary + "\n";
		}

		void AppendMember(std::string& text, const ApiIndex::Member& member, bool detailed) {
			text += "  " + member.Signature + "\n";
			AppendDocs(text, "      ", member.Summary, member.Obsolete);
			if (!detailed) return;
			for (const auto& [name, docs] : member.Params) text += "      " + name + ": " + docs + "\n";
			if (!member.Returns.empty()) text += "      Returns: " + member.Returns + "\n";
			if (!member.Remarks.empty()) text += "      Remarks: " + member.Remarks + "\n";
		}

		// Members of one type grouped by kind; memberFilter (lowercase) keeps only that name.
		std::string MembersText(const ApiIndex::Type& type, bool inherited, const std::string& memberFilter, std::size_t& outCount) {
			std::string text;
			for (const auto& [kind, title] : k_MemberGroups) {
				// A base type's constructors are not callable on the derived type.
				if (inherited && kind == "constructor") continue;
				bool titled = false;
				for (const ApiIndex::Member& member : type.Members) {
					if (member.Kind != kind) continue;
					if (!memberFilter.empty() && ApiIndex::Lower(member.Name) != memberFilter) continue;
					if (!titled) text += std::string(title) + ":\n";
					titled = true;
					AppendMember(text, member, !memberFilter.empty());
					++outCount;
				}
			}
			return text;
		}

		int RunSearch(Args& args, const ApiIndex::Index& index, const std::string& kind, std::size_t limit) {
			std::vector<std::string> words = args.RemainingPositionals();
			std::string error;
			if (!args.Finish(error)) return Fail(error, k_ExitUsage);
			if (words.empty()) return Fail("usage: funke api search <text> [--kind <kind>] [--limit <n>]", k_ExitUsage);
			std::string query;
			for (const std::string& word : words) query += (query.empty() ? "" : " ") + word;

			std::size_t total = 0;
			const std::vector<ApiIndex::Hit> hits = ApiIndex::Search(index, query, kind, limit, &total);

			if (Options().Json) {
				Json::Value root = Json::Value::MakeObject();
				root.AddMember("query", query);
				if (!kind.empty()) root.AddMember("kind", kind);
				root.AddMember("total", static_cast<int64_t>(total));
				Json::Value& results = root.AddMember("results", Json::Value::MakeArray());
				for (const ApiIndex::Hit& hit : hits) {
					Json::Value entry = hit.Entry ? MemberJson(*hit.Entry) : TypeHeaderJson(*hit.Owner);
					if (hit.Entry) entry.AddMember("type", hit.Owner->FullName);
					results.Append(std::move(entry));
				}
				Out(Json::Stringify(root, true));
				return hits.empty() ? k_ExitFailure : k_ExitOk;
			}

			if (hits.empty()) {
				return Fail("nothing in the Funke C# API matches '" + query + "'" + (kind.empty() ? "" : " (kind " + kind + ")")
					+ ". The API has no such name; try a broader word.");
			}
			std::string text;
			for (const ApiIndex::Hit& hit : hits) {
				if (hit.Entry) {
					text += hit.Entry->Kind + "  " + hit.Owner->FullName + "." + hit.Entry->Name + "\n    " + hit.Entry->Signature + "\n";
					AppendDocs(text, "    ", hit.Entry->Summary, hit.Entry->Obsolete);
				}
				else {
					text += hit.Owner->Kind + "  " + hit.Owner->FullName + "\n    " + hit.Owner->Signature + "\n";
					AppendDocs(text, "    ", hit.Owner->Summary, hit.Owner->Obsolete);
				}
			}
			if (total > hits.size()) {
				text += "... " + std::to_string(total - hits.size()) + " more (raise --limit or narrow with --kind)\n";
			}
			text += "`funke api show <Type>` lists every member of a type.";
			Out(text);
			return k_ExitOk;
		}

		int RunShow(Args& args, const ApiIndex::Index& index, bool withInherited) {
			const std::optional<std::string> name = args.Positional();
			std::string error;
			if (!args.Finish(error)) return Fail(error, k_ExitUsage);
			if (!name) return Fail("usage: funke api show <Type | Type.Member> [--no-inherited]", k_ExitUsage);

			std::vector<const ApiIndex::Type*> types = ApiIndex::FindTypes(index, *name);
			std::string memberFilter;
			// `Type.Member`: only when the whole text is not itself a (namespaced or nested) type.
			if (types.empty()) {
				if (const std::size_t dot = name->rfind('.'); dot != std::string::npos && dot > 0 && dot + 1 < name->size()) {
					types = ApiIndex::FindTypes(index, name->substr(0, dot));
					memberFilter = ApiIndex::Lower(name->substr(dot + 1));
				}
			}
			if (types.empty()) {
				std::string message = "no type named '" + *name + "' in the Funke C# API.";
				const std::vector<ApiIndex::Hit> similar = ApiIndex::Search(index, *name, "type", 8);
				if (!similar.empty()) {
					message += " Closest matches:";
					for (const ApiIndex::Hit& hit : similar) {
						message += "\n  " + hit.Owner->FullName;
					}
				}
				return Fail(message);
			}
			if (types.size() > 1) {
				std::string message = "'" + *name + "' is ambiguous; use the full name:";
				for (const ApiIndex::Type* type : types) message += "\n  " + type->FullName;
				return Fail(message);
			}

			const ApiIndex::Type& type = *types.front();
			const std::vector<const ApiIndex::Type*> bases = withInherited ? ApiIndex::BaseChain(index, type)
				: std::vector<const ApiIndex::Type*>{};

			if (Options().Json) {
				const auto membersJson = [&](const ApiIndex::Type& source, bool inherited) {
					Json::Value members = Json::Value::MakeArray();
					for (const ApiIndex::Member& member : source.Members) {
						if (inherited && member.Kind == "constructor") continue;
						if (!memberFilter.empty() && ApiIndex::Lower(member.Name) != memberFilter) continue;
						members.Append(MemberJson(member));
					}
					return members;
				};
				Json::Value root = TypeHeaderJson(type);
				std::size_t count = 0;
				Json::Value own = membersJson(type, false);
				count += own.GetArray().size();
				root.AddMember("members", std::move(own));
				Json::Value& inherited = root.AddMember("inherited", Json::Value::MakeArray());
				for (const ApiIndex::Type* base : bases) {
					Json::Value members = membersJson(*base, true);
					if (members.GetArray().empty()) continue;
					count += members.GetArray().size();
					Json::Value& group = inherited.Append(Json::Value::MakeObject());
					group.AddMember("from", base->FullName);
					group.AddMember("members", std::move(members));
				}
				Out(Json::Stringify(root, true));
				return !memberFilter.empty() && count == 0 ? k_ExitFailure : k_ExitOk;
			}

			std::size_t count = 0;
			std::string body = MembersText(type, false, memberFilter, count);
			for (const ApiIndex::Type* base : bases) {
				std::size_t inheritedCount = 0;
				const std::string inherited = MembersText(*base, true, memberFilter, inheritedCount);
				if (inheritedCount == 0) continue;
				count += inheritedCount;
				body += "\nInherited from " + base->FullName + "\n" + inherited;
			}
			if (!memberFilter.empty() && count == 0) {
				return Fail(type.FullName + " has no member named '" + name->substr(name->rfind('.') + 1)
					+ "'. `funke api show " + ApiIndex::WithoutGenerics(type.Name) + "` lists what it has.");
			}

			std::string text = type.FullName + " (" + type.Kind + ")\n" + type.Signature + "\n";
			AppendDocs(text, "  ", type.Summary, type.Obsolete);
			if (!type.Remarks.empty()) text += "  Remarks: " + type.Remarks + "\n";
			if (!body.empty()) text += "\n" + body;
			while (!text.empty() && text.back() == '\n') text.pop_back();
			Out(text);
			return k_ExitOk;
		}
	}

	int RunApi(Args& args) {
		// Options first: Positional() would otherwise take an option's value.
		const std::optional<std::string> indexPath = args.Option("index");
		const std::string kind = ToLower(args.Option("kind", "k").value_or(""));
		const std::optional<std::string> limitText = args.Option("limit", "n");
		const bool withInherited = !args.Flag("no-inherited");
		const std::optional<std::string> action = args.Positional();
		if (!action || (*action != "search" && *action != "show")) {
			return Fail("usage: funke api search <text> | funke api show <Type>   (see `funke help api`)", k_ExitUsage);
		}
		if (!ApiIndex::IsValidKindFilter(kind)) {
			return Fail("unknown --kind '" + kind + "': type, class, struct, interface, enum, delegate, method, property, field, "
				"event, constructor, operator or value", k_ExitUsage);
		}
		std::size_t limit = 25;
		if (limitText) {
			int parsed = 0;
			const auto [end, code] = std::from_chars(limitText->data(), limitText->data() + limitText->size(), parsed);
			if (code != std::errc{} || end != limitText->data() + limitText->size() || parsed < 0) {
				return Fail("--limit expects a number (0 = no limit)", k_ExitUsage);
			}
			limit = static_cast<std::size_t>(parsed);
		}

		ApiIndex::Index index;
		std::string error;
		if (!LoadIndex(indexPath, index, error)) return Fail(error);
		return *action == "search" ? RunSearch(args, index, kind, limit) : RunShow(args, index, withInherited);
	}

} // namespace Funke::Cli
