#include "UIEditorLayer.hpp"
#include "PrefabDrop.hpp"
#include "PrefabOverrides.hpp"
#include "Preferences.hpp"

#include "Bridge/PrefabPaths.hpp"
#include "Collections/AspectRatio.hpp"
#include "Components/General/NameComponent.hpp"
#include "Core/Application.hpp"
#include "Core/Window.hpp"
#include "DevTools/ScreenCapture.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/File.hpp"
#ifdef GetObject
#undef GetObject
#endif
#include "Serialization/SceneSerializerShared.hpp"
#include "Serialization/SceneSerializerStorage.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <filesystem>
#include <utility>

namespace Funke::UIEditor {
	std::string UIEditorLayer::GetBridgeBusyReason() const {
		if (!m_Shell || !m_Context.IsInitialized() || !Application::IsStartupLoadComplete()) return "the editor is still loading";
		if (m_BridgeQuit) return "the editor is closing";
		return m_Shell->BridgeBusy();
	}

	bool UIEditorLayer::IsPlayModeEntryPending() const { return m_Shell && m_Shell->WaitingForPlay(); }
	bool UIEditorLayer::BridgeAutoSavePrefabs() const { return Preferences::Get().AutoSavePrefabs; }

	bool UIEditorLayer::BridgeRequestPlay(std::string& error) {
		if (m_Context.IsEditingPrefab()) { error = "Close Prefab Mode before playing."; return false; }
		m_Shell->RunCommand("play");
		if (m_Context.IsPlaying() || IsPlayModeEntryPending()) return true;
		error = "Play mode did not start. Check the editor log.";
		return false;
	}

	void UIEditorLayer::BridgeRequestStop() { m_Shell->RunCommand("stop"); }
	void UIEditorLayer::SetPlayModePaused(bool paused) { m_Context.SetPaused(paused); }

	UndoStack& UIEditorLayer::GetBridgeUndoStack(Scene& scene) { return m_Context.SceneHistory(scene); }
	void UIEditorLayer::PrepareBridgeMutation(Scene&) { m_Shell->FinishEdits(); }
	void UIEditorLayer::BridgeDidMutate(Scene& scene) { m_Context.BridgeChanged(scene); }

	bool UIEditorLayer::BridgeSaveScenes(std::vector<std::string>& saved, std::string& error) {
		m_Shell->FinishEdits();
		return m_Context.SaveAll(&error, &saved);
	}

	bool UIEditorLayer::BridgeOpenScene(const std::string& requested, bool save, bool discard, std::string& error) {
		if (m_Context.IsPlaying() || IsPlayModeEntryPending() || (save && discard)) { error = "Stop Play and choose save or discard."; return false; }
		auto file = Path::FromUtf8(requested);
		const auto name = file.extension() == ".scene" ? Path::ToUtf8(file.stem()) : requested;
		const auto* project = ProjectManager::GetCurrentProject();
		const auto path = project ? project->GetSceneFilePath(name) : std::string{};
		Json::Value root;
		if (path.empty() || name == k_UISceneName || !SceneSerializer::PrepareFile(path, root, &error)
			|| !root.FindMember("name") || root.FindMember("name")->AsStringOr() != name) {
			if (error.empty()) error = "No project scene " + requested;
			return false;
		}
		if (file.extension() == ".scene") {
			if (file.is_relative()) file = Path::FromUtf8(project->RootDirectory) / file;
			std::error_code ec;
			if (!std::filesystem::equivalent(file, Path::FromUtf8(path), ec)) { error = "Scene path does not match the project."; return false; }
		}
		m_Shell->FinishEdits();
		if (m_Context.HasUnsavedScenes() && !save && !discard) { error = "Unsaved scenes. Pass --save or --discard."; return false; }
		if (!BridgeClosePrefab(save, discard, error)) return false;
		if (save && !m_Context.SaveAll(&error)) return false;
		if (SceneManager::IsSceneLoaded(name) && !m_Context.ActivateScene(name)) { error = "Cannot activate " + name; return false; }
		for (auto* scene : m_Context.ProjectScenes()) {
			if (scene != m_Context.GetEditedScene() && !m_Context.RemoveScene(scene->GetName(), error)) return false;
		}
		m_Options.Scene = m_Context.GetPaths().SceneName;
		if (!SwitchScene(name) || !TryInitialize()) { error = "Could not load " + name; return false; }
		return true;
	}

