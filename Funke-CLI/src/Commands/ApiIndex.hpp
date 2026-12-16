#pragma once
#include "Serialization/Json.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The C# scripting API as Funke-ScriptCore.api.json describes it (written by scripts/ApiIndex after every
// ScriptCore build). Header-only so the editor test suite can cover parsing and search without funke.exe.
namespace Funke::Cli::ApiIndex {

	constexpr int k_FormatVersion = 1;
	constexpr std::string_view k_FileName = "Funke-ScriptCore.api.json";

	struct Member {
		std::string Name;
		// constructor, field, property, method, event, operator, or value (of an enum).
		std::string Kind;
		std::string Signature;
		std::string Summary;
		std::string Remarks;
		std::string Returns;
		std::string Obsolete;
		std::vector<std::pair<std::string, std::string>> Params;
		bool Static = false;
	};

	struct Type {
		std::string Name;
		std::string FullName;
		std::string Namespace;
		// class, struct, interface, enum or delegate.
		std::string Kind;
		std::string Signature;
		// Full name of the base type when it is part of the index.
		std::string Base;
		std::string Summary;
		std::string Remarks;
		std::string Obsolete;
		std::vector<Member> Members;
	};

	struct Index {
		std::string Assembly;
		std::string Version;
		std::vector<Type> Types;
	};

	struct Hit {
		const Type* Owner = nullptr;
		// Null when the type itself matched.
		const Member* Entry = nullptr;
		int Score = 0;
	};

	inline std::string Lower(std::string_view value) {
		std::string lower(value);
		for (char& character : lower) {
			if (character >= 'A' && character <= 'Z') character = static_cast<char>(character - 'A' + 'a');
		}
		return lower;
	}

	// "NativeList<T>" -> "NativeList": people type the name without its type parameters.
	inline std::string WithoutGenerics(std::string_view name) {
		std::string result;
		int depth = 0;
		for (const char character : name) {
			if (character == '<') ++depth;
			else if (character == '>') --depth;
			else if (depth == 0) result += character;
		}
		return result;
	}

	inline bool Parse(std::string_view text, Index& outIndex, std::string& outError) {
		Json::Value root;
		if (!Json::TryParse(text, root, &outError)) return false;
		const Json::Value* version = root.FindMember("formatVersion");
		const Json::Value* types = root.FindMember("types");
		if (!root.IsObject() || !version || !types || !types->IsArray()) {
			outError = "not an API index (formatVersion and types are required)";
			return false;
		}
		if (version->AsIntOr(0) != k_FormatVersion) {
			outError = "API index format " + std::to_string(version->AsIntOr(0)) + " is not supported by this funke (expected "
				+ std::to_string(k_FormatVersion) + ")";
			return false;
		}

		const auto textOf = [](const Json::Value& object, std::string_view key) {
			const Json::Value* value = object.FindMember(key);
			return value && value->IsString() ? value->AsStringOr() : std::string{};
		};
		outIndex = {};
		outIndex.Assembly = textOf(root, "assembly");
		outIndex.Version = textOf(root, "version");
		outIndex.Types.reserve(types->GetArray().size());
		for (const Json::Value& source : types->GetArray()) {
			if (!source.IsObject()) continue;
			Type type;
			type.Name = textOf(source, "name");
			type.FullName = textOf(source, "fullName");
			type.Namespace = textOf(source, "namespace");
			type.Kind = textOf(source, "kind");
			type.Signature = textOf(source, "signature");
			type.Base = textOf(source, "base");
			type.Summary = textOf(source, "summary");
			type.Remarks = textOf(source, "remarks");
			type.Obsolete = textOf(source, "obsolete");
			if (type.Name.empty() || type.FullName.empty()) continue;
			if (const Json::Value* members = source.FindMember("members"); members && members->IsArray()) {
				type.Members.reserve(members->GetArray().size());
				for (const Json::Value& entry : members->GetArray()) {
					if (!entry.IsObject()) continue;
					Member member;
					member.Name = textOf(entry, "name");
					member.Kind = textOf(entry, "kind");
					member.Signature = textOf(entry, "signature");
					member.Summary = textOf(entry, "summary");
					member.Remarks = textOf(entry, "remarks");
					member.Returns = textOf(entry, "returns");
					member.Obsolete = textOf(entry, "obsolete");
					if (const Json::Value* isStatic = entry.FindMember("static")) member.Static = isStatic->AsBoolOr(false);
					if (const Json::Value* params = entry.FindMember("params"); params && params->IsObject()) {
						for (const auto& [name, value] : params->GetMembers()) member.Params.emplace_back(name, value.AsStringOr());
					}
					if (!member.Name.empty()) type.Members.push_back(std::move(member));
				}
			}
			outIndex.Types.push_back(std::move(type));
		}
		return true;
	}

	inline bool IsTypeKind(std::string_view kind) {
		return kind == "class" || kind == "struct" || kind == "interface" || kind == "enum" || kind == "delegate";
	}

	// What --kind accepts. "type" is any type; "enum" covers enum types and their values.
	inline bool IsValidKindFilter(std::string_view kind) {
		return kind.empty() || kind == "type" || IsTypeKind(kind) || kind == "method" || kind == "property" || kind == "field"
			|| kind == "event" || kind == "constructor" || kind == "operator" || kind == "value";
	}

	inline bool TypeMatchesKind(const Type& type, std::string_view kind) {
		return kind.empty() || kind == "type" || type.Kind == kind;
	}

