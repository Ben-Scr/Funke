#include "pch.hpp"
#include "Project/BuildPlatformSupport.hpp"

#include "Project/PlatformPackages.hpp"

namespace Funke {

	std::optional<BuildPlatform> BuildPlatformSupport::HostDesktopPlatform() {
#if defined(FNK_PLATFORM_WINDOWS)
		return BuildPlatform::Windows;
#elif defined(FNK_PLATFORM_LINUX)
		return BuildPlatform::Linux;
#elif defined(FNK_PLATFORM_MACOS)
		return BuildPlatform::MacOS;
#else
		return std::nullopt;
#endif
	}

	bool BuildPlatformSupport::IsHostDesktop(BuildPlatform platform) {
		const std::optional<BuildPlatform> host = HostDesktopPlatform();
		return host && *host == platform;
	}

	bool BuildPlatformSupport::IsAvailable(BuildPlatform platform) {
		if (IsHostDesktop(platform)) return true;
		const std::optional<PlatformPackageInfo> package = PlatformPackages::FindForPlatform(platform);
		return package && package->SupportsHost(PlatformPackages::CurrentHostName());
	}

	std::optional<PlatformPackageInfo> BuildPlatformSupport::GetPackage(BuildPlatform platform) {
		if (IsHostDesktop(platform)) return std::nullopt;
		return PlatformPackages::FindForPlatform(platform);
	}

	std::string BuildPlatformSupport::UnavailableReason(BuildPlatform platform) {
		if (IsAvailable(platform)) return {};
		const std::string displayName = FunkeBuildProfile::PlatformDisplayName(platform);
		if (const std::optional<PlatformPackageInfo> package = PlatformPackages::FindForPlatform(platform)) {
			return package->Name + " is installed but cannot build on this computer (supported hosts: "
				+ package->Hosts + ").";
		}
		// No package adds these: a desktop game is built by the Funke that runs on that system.
		if (platform == BuildPlatform::Linux || platform == BuildPlatform::MacOS || platform == BuildPlatform::Windows) {
			std::string reason = displayName + " games are built on " + displayName + ". Open the project in Funke there.";
#if defined(FNK_PLATFORM_WINDOWS)
			if (platform == BuildPlatform::Linux) reason += " With Funke in WSL, `funke build --platform Linux --worker wsl` does it from here.";
#endif
			return reason;
		}
		return displayName + " platform support is not installed. Install the Funke.Platform."
			+ FunkeBuildProfile::PlatformToString(platform) + " package (Package Manager > Platforms).";
	}

} // namespace Funke
