#pragma once
#include "Bridge/EditorBridgeHost.hpp"
#include "Core/Layer.hpp"
#include "Core/Window.hpp"
#include "EditorShell.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Funke::UIEditor {
	struct LaunchOptions {
		std::string ProjectRoot;
		std::string Scene;
		// The startup load can finish after the layer was created.
		std::shared_ptr<std::string> RecoveredScene;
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
		std::vector<std::string> Scenes;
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
	class UIEditorLayer final : public Layer, public EditorBridgeHost {
	public:
		UIEditorLayer(EditorContext& context, LaunchOptions options);
		void OnAttach(Application& app) override;
		void OnUpdate(Application& app, float deltaSeconds) override;
		// After the camera textures rendered: the animation preview puts the authored values back.
		void OnPreRender(Application& app) override;
		void OnPostRender(Application& app) override;
		void OnDetach(Application& app) override;
		void Shutdown();
		bool BridgeHidden(const Scene& scene, EntityHandle handle) const override { return m_Context.IsEditorOnly(scene, handle); }
		const Scene* BridgeOverlay() const override { return m_Context.GetUIScene(); }
		bool BridgeAutoSavePrefabs() const override;
		void BridgeDidMutate(Scene& scene) override;
		std::string GetBridgeBusyReason() const override;
		bool IsPlayModeEntryPending() const override;
		bool BridgeRequestPlay(std::string& outError) override;
		void BridgeRequestStop() override;
		void SetPlayModePaused(bool paused) override;
		bool BridgeOpenScene(const std::string& sceneNameOrPath, bool saveFirst, bool discardChanges, std::string& outError) override;
		bool BridgeSaveScenes(std::vector<std::string>& outSaved, std::string& outError) override;
		bool BridgePrepareQuit(bool save, bool discard, std::vector<std::string>& outUnsaved, std::string& outError) override;
		void BridgeConfirmQuit() override;
		UndoStack& GetBridgeUndoStack(Scene& scene) override;
		void PrepareBridgeMutation(Scene& scene) override;
		bool BridgeApplyPrefab(Scene& scene, EntityHandle entity, bool& outChanged, std::string& outPrefabPath, std::string& outError) override;
		BridgePrefabEdit GetBridgePrefabEdit() override;
		bool BridgeOpenPrefab(const std::string& path, bool save, bool discard, std::string& outError) override;
		bool BridgeSavePrefab(std::string& outError) override;
		bool BridgeClosePrefab(bool save, bool discard, std::string& outError) override;
		bool BridgeCreatePrefab(Scene& scene, EntityHandle entity, const std::string& requestedPath, std::string& outPath, std::string& outError) override;
		bool BridgeCreatePrefabVariant(const std::string& basePath, const std::string& requestedPath, std::string& outPath, std::string& outError) override;
		bool BridgeSelectEntity(const std::string& nameOrId, std::string& outSelected, std::string& outError) override;
		bool BridgeRenderGameView(int width, int height, std::vector<uint8_t>& outRgba, std::string& outError) override;
		void SetBridgeSurfaceSize(int width, int height) override;
		bool GetGameViewSurfaceSize(int& outWidth, int& outHeight) const override;

	private:
		bool TryInitialize();
		void FeedInput();
		void RunAutomation(float deltaSeconds);
		void ApplyCursor();
		void UpdateIdle(Application& app);
		// <project>/.funke/thumbnail.png, the Launcher's preview: once after opening, then on every save.
		void UpdateProjectThumbnail();
		bool SwitchScene(const std::string& name);
		bool m_BridgeQuit = false;
		bool m_ThumbnailSceneWasDirty = false, m_ThumbnailCaptured = false;
		int m_ThumbnailFrames = 0;
		void ReloadApp();

		EditorContext& m_Context;
		Window::UIRegion m_GameRegion{};
		LaunchOptions m_Options;
		std::unique_ptr<EditorShell> m_Shell;
		float m_Clock = 0;
		bool m_ScreenshotRequested = false, m_QuitRequested = false;
		float m_CaptureDoneAt = -1;
	};
}
