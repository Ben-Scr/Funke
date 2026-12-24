#pragma once

#include "Core/EngineModules.hpp"
#include "Core/Export.hpp"

#include <filesystem>
#include <string>
#include <string_view>

namespace Funke {
	struct FunkeProject;

	// A script language is a host inside the engine plus files an installation may leave out: Funke-ScriptCore for C#,
	// the Bolt desktop SDK for Bolt. This tells a project whose language is missing what to install, and refuses a
	// Funke-ScriptCore of another engine before .NET loads it.
	namespace ScriptLanguageComponents {
		inline constexpr const char* k_EngineVersionProperty = "Funke.EngineVersion";
		inline constexpr const char* k_InteropLayoutProperty = "Funke.InteropLayout";
		inline constexpr const char* k_BoltSdkUrl = "https://github.com/Ben-Scr/Bolt-Language/releases";

		// Reads what the ScriptCore build recorded in the runtimeconfig.json beside the DLL. Empty when it fits this
		// engine; also for a file without the record, which the handshake in ScriptHostBridge.Initialize then checks.
		FUNKE_API std::string CheckScriptCore(const std::filesystem::path& coreAssembly);

		// Why projects cannot use the language in this installation and how to install it. Empty when they can.
		FUNKE_API std::string GetProblem(EngineModule language);

		// The same for a project: empty when it does not use the language. Projects from before the language modules list
		// both, so Bolt counts as used only with a .bolt file in Assets.
		FUNKE_API std::string GetProjectProblem(const FunkeProject& project, EngineModule language);

		// GetProblem for C# with ScriptCore at a known place; an empty path means that none was found.
		FUNKE_API std::string GetScriptCoreProblem(const std::filesystem::path& coreAssembly);
	}

}
