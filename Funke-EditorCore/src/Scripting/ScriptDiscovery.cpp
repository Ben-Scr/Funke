#include <pch.hpp>
#include "Serialization/StreamText.hpp"
#include "Scripting/ScriptDiscovery.hpp"

#include "Assets/AssetRegistry.hpp"
#include "Core/EngineModules.hpp"
#include "Project/ProjectManager.hpp"
#include "Scripting/Bolt/EntityScriptSource.hpp"
#include "Scripting/BoltScriptHost.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Utils/StringHelper.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <fstream>
#include <iterator>
#include <mutex>

namespace Funke::EditorScriptDiscovery {

	// 1-second debounce cache for the directory walk (called once per frame from multiple panels). MarkDirty() forces an immediate rebuild on file mutations.
	namespace {
		std::vector<ScriptEntry> s_Cache;
		std::atomic<uint64_t> s_SourceRevision{ 1 };
		uint64_t s_CachedRevision = 0;
		std::chrono::steady_clock::time_point s_LastScan{};
		std::mutex s_CacheMutex;
	}

	std::string ClassDisplayName(const std::string& className)
	{
		if (!className.empty() && std::isdigit(static_cast<unsigned char>(className.front()))) {
			auto path = BoltScriptHost::ResolveAsset(className);
			if (!path.empty()) return Path::ToUtf8(Path::FromUtf8(path).stem());
		}
		if (className.starts_with("cpp:scene:") || className.starts_with("cpp:global:") || className.starts_with("cpp:data:"))
			return className.substr(className.find(':', 4) + 1);
		return className.starts_with("type:") ? className.substr(5) : className;
	}

	std::string MenuLabel(const ScriptEntry& entry)
	{
		const std::string name = entry.Type == ScriptType::Bolt ? Path::ToUtf8(entry.Path.stem()) : ClassDisplayName(entry.ClassName);
		return entry.Extension.empty() ? name : name + "  " + entry.Extension;
	}

	std::string EntryId(const ScriptEntry& entry)
	{
		if (entry.Path.empty()) return entry.Package + ":" + entry.ClassName;
		return entry.Path.string() + ":" + entry.ClassName;
	}

	std::string ShortClassName(const std::string& className)
	{
		const std::string name = ClassDisplayName(className);
		const std::size_t dot = name.find_last_of('.');
		return dot == std::string::npos ? name : name.substr(dot + 1);
	}

	std::string PackageDisplayName(const std::string& assembly)
	{
		constexpr std::string_view prefix = "Pkg.";
		return assembly.rfind(prefix, 0) == 0 ? assembly.substr(prefix.size()) : assembly;
	}

	bool IsNativeScriptBootstrapFile(const std::filesystem::path& path)
	{
		return path.filename().string() == "NativeScriptExports.cpp";
	}

	bool IsCSharpScriptExtension(const std::string& extension)
	{
		return StringHelper::ToLower(extension) == ".cs";
	}

	bool IsNativeScriptSourceExtension(const std::string& extension)
	{
		const std::string normalized = StringHelper::ToLower(extension);
		return normalized == ".cpp" || normalized == ".cc" || normalized == ".cxx";
	}

	bool IsValidRegisteredScriptToken(const std::string& token)
	{
		std::size_t offset = token.starts_with("::") ? 2 : 0;
		while (offset < token.size()) {
			const unsigned char first = static_cast<unsigned char>(token[offset]);
			if (std::isalpha(first) == 0 && first != '_') return false;
			while (++offset < token.size()) {
				const unsigned char ch = static_cast<unsigned char>(token[offset]);
				if (std::isalnum(ch) == 0 && ch != '_') break;
			}
			if (offset == token.size()) return true;
			if (token.compare(offset, 2, "::") != 0) return false;
			offset += 2;
		}
		return false;
	}

	std::string BuildBoltScriptSource(const std::string& className)
	{
		return "import Funke\n\npublic class " + className + " : EntityScript\n"
			"{\n"
			"    public override void OnStart()\n"
			"    {\n"
			"    }\n\n"
			"    public override void OnUpdate()\n"
			"    {\n"
			"    }\n"
			"}\n";
	}

