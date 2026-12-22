#pragma once
#include "Core/Time.hpp"
#include "Core/EngineModules.hpp"
#include "Editor/EditorRestart.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/RenderSettings.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Scripting/ScriptEngine.hpp"

#include <optional>
#include <utility>

namespace Funke::ProjectSettingsReload {
	inline bool IsRenderBackendRunning(FunkeProject::RenderBackend backend) {
		const GraphicsApi running = RenderApi::GetGraphicsApi();
		switch (backend) {
			case FunkeProject::RenderBackend::Direct3D11: return running == GraphicsApi::Direct3D11;
			case FunkeProject::RenderBackend::Direct3D12: return running == GraphicsApi::Direct3D12;
			case FunkeProject::RenderBackend::Vulkan: return running == GraphicsApi::Vulkan;
			case FunkeProject::RenderBackend::OpenGL: return running == GraphicsApi::OpenGL;
			case FunkeProject::RenderBackend::Metal: return running == GraphicsApi::Metal;
			case FunkeProject::RenderBackend::OpenGLES: return running == GraphicsApi::OpenGLES;
			case FunkeProject::RenderBackend::Auto:
				// Match the first automatic candidate in WebGPUApi.cpp::BackendCandidates.
				// If it is already running, Auto will select it without needing a new device.
				// Other running APIs may be explicit overrides, so keep prompting for those.
#if defined(FNK_PLATFORM_WINDOWS)
				return running == GraphicsApi::Direct3D12;
#elif defined(FNK_PLATFORM_MACOS) || defined(FNK_PLATFORM_IOS)
				return running == GraphicsApi::Metal;
#elif defined(FNK_PLATFORM_WEB)
				return running == GraphicsApi::WebGPU;
#else
				return running == GraphicsApi::Vulkan;
#endif
		}
		return false;
	}

	inline void SyncRestartReasons(std::optional<FunkeProject::RenderBackend>& launchBackend) {
		// Module changes come from the Package Manager, package installs and project.json edits alike.
		if (const FunkeProject* project = ProjectManager::GetCurrentProject()) {
			for (EngineModule module : k_AllEngineModules) {
				const std::string id(EngineModules::GetId(module));
				const bool wanted = project->HasModule(id);
				if (!EngineModules::IsCompiled(module) || wanted == EngineModules::IsActive(module)) {
					EditorRestart::Withdraw("module:" + id);
				}
				else {
					EditorRestart::Request("module:" + id, (wanted ? "Engine module added: " : "Engine module removed: ") + id);
				}
			}
			// The GPU device picks its backend once; only project settings affect the editor, not build profiles.
			if (!launchBackend) launchBackend = project->ActiveRenderBackend;
			if (project->ActiveRenderBackend == *launchBackend
				|| IsRenderBackendRunning(project->ActiveRenderBackend)) {
				EditorRestart::Withdraw("render-backend");
			}
			else {
				EditorRestart::Request("render-backend", std::string("Rendering API: ")
					+ FunkeProject::RenderBackendToString(*launchBackend) + " -> "
					+ FunkeProject::RenderBackendToString(project->ActiveRenderBackend), EditorRestart::Kind::Restart);
			}
		}
	}

	// Call after settling the editor's active fields. The editor keeps pointers to the project.
	inline void Apply(FunkeProject& current, FunkeProject reloaded) {
		const FunkeProject previous = std::move(current);
		reloaded.LegacyEditorPrefs = previous.LegacyEditorPrefs;
		if (reloaded.ProjectFormatVersion < FunkeProject::k_CurrentProjectFormatVersion) {
			// Save() refuses older formats; the next editor save writes the migrated file.
			reloaded.ProjectFormatVersion = FunkeProject::k_CurrentProjectFormatVersion;
		}
		current = std::move(reloaded);

		ProjectManager::ApplyCurrentProjectSettings();
		Time::SetFixedDeltaTime(current.GetFixedDeltaTimeSeconds());
		if (!(current.Graphics == previous.Graphics)) {
			RenderSettings::Apply(current.Graphics);
		}
		if (current.CustomDefines != previous.CustomDefines || current.ActiveBuildProfile != previous.ActiveBuildProfile) {
			(void)current.WriteManagedDefinesProps();
		}

		const auto activeGlobalSystems = [](const FunkeProject& p) {
			std::vector<std::string> names;
			for (const FunkeProject::GlobalSystemRegistration& registration : p.GlobalSystems) {
				if (registration.Active && !registration.ClassName.empty()) names.push_back(registration.ClassName);
			}
			return names;
		};
		const std::vector<std::string> globalSystems = activeGlobalSystems(current);
		if (ScriptEngine::IsInitialized() && globalSystems != activeGlobalSystems(previous)) {
			ScriptEngine::ShutdownGlobalSystems();
			ScriptEngine::InitializeGlobalSystems(globalSystems);
		}
	}
}
