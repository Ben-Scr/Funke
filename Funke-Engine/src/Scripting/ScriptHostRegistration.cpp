#include "pch.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Scripting/ScriptBuiltInHosts.hpp"

// The only file that names the language hosts built into the engine; a build without a language leaves its host out here.
#if FUNKE_WITH_BOLT
#include "Scripting/BoltScriptHost.hpp"
#endif

namespace Funke {

	// Order matters: a script of unknown language is offered to C# before native C++, and a scene tears its
	// scripts down in this order.
	void ScriptHosts::RegisterBuiltIn() {
#if FUNKE_WITH_CSHARP
		Register(GetManagedScriptLanguageHost());
#endif
#if FUNKE_WITH_BOLT
		Register(BoltScriptHost::GetLanguageHost());
#endif
		Register(GetNativeScriptLanguageHost());
	}

}