	std::string BuildCSharpScriptSource(const std::string& className, CSharpTemplate kind)
	{
		std::string boilerplate;
		if (kind == CSharpTemplate::Component) {
			boilerplate =
				"using Funke;\n"
				"\n"
				"public class " + className + " : Component\n"
				"{\n"
				"\n"
				"}\n";
		}
		else if (kind == CSharpTemplate::NativeComponent) {
			boilerplate =
				"using System.Runtime.InteropServices;\n"
				"using Funke;\n"
				"using Funke.Components;\n"
				"\n"
				"[StructLayout(LayoutKind.Sequential)]\n"
				"public struct " + className + " : IComponent\n"
				"{\n"
				"\n"
				"    public " + className + "() { }\n"
				"}\n";
		}
		else if (kind == CSharpTemplate::SceneSystem) {
			boilerplate =
				"using Funke;\n"
				"\n"
				"public class " + className + " : SceneSystem\n"
				"{\n"
				"    public override void OnStart()\n"
				"    {\n"
				"    }\n"
				"\n"
				"    public override void OnUpdate()\n"
				"    {\n"
				"    }\n"
				"}\n";
		}
		else if (kind == CSharpTemplate::GlobalSystem) {
			boilerplate =
				"using Funke;\n"
				"\n"
				"public class " + className + " : GlobalSystem\n"
				"{\n"
				"    public static " + className + " Instance { get; private set; } = null!;\n"
				"\n"
				"    public override void OnInitialize()\n"
				"    {\n"
				"        Instance = this;\n"
				"    }\n"
				"\n"
				"    public override void OnUpdate()\n"
				"    {\n"
				"    }\n"
				"}\n";
		}
		else if (kind == CSharpTemplate::DataAsset) {
			boilerplate =
				"using Funke;\n"
				"\n"
				"[CreateDataAsset(\"" + className + "\")]\n"
				"public class " + className + " : DataAsset\n"
				"{\n"
				"\n"
				"}\n";
		}
		else if (kind == CSharpTemplate::Empty) {
			boilerplate =
				"using Funke;\n"
				"\n"
				"public class " + className + "\n"
				"{\n"
				"\n"
				"}\n";
		}
		else {
			boilerplate =
				"using Funke;\n"
				"\n"
				"public class " + className + " : EntityScript\n"
				"{\n"
				"    public override void OnStart()\n"
				"    {\n"
				"    }\n"
				"\n"
				"    public override void OnUpdate()\n"
				"    {\n"
				"    }\n"
				"}\n";
		}
		return boilerplate;
	}

	std::string BuildNativeScriptSource(const std::string& className, NativeTemplate kind)
	{
		std::string source = "#include <Funke/Scripting.hpp>\n\nusing namespace Funke;\n\n";
		if (kind == NativeTemplate::Empty) return source;
		if (kind == NativeTemplate::EditorWindow) {
			return source + "#include <Scripting/NativeEditorWindow.hpp>\n\n"
				"class " + className + " : public NativeEditorWindow {\npublic:\n"
				"    void OnGUI(const EditorGuiBackend& gui) override {\n"
				"        gui.Text(\"" + className + "\", int(EditorGuiTextStyle::Heading));\n"
				"    }\n};\n\nREGISTER_EDITOR_WINDOW(" + className + ")\n";
		}
		source += "class " + className + " : public NativeScript {\npublic:\n";
		const char* registration = "REGISTER_SCRIPT";
		if (kind == NativeTemplate::SceneSystem) registration = "REGISTER_SCENE_SYSTEM";
		if (kind == NativeTemplate::GlobalSystem) registration = "REGISTER_GLOBAL_SYSTEM";
		if (kind == NativeTemplate::DataAsset) registration = "REGISTER_DATA_ASSET";
		if (kind == NativeTemplate::DataAsset || kind == NativeTemplate::Component) {
			source += "    float Value = 0.0f;\n";
		}
		else {
			for (const char* callback : { "OnAwake", "OnEnable", "Start", "Update", "FixedUpdate", "OnDisable", "OnDestroy" })
				source += std::string("    void ") + callback + "() override\n    {\n    }\n\n";
		}
		return source + "};\n\n" + registration + "(" + className + ")\n";
	}

	std::string SanitizeIdentifier(const std::string& input, const std::string& fallback)
	{
		std::string out;
		out.reserve(input.size());
		for (char ch : input) {
			const unsigned char uch = static_cast<unsigned char>(ch);
			if (std::isalnum(uch) != 0 || ch == '_') {
				out.push_back(ch);
			}
		}
		if (out.empty()) {
			return fallback;
		}
		if (std::isdigit(static_cast<unsigned char>(out[0])) != 0) {
			out.insert(out.begin(), '_');
		}
		return out;
	}

