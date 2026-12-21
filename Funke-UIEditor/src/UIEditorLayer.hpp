#pragma once
#include "Core/Layer.hpp"
#include "EditorShell.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Funke::UIEditor {
	struct LaunchOptions {
		std::string ProjectRoot;
		std::string Scene;
		// --screenshot <path> after --screenshot-after seconds (wall clock from the moment the UI is up).
		std::string ScreenshotPath;
		float ScreenshotAfter = 2.0f;
		// Negative: never; with a screenshot and no --exit-after, half a second after the capture is written.
		float ExitAfter = -1.0f;
		// Test hook: select this entity (by name) once the UI is up.
		std::string Select;
	};

	// What Reload App carries across Application::Reload: the layer and shell are rebuilt, this stays.
	struct ReloadState {
		bool Pending = false;
		int Count = 0;
		std::string Scene;
		std::vector<uint64_t> Selection;
		uint64_t Primary = 0;
		// Shell commands that open the OS windows that were open ("window.preferences").
		std::vector<std::string> Windows;
		// The automation clock, so --screenshot and --exit-after keep counting from the first start.
		float Clock = 0, CaptureDoneAt = -1;
		bool ScreenshotRequested = false;
	};
	ReloadState& GetReloadState();

	// Hosts the editor: mounts the UI on the UI scene once both scenes loaded, drives the document's input while the
	// edited scene stays in edit mode (no scene update runs), dispatches its events and serves the automation flags.
	class UIEditorLayer final : public Layer {
	public:
		UIEditorLayer(EditorContext& context, LaunchOptions options);
		void OnUpdate(Application& app, float deltaSeconds) override;
		// After the camera textures rendered: the animation preview puts the authored values back.
		void OnPreRender(Application& app) override;
		void OnDetach(Application& app) override;
		void Shutdown();

	private:
		bool TryInitialize();
		void FeedInput();
		void RunAutomation(float deltaSeconds);
		void ApplyCursor();
		void SwitchScene(const std::string& name);
		void ReloadApp();

		EditorContext& m_Context;
		LaunchOptions m_Options;
		std::unique_ptr<EditorShell> m_Shell;
		float m_Clock = 0;
		bool m_ScreenshotRequested = false, m_QuitRequested = false;
		float m_CaptureDoneAt = -1;
	};
}
