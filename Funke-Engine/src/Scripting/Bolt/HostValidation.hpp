#pragma once

#include "Scripting/Bolt/CompilerHost.h"

#include <filesystem>
#include <span>
#include <string>
#include <vector>

namespace Funke::BoltScriptHost {
	struct ComponentUnit;
	struct CompilerMode {
		int Profile = BOLT_HOST_DEBUG;
		std::filesystem::path Llvm;
	};

	CompilerMode CurrentCompilerMode();
	std::span<const BoltHostBinding> HostBindings();
	bool CompileValidationUnits(const std::vector<std::string>& paths, std::string& error,
		const std::vector<ComponentUnit>* projectUnits, const std::filesystem::path& aotDirectory, const CompilerMode& mode);
} // namespace Funke::BoltScriptHost