	bool ContainsScriptEntry(
		const std::vector<ScriptEntry>& entries,
		const std::string& className,
		ScriptType type)
	{
		return std::any_of(entries.begin(), entries.end(), [&](const ScriptEntry& entry) {
			return entry.ClassName == className && entry.Type == type;
		});
	}

	void AppendScriptEntry(
		std::vector<ScriptEntry>& entries,
		const std::string& className,
		const std::filesystem::path& path,
		const std::string& extension,
		ScriptType type,
		bool isManagedComponent,
		bool isNativeComponent,
		std::string nativeName,
		bool isSceneSystem,
		bool isGlobalSystem)
	{
		if (className.empty() || type == ScriptType::Unknown || ContainsScriptEntry(entries, className, type)) {
			return;
		}

		ScriptEntry entry;
		entry.ClassName = className;
		entry.Path = path;
		entry.Extension = extension;
		entry.Type = type;
		entry.IsManagedComponent = isManagedComponent;
		entry.IsNativeComponent = isNativeComponent;
		entry.NativeName = std::move(nativeName);
		entry.IsSceneSystem = isSceneSystem;
		entry.IsGlobalSystem = isGlobalSystem;
		entries.push_back(std::move(entry));
	}

	std::string ReadSourceWithoutWhitespace(const std::filesystem::path& filePath)
	{
		std::ifstream input(filePath, std::ios::binary);
		if (!input) {
			return {};
		}

		const std::string source = ReadStreamText(input);
		std::string compactSource;
		compactSource.reserve(source.size());
		for (char ch : source) {
			if (std::isspace(static_cast<unsigned char>(ch)) == 0) {
				compactSource.push_back(ch);
			}
		}

		return compactSource;
	}

	bool SourceHasBaseClass(const std::string& compactSource, std::string_view baseClassName)
	{
		const std::string shortPattern = ":" + std::string(baseClassName);
		const std::string qualifiedPattern = ":Funke." + std::string(baseClassName);
		const std::string globalPattern = ":global::Funke." + std::string(baseClassName);
		return compactSource.find(shortPattern) != std::string::npos
			|| compactSource.find(qualifiedPattern) != std::string::npos
			|| compactSource.find(globalPattern) != std::string::npos;
	}

	bool SourceLooksLikeManagedComponent(const std::filesystem::path& filePath)
	{
		const std::string compactSource = ReadSourceWithoutWhitespace(filePath);
		return compactSource.find(":Component") != std::string::npos
			|| compactSource.find(":Funke.Component") != std::string::npos
			|| compactSource.find(":global::Funke.Component") != std::string::npos
			|| compactSource.find(":IComponent") != std::string::npos
			|| compactSource.find(":Funke.Components.IComponent") != std::string::npos
			|| compactSource.find(":global::Funke.Components.IComponent") != std::string::npos;
	}

	std::string ExtractNativeComponentAttributeName(const std::filesystem::path& filePath)
	{
		std::ifstream input(filePath, std::ios::binary);
		if (!input) {
			return {};
		}

		const std::string source = ReadStreamText(input);
		constexpr std::string_view marker = "NativeComponent";
		std::size_t pos = 0;
		while ((pos = source.find(marker, pos)) != std::string::npos) {
			// Look back past whitespace for '[' to confirm this is an attribute, not ':IComponent' or 'using' occurrences of the token.
			std::size_t bracket = pos;
			while (bracket > 0 && std::isspace(static_cast<unsigned char>(source[bracket - 1]))) {
				--bracket;
			}
			if (bracket == 0 || source[bracket - 1] != '[') {
				pos += marker.size();
				continue;
			}

			std::size_t open = source.find('(', pos + marker.size());
			if (open == std::string::npos) return {};
			std::size_t quoteOpen = source.find('"', open);
			if (quoteOpen == std::string::npos) return {};
			std::size_t quoteClose = source.find('"', quoteOpen + 1);
			if (quoteClose == std::string::npos) return {};
			return StringHelper::Trim(source.substr(quoteOpen + 1, quoteClose - quoteOpen - 1));
		}
		return {};
	}

