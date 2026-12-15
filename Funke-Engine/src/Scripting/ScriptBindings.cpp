#include "pch.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptBindingsInternal.hpp"
#include "Scripting/ScriptEntityReference.hpp"
#include "Graphics/GameViews.hpp"
#include "Scripting/ScriptPreferences.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptEditorGui.hpp"
#include "Core/Application.hpp"
#include "Core/Window.hpp"
#include "Components/Graphics/CameraOutput.hpp"
// Camera2DComponent is FUNKE_API, so including it emits its inline members, which a build without 2D cannot link.
#if FUNKE_WITH_2D
#include "Components/Graphics/Camera2DComponent.hpp"
#endif
#if FUNKE_WITH_3D
#include "Components/Graphics/Camera3DComponent.hpp"
#endif
#include "Scene/SceneExecutionContext.hpp"
#include "Scene/SceneManager.hpp"
#include "DevTools/DevConsole.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/Tags.hpp"

namespace Funke {
	bool ScriptBindings::IsScriptInputEnabled()
	{
		return Application::s_Instance && Application::s_Instance->m_IsScriptInputEnabled && !DevConsole::IsOpen();
	}

	EntityHandle ToEntityHandle(uint64_t id)
	{
		return static_cast<EntityHandle>(static_cast<uint32_t>(id));
	}

	uint64_t FromEntityHandle(EntityHandle handle)
	{
		return static_cast<uint64_t>(static_cast<uint32_t>(handle));
	}

	uint64_t GetEntityScriptId(const Scene& scene, EntityHandle handle)
	{
		// Returns the persistent UUID so all script-side entity IDs match Entity.ID and serialized refs; falls back to entt handle during mid-construction before UUIDComponent is added.
		if (scene.IsValid(handle)) {
			const uint64_t persistentId = scene.GetEntityPersistentID(handle);
			if (persistentId != 0) {
				return persistentId;
			}
		}

		return FromEntityHandle(handle);
	}

	bool TryResolveEntityByUUID(const Scene& scene, uint64_t entityID, EntityHandle& outHandle)
	{
		return scene.TryResolveEntityRef(entityID, outHandle);
	}

	bool ResolveEntityReference(uint64_t entityID, Scene*& outScene, EntityHandle& outHandle)
	{
		outScene = nullptr;
		outHandle = entt::null;

		if (entityID == 0) {
			return false;
		}

		// Never fall back to ToEntityHandle(entityID) — UUIDs would truncate and silently alias entt handles.
		Scene* currentScene = GetCurrentExecutionScene();
		if (!currentScene) {
			currentScene = ScriptEngine::GetScene();
		}
		if (currentScene) {
			if (TryResolveEntityByUUID(*currentScene, entityID, outHandle)) {
				outScene = currentScene;
				return true;
			}
		}

		SceneManager::ForeachLoadedScene([&](const Scene& scene) {
			if (outScene || &scene == currentScene) {
				return;
			}

			EntityHandle resolvedHandle = entt::null;
			if (TryResolveEntityByUUID(scene, entityID, resolvedHandle)) {
				outScene = const_cast<Scene*>(&scene);
				outHandle = resolvedHandle;
			}
		});

		return outScene != nullptr;
	}

	Scene* GetScene()
	{
		if (Scene* scene = GetCurrentExecutionScene()) {
			return scene;
		}

		Scene* scene = ScriptEngine::GetScene();
		if (scene) {
			return scene;
		}

		return ResolveImplicitScene();
	}

	void PopulateNonComponentBindings(NativeBindings& b);
	void PopulatePostProcessingBindings(NativeBindings& b);
	void PopulateEcbBindings(NativeBindings& b);
	void PopulateJobsBindings(NativeBindings& b);
	void PopulateMaterialBindings(NativeBindings& b);
	void PopulateAnimationBindings(NativeBindings& b);
	void PopulateLocalizationBindings(NativeBindings& b);

