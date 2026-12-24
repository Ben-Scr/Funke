#pragma once

namespace Funke {
	class ScriptLanguageHost;

	// Registered by ScriptHostRegistration.cpp; defined in ManagedScriptHost.cpp and NativeScriptLanguageHost.cpp.
	ScriptLanguageHost& GetManagedScriptLanguageHost();
	ScriptLanguageHost& GetNativeScriptLanguageHost();
}