	std::string NativeSourceWithoutCommentsAndLiterals(const std::string& source)
	{
		std::string code = source;
		for (std::size_t i = 0; i < source.size();) {
			const std::size_t start = i;
			if (source[i] == '\'' && i > 0 && i + 1 < source.size()
				&& std::isxdigit(static_cast<unsigned char>(source[i - 1])) != 0
				&& std::isxdigit(static_cast<unsigned char>(source[i + 1])) != 0) {
				std::size_t numberStart = i - 1;
				while (numberStart > 0 && (std::isalnum(static_cast<unsigned char>(source[numberStart - 1])) != 0
					|| source[numberStart - 1] == '\'' || source[numberStart - 1] == '_')) --numberStart;
				if (std::isdigit(static_cast<unsigned char>(source[numberStart])) != 0) { ++i; continue; }
			}
			if (source.compare(i, 2, "//") == 0 || source[i] == '#') {
				i = source.find('\n', i);
				while (i != std::string::npos && i > start && (source[i - 1] == '\\'
					|| (i > start + 1 && source[i - 1] == '\r' && source[i - 2] == '\\'))) {
					i = source.find('\n', i + 1);
				}
				if (i == std::string::npos) i = source.size();
			}
			else if (source.compare(i, 2, "/*") == 0) {
				const std::size_t end = source.find("*/", i + 2);
				i = end == std::string::npos ? source.size() : end + 2;
			}
			else if (source.compare(i, 2, "R\"") == 0) {
				const std::size_t delimiterEnd = source.find('(', i + 2);
				if (delimiterEnd != std::string::npos && delimiterEnd - i <= 18) {
					const std::string terminator = ")" + source.substr(i + 2, delimiterEnd - i - 2) + "\"";
					const std::size_t end = source.find(terminator, delimiterEnd + 1);
					i = end == std::string::npos ? source.size() : end + terminator.size();
				}
				else {
					++i;
					continue;
				}
			}
			else if (source[i] == '"' || source[i] == '\'') {
				const char quote = source[i++];
				while (i < source.size()) {
					if (source[i] == '\\' && i + 1 < source.size()) { i += 2; continue; }
					if (source[i++] == quote) break;
				}
			}
			else {
				++i;
				continue;
			}
			for (std::size_t j = start; j < i; ++j) {
				if (code[j] != '\n') code[j] = ' ';
			}
		}
		return code;
	}

	static std::vector<std::string> ExtractRegistrations(const std::string& source, std::string_view token)
	{
		const auto isIdentifierChar = [](char ch) {
			return std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '_';
		};

		std::vector<std::string> classes;
		std::size_t searchOffset = 0;
		while (true) {
			const std::size_t tokenPosition = source.find(token.data(), searchOffset, token.size());
			if (tokenPosition == std::string::npos) {
				break;
			}

			searchOffset = tokenPosition + token.size();
			if ((tokenPosition > 0 && isIdentifierChar(source[tokenPosition - 1]))
				|| (searchOffset < source.size() && isIdentifierChar(source[searchOffset]))) {
				continue;
			}
			std::size_t openParen = searchOffset;
			while (openParen < source.size() && std::isspace(static_cast<unsigned char>(source[openParen])) != 0) ++openParen;
			if (openParen == source.size() || source[openParen] != '(') {
				continue;
			}

			const std::size_t closeParen = source.find(')', openParen + 1);
			if (closeParen == std::string::npos) {
				break;
			}

			std::string className = StringHelper::Trim(source.substr(openParen + 1, closeParen - openParen - 1));
			if (IsValidRegisteredScriptToken(className)
				&& std::find(classes.begin(), classes.end(), className) == classes.end()) {
				classes.push_back(std::move(className));
			}

			searchOffset = closeParen + 1;
		}

		return classes;
	}

	static std::string ReadNativeSource(const std::filesystem::path& filePath)
	{
		std::ifstream input(filePath, std::ios::binary);
		if (!input) return {};
		return NativeSourceWithoutCommentsAndLiterals(ReadStreamText(input));
	}

	std::vector<std::string> ExtractRegisteredNativeDataAssets(const std::filesystem::path& filePath)
	{
		return ExtractRegistrations(ReadNativeSource(filePath), "REGISTER_DATA_ASSET");
	}

	std::vector<std::string> ExtractRegisteredNativeScriptClasses(const std::filesystem::path& filePath)
	{
		return ExtractRegistrations(ReadNativeSource(filePath), "REGISTER_SCRIPT");
	}

