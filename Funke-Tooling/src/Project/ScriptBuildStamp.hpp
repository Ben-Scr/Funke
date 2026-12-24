#pragma once

#include "Project/PackageBuildCache.hpp"

// Lets the Launcher start a game without `dotnet build` while nothing that build reads or writes has changed.
// Every doubt (custom project files, unreadable inputs) means "build".
namespace Funke::ScriptBuildStamp {
	// Only the shape Funke generates is understood: other items, targets and imports can read files unknown here.
	inline bool SupportedProjectFile(const std::filesystem::path& csproj) {
		std::string xml = File::ReadAllText(Path::ToUtf8(csproj));
		if (xml.empty() || xml.find('\0') != std::string::npos) return false;
		xml.push_back('\0');
		rapidxml::xml_document<> document;
		try { document.parse<rapidxml::parse_validate_closing_tags>(xml.data()); }
		catch (const rapidxml::parse_error&) { return false; }
		const auto* project = document.first_node("Project");
		if (!project || project->next_sibling()) return false;
		const auto attribute = [](const rapidxml::xml_node<>* node, const char* name) {
			const auto* found = node->first_attribute(name);
			std::string value = found ? found->value() : "";
			std::replace(value.begin(), value.end(), '\\', '/');
			return value;
		};
		for (const auto* node = project->first_node(); node; node = node->next_sibling()) {
			if (node->type() != rapidxml::node_element) continue;
			const std::string_view name(node->name());
			if (name == "PropertyGroup") continue;
			if (name == "Import") {
				const std::string path = attribute(node, "Project");
				if (!path.starts_with("Packages/") || path.find("..") != std::string::npos || path.find("$(") != std::string::npos) return false;
				continue;
			}
			if (name != "ItemGroup") return false;
			for (const auto* item = node->first_node(); item; item = item->next_sibling()) {
				if (item->type() != rapidxml::node_element) continue;
				const std::string_view kind(item->name());
				if (kind == "PackageReference") continue;
				if (kind == "Reference") {
					const auto* hint = item->first_node("HintPath");
					std::string path = hint ? hint->value() : "";
					std::replace(path.begin(), path.end(), '\\', '/');
					if (!path.starts_with("Packages/") || path.find("..") != std::string::npos) return false;
					continue;
				}
				const std::string path = attribute(item, "Include");
				if (kind != "Compile" || !path.starts_with("Assets/") || !path.ends_with(".cs")
					|| path.find("..") != std::string::npos || path.find("$(") != std::string::npos) return false;
			}
		}
		return true;
	}

	inline void AddFiles(PackageBuildCache::Inventory& files, const std::filesystem::path& root,
		std::initializer_list<std::string_view> extensions) {
		std::error_code error;
		if (!std::filesystem::exists(root, error)) {
			if (error) files.Valid = false;
			files.Files[Path::ToGenericUtf8(root)] = "missing-directory";
			return;
		}
		for (std::filesystem::recursive_directory_iterator it(root, error), end; files.Valid && !error && it != end; it.increment(error)) {
			if (it->is_symlink(error)) { files.Valid = false; return; }
			const std::string extension = Path::ToUtf8(it->path().extension());
			if (std::find(extensions.begin(), extensions.end(), extension) != extensions.end() && it->is_regular_file(error))
				files.Add(it->path());
		}
		if (error) files.Valid = false;
	}

	inline std::filesystem::path StampPath(const FunkeProject& project, const std::string& configuration) {
		return Path::FromUtf8(project.RootDirectory) / ".funke/build" / ("play-scripts-" + configuration + ".stamp");
	}

	// Everything the build reads; empty when that is not certain.
	inline std::string Inputs(const FunkeProject& project, const std::string& configuration, const std::string& arguments) {
		const auto root = Path::FromUtf8(project.RootDirectory);
		const auto csproj = Path::FromUtf8(project.CsprojPath);
		if (!SupportedProjectFile(csproj)) return {};
		PackageBuildCache::Inventory files;
		files.Files["schema"] = "1";
		files.Files["arguments"] = configuration + "\n" + arguments;
		for (const char* name : { "DOTNET_ROOT", "MSBuildSDKsPath", "MSBUILD_EXE_PATH", "NUGET_PACKAGES" }) {
			const char* value = std::getenv(name);
			files.Files[std::string("env:") + name] = value ? value : "";
		}
		files.Add(csproj, true, true);
		files.Add(Path::FromUtf8(project.CsprojPath + ".user"));
		PackageBuildCache::AddBuildSettings(files, root);
		for (const char* name : { "Directory.Build.rsp", ".editorconfig", ".globalconfig" }) files.Add(root / name);
		AddFiles(files, root / "Assets", { ".cs" });
		files.Tree(root / "Packages", false);
		AddFiles(files, root / ".funke/build/packages/bin", { ".dll" });
		const auto dotnet = PackageBuildCache::FindDotnet();
		files.Add(dotnet, false, true);
		if (!dotnet.empty()) PackageBuildCache::AddManagedSdks(files, dotnet.parent_path());
		return files.Digest();
	}

	// The editor and `dotnet build` by hand write the same folder with other defines, so its state counts too.
	inline std::string Outputs(const FunkeProject& project, const std::string& configuration) {
		const auto directory = Path::FromUtf8(project.RootDirectory) / "bin" / configuration;
		std::error_code error;
		if (!std::filesystem::is_directory(directory, error)) return {};
		PackageBuildCache::Inventory files;
		AddFiles(files, directory, { ".dll" });
		files.Add(Path::FromUtf8(project.GetUserAssemblyOutputPath()), false, true);
		return files.Digest();
	}

	inline bool IsCurrent(const FunkeProject& project, const std::string& configuration, const std::string& inputs) {
		if (inputs.empty()) return false;
		const std::string outputs = Outputs(project, configuration);
		std::error_code error;
		const auto stamp = StampPath(project, configuration);
		return !outputs.empty() && std::filesystem::is_regular_file(stamp, error)
			&& File::ReadAllText(Path::ToUtf8(stamp)) == inputs + "\n" + outputs + "\n";
	}

	// `inputs` as captured before the build: files edited while it ran cannot certify its output.
	inline void Store(const FunkeProject& project, const std::string& configuration, const std::string& arguments, const std::string& inputs) {
		const auto stamp = StampPath(project, configuration);
		const std::string outputs = Outputs(project, configuration);
		std::error_code error;
		if (inputs.empty() || outputs.empty() || Inputs(project, configuration, arguments) != inputs) {
			std::filesystem::remove(stamp, error);
			return;
		}
		std::filesystem::create_directories(stamp.parent_path(), error);
		if (!File::WriteAllText(Path::ToUtf8(stamp), inputs + "\n" + outputs + "\n")) std::filesystem::remove(stamp, error);
	}
}
