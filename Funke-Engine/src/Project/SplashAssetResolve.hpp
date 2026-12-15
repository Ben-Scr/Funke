#pragma once

#include "Core/Export.hpp"

#include <string>

namespace Funke {
	struct FunkeProject;

	// Centralises the three stored-path forms (project-relative, "funke:<sub>", absolute) for splash/icon assets.
	namespace SplashAssetResolve {
		FUNKE_API std::string Resolve(const std::string& stored, const FunkeProject* project);
		FUNKE_API std::string NormalizeForStorage(const std::string& pickedAbsolute, const FunkeProject* project);
		FUNKE_API std::string DefaultLogoPath();
		// Tint for the default logo: it is white, so a light splash background needs it drawn dark.
		FUNKE_API void DefaultLogoTint(float backgroundR, float backgroundG, float backgroundB, float outRgb[3]);
		// Returns "Funke <version> · <platform> · <profile>"; each binary compiles its own values.
		FUNKE_API std::string DefaultSubtitleLine();
	}
}