	void CollectScriptFile(const std::filesystem::path& filePath, std::vector<ScriptEntry>& entries)
	{
		std::string extension = StringHelper::ToLower(filePath.extension().string());
		if (extension == ".bolt") {
			// Scripts of a language the project switched off cannot be attached.
			if (!EngineModules::IsActive(EngineModule::Bolt)) return;
			const uint64_t id = AssetRegistry::GetGUID(Path::ToUtf8(filePath));
			if (id) {
				std::ifstream file(filePath, std::ios::binary);
				const std::string source = ReadStreamText(file);
				auto kind = BoltScriptHost::ScriptBase::Procedural;
				BoltScriptHost::ScriptClass(source, kind);
				for (const auto& declaration : BoltScriptHost::ScriptDeclarations(source)) {
					if (declaration.Kind == BoltScriptHost::ScriptBase::NativeStruct) {
						AppendScriptEntry(entries, "bolt:" + declaration.Name, filePath, ".bolt", ScriptType::Bolt, false, true);
					}
				}
				if (kind == BoltScriptHost::ScriptBase::NativeStruct) return;
				AppendScriptEntry(entries, std::to_string(id), filePath, ".bolt", ScriptType::Bolt, false, false, {},
					kind == BoltScriptHost::ScriptBase::Scene, kind == BoltScriptHost::ScriptBase::Global);
			}
			return;
		}
		if (IsCSharpScriptExtension(extension)) {
			std::vector<ScriptEntry> compiled;
			AppendCompiledProjectScripts(compiled);
			for (auto& entry : compiled) {
				std::error_code ec;
				if (!entry.Path.empty() && std::filesystem::equivalent(entry.Path, filePath, ec)
					&& !ContainsScriptEntry(entries, entry.ClassName, entry.Type)) entries.push_back(std::move(entry));
			}
			return;
		}

		if (!IsNativeScriptSourceExtension(extension) || IsNativeScriptBootstrapFile(filePath)) {
			return;
		}

		const auto source = ReadNativeSource(filePath);
		for (const auto& name : ExtractRegistrations(source, "REGISTER_SCRIPT"))
			AppendScriptEntry(entries, name, filePath, extension, ScriptType::Native);
		for (const auto& name : ExtractRegistrations(source, "REGISTER_SCENE_SYSTEM"))
			AppendScriptEntry(entries, "cpp:scene:" + name, filePath, extension, ScriptType::Native, false, false, {}, true, false);
		for (const auto& name : ExtractRegistrations(source, "REGISTER_GLOBAL_SYSTEM"))
			AppendScriptEntry(entries, "cpp:global:" + name, filePath, extension, ScriptType::Native, false, false, {}, false, true);
	}

	void CollectScriptFiles(const std::filesystem::path& directory, std::vector<ScriptEntry>& entries)
	{
		std::error_code ec;
		if (directory.empty() || !std::filesystem::exists(directory, ec) || ec) {
			return;
		}

		for (std::filesystem::recursive_directory_iterator it(directory, std::filesystem::directory_options::skip_permission_denied, ec), end;
			 it != end;
			 it.increment(ec)) {
			if (ec) {
				ec.clear();
				continue;
			}

			if (!it->is_regular_file(ec) || ec) {
				ec.clear();
				continue;
			}

			if (!IsCSharpScriptExtension(it->path().extension().string())) CollectScriptFile(it->path(), entries);
		}
	}

	void SortScriptEntries(std::vector<ScriptEntry>& entries)
	{
		std::sort(entries.begin(), entries.end(), [](const ScriptEntry& a, const ScriptEntry& b) {
			if (a.ClassName != b.ClassName) {
				return a.ClassName < b.ClassName;
			}
			if (a.Type != b.Type) {
				return a.Type < b.Type;
			}
			return a.Path.string() < b.Path.string();
		});
	}