	bool UIEditorLayer::BridgePrepareQuit(bool save, bool discard, std::vector<std::string>& unsaved, std::string& error) {
		if (m_Context.IsPlaying() || IsPlayModeEntryPending()) { error = "Stop Play mode first."; return false; }
		if (save && discard) { error = "Choose save or discard."; return false; }
		m_Shell->FinishEdits();
		for (auto* scene : m_Context.ProjectScenes())
			if (scene->IsDirty()) unsaved.push_back("scene " + scene->GetName());
		if (m_Context.HasUnsavedScenes() && unsaved.empty()) unsaved.push_back("scene " + m_Context.GetPaths().SceneName);
		if (m_Context.IsEditingPrefab() && m_Context.IsDirty()) unsaved.push_back("prefab " + m_Context.EditName());
		if (!m_Shell->PrepareDocuments(save, discard, unsaved)) {
			error = save ? "Could not save open documents." : "Unsaved changes. Pass --save or --discard.";
			return false;
		}
		if (save && !m_Context.SaveForBuild(error)) return false;
		m_BridgeQuit = true;
		return true;
	}

	void UIEditorLayer::BridgeConfirmQuit() {
		if (std::exchange(m_BridgeQuit, false)) Application::Quit();
	}

	bool UIEditorLayer::BridgeSelectEntity(const std::string& name, std::string& selected, std::string& error) {
		if (name.empty()) { m_Context.Select(entt::null); return true; }
		auto candidates = m_Context.ProjectScenes();
		auto* current = m_Context.GetEditedScene();
		if (m_Context.IsEditingPrefab() || m_Context.IsPlaying()) candidates.clear();
		std::erase(candidates, current);
		candidates.insert(candidates.begin(), current);
		uint64_t id = 0;
		const auto parsed = std::from_chars(name.data(), name.data() + name.size(), id);
		for (auto* scene : candidates) {
			EntityHandle found = entt::null;
			if (parsed.ec == std::errc{} && parsed.ptr == name.data() + name.size()) scene->TryResolveEntityRef(id, found);
			if (found == entt::null)
				for (auto [handle, label] : scene->GetRegistry().view<NameComponent>().each())
					if (label.Name == name && !m_Context.IsEditorOnly(*scene, handle)) { found = handle; break; }
			if (!scene->IsValid(found) || m_Context.IsEditorOnly(*scene, found)) continue;
			m_Shell->FinishEdits();
			if (scene != current) {
				if (!m_Context.ActivateScene(scene->GetName())) break;
				m_Shell->OnSceneLoaded();
			}
			m_Context.Select(found);
			const auto* label = scene->GetRegistry().try_get<NameComponent>(found);
			selected = label ? label->Name : name;
			return true;
		}
		error = "No entity matching " + name;
		return false;
	}

	EditorBridgeHost::BridgePrefabEdit UIEditorLayer::GetBridgePrefabEdit() {
		if (!m_Context.IsEditingPrefab()) return {};
		return { m_Context.PrefabSource(), m_Context.EditPath(), m_Context.PrefabRoot(), m_Context.IsDirty() };
	}

	bool UIEditorLayer::BridgeOpenPrefab(const std::string& path, bool save, bool discard, std::string& error) {
		if (m_Context.IsPlaying() || IsPlayModeEntryPending() || (save && discard)) { error = "Cannot enter Prefab Mode."; return false; }
		if (m_Context.IsEditingPrefab() && m_Context.EditPath() == path) return true;
		m_Shell->FinishEdits();
		if (m_Context.IsEditingPrefab() && m_Context.IsDirty() && !discard) {
			if (!save) { error = "Unsaved prefab. Pass --save or --discard."; return false; }
			if (!BridgeSavePrefab(error)) return false;
		}
		if (!m_Context.OpenPrefab(path, error)) return false;
		m_Shell->OnSceneLoaded();
		return true;
	}

	bool UIEditorLayer::BridgeSavePrefab(std::string& error) {
		if (!m_Context.IsEditingPrefab()) { error = "No open prefab."; return false; }
		m_Shell->FinishEdits();
		return m_Context.SaveScene(&error);
	}

