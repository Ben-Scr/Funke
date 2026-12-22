#pragma once

#include "Core/Application.hpp"
#include "Video/VideoPlayers.hpp"

namespace Funke {
	class ApplicationEditorAccess {
	public:
		static void SetPlaymodePaused(bool paused)
		{
			if (Application::s_Instance) {
				Application::s_Instance->m_IsGameplayPaused = paused;
				VideoPlayers::SetSuspended(paused);
			}
		}

		static bool IsPlaymodePaused()
		{
			return Application::s_Instance ? Application::s_Instance->m_IsGameplayPaused : false;
		}

		static void SetGameInputEnabled(bool enabled)
		{
			if (Application::s_Instance) {
				Application::s_Instance->m_IsScriptInputEnabled = enabled;
			}
		}

		static bool IsGameInputEnabled()
		{
			return Application::s_Instance ? Application::s_Instance->m_IsScriptInputEnabled : true;
		}

		// A minimized window pauses the engine. The Editor Bridge clears the flag while it works so a minimized editor
		// keeps updating and rendering offscreen; the window's own minimize/restore events still set it.
		static bool IsMinimizedPauseActive()
		{
			return Application::s_Instance ? Application::s_Instance->m_IsMinimized.load() : false;
		}

		static void SetMinimizedPauseActive(bool minimized)
		{
			if (Application::s_Instance) {
				Application::s_Instance->m_IsMinimized = minimized;
			}
		}

		// Application.Quit() in the editor raises this flag instead of closing the process; poll+consume each frame via the normal stop-play path.
		static bool ConsumeQuitStopPlayRequest()
		{
			if (!Application::s_Instance) return false;
			const bool requested = Application::s_Instance->m_EditorStopPlayRequested;
			Application::s_Instance->m_EditorStopPlayRequested = false;
			return requested;
		}

		// Note: `RequestEditorStopPlay()` lives on `Application` (Core) because the
		// engine-side script bindings (ScriptBindingsScene) need to signal the editor
		// without depending on editor-side headers. Don't duplicate it here.

		// Called at editor play-mode entry so every play session starts at t=0 with a deterministic first delta
		// (see Application::StartGameClock); built games get this when their startup scenes are loaded.
		static void MarkGameStart()
		{
			Application::StartGameClock();
		}

	private:
		ApplicationEditorAccess() = delete;
	};
}