	// Target, clear, order and normalized rectangle. The last four values return the rounded game-surface rectangle.
	static int ExchangeCameraOutput(uint64_t id, int dimension, int write, float* values, int count) {
		Scene* scene = nullptr;
		EntityHandle entity = entt::null;
		if (!values || count < 11 || !ResolveEntityReference(id, scene, entity)) return 0;
		CameraOutput* output = nullptr;
#if FUNKE_WITH_2D
		if (dimension == 2) {
			if (auto* camera = scene->GetRegistry().try_get<Camera2DComponent>(entity)) output = &camera->Output;
		}
#endif
#if FUNKE_WITH_3D
		if (dimension == 3) {
			if (auto* camera = scene->GetRegistry().try_get<Camera3DComponent>(entity)) output = &camera->Output;
		}
#endif
		if (!output) return 0;
		if (write) {
			for (int i = 0; i < 7; ++i) {
				if (!std::isfinite(values[i])) return 0;
				if (i < 3 && std::trunc(values[i]) != values[i]) return 0;
				if (i >= 3 && (values[i] < 0 || values[i] > 1)) return 0;
			}
			if (values[0] < 0 || values[0] > 2 || values[1] < 0 || values[1] > 1
				|| values[2] < -32768 || values[2] > 32767) return 0;
			*output = { static_cast<CameraTarget>(static_cast<int>(values[0])),
				static_cast<CameraClear>(static_cast<int>(values[1])), static_cast<int>(values[2]),
				values[3], values[4], values[5], values[6] };
		}
		const auto region = Window::GetUIRegion();
		const auto* viewport = Window::GetMainViewport();
		const auto rect = output->Pixels(region.IsActive() ? region.Width : viewport ? viewport->GetWidth() : 0,
			region.IsActive() ? region.Height : viewport ? viewport->GetHeight() : 0);
		values[0] = static_cast<float>(output->Target);
		values[1] = static_cast<float>(output->Clear);
		values[2] = static_cast<float>(output->Order);
		values[3] = output->X;
		values[4] = output->Y;
		values[5] = output->Width;
		values[6] = output->Height;
		values[7] = static_cast<float>(rect.X);
		values[8] = static_cast<float>(rect.Y);
		values[9] = static_cast<float>(rect.Width);
		values[10] = static_cast<float>(rect.Height);
		return 1;
	}

	static uint64_t FindCameraAt(int dimension, float x, float y) {
#if FUNKE_WITH_RENDER
		Scene* scene = GetScene();
		if (!scene) return 0;
		const auto region = Window::GetUIRegion();
		const auto* viewport = Window::GetMainViewport();
		if (!region.IsActive() && !viewport) return 0;
		Scene* owner;
		EntityHandle entity;
		const auto view = GameViews::FindCamera(*scene, region.IsActive() ? region.Width : viewport->GetWidth(),
			region.IsActive() ? region.Height : viewport->GetHeight(), { x, y }, dimension == 3, owner, entity);
		if (view == GameViews::PointerView::Miss) return 0;
		if (view == GameViews::PointerView::Projected) return GetEntityScriptId(*owner, entity);
#endif
		return UINT64_MAX; // Legacy selection stays with the main-camera bindings.
	}

	void ScriptBindings::PopulateNativeBindings(NativeBindings& b)
	{
		b.Camera_ExchangeOutput = ExchangeCameraOutput;
		b.Camera_FindAt = FindCameraAt;
		b.PlayerPrefs_Access = ScriptPreferences::Access;
		PopulateNonComponentBindings(b);
		PopulatePostProcessingBindings(b);
		ScriptEditorGui::PopulateBindings(b);
		// ECB slots — appended at the end of NativeBindings for binary
		// compat. Wired here so the managed bindings copy picks them up
		// in the same initialization step as the rest of the surface.
		PopulateEcbBindings(b);
		// JobSystem slots — same append-for-binary-compat pattern. Wires
		// the managed Job.Schedule path into the native work-stealing
		// pool so C# work shares cores cleanly with native systems.
		PopulateJobsBindings(b);
		PopulateMaterialBindings(b);
		PopulateAnimationBindings(b);
		PopulateLocalizationBindings(b);
		PopulateModuleBindings(b);
		ScriptBindingDetail::PopulateEntityBindings(b);
		ScriptBindingDetail::PopulateQueriesBindings(b);
		ScriptBindingDetail::PopulateSceneManagementBindings(b);
		ScriptBindingDetail::PopulateMediaBindings(b);
		ScriptBindingDetail::PopulatePresentationBindings(b);
		ScriptBindingDetail::PopulateWidgetsBindings(b);
		ScriptBindingDetail::PopulateLayoutBindings(b);
	}
} // namespace Funke