	inline bool MemberMatchesKind(const Member& member, std::string_view kind) {
		return kind.empty() || member.Kind == kind || (kind == "enum" && member.Kind == "value");
	}

	namespace Detail {
		inline std::vector<std::string> Tokens(std::string_view query) {
			std::vector<std::string> tokens;
			std::string current;
			for (const char character : Lower(query)) {
				if (character == ' ' || character == '\t') {
					if (!current.empty()) tokens.push_back(std::move(current));
					current.clear();
				}
				else current += character;
			}
			if (!current.empty()) tokens.push_back(std::move(current));
			return tokens;
		}

		// 0 when the token is nowhere; a name match outranks a signature match, which outranks a doc match.
		inline int ScoreToken(std::string_view token, std::string_view name, std::string_view qualified, std::string_view signature,
			std::string_view docs) {
			if (name == token || qualified == token) return 100;
			if (name.rfind(token, 0) == 0) return 80;
			if (name.find(token) != std::string_view::npos) return 60;
			if (qualified.find(token) != std::string_view::npos) return 50;
			if (signature.find(token) != std::string_view::npos) return 30;
			if (docs.find(token) != std::string_view::npos) return 10;
			return 0;
		}

		inline int Score(const std::vector<std::string>& tokens, std::string_view name, std::string_view qualified,
			std::string_view signature, std::string_view docs) {
			int total = 0;
			for (const std::string& token : tokens) {
				const int score = ScoreToken(token, name, qualified, signature, docs);
				if (score == 0) return 0;
				total += score;
			}
			return total;
		}
	}

	// Every whitespace-separated word of the query has to match the entry's name, signature or docs
	// (case-insensitive). `Type.Member` matches the qualified name. Best matches first; outTotal counts all.
	inline std::vector<Hit> Search(const Index& index, std::string_view query, std::string_view kind, std::size_t limit,
		std::size_t* outTotal = nullptr) {
		const std::vector<std::string> tokens = Detail::Tokens(query);
		std::vector<Hit> hits;
		if (tokens.empty()) {
			if (outTotal) *outTotal = 0;
			return hits;
		}

		for (const Type& type : index.Types) {
			const std::string typeName = Lower(WithoutGenerics(type.Name));
			if (TypeMatchesKind(type, kind)) {
				const int score = Detail::Score(tokens, typeName, Lower(type.FullName), Lower(type.Signature),
					Lower(type.Summary + " " + type.Remarks));
				// A type outranks its own members on an equal match.
				if (score > 0) hits.push_back({ &type, nullptr, score + 5 });
			}
			for (const Member& member : type.Members) {
				if (!MemberMatchesKind(member, kind)) continue;
				const std::string name = Lower(member.Name);
				const int score = Detail::Score(tokens, name, typeName + "." + name, Lower(member.Signature),
					Lower(member.Summary + " " + member.Remarks));
				if (score > 0) hits.push_back({ &type, &member, score });
			}
		}

		std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
			if (a.Score != b.Score) return a.Score > b.Score;
			const bool aObsolete = !(a.Entry ? a.Entry->Obsolete : a.Owner->Obsolete).empty();
			const bool bObsolete = !(b.Entry ? b.Entry->Obsolete : b.Owner->Obsolete).empty();
			if (aObsolete != bObsolete) return bObsolete;
			// Equal matches: the root namespace holds the gameplay API, and documented entries say more.
			const bool aRoot = a.Owner->Namespace == "Funke";
			const bool bRoot = b.Owner->Namespace == "Funke";
			if (aRoot != bRoot) return aRoot;
			const bool aDocumented = !(a.Entry ? a.Entry->Summary : a.Owner->Summary).empty();
			const bool bDocumented = !(b.Entry ? b.Entry->Summary : b.Owner->Summary).empty();
			return aDocumented && !bDocumented;
		});
		if (outTotal) *outTotal = hits.size();
		if (limit > 0 && hits.size() > limit) hits.resize(limit);
		return hits;
	}

	// By full name or by name, with or without type parameters; case-insensitive unless a case-exact
	// match exists. Several results mean the short name is ambiguous across namespaces.
	inline std::vector<const Type*> FindTypes(const Index& index, std::string_view name) {
		std::vector<const Type*> exact;
		std::vector<const Type*> loose;
		const std::string wanted = WithoutGenerics(name);
		const std::string wantedLower = Lower(wanted);
		for (const Type& type : index.Types) {
			const std::string shortName = WithoutGenerics(type.Name);
			const std::string fullName = WithoutGenerics(type.FullName);
			if (shortName == wanted || fullName == wanted) exact.push_back(&type);
			else if (Lower(shortName) == wantedLower || Lower(fullName) == wantedLower) loose.push_back(&type);
		}
		return exact.empty() ? loose : exact;
	}

	inline const Type* FindByFullName(const Index& index, std::string_view fullName) {
		for (const Type& type : index.Types) {
			if (type.FullName == fullName) return &type;
		}
		return nullptr;
	}

	// The indexed base types of a type, nearest first.
	inline std::vector<const Type*> BaseChain(const Index& index, const Type& type) {
		std::vector<const Type*> chain;
		const Type* current = &type;
		// The bound only guards against a malformed index with a base cycle.
		while (!current->Base.empty() && chain.size() < 32) {
			current = FindByFullName(index, current->Base);
			if (!current) break;
			chain.push_back(current);
		}
		return chain;
	}

} // namespace Funke::Cli::ApiIndex
