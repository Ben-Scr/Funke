#pragma once

namespace Funke {
	class ScriptLanguageHost;

	// Registered by ScriptHostRegistration.cpp and defined in ScriptBuiltInHostsRuntime.cpp.
	ScriptLanguageHost& GetManagedScriptLanguageHost();
	ScriptLanguageHost& GetNativeScriptLanguageHost();
}