	void AppendPackageScriptEntries(const std::string& json, std::vector<ScriptEntry>& entries)
	{
		Json::Value root;
		if (!Json::TryParse(json, root) || !root.IsArray()) {
			return;
		}

		for (const Json::Value& item : root.GetArray()) {
			const Json::Value* name = item.IsObject() ? item.FindMember("name") : nullptr;
			const Json::Value* kind = item.IsObject() ? item.FindMember("kind") : nullptr;
			const Json::Value* assembly = item.IsObject() ? item.FindMember("assembly") : nullptr;
			if (!name || !name->IsString() || !kind || !kind->IsString() || !assembly || !assembly->IsString()) {
				continue;
			}

			ScriptEntry entry;
			entry.ClassName = name->AsStringOr();
			entry.Package = assembly->AsStringOr();
			entry.Type = ScriptType::Managed;
			const std::string kindName = kind->AsStringOr();
			entry.IsManagedComponent = kindName == "component";
			entry.IsSceneSystem = kindName == "sceneSystem";
			entry.IsGlobalSystem = kindName == "globalSystem";
			const bool knownKind = kindName == "script" || entry.IsManagedComponent || entry.IsSceneSystem || entry.IsGlobalSystem;
			if (!knownKind || entry.ClassName.empty() || entry.Package.empty()
				|| ContainsScriptEntry(entries, entry.ClassName, ScriptType::Managed)) {
				continue;
			}
			entries.push_back(std::move(entry));
		}
	}

	void MarkDirty()
	{
		s_SourceRevision.fetch_add(1, std::memory_order_release);
	}

	uint64_t GetSourceRevision()
	{
		return s_SourceRevision.load(std::memory_order_acquire);
	}

	void AppendCompiledProjectScriptEntries(const char* json, std::vector<ScriptEntry>& entries)
	{
		Json::Value root;
		if (!json || !Json::TryParse(json, root) || !root.IsArray()) return;
		for (const auto& item : root.GetArray()) {
			const auto* name = item.FindMember("name");
			const auto* kind = item.FindMember("kind");
			const auto* path = item.FindMember("path");
			const auto* nativeName = item.FindMember("nativeName");
			if (!name || !kind) continue;
			const std::string category = kind->AsStringOr();
			if (category == "dataAsset") continue;
			AppendScriptEntry(entries, name->AsStringOr(), path ? Path::FromUtf8(path->AsStringOr()) : std::filesystem::path{},
				".cs", ScriptType::Managed, category == "component", category == "nativeComponent",
				nativeName ? nativeName->AsStringOr() : "", category == "sceneSystem", category == "globalSystem");
		}
	}

	void AppendCompiledProjectScripts(std::vector<ScriptEntry>& entries)
	{
		if (!ScriptEngine::IsInitialized()) return;
		auto query = ScriptEngine::GetCallbacks().GetClassFieldDefs;
		AppendCompiledProjectScriptEntries(query ? query("catalog:") : nullptr, entries);
	}

	void CollectProjectScriptEntries(std::vector<ScriptEntry>& entries)
	{
		using namespace std::chrono;
		const auto now = steady_clock::now();
		const auto revision = GetSourceRevision();

		{
			std::scoped_lock lock(s_CacheMutex);
			const auto sinceLast = duration_cast<milliseconds>(now - s_LastScan);
			if (revision == s_CachedRevision && sinceLast < milliseconds(1000)) {
				entries.insert(entries.end(), s_Cache.begin(), s_Cache.end());
				return;
			}
		}

		// Rebuild outside the lock — directory iteration is the slow part
		// and we don't want to block other readers while it runs. The
		// cache write is short and re-takes the lock.
		std::vector<ScriptEntry> rebuilt;
		if (FunkeProject* project = ProjectManager::GetCurrentProject()) {
			CollectScriptFiles(std::filesystem::path(project->AssetsDirectory), rebuilt);
			CollectScriptFiles(std::filesystem::path(project->NativeSourceDir), rebuilt);
		}
		else {
			const std::filesystem::path base = std::filesystem::path(Path::ExecutableDir());
			CollectScriptFiles(base / ".." / ".." / ".." / "Funke-Sandbox" / "Source", rebuilt);
			CollectScriptFiles(base / ".." / ".." / ".." / "Funke-NativeScripts" / "Source", rebuilt);
		}
		// Package sources aren't in the project, so the loaded assemblies are asked instead.
		AppendCompiledProjectScripts(rebuilt);
		AppendPackageScriptEntries(ScriptEngine::GetPackageScriptTypes(), rebuilt);
		SortScriptEntries(rebuilt);

		{
			std::scoped_lock lock(s_CacheMutex);
			s_Cache = rebuilt;
			s_LastScan = now;
			s_CachedRevision = revision;
		}

		entries.insert(entries.end(), rebuilt.begin(), rebuilt.end());
	}

} // namespace Funke::EditorScriptDiscovery
