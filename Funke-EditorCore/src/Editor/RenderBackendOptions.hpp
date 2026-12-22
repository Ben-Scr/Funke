#pragma once
#include "Project/FunkeProject.hpp"

namespace Funke::EditorSettingsUI {
	struct RenderBackendOption {
		FunkeProject::RenderBackend Backend;
		const char* Label;
	};

	inline constexpr RenderBackendOption k_RenderBackendOptions[] = {
		{ FunkeProject::RenderBackend::Auto,       "Auto (platform best)" },
		{ FunkeProject::RenderBackend::Vulkan,     "Vulkan" },
		{ FunkeProject::RenderBackend::Direct3D11, "Direct3D 11" },
		{ FunkeProject::RenderBackend::Direct3D12, "Direct3D 12" },
		{ FunkeProject::RenderBackend::Metal,      "Metal" },
		{ FunkeProject::RenderBackend::OpenGL,     "OpenGL" },
		{ FunkeProject::RenderBackend::OpenGLES,   "OpenGL ES" },
	};

	inline constexpr bool IsRenderBackendSupportedOnHost(FunkeProject::RenderBackend backend) {
		if (backend == FunkeProject::RenderBackend::Auto) return true;
#if defined(FNK_PLATFORM_WINDOWS)
		return backend == FunkeProject::RenderBackend::Vulkan
			|| backend == FunkeProject::RenderBackend::Direct3D11
			|| backend == FunkeProject::RenderBackend::Direct3D12
			|| backend == FunkeProject::RenderBackend::OpenGL;
#elif defined(FNK_PLATFORM_MACOS)
		return backend == FunkeProject::RenderBackend::Metal;
#elif defined(FNK_PLATFORM_LINUX)
		return backend == FunkeProject::RenderBackend::Vulkan
			|| backend == FunkeProject::RenderBackend::OpenGL
			|| backend == FunkeProject::RenderBackend::OpenGLES;
#else
		return false;
#endif
	}
}