	bool UIEditorLayer::BridgeClosePrefab(bool save, bool discard, std::string& error) {
		if (!m_Context.IsEditingPrefab()) return true;
		m_Shell->FinishEdits();
		if (save && discard) { error = "Choose save or discard."; return false; }
		if (m_Context.IsDirty() && !discard) {
			if (!save) { error = "Unsaved prefab. Pass --save or --discard."; return false; }
			if (!BridgeSavePrefab(error)) return false;
		}
		m_Context.ClosePrefab();
		m_Shell->OnSceneLoaded();
		return true;
	}

	bool UIEditorLayer::BridgeApplyPrefab(Scene& scene, EntityHandle entity, bool& changed, std::string& path, std::string& error) {
		changed = false;
		PrepareBridgeMutation(scene);
		const auto root = SceneSerializer::GetPrefabInstanceRoot(scene, entity);
		if (root == entt::null) { error = "No prefab instance."; return false; }
		const auto edits = PrefabOverrides::Read(scene, root);
		path = edits.Path;
		if (!edits.CanApply) return true;
		size_t count = 0;
		if (!edits.Apply(scene, nullptr, count)) { error = "Could not apply prefab overrides."; return false; }
		m_Context.PrefabInstancesRefreshed(count);
		changed = true;
		return true;
	}

	bool UIEditorLayer::BridgeCreatePrefab(Scene& scene, EntityHandle entity, const std::string& requested, std::string& path, std::string& error) {
		const auto* project = ProjectManager::GetCurrentProject();
		if (!project || !scene.IsValid(entity) || m_Context.IsEditorOnly(scene, entity)) { error = "Invalid prefab source."; return false; }
		PrepareBridgeMutation(scene);
		if (&scene != m_Context.GetEditedScene()) {
			if (!m_Context.ActivateScene(scene.GetName())) { error = "Close Prefab Mode first."; return false; }
			m_Shell->OnSceneLoaded();
		}
		auto stem = scene.GetEntity(entity).GetName();
		for (char& ch : stem) if (std::string_view("<>:\"/\\|?*").find(ch) != std::string_view::npos || (unsigned char)ch < 32) ch = '_';
		auto file = requested.empty() ? BridgePaths::FreePrefabPath(Path::FromUtf8(project->AssetsDirectory) / "Prefabs", stem.empty() ? "Entity" : stem)
			: BridgePaths::ResolveBridgePrefabTarget(*project, requested, error);
		if (file.empty()) return false;
		std::error_code ec;
		std::filesystem::create_directories(file.parent_path(), ec);
		path = Path::ToUtf8(file);
		auto change = m_Context.AssetHistory().Begin({ path }, "Create Prefab");
		if (ec || !change || !PrefabDrop::Create(m_Context, entity, path, *change)) { error = "Could not create " + path; return false; }
		AssetRegistry::ImportAssetPathIncremental(path);
		m_Context.AssetHistory().Commit(change);
		m_Context.AssetEditRecorded();
		m_Shell->RunCommand("project.refresh");
		return true;
	}

	bool UIEditorLayer::BridgeCreatePrefabVariant(const std::string& base, const std::string& requested, std::string& path, std::string& error) {
		const auto* project = ProjectManager::GetCurrentProject();
		const auto guid = AssetRegistry::GetOrCreateAssetUUID(base);
		Json::Value expanded;
		if (!project || !guid || !SceneSerializer::ResolvePrefabSource(guid, expanded)) { error = "Invalid base prefab."; return false; }
		const auto source = Path::FromUtf8(base);
		auto file = requested.empty() ? BridgePaths::FreePrefabPath(source.parent_path(), Path::ToUtf8(source.stem()) + " Variant")
			: BridgePaths::ResolveBridgePrefabTarget(*project, requested, error);
		if (file.empty()) return false;
		std::error_code ec;
		std::filesystem::create_directories(file.parent_path(), ec);
		path = Path::ToUtf8(file);
		auto change = m_Context.AssetHistory().Begin({ path }, "Create Variant");
		auto root = Json::Value::MakeObject();
		root.AddMember("version", Json::Value(SceneSerializerInternal::k_SceneFormatVersion));
		root.AddMember("type", Json::Value("Prefab"));
		root.AddMember("PrefabRef", Json::Value(std::to_string(guid)));
		root.AddMember("Overrides", Json::Value::MakeObject());
		if (ec || !change || !SceneSerializerStorage::WriteRootToFile(path, root, SceneSerializationFormat::Json)) {
			error = "Could not create " + path;
			return false;
		}
		AssetRegistry::ImportAssetPathIncremental(path);
		m_Context.AssetHistory().Commit(change);
		m_Context.AssetEditRecorded();
		m_Shell->RunCommand("project.refresh");
		return true;
	}

