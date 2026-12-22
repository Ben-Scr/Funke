#pragma once
#include "Scene/EntityHandle.hpp"

#include <memory>
#include <string>
#include <vector>

namespace Funke {
	class Scene;
	class UndoStack;

	// Main-thread editor operations. Transport, command validation, scripting and jobs are shared.
	class EditorBridgeHost {
	public:
		virtual ~EditorBridgeHost() = default;
		struct BridgePrefabEdit {
			std::weak_ptr<Scene> EditScene;
			std::string Path;
			EntityHandle Root = entt::null;
			bool Dirty = false;
		};
		virtual bool BridgeHidden(const Scene&, EntityHandle) const { return false; }
		virtual const Scene* BridgeOverlay() const { return nullptr; }
		virtual bool BridgeAutoSavePrefabs() const = 0;
		virtual void BridgeDidMutate(Scene&) {}
		virtual std::string GetBridgeBusyReason() const = 0;
		virtual bool IsPlayModeEntryPending() const = 0;
		virtual bool BridgeRequestPlay(std::string& outError) = 0;
		virtual void BridgeRequestStop() = 0;
		virtual void SetPlayModePaused(bool paused) = 0;
		virtual bool BridgeOpenScene(const std::string& sceneNameOrPath, bool saveFirst, bool discardChanges, std::string& outError) = 0;
		virtual bool BridgeSaveScenes(std::vector<std::string>& outSaved, std::string& outError) = 0;
		virtual bool BridgePrepareQuit(bool save, bool discard, std::vector<std::string>& outUnsaved, std::string& outError) = 0;
		virtual void BridgeConfirmQuit() = 0;
		virtual UndoStack& GetBridgeUndoStack(Scene& scene) = 0;
		virtual void PrepareBridgeMutation(Scene& scene) = 0;
		virtual bool BridgeApplyPrefab(Scene& scene, EntityHandle entity, bool& outChanged, std::string& outPrefabPath, std::string& outError) = 0;
		virtual BridgePrefabEdit GetBridgePrefabEdit() = 0;
		virtual bool BridgeOpenPrefab(const std::string& path, bool save, bool discard, std::string& outError) = 0;
		virtual bool BridgeSavePrefab(std::string& outError) = 0;
		virtual bool BridgeClosePrefab(bool save, bool discard, std::string& outError) = 0;
		virtual bool BridgeCreatePrefab(Scene& scene, EntityHandle entity, const std::string& requestedPath, std::string& outPath, std::string& outError) = 0;
		virtual bool BridgeCreatePrefabVariant(const std::string& basePath, const std::string& requestedPath, std::string& outPath, std::string& outError) = 0;
		virtual bool BridgeSelectEntity(const std::string& nameOrId, std::string& outSelected, std::string& outError) = 0;
		virtual bool BridgeRenderGameView(int width, int height, std::vector<uint8_t>& outRgba, std::string& outError) = 0;
		virtual void SetBridgeSurfaceSize(int width, int height) = 0;
		virtual bool GetGameViewSurfaceSize(int& outWidth, int& outHeight) const = 0;
	};
}
