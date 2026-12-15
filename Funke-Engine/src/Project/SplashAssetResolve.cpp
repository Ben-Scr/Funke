#include "pch.hpp"
#include "Project/SplashAssetResolve.hpp"

#include "Core/Version.hpp"
#include "Project/FunkeProject.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/File.hpp"

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace Funke::SplashAssetResolve {

	namespace {
		constexpr std::string_view k_FunkeAssetsPrefix = "funke:";

		bool StartsWith(const std::string& s, std::string_view prefix) {
			return s.size() >= prefix.size() && std::memcmp(s.data(), prefix.data(), prefix.size()) == 0;
		}

		std::string StripPrefix(const std::string& s, std::string_view prefix) {
			return s.substr(prefix.size());
		}

		// Case-insensitive prefix compare for path roots — Windows paths
		// can mix "C:/Users/foo" vs "C:\\Users\\Foo" with different casing on
		// the drive letter even though they refer to the same location.
		bool PathStartsWith(const std::filesystem::path& candidate, const std::filesystem::path& root) {
			auto canIt = candidate.begin();
			auto canEnd = candidate.end();
			auto rootIt = root.begin();
			auto rootEnd = root.end();
			for (; rootIt != rootEnd; ++rootIt, ++canIt) {
				if (canIt == canEnd) return false;
				if (rootIt->empty()) continue;
				if (rootIt->compare(*canIt) != 0) {
					// Fall back to case-insensitive compare for the drive
					// component on Windows — pure path::compare is byte-exact.
					const std::string a = rootIt->string();
					const std::string b = canIt->string();
					if (a.size() != b.size()) return false;
					for (size_t i = 0; i < a.size(); ++i) {
						if (std::tolower(static_cast<unsigned char>(a[i])) !=
							std::tolower(static_cast<unsigned char>(b[i]))) {
							return false;
						}
					}
				}
			}
			return true;
		}
	}

	std::string Resolve(const std::string& stored, const FunkeProject* project) {
		if (stored.empty()) return {};

		// Engine-shipped FunkeAssets — "funke:Textures/icon.png" → <FunkeAssets>/Textures/icon.png
		if (StartsWith(stored, k_FunkeAssetsPrefix)) {
			const std::string sub = StripPrefix(stored, k_FunkeAssetsPrefix);
			const std::string root = Path::ResolveFunkeAssets("");
			if (root.empty()) return {};
			std::filesystem::path candidate = std::filesystem::path(root) / sub;
			if (File::Exists(Path::ToUtf8(candidate))) return Path::ToUtf8(candidate);
			return {};
		}

		// Absolute path — accept verbatim when it exists (non-portable, but
		// supports the "I dragged a file from outside the project" case).
		std::filesystem::path p(stored);
		if (p.is_absolute()) {
			return File::Exists(Path::ToUtf8(p)) ? Path::ToUtf8(p) : std::string{};
		}

		if (!project) return {};

		// Project-relative ("Assets/foo.png" style).
		std::filesystem::path projectRel = std::filesystem::path(project->RootDirectory) / p;
		if (File::Exists(Path::ToUtf8(projectRel))) return Path::ToUtf8(projectRel);

		// Last-resort: project assets dir + bare filename. Mirrors the
		// fallback the runtime used historically when launched with a cwd
		// different from the project root.
		std::filesystem::path assetsRel = std::filesystem::path(project->AssetsDirectory) / p.filename();
		if (File::Exists(Path::ToUtf8(assetsRel))) return Path::ToUtf8(assetsRel);

		return {};
	}

	std::string NormalizeForStorage(const std::string& pickedAbsolute, const FunkeProject* project) {
		if (pickedAbsolute.empty()) return {};

		std::error_code ec;
		std::filesystem::path absFs = std::filesystem::weakly_canonical(
			std::filesystem::path(pickedAbsolute), ec);
		if (ec) absFs = std::filesystem::path(pickedAbsolute);

		// Inside FunkeAssets? Store as "funke:<subpath>" so the path stays
		// machine-independent (different installs put FunkeAssets in
		// different absolute locations) and the resolver can route through
		// Path::ResolveFunkeAssets at load time.
		const std::string funkeRootStr = Path::ResolveFunkeAssets("");
		if (!funkeRootStr.empty()) {
			std::filesystem::path funkeRoot = std::filesystem::weakly_canonical(
				std::filesystem::path(funkeRootStr), ec);
			if (ec) funkeRoot = std::filesystem::path(funkeRootStr);
			if (PathStartsWith(absFs, funkeRoot)) {
				std::filesystem::path rel = std::filesystem::relative(absFs, funkeRoot, ec);
				if (!ec && !rel.empty()) {
					std::string sub = rel.generic_string();
					return std::string(k_FunkeAssetsPrefix) + sub;
				}
			}
		}

		// Inside the project's Assets/ tree? Store relative to the project
		// root (matches the existing "Assets/foo.png" convention).
		if (project) {
			std::filesystem::path assetsDir = std::filesystem::weakly_canonical(
				std::filesystem::path(project->AssetsDirectory), ec);
			if (ec) assetsDir = std::filesystem::path(project->AssetsDirectory);
			if (PathStartsWith(absFs, assetsDir)) {
				std::filesystem::path rel = std::filesystem::relative(absFs, assetsDir.parent_path(), ec);
				if (!ec && !rel.empty()) return rel.generic_string();
			}
		}

		// Outside both trees — fall back to bare filename. Same behaviour
		// the old inline picker code had; preserved so existing projects
		// don't regress, but it produces an unresolvable path at load
		// time (no portable anchor). The picker UI lists a warning when
		// this branch fires.
		return absFs.filename().string();
	}

	std::string DefaultLogoPath() {
		const std::string root = Path::ResolveFunkeAssets("Textures");
		if (root.empty()) return {};
		// Exact case: the Web, Android and Linux file systems are case-sensitive.
		for (const char* name : { "Icon.png", "icon.png", "Funke64.png" }) {
			const std::filesystem::path candidate = std::filesystem::path(root) / name;
			if (File::Exists(Path::ToUtf8(candidate))) return Path::ToUtf8(candidate);
		}
		return {};
	}

	void DefaultLogoTint(float backgroundR, float backgroundG, float backgroundB, float outRgb[3]) {
		constexpr float k_Dark[3] = { 0.12f, 0.13f, 0.16f };
		auto linear = [](float c) {
			c = std::clamp(c, 0.0f, 1.0f);
			return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
		};
		auto luminance = [&](float r, float g, float b) {
			return 0.2126f * linear(r) + 0.7152f * linear(g) + 0.0722f * linear(b);
		};
		// WCAG contrast ratios of white and of the dark tint against the background; the larger one wins.
		const float background = luminance(backgroundR, backgroundG, backgroundB);
		const float whiteContrast = 1.05f / (background + 0.05f);
		const float darkContrast = (background + 0.05f) / (luminance(k_Dark[0], k_Dark[1], k_Dark[2]) + 0.05f);
		const bool dark = darkContrast > whiteContrast;
		for (int i = 0; i < 3; ++i) outRgb[i] = dark ? k_Dark[i] : 1.0f;
	}

	std::string DefaultSubtitleLine() {
		std::string profile;
#if defined(FUNKE_BUILD_RELEASE)
		profile = "Release";
#elif defined(FUNKE_BUILD_DEVELOPMENT)
		profile = "Development";
#else
		profile = "Development";
#endif
		const std::string platform = FNK_PLATFORM_NAME;
		// "  ·  " uses U+00B7 (middle dot), inside the Latin-1 supplement
		// the engine's text renderer + ImGui's default font both bake by
		// default. Higher codepoints would need the on-demand SDF path.
		return std::string("Funke ") + FNK_VERSION + "  \xC2\xB7  " + platform + "  \xC2\xB7  " + profile;
	}
}
