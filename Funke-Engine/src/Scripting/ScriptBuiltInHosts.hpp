#pragma once

namespace Funke {
	class ScriptLanguageHost;

	// Registered by ScriptHostRegistration.cpp; defined in ScriptBuiltInHosts.cpp.
	ScriptLanguageHost& GetManagedScriptLanguageHost();
	ScriptLanguageHost& GetNativeScriptLanguageHost();
}