	void UIEditorLayer::UpdateProjectThumbnail() {
		const bool dirty = m_Context.IsDirty();
		const bool saved = std::exchange(m_ThumbnailSceneWasDirty, dirty) && !dirty;
		if (m_Context.IsPlaying() || m_Context.IsEditingPrefab()) return;
		// The first capture waits for textures and scripts to settle after the project opens.
		const bool initial = !m_ThumbnailCaptured && ++m_ThumbnailFrames > 90;
		if (!saved && !initial) return;
		m_ThumbnailCaptured = true;
		const auto* project = ProjectManager::GetCurrentProject();
		const auto& view = m_Context.GetGameView();
		if (!project || !view.IsValid()) return;

		// The game's own aspect, so portrait games aren't squashed.
		float aspect = AspectRatioFromLabel(project->BuildAspect);
		if (aspect <= 0) aspect = AspectRatioFromLabel(project->GameViewAspect);
		if (aspect <= 0 && view.Width > 0 && view.Height > 0) aspect = float(view.Width) / float(view.Height);
		aspect = aspect <= 0 ? 16.f / 9 : std::clamp(aspect, .25f, 4.f);
		constexpr float k_LongSide = 480;
		const int width = std::max(1, int(std::round(k_LongSide * std::min(1.f, aspect))));
		const int height = std::max(1, int(std::round(k_LongSide / std::max(1.f, aspect))));
		std::vector<uint8_t> pixels;
		std::string error;
		if (!BridgeRenderGameView(width, height, pixels, error)) {
			FNK_CORE_WARN_TAG("UIEditor", "Project thumbnail: {}", error);
			return;
		}
		const auto directory = Path::FromUtf8(project->RootDirectory) / ".funke";
		std::error_code ec;
		std::filesystem::create_directories(directory, ec);
		if (!ScreenCapture::WritePng(Path::ToUtf8(directory / "thumbnail.png"), uint32_t(width), uint32_t(height), pixels))
			FNK_CORE_WARN_TAG("UIEditor", "Could not write the project thumbnail");
	}

	void UIEditorLayer::SetBridgeSurfaceSize(int width, int height) {
		m_Context.SurfaceWidth = width;
		m_Context.SurfaceHeight = height;
		if (width > 0) m_Context.ResizeGameView(width, height);
		m_Context.NotifySceneChanged();
	}

	bool UIEditorLayer::GetGameViewSurfaceSize(int& width, int& height) const {
		const auto& view = m_Context.GetGameView();
		width = m_Context.SurfaceWidth ? m_Context.SurfaceWidth : view.Width;
		height = m_Context.SurfaceHeight ? m_Context.SurfaceHeight : view.Height;
		return width > 0 && height > 0;
	}

	bool UIEditorLayer::BridgeRenderGameView(int width, int height, std::vector<uint8_t>& output, std::string& error) {
		auto* app = Application::GetInstance();
		const auto view = m_Context.GetGameView();
		if (!app || !view.IsValid()) { error = "The active scene has no game camera."; return false; }
		if (!m_Context.ResizeGameView(width, height)) { error = "Could not resize the game surface."; return false; }
		CameraTextures::RequestRender(*view.Owner, view.Camera, view.Is3D);
		CameraTextures::Render(app->GetRenderer2D(), app->GetRenderer3D());
		const auto* buffer = CameraTextures::GetFramebuffer(*view.Owner, view.Camera);
		const bool read = buffer && buffer->GetWidth() == width && buffer->GetHeight() == height && buffer->ReadPixelsRGBA8(output);
		m_Context.ResizeGameView(view.Width, view.Height);
		if (!read) { error = "Could not read the Game View framebuffer."; return false; }
		for (size_t i = 3; i < output.size(); i += 4) output[i] = 255;
		return true;
	}
}
