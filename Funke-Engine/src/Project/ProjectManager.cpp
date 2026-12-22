#include "pch.hpp"
#include "Project/ProjectManager.hpp"
#include "Project/FunkeProject.hpp"
#if FUNKE_WITH_PHYSICS2D
#include "Physics/PhysicsSystem2D.hpp"
#endif
#if FUNKE_WITH_PHYSICS3D
#include "Physics3D/PhysicsSystem3D.hpp"
#include "Scene/SceneManager.hpp"
#endif
#include "Assets/AssetRegistry.hpp"
#include "Assets/AssetBundle.hpp"
#include "Localization/GameLocalization.hpp"
#include "Serialization/Path.hpp"
#if FUNKE_WITH_APPLICATION
#include "Serialization/PrefabTemplateCache.hpp"
#include "Core/Application.hpp"
#include "Graphics/Text/FontManager.hpp"
#endif

namespace Funke {

	std::unique_ptr<FunkeProject> ProjectManager::s_CurrentProject = nullptr;

	void ProjectManager::SetCurrentProject(std::unique_ptr<FunkeProject> project, bool assetsImmutable) {
		if (!assetsImmutable || !project) AssetBundle::UnmountAll();
		s_CurrentProject = std::move(project);
		ApplyCurrentProjectSettings();

		// Set immutability before anything triggers a rebuild (see header). Standalone runtimes then
		// trust the shipped manifest; the editor stays mutable so on-disk edits are detected.
		AssetRegistry::SetAssetsImmutable(assetsImmutable);

		// Mark dirty but DON'T Sync() here: the rebuild is the multi-second walk on an asset-heavy
		// project, and SetCurrentProject runs before the window exists (CreateApplication). Leaving it
		// dirty lets the first lazy consumer — the deferred startup scene load, which runs behind the
		// splash — trigger the single rebuild, off the pre-window critical path.
		AssetRegistry::MarkDirty();

		if (s_CurrentProject && !s_CurrentProject->AssetsDirectory.empty()) {
			GameLocalization::Load(Path::FromUtf8(s_CurrentProject->AssetsDirectory) / "Localization");
		}
		else {
			GameLocalization::Unload();
		}

#if FUNKE_WITH_APPLICATION
		// Invalidate stale prefab templates and re-point the file watcher at the new project root.
		PrefabTemplateCache& cache = PrefabTemplateCache::Get();
		cache.InvalidateAll();
#if FUNKE_WITH_EDITOR
		// The .prefab auto-invalidation watcher is an editor-authoring convenience: a
		// standalone runtime never edits prefabs, so starting it there only pays a recursive
		// Assets/ walk for nothing. Gate on the editor host at runtime — FUNKE_WITH_EDITOR is
		// still 1 in Development standalone builds (only Dist strips it).
		if (Application::IsEditor()
			&& s_CurrentProject != nullptr && !s_CurrentProject->AssetsDirectory.empty()) {
			cache.InitializeForProject(s_CurrentProject->AssetsDirectory);
		}
		else {
			cache.Shutdown();
		}
#endif
#endif
	}

	void ProjectManager::ApplyPhysicsDefaults() {
		const Vec2 gravity2D = s_CurrentProject ? s_CurrentProject->PhysicsGravity2D : Vec2(0, -9.8f);
		const Vec3 gravity3D = s_CurrentProject ? s_CurrentProject->PhysicsGravity3D : Vec3(0, -9.81f, 0);
#if FUNKE_WITH_PHYSICS2D
		if (PhysicsSystem2D::IsInitialized()) {
			PhysicsSystem2D::GetMainPhysicsWorld().SetGravity(gravity2D);
			PhysicsSystem2D::WakeAllBodies();
		}
#endif
#if FUNKE_WITH_PHYSICS3D
		SceneManager::ForeachLoadedScene([&](Scene& scene) {
			if (!scene.HasSystem<PhysicsSystem3D>()) return;
			if (auto* world = PhysicsSystem3D::FindWorld(scene, false)) world->SetGravity(gravity3D);
		});
#endif
	}

	void ProjectManager::ApplyCurrentProjectSettings() {
		ApplyPhysicsDefaults();
#if FUNKE_WITH_APPLICATION
		// Pure static setters, safe even before FontManager::Initialize.
        FontManager::SetFallbackFonts(s_CurrentProject ? s_CurrentProject->FontFallbackAssets : std::vector<uint64_t>{});
        FontManager::SetSystemFallbackEnabled(!s_CurrentProject || s_CurrentProject->FontSystemFallback);
		if (s_CurrentProject) {
			FontManager::SetBakeStep(s_CurrentProject->FontBakeStep);
			FontManager::SetAtlasMemoryBudgetMB(s_CurrentProject->FontAtlasBudgetMB);
		}
#endif
	}

	FunkeProject* ProjectManager::GetCurrentProject() {
		return s_CurrentProject.get();
	}

	bool ProjectManager::HasProject() {
		return s_CurrentProject != nullptr;
	}

} // namespace Funke
