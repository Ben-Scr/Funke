#pragma once
#include <cstdint>

namespace Funke {

	// Bump together with InteropHandshake.LayoutVersion (ScriptHostBridge.cs) on any add/remove/reorder in NativeBindings or ManagedCallbacks.
	inline constexpr int32_t k_ScriptInteropLayoutVersion = 90;

	/// Layout must match C# NativeBindingsStruct exactly (Sequential, blittable).
	struct NativeBindings
	{
		// ── Application ──────────────────────────────────────────────
		float  (*Application_GetDeltaTime)();
		float  (*Application_GetElapsedTime)();
		int    (*Application_GetScreenWidth)();
		int    (*Application_GetScreenHeight)();
		float  (*Application_GetTargetFrameRate)();
		void   (*Application_SetTargetFrameRate)(float fps);
		void   (*Application_Quit)();
		void   (*Application_Reload)();
		float  (*Application_GetFixedDeltaTime)();
		void   (*Application_SetFixedDeltaTime)(float step);
		float  (*Application_GetUnscaledDeltaTime)();
		float  (*Application_GetFixedUnscaledDeltaTime)();
		float  (*Application_GetTimeScale)();
		void   (*Application_SetTimeScale)(float scale);
		int    (*Application_IsEditor)(); // 1 = host is editor, 0 = standalone runtime
		int    (*Application_GetClipboardStringBuffer)(char* outBuffer, int capacity);
		void   (*Application_SetClipboardString)(const char* value);
		int    (*Application_GetVsyncEnabled)();
		void   (*Application_SetVsyncEnabled)(int enabled);

		// ── Window ───────────────────────────────────────────────────
		int    (*Window_GetWidth)();
		int    (*Window_GetHeight)();
		int    (*Window_GetTitleBuffer)(char* outBuffer, int capacity);
		void   (*Window_SetTitle)(const char* title);
		void   (*Window_Minimize)();
		void   (*Window_Maximize)();
		int    (*Window_IsMaximized)();
		int    (*Window_IsFullScreen)();
		void   (*Window_SetFullScreen)(int enabled);
		void   (*Window_GetPosition)(int* outX, int* outY);
		void   (*Window_SetPosition)(int x, int y);
		void   (*Window_Focus)();
		// Returns the primary monitor's video-mode dimensions. Used by
		// `Window.ScreenCenter` to compute the desktop centre; mirrors
		// `Window::GetScreenCenter()`'s engine-side data source.
		void   (*Window_GetScreenSize)(int* outWidth, int* outHeight);

		// ── Engine ───────────────────────────────────────────────────
		int    (*Engine_GetVersionBuffer)(char* outBuffer, int capacity);
		// "Funke <version> (<platform> <config>)" — matches FNK_VERSION_LONG.
		int    (*Engine_GetVersionLongBuffer)(char* outBuffer, int capacity);
		// 0 = Debug (editor preview), 1 = Development, 2 = Release.
		int    (*Engine_GetBuildConfiguration)();
		int    (*Engine_GetPlatformBuffer)(char* outBuffer, int capacity);
		int    (*Engine_GetGraphicsApiBuffer)(char* outBuffer, int capacity);
		int    (*Engine_GetGpuVendorBuffer)(char* outBuffer, int capacity);
		int    (*Engine_GetGpuRendererBuffer)(char* outBuffer, int capacity);

		// ── Time ─────────────────────────────────────────────────────
		int    (*Time_GetFrameCount)();
		float  (*Time_GetTimeSinceStartup)();
		float  (*Time_GetRealtimeSinceStartup)();

		// ── Log ──────────────────────────────────────────────────────
		void   (*Log_Trace)(const char* message, const char* file, int line);
		void   (*Log_Info)(const char* message, const char* file, int line);
		void   (*Log_Warn)(const char* message, const char* file, int line);
		void   (*Log_Error)(const char* message, const char* file, int line);

		// ── Input ────────────────────────────────────────────────────
		int    (*Input_GetKey)(int keyCode);
		int    (*Input_GetKeyDown)(int keyCode);
		int    (*Input_GetKeyUp)(int keyCode);
		int    (*Input_GetAnyKey)();
		int    (*Input_GetMouseButton)(int button);
		int    (*Input_GetMouseButtonDown)(int button);
		int    (*Input_GetMouseButtonUp)(int button);
		void   (*Input_GetMousePosition)(float* outX, float* outY);
		void   (*Input_GetAxis)(float* outX, float* outY);
		void   (*Input_GetMouseDelta)(float* outX, float* outY);
		float  (*Input_GetScrollWheelDelta)();

		// ── Entity ───────────────────────────────────────────────────
		int      (*Entity_IsValid)(uint64_t entityID);
		uint64_t (*Entity_FindByName)(const char* name);
		void     (*Entity_Destroy)(uint64_t entityID);
		uint64_t (*Entity_Create)(const char* name);
		uint64_t (*Entity_Clone)(uint64_t sourceEntityID);
		uint64_t (*Entity_InstantiatePrefab)(uint64_t prefabGuid);
		int      (*Entity_GetOrigin)(uint64_t entityID);
		uint64_t (*Entity_GetRuntimeID)(uint64_t entityID);
		uint64_t (*Entity_GetSceneGUID)(uint64_t entityID);
		uint64_t (*Entity_GetPrefabGUID)(uint64_t entityID);
		int      (*Entity_HasComponent)(uint64_t entityID, const char* componentName);
		int      (*Entity_AddComponent)(uint64_t entityID, const char* componentName);
		int      (*Entity_RemoveComponent)(uint64_t entityID, const char* componentName);
		int      (*Entity_AddScript)(uint64_t entityID, const char* className);
		int      (*Entity_HasScript)(uint64_t entityID, const char* className);
		int      (*Entity_RemoveScript)(uint64_t entityID, const char* className);
		// Delayed destruction — push onto Scene::m_PendingDestroys.
		// Forwards to Scene::DestroyEntity(handle, delay).
		void     (*Entity_DestroyDelayed)(uint64_t entityID, float delay);
		int      (*Entity_GetManagedComponentFieldsBuffer)(uint64_t entityID, const char* componentName, char* outBuffer, int capacity);
		int      (*Entity_GetIsStatic)(uint64_t entityID);
		void     (*Entity_SetIsStatic)(uint64_t entityID, int isStatic);
		int      (*Entity_GetIsEnabled)(uint64_t entityID);
		int      (*Entity_GetIsEnabledInHierarchy)(uint64_t entityID);
		void     (*Entity_SetIsEnabled)(uint64_t entityID, int isEnabled);

		// ── NameComponent ────────────────────────────────────────────
		int         (*NameComponent_GetNameBuffer)(uint64_t entityID, char* outBuffer, int capacity);
		void        (*NameComponent_SetName)(uint64_t entityID, const char* name);

		// ── Transform2D ──────────────────────────────────────────────
		void  (*Transform2D_GetPosition)(uint64_t entityID, float* outX, float* outY);
		void  (*Transform2D_SetPosition)(uint64_t entityID, float x, float y);
		float (*Transform2D_GetRotation)(uint64_t entityID);
		void  (*Transform2D_SetRotation)(uint64_t entityID, float rotation);
		void  (*Transform2D_GetScale)(uint64_t entityID, float* outX, float* outY);
		void  (*Transform2D_SetScale)(uint64_t entityID, float x, float y);
		uint64_t (*Transform2D_GetEntity)(uint64_t entityID);
		void  (*Transform2D_GetLocalPosition)(uint64_t entityID, float* outX, float* outY);
		void  (*Transform2D_SetLocalPosition)(uint64_t entityID, float x, float y);
		float (*Transform2D_GetLocalRotation)(uint64_t entityID);
		void  (*Transform2D_SetLocalRotation)(uint64_t entityID, float rotation);
		void  (*Transform2D_GetLocalScale)(uint64_t entityID, float* outX, float* outY);
		void  (*Transform2D_SetLocalScale)(uint64_t entityID, float x, float y);
		// Parent/child hierarchy is entity-level (HierarchyComponent); kept in this slot range to preserve the locked callback order.
		uint64_t (*Entity_GetParent)(uint64_t entityID);
		int   (*Entity_SetParent)(uint64_t entityID, uint64_t parentEntityID, int worldPositionStays);
		int   (*Entity_GetChildCount)(uint64_t entityID);
		uint64_t (*Entity_GetChildAt)(uint64_t entityID, int index);
		int   (*Entity_GetChildren)(uint64_t entityID, uint64_t* outIDs, int maxOut);

		// ── SpriteRenderer ───────────────────────────────────────────
		void (*SpriteRenderer_GetColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*SpriteRenderer_SetColor)(uint64_t entityID, float r, float g, float b, float a);
		uint64_t (*SpriteRenderer_GetTexture)(uint64_t entityID);
		void (*SpriteRenderer_SetTexture)(uint64_t entityID, uint64_t assetId);
		int  (*SpriteRenderer_GetSortingOrder)(uint64_t entityID);
		void (*SpriteRenderer_SetSortingOrder)(uint64_t entityID, int order);
		int  (*SpriteRenderer_GetSortingLayer)(uint64_t entityID);
		void (*SpriteRenderer_SetSortingLayer)(uint64_t entityID, int layer);

		// ── TextRenderer ─────────────────────────────────────────────
		int         (*TextRenderer_GetTextBuffer)(uint64_t entityID, char* outBuffer, int capacity);
		void        (*TextRenderer_SetText)(uint64_t entityID, const char* text);
		uint64_t    (*TextRenderer_GetFont)(uint64_t entityID);
		void        (*TextRenderer_SetFont)(uint64_t entityID, uint64_t assetId);
		float       (*TextRenderer_GetFontSize)(uint64_t entityID);
		void        (*TextRenderer_SetFontSize)(uint64_t entityID, float size);
		void        (*TextRenderer_GetColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void        (*TextRenderer_SetColor)(uint64_t entityID, float r, float g, float b, float a);
		float       (*TextRenderer_GetLetterSpacing)(uint64_t entityID);
		void        (*TextRenderer_SetLetterSpacing)(uint64_t entityID, float spacing);
		float       (*TextRenderer_GetLineSpacing)(uint64_t entityID);
		void        (*TextRenderer_SetLineSpacing)(uint64_t entityID, float spacing);
		int         (*TextRenderer_GetHAlign)(uint64_t entityID);
		void        (*TextRenderer_SetHAlign)(uint64_t entityID, int alignment);
		int         (*TextRenderer_GetVAlign)(uint64_t entityID);
		void        (*TextRenderer_SetVAlign)(uint64_t entityID, int alignment);
		int         (*TextRenderer_GetWrapMode)(uint64_t entityID);
		void        (*TextRenderer_SetWrapMode)(uint64_t entityID, int mode);
		// WrapWidth slots removed — wrap area is now derived from
		// the host RectTransform2D's width minus Margin.
		int         (*TextRenderer_GetSortingOrder)(uint64_t entityID);
		void        (*TextRenderer_SetSortingOrder)(uint64_t entityID, int order);
		int         (*TextRenderer_GetSortingLayer)(uint64_t entityID);
		void        (*TextRenderer_SetSortingLayer)(uint64_t entityID, int layer);

		// ── Camera2D ─────────────────────────────────────────────────
		float (*Camera2D_GetOrthographicSize)(uint64_t entityID);
		void  (*Camera2D_SetOrthographicSize)(uint64_t entityID, float size);
		float (*Camera2D_GetZoom)(uint64_t entityID);
		void  (*Camera2D_SetZoom)(uint64_t entityID, float zoom);
		void  (*Camera2D_GetClearColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void  (*Camera2D_SetClearColor)(uint64_t entityID, float r, float g, float b, float a);
		void  (*Camera2D_ScreenToWorld)(uint64_t entityID, float sx, float sy, float* outX, float* outY);
		float (*Camera2D_GetViewportWidth)(uint64_t entityID);
		float (*Camera2D_GetViewportHeight)(uint64_t entityID);
		// Returns the entity ID of the active scene's main camera (0 if none).
		// Backs C# `Camera2DComponent.Main`.
		uint64_t (*Camera2D_GetMainEntity)();
		// World-space axis-aligned view bounds (min/max corners). Backs C# `Camera2D.Frustum`.
		void  (*Camera2D_GetFrustum)(uint64_t entityID, float* minX, float* minY, float* maxX, float* maxY);

		// ── Rigidbody2D ──────────────────────────────────────────────
		void  (*Rigidbody2D_ApplyForce)(uint64_t entityID, float forceX, float forceY, int wake);
		void  (*Rigidbody2D_ApplyImpulse)(uint64_t entityID, float impulseX, float impulseY, int wake);
		void  (*Rigidbody2D_GetLinearVelocity)(uint64_t entityID, float* outX, float* outY);
		void  (*Rigidbody2D_SetLinearVelocity)(uint64_t entityID, float x, float y);
		float (*Rigidbody2D_GetAngularVelocity)(uint64_t entityID);
		void  (*Rigidbody2D_SetAngularVelocity)(uint64_t entityID, float velocity);
		int   (*Rigidbody2D_GetBodyType)(uint64_t entityID);
		void  (*Rigidbody2D_SetBodyType)(uint64_t entityID, int type);
		float (*Rigidbody2D_GetGravityScale)(uint64_t entityID);
		void  (*Rigidbody2D_SetGravityScale)(uint64_t entityID, float scale);
		float (*Rigidbody2D_GetMass)(uint64_t entityID);
		void  (*Rigidbody2D_SetMass)(uint64_t entityID, float mass);

		// ── BoxCollider2D ────────────────────────────────────────────
		void  (*BoxCollider2D_GetScale)(uint64_t entityID, float* outX, float* outY);
		void  (*BoxCollider2D_GetCenter)(uint64_t entityID, float* outX, float* outY);
		void  (*BoxCollider2D_SetEnabled)(uint64_t entityID, int enabled);

		// ── CircleCollider2D ─────────────────────────────────────────
		float (*CircleCollider2D_GetRadius)(uint64_t entityID);
		void  (*CircleCollider2D_SetRadius)(uint64_t entityID, float radius);
		void  (*CircleCollider2D_GetCenter)(uint64_t entityID, float* outX, float* outY);
		void  (*CircleCollider2D_SetCenter)(uint64_t entityID, float x, float y);
		void  (*CircleCollider2D_SetEnabled)(uint64_t entityID, int enabled);

		// ── PolygonCollider2D ────────────────────────────────────────
		int   (*PolygonCollider2D_GetVertexCount)(uint64_t entityID);
		int   (*PolygonCollider2D_GetWorldPoints)(uint64_t entityID, float* outPoints, int maxOut);
		// points: interleaved x,y; pointCount in [3, B2_MAX_POLYGON_VERTICES (8)].
		void  (*PolygonCollider2D_SetPoints)(uint64_t entityID, const float* points, int pointCount);
		void  (*PolygonCollider2D_SetSides)(uint64_t entityID, int sides);
		void  (*PolygonCollider2D_GetCenter)(uint64_t entityID, float* outX, float* outY);
		void  (*PolygonCollider2D_SetCenter)(uint64_t entityID, float x, float y);
		void  (*PolygonCollider2D_GetSize)(uint64_t entityID, float* outX, float* outY);
		void  (*PolygonCollider2D_SetSize)(uint64_t entityID, float x, float y);
		void  (*PolygonCollider2D_SetEnabled)(uint64_t entityID, int enabled);

		// ── AudioSource ──────────────────────────────────────────────
		void  (*AudioSource_Play)(uint64_t entityID);
		void  (*AudioSource_Pause)(uint64_t entityID);
		void  (*AudioSource_Stop)(uint64_t entityID);
		void  (*AudioSource_Resume)(uint64_t entityID);
		float (*AudioSource_GetVolume)(uint64_t entityID);
		void  (*AudioSource_SetVolume)(uint64_t entityID, float volume);
		float (*AudioSource_GetPitch)(uint64_t entityID);
		void  (*AudioSource_SetPitch)(uint64_t entityID, float pitch);
		int   (*AudioSource_GetLoop)(uint64_t entityID);
		void  (*AudioSource_SetLoop)(uint64_t entityID, int loop);
		int   (*AudioSource_IsPlaying)(uint64_t entityID);
		int   (*AudioSource_IsPaused)(uint64_t entityID);
		// Audio asset reference: backs C# `AudioSourceComponent.Audio`.
		// Get returns the asset UUID currently assigned (0 when none).
		// Set assigns by UUID and refreshes the live AudioHandle via AudioManager.
		uint64_t (*AudioSource_GetAudio)(uint64_t entityID);
		void     (*AudioSource_SetAudio)(uint64_t entityID, uint64_t assetId);


		// ── Scene ────────────────────────────────────────────────────
		int         (*Scene_GetActiveSceneNameBuffer)(char* outBuffer, int capacity);
		int         (*Scene_GetEntityCount)();
		int         (*Scene_GetEntityCountByName)(const char* sceneName);
		int         (*Scene_LoadAdditive)(const char* sceneName);
		int         (*Scene_Load)(const char* sceneName);
		void        (*Scene_Unload)(const char* sceneName);
		int         (*Scene_SetActive)(const char* sceneName);
		int         (*Scene_Reload)(const char* sceneName);
		int         (*Scene_SetSceneSystemEnabled)(const char* sceneName, const char* className, int enabled);
		int         (*Scene_IsSceneSystemEnabled)(const char* sceneName, const char* className);
		void        (*Scene_SetGlobalSystemEnabled)(const char* className, int enabled);
		int         (*Scene_DoesSceneExist)(const char* sceneName);
		int         (*Scene_GetLoadedCount)();
		int         (*Scene_GetLoadedSceneNameAtBuffer)(int index, char* outBuffer, int capacity);
		int         (*Scene_GetEntityNameByUUIDBuffer)(uint64_t uuid, char* outBuffer, int capacity);
		int         (*Scene_QueryEntities)(const char* componentNames, uint64_t* outEntityIDs, int maxOut);
		int         (*Scene_QueryEntitiesFiltered)(const char* withComponents, const char* withoutComponents, const char* mustHaveComponents, int enableFilter, uint64_t* outEntityIDs, int maxOut);
		int         (*Scene_QueryEntitiesInScene)(const char* sceneName, const char* componentNames, uint64_t* outEntityIDs, int maxOut);
		int         (*Scene_QueryEntitiesFilteredInScene)(const char* sceneName, const char* withComponents, const char* withoutComponents, const char* mustHaveComponents, int enableFilter, uint64_t* outEntityIDs, int maxOut);
		int         (*Asset_IsValid)(uint64_t assetId);
		uint64_t    (*Asset_GetOrCreateUUIDFromPath)(const char* path);
		int         (*Asset_GetPathBuffer)(uint64_t assetId, char* outBuffer, int capacity);
		int         (*Asset_GetDisplayNameBuffer)(uint64_t assetId, char* outBuffer, int capacity);
		int         (*Asset_GetKind)(uint64_t assetId);
		int         (*Asset_FindAllBuffer)(const char* pathPrefix, int kind, char* outBuffer, int capacity);
		int         (*Texture_LoadAsset)(uint64_t assetId);
		int         (*Texture_GetWidth)(uint64_t assetId);
		int         (*Texture_GetHeight)(uint64_t assetId);
		// Resolve a built-in DefaultTexture enum value to its
		// AssetRegistry GUID so `new Texture(assetId)` round-trips.
		// Returns 0 for out-of-range or pre-init queries.
		uint64_t    (*Texture_GetDefaultAssetUUID)(uint8_t which);
		// Runtime/procedural textures. rgba is width*height*4 RGBA8 bytes owned
		// by the managed side; Create returns a synthetic UUID (0 on failure),
		// Update re-uploads the full image, Destroy frees the GPU resource.
		uint64_t    (*Texture_CreateRuntime)(int width, int height, const uint8_t* rgba, int filter);
		int         (*Texture_UpdateRuntime)(uint64_t runtimeUuid, const uint8_t* rgba, int byteCount);
		void        (*Texture_DestroyRuntime)(uint64_t runtimeUuid);
		// 1 when the UUID is a runtime/procedural texture (not in the
		// AssetRegistry) — lets the managed Texture wrapper accept it without
		// the file-asset validity check rejecting it.
		int         (*Texture_IsRuntime)(uint64_t uuid);
		int         (*Audio_LoadAsset)(uint64_t assetId);
		// One-shot id for Audio_SetOneShotVolume/Stop/IsActive; 0 when not started or queued.
		uint64_t    (*Audio_PlayOneShotAsset)(uint64_t assetId, float volume);
		int         (*Font_LoadAsset)(uint64_t assetId);

		// ── ParticleSystem2D ─────────────────────────────────────────
		void  (*ParticleSystem2D_Play)(uint64_t entityID);
		void  (*ParticleSystem2D_Pause)(uint64_t entityID);
		void  (*ParticleSystem2D_Stop)(uint64_t entityID);
		int   (*ParticleSystem2D_IsPlaying)(uint64_t entityID);
		int   (*ParticleSystem2D_GetPlayOnAwake)(uint64_t entityID);
		void  (*ParticleSystem2D_SetPlayOnAwake)(uint64_t entityID, int enabled);
		void  (*ParticleSystem2D_GetColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void  (*ParticleSystem2D_SetColor)(uint64_t entityID, float r, float g, float b, float a);
		float (*ParticleSystem2D_GetLifeTime)(uint64_t entityID);
		void  (*ParticleSystem2D_SetLifeTime)(uint64_t entityID, float lifetime);
		float (*ParticleSystem2D_GetSpeed)(uint64_t entityID);
		void  (*ParticleSystem2D_SetSpeed)(uint64_t entityID, float speed);
		void  (*ParticleSystem2D_GetScale)(uint64_t entityID, float* outX, float* outY);
		void  (*ParticleSystem2D_SetScale)(uint64_t entityID, float x, float y);
		int   (*ParticleSystem2D_GetEmitOverTime)(uint64_t entityID);
		void  (*ParticleSystem2D_SetEmitOverTime)(uint64_t entityID, int rate);
		void  (*ParticleSystem2D_Emit)(uint64_t entityID, int count);

		// ── Gizmos ───────────────────────────────────────────────────
		void (*Gizmo_DrawLine)(float x1, float y1, float x2, float y2);
		void (*Gizmo_DrawWireSquare)(float cx, float cy, float sx, float sy, float degrees);
		void (*Gizmo_DrawWireCircle)(float cx, float cy, float radius, int segments);
		void (*Gizmo_SetColor)(float r, float g, float b, float a);
		void (*Gizmo_GetColor)(float* r, float* g, float* b, float* a);
		float (*Gizmo_GetLineWidth)();
		void (*Gizmo_SetLineWidth)(float width);
		void (*Gizmo_SetMaxVertices)(int maxVertices);
		int (*Gizmo_GetMaxVertices)();
		int (*Gizmo_GetRegisteredVertices)();

		// ── Physics2D ────────────────────────────────────────────────
		int (*Physics2D_Raycast)(float originX, float originY, float dirX, float dirY, float distance,
		                         uint64_t* hitEntityID, float* hitX, float* hitY, float* hitNormalX, float* hitNormalY, float* hitDistance);
		int (*Physics2D_OverlapCircle)(float originX, float originY, float radius, int mode, uint64_t* entityID);
		int (*Physics2D_OverlapBox)(float originX, float originY, float halfX, float halfY, float degrees, int mode, uint64_t* entityID);
		int (*Physics2D_OverlapPolygon)(float originX, float originY, const float* points, int pointCount, int mode, uint64_t* entityID);
		int (*Physics2D_OverlapCircleAll)(float originX, float originY, float radius, uint64_t* outEntityIDs, int maxOut);
		int (*Physics2D_OverlapBoxAll)(float originX, float originY, float halfX, float halfY, float degrees, uint64_t* outEntityIDs, int maxOut);
		int (*Physics2D_OverlapPolygonAll)(float originX, float originY, const float* points, int pointCount, uint64_t* outEntityIDs, int maxOut);
		int (*Physics2D_ContainsPoint)(float originX, float originY, int mode, uint64_t* entityID);
		int (*Physics2D_ContainsPointAll)(float originX, float originY, uint64_t* outEntityIDs, int maxOut);


		// ── EntityPicker ─────────────────────────────────────────────
		int (*EntityPicker_TryPickEntity)(float worldX, float worldY, uint64_t* entityID);

		// ── UI: RectTransform2D ──────────────────────────────────────
		void (*RectTransform_GetAnchorMin)(uint64_t entityID, float* outX, float* outY);
		void (*RectTransform_SetAnchorMin)(uint64_t entityID, float x, float y);
		void (*RectTransform_GetAnchorMax)(uint64_t entityID, float* outX, float* outY);
		void (*RectTransform_SetAnchorMax)(uint64_t entityID, float x, float y);
		void (*RectTransform_GetPivot)(uint64_t entityID, float* outX, float* outY);
		void (*RectTransform_SetPivot)(uint64_t entityID, float x, float y);
		void (*RectTransform_GetAnchoredPosition)(uint64_t entityID, float* outX, float* outY);
		void (*RectTransform_SetAnchoredPosition)(uint64_t entityID, float x, float y);
		void (*RectTransform_GetSizeDelta)(uint64_t entityID, float* outX, float* outY);
		void (*RectTransform_SetSizeDelta)(uint64_t entityID, float x, float y);
		float (*RectTransform_GetRotation)(uint64_t entityID);
		void (*RectTransform_SetRotation)(uint64_t entityID, float rotation);
		void (*RectTransform_GetScale)(uint64_t entityID, float* outX, float* outY);
		void (*RectTransform_SetScale)(uint64_t entityID, float x, float y);
		float (*RectTransform_GetLocalRotation)(uint64_t entityID);
		void (*RectTransform_SetLocalRotation)(uint64_t entityID, float rotation);
		void (*RectTransform_GetLocalScale)(uint64_t entityID, float* outX, float* outY);
		void (*RectTransform_SetLocalScale)(uint64_t entityID, float x, float y);
		void (*RectTransform_GetResolvedSize)(uint64_t entityID, float* outW, float* outH);

		// ── UI: Image ────────────────────────────────────────────────
		void (*Image_GetColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Image_SetColor)(uint64_t entityID, float r, float g, float b, float a);
		uint64_t (*Image_GetTexture)(uint64_t entityID);
		void (*Image_SetTexture)(uint64_t entityID, uint64_t assetId);
		int  (*Image_GetSortingOrder)(uint64_t entityID);
		void (*Image_SetSortingOrder)(uint64_t entityID, int order);
		int  (*Image_GetSortingLayer)(uint64_t entityID);
		void (*Image_SetSortingLayer)(uint64_t entityID, int layer);

		// ── UI: Interactable ─────────────────────────────────────────
		int (*Interactable_GetInteractable)(uint64_t entityID);
		void (*Interactable_SetInteractable)(uint64_t entityID, int value);
		int (*Interactable_GetIsHovered)(uint64_t entityID);
		int (*Interactable_GetIsClicked)(uint64_t entityID);
		int (*Interactable_GetIsPressed)(uint64_t entityID);
		int (*Interactable_GetIsMouseDown)(uint64_t entityID);
		int (*Interactable_GetIsMouseUp)(uint64_t entityID);
		// Optional focus / selection navigation. Focusable defaults to
		// false so existing scenes are not silently included in Tab
		// order; IsFocused is normally driven by UIFocusSystem but the
		// setter is honoured for one frame so script-driven focus
		// (e.g. "open this menu and put focus on the first button")
		// works without a separate API.
		int (*Interactable_GetFocusable)(uint64_t entityID);
		void (*Interactable_SetFocusable)(uint64_t entityID, int value);
		int (*Interactable_GetIsFocused)(uint64_t entityID);
		void (*Interactable_SetIsFocused)(uint64_t entityID, int value);

		// ── UI: Button ───────────────────────────────────────────────
		void (*Button_GetNormalColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Button_SetNormalColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Button_GetHoveredColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Button_SetHoveredColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Button_GetPressedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Button_SetPressedColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Button_GetDisabledColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Button_SetDisabledColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Button_GetFocusedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Button_SetFocusedColor)(uint64_t entityID, float r, float g, float b, float a);

		void (*Toggle_GetFocusedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Toggle_SetFocusedColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Slider_GetFocusedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Slider_SetFocusedColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*InputField_GetFocusedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*InputField_SetFocusedColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Dropdown_GetFocusedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Dropdown_SetFocusedColor)(uint64_t entityID, float r, float g, float b, float a);

		// ── UI: TransitionMode + sprite slots ────────────────────────
		// TransitionMode is the enum that picks ColorSwap / SpriteSwap /
		// None for each widget. Sprite slots are UUIDs (0 == unset).
		// One slot per state mirrors the *Color slots above.
		int (*Button_GetTransitionMode)(uint64_t entityID);
		void (*Button_SetTransitionMode)(uint64_t entityID, int mode);
		int (*Toggle_GetTransitionMode)(uint64_t entityID);
		void (*Toggle_SetTransitionMode)(uint64_t entityID, int mode);
		int (*Slider_GetTransitionMode)(uint64_t entityID);
		void (*Slider_SetTransitionMode)(uint64_t entityID, int mode);
		int (*InputField_GetTransitionMode)(uint64_t entityID);
		void (*InputField_SetTransitionMode)(uint64_t entityID, int mode);
		int (*Dropdown_GetTransitionMode)(uint64_t entityID);
		void (*Dropdown_SetTransitionMode)(uint64_t entityID, int mode);

		uint64_t (*Button_GetNormalSprite)(uint64_t entityID);
		void     (*Button_SetNormalSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Button_GetHoveredSprite)(uint64_t entityID);
		void     (*Button_SetHoveredSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Button_GetPressedSprite)(uint64_t entityID);
		void     (*Button_SetPressedSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Button_GetDisabledSprite)(uint64_t entityID);
		void     (*Button_SetDisabledSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Button_GetFocusedSprite)(uint64_t entityID);
		void     (*Button_SetFocusedSprite)(uint64_t entityID, uint64_t uuid);

		uint64_t (*Toggle_GetNormalSprite)(uint64_t entityID);
		void     (*Toggle_SetNormalSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Toggle_GetHoveredSprite)(uint64_t entityID);
		void     (*Toggle_SetHoveredSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Toggle_GetPressedSprite)(uint64_t entityID);
		void     (*Toggle_SetPressedSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Toggle_GetDisabledSprite)(uint64_t entityID);
		void     (*Toggle_SetDisabledSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Toggle_GetFocusedSprite)(uint64_t entityID);
		void     (*Toggle_SetFocusedSprite)(uint64_t entityID, uint64_t uuid);

		uint64_t (*Slider_GetNormalSprite)(uint64_t entityID);
		void     (*Slider_SetNormalSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Slider_GetHoveredSprite)(uint64_t entityID);
		void     (*Slider_SetHoveredSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Slider_GetPressedSprite)(uint64_t entityID);
		void     (*Slider_SetPressedSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Slider_GetDisabledSprite)(uint64_t entityID);
		void     (*Slider_SetDisabledSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Slider_GetFocusedSprite)(uint64_t entityID);
		void     (*Slider_SetFocusedSprite)(uint64_t entityID, uint64_t uuid);

		uint64_t (*InputField_GetNormalSprite)(uint64_t entityID);
		void     (*InputField_SetNormalSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*InputField_GetHoveredSprite)(uint64_t entityID);
		void     (*InputField_SetHoveredSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*InputField_GetPressedSprite)(uint64_t entityID);
		void     (*InputField_SetPressedSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*InputField_GetDisabledSprite)(uint64_t entityID);
		void     (*InputField_SetDisabledSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*InputField_GetFocusedSprite)(uint64_t entityID);
		void     (*InputField_SetFocusedSprite)(uint64_t entityID, uint64_t uuid);

		uint64_t (*Dropdown_GetNormalSprite)(uint64_t entityID);
		void     (*Dropdown_SetNormalSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Dropdown_GetHoveredSprite)(uint64_t entityID);
		void     (*Dropdown_SetHoveredSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Dropdown_GetPressedSprite)(uint64_t entityID);
		void     (*Dropdown_SetPressedSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Dropdown_GetDisabledSprite)(uint64_t entityID);
		void     (*Dropdown_SetDisabledSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Dropdown_GetFocusedSprite)(uint64_t entityID);
		void     (*Dropdown_SetFocusedSprite)(uint64_t entityID, uint64_t uuid);

		// ── UI: IsReadOnly + entity-ref + popup-option colors ────────
		int  (*Toggle_GetIsReadOnly)(uint64_t entityID);
		void (*Toggle_SetIsReadOnly)(uint64_t entityID, int value);
		int  (*Slider_GetIsReadOnly)(uint64_t entityID);
		void (*Slider_SetIsReadOnly)(uint64_t entityID, int value);
		int  (*Dropdown_GetIsReadOnly)(uint64_t entityID);
		void (*Dropdown_SetIsReadOnly)(uint64_t entityID, int value);

		uint64_t (*Button_GetTargetGraphic)(uint64_t entityID);
		void     (*Button_SetTargetGraphic)(uint64_t entityID, uint64_t refUuid);
		uint64_t (*Slider_GetFillEntity)(uint64_t entityID);
		void     (*Slider_SetFillEntity)(uint64_t entityID, uint64_t refUuid);
		uint64_t (*Slider_GetHandleEntity)(uint64_t entityID);
		void     (*Slider_SetHandleEntity)(uint64_t entityID, uint64_t refUuid);
		uint64_t (*Slider_GetBackgroundEntity)(uint64_t entityID);
		void     (*Slider_SetBackgroundEntity)(uint64_t entityID, uint64_t refUuid);
		uint64_t (*Toggle_GetCheckmarkEntity)(uint64_t entityID);
		void     (*Toggle_SetCheckmarkEntity)(uint64_t entityID, uint64_t refUuid);
		uint64_t (*InputField_GetTextEntity)(uint64_t entityID);
		void     (*InputField_SetTextEntity)(uint64_t entityID, uint64_t refUuid);
		uint64_t (*Dropdown_GetLabelEntity)(uint64_t entityID);
		void     (*Dropdown_SetLabelEntity)(uint64_t entityID, uint64_t refUuid);

		void (*Dropdown_GetOptionNormalColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Dropdown_SetOptionNormalColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Dropdown_GetOptionHoverColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Dropdown_SetOptionHoverColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Dropdown_GetOptionPressedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Dropdown_SetOptionPressedColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Dropdown_GetOptionSelectedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Dropdown_SetOptionSelectedColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Dropdown_GetPopupBackgroundColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Dropdown_SetPopupBackgroundColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Dropdown_GetOptionTextColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Dropdown_SetOptionTextColor)(uint64_t entityID, float r, float g, float b, float a);

		// ── UI: Slider ───────────────────────────────────────────────
		float (*Slider_GetValue)(uint64_t entityID);
		void (*Slider_SetValue)(uint64_t entityID, float value);
		float (*Slider_GetMinValue)(uint64_t entityID);
		void (*Slider_SetMinValue)(uint64_t entityID, float value);
		float (*Slider_GetMaxValue)(uint64_t entityID);
		void (*Slider_SetMaxValue)(uint64_t entityID, float value);
		int (*Slider_GetWholeNumbers)(uint64_t entityID);
		void (*Slider_SetWholeNumbers)(uint64_t entityID, int value);
		int (*Slider_GetValueChangedThisFrame)(uint64_t entityID);
		void (*Slider_MarkValueObserved)(uint64_t entityID);
		void (*Slider_GetNormalColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Slider_SetNormalColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Slider_GetHoveredColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Slider_SetHoveredColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Slider_GetPressedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Slider_SetPressedColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Slider_GetDisabledColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Slider_SetDisabledColor)(uint64_t entityID, float r, float g, float b, float a);

		// ── UI: Toggle ───────────────────────────────────────────────
		int (*Toggle_GetIsOn)(uint64_t entityID);
		void (*Toggle_SetIsOn)(uint64_t entityID, int value);
		int (*Toggle_GetValueChangedThisFrame)(uint64_t entityID);
		void (*Toggle_MarkIsOnObserved)(uint64_t entityID);
		void (*Toggle_GetNormalColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Toggle_SetNormalColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Toggle_GetHoveredColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Toggle_SetHoveredColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Toggle_GetPressedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Toggle_SetPressedColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Toggle_GetDisabledColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Toggle_SetDisabledColor)(uint64_t entityID, float r, float g, float b, float a);

		// ── UI: InputField ───────────────────────────────────────────
		int (*InputField_GetTextBuffer)(uint64_t entityID, char* outBuffer, int capacity);
		void (*InputField_SetText)(uint64_t entityID, const char* text);
		int (*InputField_GetPlaceholderTextBuffer)(uint64_t entityID, char* outBuffer, int capacity);
		void (*InputField_SetPlaceholderText)(uint64_t entityID, const char* text);
		int (*InputField_GetIsFocused)(uint64_t entityID);
		void (*InputField_SetIsFocused)(uint64_t entityID, int value);
		int (*InputField_GetSubmittedThisFrame)(uint64_t entityID);
		int (*InputField_GetCharacterLimit)(uint64_t entityID);
		void (*InputField_SetCharacterLimit)(uint64_t entityID, int value);
		void (*InputField_GetNormalColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*InputField_SetNormalColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*InputField_GetHoveredColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*InputField_SetHoveredColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*InputField_GetPressedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*InputField_SetPressedColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*InputField_GetDisabledColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*InputField_SetDisabledColor)(uint64_t entityID, float r, float g, float b, float a);

		// ── UI: Dropdown ─────────────────────────────────────────────
		int (*Dropdown_GetSelectedIndex)(uint64_t entityID);
		void (*Dropdown_SetSelectedIndex)(uint64_t entityID, int value);
		int (*Dropdown_GetIsOpen)(uint64_t entityID);
		void (*Dropdown_SetIsOpen)(uint64_t entityID, int value);
		int (*Dropdown_GetSelectionChangedThisFrame)(uint64_t entityID);
		void (*Dropdown_MarkSelectedIndexObserved)(uint64_t entityID);
		int (*Dropdown_GetOptionCount)(uint64_t entityID);
		int (*Dropdown_GetOptionBuffer)(uint64_t entityID, int index, char* outBuffer, int capacity);
		void (*Dropdown_SetOption)(uint64_t entityID, int index, const char* text);
		void (*Dropdown_AddOption)(uint64_t entityID, const char* text);
		void (*Dropdown_RemoveOption)(uint64_t entityID, int index);
		void (*Dropdown_ClearOptions)(uint64_t entityID);
		void (*Dropdown_GetNormalColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Dropdown_SetNormalColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Dropdown_GetHoveredColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Dropdown_SetHoveredColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Dropdown_GetPressedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Dropdown_SetPressedColor)(uint64_t entityID, float r, float g, float b, float a);
		void (*Dropdown_GetDisabledColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void (*Dropdown_SetDisabledColor)(uint64_t entityID, float r, float g, float b, float a);

		// ── ECS ref-API (appended for binary compat) ────────────────
		// Pointer into EnTT storage; valid only until next structural change — callers must NOT cache across frames.
		void* (*Entity_GetComponentPtr)(uint64_t entityID, const char* componentName);

		// sizeof(T); C# checks this against its mirror struct at init and refuses to load on mismatch (guards layout drift).
		int (*Entity_GetComponentSize)(const char* componentName);

		// Pointers are invalidated by any structural change; scripts must NOT add/remove/destroy entities inside iteration.
		int (*Scene_OpenQueryView)(
			const char* sceneName,
			const char* writeNames,
			const char* readonlyNames,
			const char* mustHaveNames,
			const char* withoutNames,
			int enableFilter,
			void** outPointers,
			int maxRows);

		int      (*Application_GetRunInBackground)();
		void     (*Application_SetRunInBackground)(int enabled);
		void     (*Window_Restore)();
		int      (*Cursor_GetMode)();
		void     (*Cursor_SetMode)(int mode);
		uint64_t (*Cursor_GetTexture)();
		void     (*Cursor_SetTexture)(uint64_t assetId, int hotspotX, int hotspotY);

		// ── EntityCommandBuffer (appended for binary compat) ────────────
		// Returns 0 when unknown; cached in ComponentTypes<T>.NativeId so the hot path avoids string lookups.
		uint32_t (*Component_GetTypeId)(const char* componentName);

		// Returns entities created, or -1 = bad header, -2 = no scene, -3 = output buffer too small.
		int (*Ecb_Playback)(const uint8_t* buffer, int length,
			uint64_t* outRuntimeIds, int maxOut);

		// ── JobSystem (appended for binary compat) ──────────────────────
		// releaseContext fires on Release (after Wait) — managed side passes &FreeGCHandle to free the per-job GCHandle.
		uint64_t (*JobSystem_Enqueue)(
			void (*work)(void* context),
			void* context,
			void (*releaseContext)(void* context));

		uint64_t (*JobSystem_ParallelFor)(
			int begin, int end, int batchSize,
			void (*work)(void* context, int lo, int hi),
			void* context,
			void (*releaseContext)(void* context));

		// Work-steals while waiting; deadlock-safe for sub-job patterns.
		void (*JobSystem_Wait)(uint64_t handle);
		int (*JobSystem_IsComplete)(uint64_t handle);
		// Must be called exactly once after Wait / IsComplete==1.
		void (*JobSystem_Release)(uint64_t handle);

		int (*JobSystem_GetWorkerCount)();
		int (*JobSystem_GetCallerWorkerIndex)(); // -1 when not on a worker

		// ── UI: Scrollbar ─────────────────────────────────────────────
		float    (*Scrollbar_GetValue)(uint64_t entityID);
		void     (*Scrollbar_SetValue)(uint64_t entityID, float value);
		float    (*Scrollbar_GetSize)(uint64_t entityID);
		void     (*Scrollbar_SetSize)(uint64_t entityID, float value);
		int      (*Scrollbar_GetNumberOfSteps)(uint64_t entityID);
		void     (*Scrollbar_SetNumberOfSteps)(uint64_t entityID, int value);
		int      (*Scrollbar_GetDirection)(uint64_t entityID);
		void     (*Scrollbar_SetDirection)(uint64_t entityID, int value);
		int      (*Scrollbar_GetIsReadOnly)(uint64_t entityID);
		void     (*Scrollbar_SetIsReadOnly)(uint64_t entityID, int value);
		uint64_t (*Scrollbar_GetHandleEntity)(uint64_t entityID);
		void     (*Scrollbar_SetHandleEntity)(uint64_t entityID, uint64_t refUuid);
		int      (*Scrollbar_GetValueChangedThisFrame)(uint64_t entityID);
		void     (*Scrollbar_MarkValueObserved)(uint64_t entityID);
		void     (*Scrollbar_GetNormalColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void     (*Scrollbar_SetNormalColor)(uint64_t entityID, float r, float g, float b, float a);
		void     (*Scrollbar_GetHoveredColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void     (*Scrollbar_SetHoveredColor)(uint64_t entityID, float r, float g, float b, float a);
		void     (*Scrollbar_GetPressedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void     (*Scrollbar_SetPressedColor)(uint64_t entityID, float r, float g, float b, float a);
		void     (*Scrollbar_GetDisabledColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void     (*Scrollbar_SetDisabledColor)(uint64_t entityID, float r, float g, float b, float a);
		void     (*Scrollbar_GetFocusedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void     (*Scrollbar_SetFocusedColor)(uint64_t entityID, float r, float g, float b, float a);
		int      (*Scrollbar_GetTransitionMode)(uint64_t entityID);
		void     (*Scrollbar_SetTransitionMode)(uint64_t entityID, int mode);
		uint64_t (*Scrollbar_GetNormalSprite)(uint64_t entityID);
		void     (*Scrollbar_SetNormalSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Scrollbar_GetHoveredSprite)(uint64_t entityID);
		void     (*Scrollbar_SetHoveredSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Scrollbar_GetPressedSprite)(uint64_t entityID);
		void     (*Scrollbar_SetPressedSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Scrollbar_GetDisabledSprite)(uint64_t entityID);
		void     (*Scrollbar_SetDisabledSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*Scrollbar_GetFocusedSprite)(uint64_t entityID);
		void     (*Scrollbar_SetFocusedSprite)(uint64_t entityID, uint64_t uuid);

		// ── UI: ScrollRect ────────────────────────────────────────────
		uint64_t (*ScrollRect_GetContent)(uint64_t entityID);
		void     (*ScrollRect_SetContent)(uint64_t entityID, uint64_t refUuid);
		uint64_t (*ScrollRect_GetViewport)(uint64_t entityID);
		void     (*ScrollRect_SetViewport)(uint64_t entityID, uint64_t refUuid);
		int      (*ScrollRect_GetHorizontal)(uint64_t entityID);
		void     (*ScrollRect_SetHorizontal)(uint64_t entityID, int value);
		int      (*ScrollRect_GetVertical)(uint64_t entityID);
		void     (*ScrollRect_SetVertical)(uint64_t entityID, int value);
		int      (*ScrollRect_GetMovementType)(uint64_t entityID);
		void     (*ScrollRect_SetMovementType)(uint64_t entityID, int value);
		float    (*ScrollRect_GetElasticity)(uint64_t entityID);
		void     (*ScrollRect_SetElasticity)(uint64_t entityID, float value);
		int      (*ScrollRect_GetInertia)(uint64_t entityID);
		void     (*ScrollRect_SetInertia)(uint64_t entityID, int value);
		float    (*ScrollRect_GetDecelerationRate)(uint64_t entityID);
		void     (*ScrollRect_SetDecelerationRate)(uint64_t entityID, float value);
		float    (*ScrollRect_GetScrollSensitivity)(uint64_t entityID);
		void     (*ScrollRect_SetScrollSensitivity)(uint64_t entityID, float value);
		uint64_t (*ScrollRect_GetHorizontalScrollbar)(uint64_t entityID);
		void     (*ScrollRect_SetHorizontalScrollbar)(uint64_t entityID, uint64_t refUuid);
		uint64_t (*ScrollRect_GetVerticalScrollbar)(uint64_t entityID);
		void     (*ScrollRect_SetVerticalScrollbar)(uint64_t entityID, uint64_t refUuid);
		int      (*ScrollRect_GetHorizontalScrollbarVisibility)(uint64_t entityID);
		void     (*ScrollRect_SetHorizontalScrollbarVisibility)(uint64_t entityID, int value);
		int      (*ScrollRect_GetVerticalScrollbarVisibility)(uint64_t entityID);
		void     (*ScrollRect_SetVerticalScrollbarVisibility)(uint64_t entityID, int value);
		float    (*ScrollRect_GetHorizontalScrollbarSpacing)(uint64_t entityID);
		void     (*ScrollRect_SetHorizontalScrollbarSpacing)(uint64_t entityID, float value);
		float    (*ScrollRect_GetVerticalScrollbarSpacing)(uint64_t entityID);
		void     (*ScrollRect_SetVerticalScrollbarSpacing)(uint64_t entityID, float value);
		void     (*ScrollRect_GetNormalizedPosition)(uint64_t entityID, float* outX, float* outY);
		void     (*ScrollRect_SetNormalizedPosition)(uint64_t entityID, float x, float y);
		int      (*ScrollRect_GetValueChangedThisFrame)(uint64_t entityID);
		void     (*ScrollRect_MarkValueObserved)(uint64_t entityID);

		// ── UI: Mask ──────────────────────────────────────────────────
		int  (*Mask_GetShowMaskGraphic)(uint64_t entityID);
		void (*Mask_SetShowMaskGraphic)(uint64_t entityID, int value);

		// ── UI: CircularSlider ────────────────────────────────────────
		float    (*CircularSlider_GetValue)(uint64_t entityID);
		void     (*CircularSlider_SetValue)(uint64_t entityID, float value);
		float    (*CircularSlider_GetMinValue)(uint64_t entityID);
		void     (*CircularSlider_SetMinValue)(uint64_t entityID, float value);
		float    (*CircularSlider_GetMaxValue)(uint64_t entityID);
		void     (*CircularSlider_SetMaxValue)(uint64_t entityID, float value);
		int      (*CircularSlider_GetWholeNumbers)(uint64_t entityID);
		void     (*CircularSlider_SetWholeNumbers)(uint64_t entityID, int value);
		int      (*CircularSlider_GetIsReadOnly)(uint64_t entityID);
		void     (*CircularSlider_SetIsReadOnly)(uint64_t entityID, int value);
		float    (*CircularSlider_GetStartAngleDegrees)(uint64_t entityID);
		void     (*CircularSlider_SetStartAngleDegrees)(uint64_t entityID, float value);
		float    (*CircularSlider_GetSweepDegrees)(uint64_t entityID);
		void     (*CircularSlider_SetSweepDegrees)(uint64_t entityID, float value);
		int      (*CircularSlider_GetClockwise)(uint64_t entityID);
		void     (*CircularSlider_SetClockwise)(uint64_t entityID, int value);
		float    (*CircularSlider_GetRingThickness)(uint64_t entityID);
		void     (*CircularSlider_SetRingThickness)(uint64_t entityID, float value);
		int      (*CircularSlider_GetRingSegments)(uint64_t entityID);
		void     (*CircularSlider_SetRingSegments)(uint64_t entityID, int value);
		void     (*CircularSlider_GetBackgroundColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void     (*CircularSlider_SetBackgroundColor)(uint64_t entityID, float r, float g, float b, float a);
		void     (*CircularSlider_GetFillColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void     (*CircularSlider_SetFillColor)(uint64_t entityID, float r, float g, float b, float a);
		uint64_t (*CircularSlider_GetHandleEntity)(uint64_t entityID);
		void     (*CircularSlider_SetHandleEntity)(uint64_t entityID, uint64_t refUuid);
		int      (*CircularSlider_GetValueChangedThisFrame)(uint64_t entityID);
		void     (*CircularSlider_MarkValueObserved)(uint64_t entityID);
		void     (*CircularSlider_GetNormalColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void     (*CircularSlider_SetNormalColor)(uint64_t entityID, float r, float g, float b, float a);
		void     (*CircularSlider_GetHoveredColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void     (*CircularSlider_SetHoveredColor)(uint64_t entityID, float r, float g, float b, float a);
		void     (*CircularSlider_GetPressedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void     (*CircularSlider_SetPressedColor)(uint64_t entityID, float r, float g, float b, float a);
		void     (*CircularSlider_GetDisabledColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void     (*CircularSlider_SetDisabledColor)(uint64_t entityID, float r, float g, float b, float a);
		void     (*CircularSlider_GetFocusedColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void     (*CircularSlider_SetFocusedColor)(uint64_t entityID, float r, float g, float b, float a);
		int      (*CircularSlider_GetTransitionMode)(uint64_t entityID);
		void     (*CircularSlider_SetTransitionMode)(uint64_t entityID, int mode);
		uint64_t (*CircularSlider_GetNormalSprite)(uint64_t entityID);
		void     (*CircularSlider_SetNormalSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*CircularSlider_GetHoveredSprite)(uint64_t entityID);
		void     (*CircularSlider_SetHoveredSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*CircularSlider_GetPressedSprite)(uint64_t entityID);
		void     (*CircularSlider_SetPressedSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*CircularSlider_GetDisabledSprite)(uint64_t entityID);
		void     (*CircularSlider_SetDisabledSprite)(uint64_t entityID, uint64_t uuid);
		uint64_t (*CircularSlider_GetFocusedSprite)(uint64_t entityID);
		void     (*CircularSlider_SetFocusedSprite)(uint64_t entityID, uint64_t uuid);

		// ── UI: HorizontalLayoutGroup ─────────────────────────────────
		float (*HorizontalLayoutGroup_GetPaddingLeft)(uint64_t entityID);
		void  (*HorizontalLayoutGroup_SetPaddingLeft)(uint64_t entityID, float value);
		float (*HorizontalLayoutGroup_GetPaddingRight)(uint64_t entityID);
		void  (*HorizontalLayoutGroup_SetPaddingRight)(uint64_t entityID, float value);
		float (*HorizontalLayoutGroup_GetPaddingTop)(uint64_t entityID);
		void  (*HorizontalLayoutGroup_SetPaddingTop)(uint64_t entityID, float value);
		float (*HorizontalLayoutGroup_GetPaddingBottom)(uint64_t entityID);
		void  (*HorizontalLayoutGroup_SetPaddingBottom)(uint64_t entityID, float value);
		float (*HorizontalLayoutGroup_GetSpacing)(uint64_t entityID);
		void  (*HorizontalLayoutGroup_SetSpacing)(uint64_t entityID, float value);
		int   (*HorizontalLayoutGroup_GetChildAlignment)(uint64_t entityID);
		void  (*HorizontalLayoutGroup_SetChildAlignment)(uint64_t entityID, int value);
		int   (*HorizontalLayoutGroup_GetReverseArrangement)(uint64_t entityID);
		void  (*HorizontalLayoutGroup_SetReverseArrangement)(uint64_t entityID, int value);
		int   (*HorizontalLayoutGroup_GetControlChildWidth)(uint64_t entityID);
		void  (*HorizontalLayoutGroup_SetControlChildWidth)(uint64_t entityID, int value);
		int   (*HorizontalLayoutGroup_GetControlChildHeight)(uint64_t entityID);
		void  (*HorizontalLayoutGroup_SetControlChildHeight)(uint64_t entityID, int value);
		int   (*HorizontalLayoutGroup_GetUseChildScaleWidth)(uint64_t entityID);
		void  (*HorizontalLayoutGroup_SetUseChildScaleWidth)(uint64_t entityID, int value);
		int   (*HorizontalLayoutGroup_GetUseChildScaleHeight)(uint64_t entityID);
		void  (*HorizontalLayoutGroup_SetUseChildScaleHeight)(uint64_t entityID, int value);
		int   (*HorizontalLayoutGroup_GetChildForceExpandWidth)(uint64_t entityID);
		void  (*HorizontalLayoutGroup_SetChildForceExpandWidth)(uint64_t entityID, int value);
		int   (*HorizontalLayoutGroup_GetChildForceExpandHeight)(uint64_t entityID);
		void  (*HorizontalLayoutGroup_SetChildForceExpandHeight)(uint64_t entityID, int value);

		// ── UI: VerticalLayoutGroup ───────────────────────────────────
		float (*VerticalLayoutGroup_GetPaddingLeft)(uint64_t entityID);
		void  (*VerticalLayoutGroup_SetPaddingLeft)(uint64_t entityID, float value);
		float (*VerticalLayoutGroup_GetPaddingRight)(uint64_t entityID);
		void  (*VerticalLayoutGroup_SetPaddingRight)(uint64_t entityID, float value);
		float (*VerticalLayoutGroup_GetPaddingTop)(uint64_t entityID);
		void  (*VerticalLayoutGroup_SetPaddingTop)(uint64_t entityID, float value);
		float (*VerticalLayoutGroup_GetPaddingBottom)(uint64_t entityID);
		void  (*VerticalLayoutGroup_SetPaddingBottom)(uint64_t entityID, float value);
		float (*VerticalLayoutGroup_GetSpacing)(uint64_t entityID);
		void  (*VerticalLayoutGroup_SetSpacing)(uint64_t entityID, float value);
		int   (*VerticalLayoutGroup_GetChildAlignment)(uint64_t entityID);
		void  (*VerticalLayoutGroup_SetChildAlignment)(uint64_t entityID, int value);
		int   (*VerticalLayoutGroup_GetReverseArrangement)(uint64_t entityID);
		void  (*VerticalLayoutGroup_SetReverseArrangement)(uint64_t entityID, int value);
		int   (*VerticalLayoutGroup_GetControlChildWidth)(uint64_t entityID);
		void  (*VerticalLayoutGroup_SetControlChildWidth)(uint64_t entityID, int value);
		int   (*VerticalLayoutGroup_GetControlChildHeight)(uint64_t entityID);
		void  (*VerticalLayoutGroup_SetControlChildHeight)(uint64_t entityID, int value);
		int   (*VerticalLayoutGroup_GetUseChildScaleWidth)(uint64_t entityID);
		void  (*VerticalLayoutGroup_SetUseChildScaleWidth)(uint64_t entityID, int value);
		int   (*VerticalLayoutGroup_GetUseChildScaleHeight)(uint64_t entityID);
		void  (*VerticalLayoutGroup_SetUseChildScaleHeight)(uint64_t entityID, int value);
		int   (*VerticalLayoutGroup_GetChildForceExpandWidth)(uint64_t entityID);
		void  (*VerticalLayoutGroup_SetChildForceExpandWidth)(uint64_t entityID, int value);
		int   (*VerticalLayoutGroup_GetChildForceExpandHeight)(uint64_t entityID);
		void  (*VerticalLayoutGroup_SetChildForceExpandHeight)(uint64_t entityID, int value);

		// ── UI: GridLayoutGroup ───────────────────────────────────────
		float (*GridLayoutGroup_GetPaddingLeft)(uint64_t entityID);
		void  (*GridLayoutGroup_SetPaddingLeft)(uint64_t entityID, float value);
		float (*GridLayoutGroup_GetPaddingRight)(uint64_t entityID);
		void  (*GridLayoutGroup_SetPaddingRight)(uint64_t entityID, float value);
		float (*GridLayoutGroup_GetPaddingTop)(uint64_t entityID);
		void  (*GridLayoutGroup_SetPaddingTop)(uint64_t entityID, float value);
		float (*GridLayoutGroup_GetPaddingBottom)(uint64_t entityID);
		void  (*GridLayoutGroup_SetPaddingBottom)(uint64_t entityID, float value);
		void  (*GridLayoutGroup_GetCellSize)(uint64_t entityID, float* outX, float* outY);
		void  (*GridLayoutGroup_SetCellSize)(uint64_t entityID, float x, float y);
		void  (*GridLayoutGroup_GetSpacing)(uint64_t entityID, float* outX, float* outY);
		void  (*GridLayoutGroup_SetSpacing)(uint64_t entityID, float x, float y);
		int   (*GridLayoutGroup_GetStartCorner)(uint64_t entityID);
		void  (*GridLayoutGroup_SetStartCorner)(uint64_t entityID, int value);
		int   (*GridLayoutGroup_GetStartAxis)(uint64_t entityID);
		void  (*GridLayoutGroup_SetStartAxis)(uint64_t entityID, int value);
		int   (*GridLayoutGroup_GetChildAlignment)(uint64_t entityID);
		void  (*GridLayoutGroup_SetChildAlignment)(uint64_t entityID, int value);
		int   (*GridLayoutGroup_GetConstraint)(uint64_t entityID);
		void  (*GridLayoutGroup_SetConstraint)(uint64_t entityID, int value);
		int   (*GridLayoutGroup_GetConstraintCount)(uint64_t entityID);
		void  (*GridLayoutGroup_SetConstraintCount)(uint64_t entityID, int value);
		int   (*GridLayoutGroup_GetReverse)(uint64_t entityID);
		void  (*GridLayoutGroup_SetReverse)(uint64_t entityID, int value);

		// ── UI: ContentSizeFitter ─────────────────────────────────────
		int   (*ContentSizeFitter_GetHorizontalFit)(uint64_t entityID);
		void  (*ContentSizeFitter_SetHorizontalFit)(uint64_t entityID, int value);
		int   (*ContentSizeFitter_GetVerticalFit)(uint64_t entityID);
		void  (*ContentSizeFitter_SetVerticalFit)(uint64_t entityID, int value);
		float (*ContentSizeFitter_GetPaddingLeft)(uint64_t entityID);
		void  (*ContentSizeFitter_SetPaddingLeft)(uint64_t entityID, float value);
		float (*ContentSizeFitter_GetPaddingRight)(uint64_t entityID);
		void  (*ContentSizeFitter_SetPaddingRight)(uint64_t entityID, float value);
		float (*ContentSizeFitter_GetPaddingTop)(uint64_t entityID);
		void  (*ContentSizeFitter_SetPaddingTop)(uint64_t entityID, float value);
		float (*ContentSizeFitter_GetPaddingBottom)(uint64_t entityID);
		void  (*ContentSizeFitter_SetPaddingBottom)(uint64_t entityID, float value);

		// ── UI: WidthConstraint ───────────────────────────────────────
		float (*WidthConstraint_GetMinWidth)(uint64_t entityID);
		void  (*WidthConstraint_SetMinWidth)(uint64_t entityID, float value);
		float (*WidthConstraint_GetMaxWidth)(uint64_t entityID);
		void  (*WidthConstraint_SetMaxWidth)(uint64_t entityID, float value);

		// ── CPU / JobSystem tuning (appended for binary compat) ──
		int (*Application_GetProcessorCount)();
		// workerCount <= 0 = auto-default; clamped to [1, 32]. Drains + joins existing workers — may briefly stall caller.
		int (*JobSystem_Reconfigure)(int workerCount);

		// ── SpriteRenderer filter (appended for binary compat) ──
		// Also calls Texture2D::SetFilter to regenerate the sampler. Filter: 0=Point, 1=Bilinear, 2=Trilinear, 3=Anisotropic.
		int  (*SpriteRenderer_GetFilter)(uint64_t entityID);
		void (*SpriteRenderer_SetFilter)(uint64_t entityID, int filter);

		// Empty = full texture; stale names fall back to full texture with a one-shot editor warning.
		int  (*SpriteRenderer_GetSpriteNameBuffer)(uint64_t entityID, char* outBuffer, int capacity);
		void (*SpriteRenderer_SetSpriteName)(uint64_t entityID, const char* name);

		// ── Dynamic component registration (appended for binary compat) ──
		// Returns stable typeIdU32, or 0 on failure. Category: 0 = Component, 1 = Tag.
		uint32_t (*Component_RegisterDynamic)(
			const char* displayName,
			const char* serializedName,
			const char* subcategory,
			uint32_t category,
			uint32_t size,
			uint32_t alignment);

		// MUST be called before ALC teardown; captured lambdas would outlive their storage otherwise.
		void (*Component_UnregisterAllDynamic)();

		// ── Scene load-by-GUID (appended for binary compat) ──
		int      (*Scene_LoadByGuid)(uint64_t sceneGuid);
		int      (*Scene_LoadAdditiveByGuid)(uint64_t sceneGuid);
		void     (*Scene_UnloadByGuid)(uint64_t sceneGuid);
		int      (*Scene_SetActiveByGuid)(uint64_t sceneGuid);
		int      (*Scene_ReloadByGuid)(uint64_t sceneGuid);
		int      (*Scene_DoesSceneExistByGuid)(uint64_t sceneGuid);
		// Round-trip: read the active scene back out as its tracked GUID.
		// Returns 0 when the active scene's source file isn't asset-
		// tracked (freshly created and unsaved, etc.).
		uint64_t (*Scene_GetActiveSceneGuid)();

		// ── Rigidbody2D motion locks (appended for binary compat) ──
		int  (*Rigidbody2D_GetFreezePositionX)(uint64_t entityID);
		void (*Rigidbody2D_SetFreezePositionX)(uint64_t entityID, int freeze);
		int  (*Rigidbody2D_GetFreezePositionY)(uint64_t entityID);
		void (*Rigidbody2D_SetFreezePositionY)(uint64_t entityID, int freeze);
		int  (*Rigidbody2D_GetFreezeRotation)(uint64_t entityID);
		void (*Rigidbody2D_SetFreezeRotation)(uint64_t entityID, int freeze);

		// ── ParticleSystem2D texture (appended for binary compat) ──
		uint64_t (*ParticleSystem2D_GetTexture)(uint64_t entityID);
		void     (*ParticleSystem2D_SetTexture)(uint64_t entityID, uint64_t assetId);

		// ── Application data path (appended for binary compat) ──
		// Current project's absolute Assets directory; empty if none. Backs Application.DataPath.
		int (*Application_GetDataPathBuffer)(char* outBuffer, int capacity);

		// ECS ref-API entity rows (appended for binary compat).
		int (*Scene_OpenQueryViewWithEntities)(
			const char* sceneName,
			const char* writeNames,
			const char* readonlyNames,
			const char* mustHaveNames,
			const char* withoutNames,
			int enableFilter,
			void** outPointers,
			uint64_t* outEntityIDs,
			int maxRows);

		// ── DataAsset (appended for binary compat) ──
		// Triggers DataAssetManager::Load; returns 1 if a managed instance now exists for the GUID.
		int (*DataAsset_EnsureLoaded)(uint64_t guid);

		// ── Application name/version/company (appended for binary compat; keep in lock-step with NativeBindingsStruct) ──
		int (*Application_GetNameBuffer)(char* outBuffer, int capacity);
		int (*Application_GetVersionBuffer)(char* outBuffer, int capacity);
		int (*Application_GetCompanyBuffer)(char* outBuffer, int capacity);

		// ── Gizmos: filled + text (appended for binary compat; keep in lock-step with NativeBindingsStruct) ──
		void (*Gizmo_DrawSquare)(float cx, float cy, float sx, float sy, float degrees);
		void (*Gizmo_DrawCircle)(float cx, float cy, float radius, int segments);
		void (*Gizmo_DrawText)(const char* text, float x, float y, float rotation, float size);

		// ── UI: hovered entity (appended for binary compat; keep in lock-step with NativeBindingsStruct) ──
		// Writes the front-most hovered Interactable entity id and returns 1; returns 0 when nothing is hovered.
		int (*UI_GetHoveredEntity)(uint64_t* entityID);

		// RectTransform screen position (appended for binary compat; keep in lock-step with NativeBindingsStruct).
		void (*RectTransform_GetScreenPosition)(uint64_t entityID, float* outX, float* outY);
		void (*RectTransform_SetScreenPosition)(uint64_t entityID, float x, float y);

		// InputField multiline toggle (appended for binary compat; keep in lock-step with NativeBindingsStruct).
		int (*InputField_GetMultiline)(uint64_t entityID);
		void (*InputField_SetMultiline)(uint64_t entityID, int value);
		uint64_t (*InputField_GetVerticalScrollbarEntity)(uint64_t entityID);
		void     (*InputField_SetVerticalScrollbarEntity)(uint64_t entityID, uint64_t refUuid);

		// Gizmo enable toggle (appended for binary compat; keep in lock-step with C# NativeBindings).
		int  (*Gizmo_GetEnabled)();
		void (*Gizmo_SetEnabled)(int enabled);

		// Application restart (appended for binary compat; keep in lock-step with C# NativeBindings).
		void (*Application_Restart)();

		void (*RenderSettings_Get)(float* renderScale, int* upscaleFilter,
			int* postProcessingEnabled, int* postProcessingQuality, int* particleQuality);
		int (*RenderSettings_Apply)(float renderScale, int upscaleFilter,
			int postProcessingEnabled, int postProcessingQuality, int particleQuality);
		int (*RenderSettings_ResetToDefaults)();

		// ── Gamepad (appended for binary compat) ──
		int   (*Input_IsGamepadConnected)(int gamepadIndex);
		int   (*Input_GetGamepadButton)(int button, int gamepadIndex);
		int   (*Input_GetGamepadButtonDown)(int button, int gamepadIndex);
		int   (*Input_GetGamepadButtonUp)(int button, int gamepadIndex);
		float (*Input_GetGamepadAxis)(int axis, int gamepadIndex);

		// ── Collider settings + query layer mask (appended for binary compat) ──
		// colliderType: 0 = Box, 1 = Circle, 2 = Polygon.
		void     (*Physics2D_SetQueryLayerMask)(uint64_t layerMask);
		int      (*Collider2D_GetSensor)(uint64_t entityID, int colliderType);
		void     (*Collider2D_SetSensor)(uint64_t entityID, int colliderType, int sensor);
		uint64_t (*Collider2D_GetLayer)(uint64_t entityID, int colliderType);
		void     (*Collider2D_SetLayer)(uint64_t entityID, int colliderType, uint64_t layer);
		uint64_t (*Collider2D_GetCollisionMask)(uint64_t entityID, int colliderType);
		void     (*Collider2D_SetCollisionMask)(uint64_t entityID, int colliderType, uint64_t mask);
		float    (*Collider2D_GetFriction)(uint64_t entityID, int colliderType);
		void     (*Collider2D_SetFriction)(uint64_t entityID, int colliderType, float friction);
		float    (*Collider2D_GetBounciness)(uint64_t entityID, int colliderType);
		void     (*Collider2D_SetBounciness)(uint64_t entityID, int colliderType, float bounciness);
		int      (*Collider2D_GetContactEvents)(uint64_t entityID, int colliderType);
		void     (*Collider2D_SetContactEvents)(uint64_t entityID, int colliderType, int enabled);

		// ── PostProcessing2D (appended for binary compat) ──
		// effect: PostProcessingInterop::Effect; data/size: the matching PostProcessingInterop struct. Returns 1 on success.
		int (*PostProcessing2D_GetEffect)(uint64_t entityID, int effect, void* outData, int size);
		int (*PostProcessing2D_SetEffect)(uint64_t entityID, int effect, void* data, int size);

		// ── Safe area (appended for binary compat) ── pixels from each edge of the screen.
		void (*Application_GetSafeAreaInsets)(float* left, float* top, float* right, float* bottom);

		// ── Read-only ECS ref (appended for binary compat) ── unlike Entity_GetComponentPtr, never marks transforms dirty.
		void* (*Entity_GetComponentPtrReadOnly)(uint64_t entityID, const char* componentName);

		// ── 3D components (appended for binary compat) ── rotations are Euler degrees; bools/enums travel as int.
		void  (*Transform3D_GetPosition)(uint64_t entityID, float* x, float* y, float* z);
		void  (*Transform3D_SetPosition)(uint64_t entityID, float x, float y, float z);
		void  (*Transform3D_GetRotation)(uint64_t entityID, float* x, float* y, float* z);
		void  (*Transform3D_SetRotation)(uint64_t entityID, float x, float y, float z);
		void  (*Transform3D_GetScale)(uint64_t entityID, float* x, float* y, float* z);
		void  (*Transform3D_SetScale)(uint64_t entityID, float x, float y, float z);
		void  (*Transform3D_GetWorldPosition)(uint64_t entityID, float* x, float* y, float* z);
		void  (*Transform3D_GetForward)(uint64_t entityID, float* x, float* y, float* z);
		int   (*Camera3D_GetProjection)(uint64_t entityID);
		void  (*Camera3D_SetProjection)(uint64_t entityID, int projection);
		float (*Camera3D_GetFieldOfView)(uint64_t entityID);
		void  (*Camera3D_SetFieldOfView)(uint64_t entityID, float degrees);
		float (*Camera3D_GetOrthographicSize)(uint64_t entityID);
		void  (*Camera3D_SetOrthographicSize)(uint64_t entityID, float size);
		float (*Camera3D_GetNearClip)(uint64_t entityID);
		void  (*Camera3D_SetNearClip)(uint64_t entityID, float value);
		float (*Camera3D_GetFarClip)(uint64_t entityID);
		void  (*Camera3D_SetFarClip)(uint64_t entityID, float value);
		void  (*Camera3D_GetClearColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void  (*Camera3D_SetClearColor)(uint64_t entityID, float r, float g, float b, float a);
		uint64_t (*Camera3D_GetMainEntity)();
		int   (*MeshRenderer_GetMesh)(uint64_t entityID);
		void  (*MeshRenderer_SetMesh)(uint64_t entityID, int mesh);
		void  (*MeshRenderer_GetColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void  (*MeshRenderer_SetColor)(uint64_t entityID, float r, float g, float b, float a);
		int   (*MeshRenderer_GetLit)(uint64_t entityID);
		void  (*MeshRenderer_SetLit)(uint64_t entityID, int lit);
		void  (*DirectionalLight_GetColor)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void  (*DirectionalLight_SetColor)(uint64_t entityID, float r, float g, float b, float a);
		float (*DirectionalLight_GetIntensity)(uint64_t entityID);
		void  (*DirectionalLight_SetIntensity)(uint64_t entityID, float intensity);
		void  (*DirectionalLight_GetAmbient)(uint64_t entityID, float* r, float* g, float* b, float* a);
		void  (*DirectionalLight_SetAmbient)(uint64_t entityID, float r, float g, float b, float a);

		// ── 3D materials, lights, sky, 3D graphics settings (appended for binary compat) ──
		// Packed float arrays; index layouts are documented next to the implementations in ScriptBindings3D.cpp.
		uint64_t (*MeshRenderer_GetMaterial)(uint64_t entityID);
		void  (*MeshRenderer_SetMaterial)(uint64_t entityID, uint64_t materialGuid);
		int   (*MeshRenderer_GetCastShadows)(uint64_t entityID);
		void  (*MeshRenderer_SetCastShadows)(uint64_t entityID, int castShadows);
		int   (*DirectionalLight_GetCastShadows)(uint64_t entityID);
		void  (*DirectionalLight_SetCastShadows)(uint64_t entityID, int castShadows);
		int   (*Material_Get)(uint64_t materialGuid, float* values, int count);
		void  (*Material_Set)(uint64_t materialGuid, const float* values, int count);
		uint64_t (*Material_GetTexture)(uint64_t materialGuid);
		void  (*Material_SetTexture)(uint64_t materialGuid, uint64_t textureGuid);
		void  (*PointLight_Get)(uint64_t entityID, float* values, int count);
		void  (*PointLight_Set)(uint64_t entityID, const float* values, int count);
		void  (*SpotLight_Get)(uint64_t entityID, float* values, int count);
		void  (*SpotLight_Set)(uint64_t entityID, const float* values, int count);
		void  (*Camera3D_GetSky)(uint64_t entityID, float* values, int count);
		void  (*Camera3D_SetSky)(uint64_t entityID, const float* values, int count);
		void  (*RenderSettings_Get3D)(int* shadowQuality, float* shadowDistance, int* maxLights, float* exposure, int* toneMapping);
		int   (*RenderSettings_Apply3D)(int shadowQuality, float shadowDistance, int maxLights, float exposure, int toneMapping);

		// ── Audio streams, runtime permissions (appended for binary compat) ──
		uint32_t (*AudioStream_Open)(const char* path);
		void  (*AudioStream_Close)(uint32_t stream);
		int   (*AudioStream_Play)(uint32_t stream);
		void  (*AudioStream_Pause)(uint32_t stream);
		void  (*AudioStream_Stop)(uint32_t stream);
		int   (*AudioStream_IsPlaying)(uint32_t stream);
		int   (*AudioStream_IsAtEnd)(uint32_t stream);
		float (*AudioStream_GetCursor)(uint32_t stream);
		float (*AudioStream_GetLength)(uint32_t stream);
		void  (*AudioStream_Seek)(uint32_t stream, float seconds);
		float (*AudioStream_GetVolume)(uint32_t stream);
		void  (*AudioStream_SetVolume)(uint32_t stream, float volume);
		int   (*AudioStream_GetLoop)(uint32_t stream);
		void  (*AudioStream_SetLoop)(uint32_t stream, int loop);
		void  (*Application_RequestPermission)(const char* permission);
		int   (*Application_GetPermissionState)(const char* permission);

		// ── Physics 3D / Jolt (appended for binary compat) ──
		// Packed value layouts are documented in ScriptBindingsPhysics3D.cpp.
		void  (*Rigidbody3D_Get)(uint64_t entityID, float* values, int count);
		void  (*Rigidbody3D_Set)(uint64_t entityID, const float* values, int count);
		void  (*Rigidbody3D_GetVelocity)(uint64_t entityID, int angular, float* x, float* y, float* z);
		void  (*Rigidbody3D_SetVelocity)(uint64_t entityID, int angular, float x, float y, float z);
		void  (*Rigidbody3D_AddForce)(uint64_t entityID, int kind, int mode, float x, float y, float z, float px, float py, float pz);
		int   (*Rigidbody3D_IsSleeping)(uint64_t entityID);
		void  (*Rigidbody3D_SetSleeping)(uint64_t entityID, int sleeping);
		void  (*Collider3D_Get)(uint64_t entityID, int kind, float* values, int count);
		void  (*Collider3D_Set)(uint64_t entityID, int kind, const float* values, int count);
		int   (*Physics3D_Raycast)(float ox, float oy, float oz, float dx, float dy, float dz, float maxDistance, uint64_t* hitEntityID, float* hitValues, int count);
		void  (*Physics3D_GetGravity)(float* x, float* y, float* z);
		void  (*Physics3D_SetGravity)(float x, float y, float z);

		// ── Background audio (appended for binary compat) ──
		void  (*Audio_SetPlayInBackground)(int enabled);
		int   (*Audio_GetPlayInBackground)();

		// ── Image decoding (appended for binary compat) ── thread-safe, touches no engine state.
		int   (*Image_Decode)(const uint8_t* data, int size, int maxSize, uint8_t* outRgba, int capacity, int* outWidth, int* outHeight);

		// ── Custom meshes (appended for binary compat) ──
		uint64_t (*MeshRenderer_GetCustomMesh)(uint64_t entityID);
		void  (*MeshRenderer_SetCustomMesh)(uint64_t entityID, uint64_t meshGuid);
		uint64_t (*MeshCollider3D_GetCustomMesh)(uint64_t entityID);
		void  (*MeshCollider3D_SetCustomMesh)(uint64_t entityID, uint64_t meshGuid);
		// Layout documented next to the implementation in ScriptBindings3D.cpp.
		int   (*Mesh_GetInfo)(uint64_t meshGuid, float* values, int count);

		// ── ParticleSystem3D (appended for binary compat) ──
		// Packed value layout and control ops are documented in ScriptBindings3D.cpp.
		void  (*ParticleSystem3D_Get)(uint64_t entityID, float* values, int count);
		void  (*ParticleSystem3D_Set)(uint64_t entityID, const float* values, int count);
		void  (*ParticleSystem3D_Control)(uint64_t entityID, int op);
		void  (*ParticleSystem3D_Emit)(uint64_t entityID, int count);
		int   (*ParticleSystem3D_GetState)(uint64_t entityID, int* particleCount);
		uint64_t (*ParticleSystem3D_GetTexture)(uint64_t entityID);
		void  (*ParticleSystem3D_SetTexture)(uint64_t entityID, uint64_t textureGuid);

		// ── Media session (appended for binary compat) ──
		void  (*Media_SetNowPlaying)(const char* title, const char* artist, const char* album, float durationSeconds,
			const uint8_t* rgba, int width, int height);
		void  (*Media_SetPlaybackState)(int playing, float positionSeconds);
		int   (*Media_PollCommand)(float* seekSeconds);

		// ── Runtime mesh (appended for binary compat) ──
		uint64_t (*Mesh_CreateRuntime)();
		// normals/uvs may be null (normals are then recalculated smooth); indices are a triangle list.
		int   (*Mesh_SetData)(uint64_t meshGuid, const float* positions, const float* normals, const float* uvs, int vertexCount,
			const uint32_t* indices, int indexCount);
		int   (*Mesh_DestroyRuntime)(uint64_t meshGuid);
		int   (*Mesh_IsRuntime)(uint64_t meshGuid);
		// Copies up to the capacities (null arrays are skipped); 0 when the mesh can't be loaded.
		int   (*Mesh_GetData)(uint64_t meshGuid, float* positions, float* normals, float* uvs, int vertexCapacity,
			uint32_t* indices, int indexCapacity);
		// New runtime mesh holding a copy of the source's geometry (all submeshes); 0 when the source can't be loaded.
		uint64_t (*Mesh_CreateRuntimeCopy)(uint64_t sourceGuid);

		// ── Motion sensors (appended for binary compat) ──
		void  (*Input_GetAcceleration)(float* x, float* y, float* z);
		void  (*Input_GetGyroscope)(float* x, float* y, float* z);
		// sensor: 0 = accelerometer, 1 = gyroscope.
		int   (*Input_IsMotionSensorAvailable)(int sensor);

		// ── Material shader properties (appended for binary compat) ──
		uint64_t (*Material_GetShader)(uint64_t guid);
		void     (*Material_SetShader)(uint64_t guid, uint64_t shaderGuid);
		// values: 4 floats; returns the ShaderPropertyType + 1, 0 when the property is unknown.
		int      (*Material_GetProperty)(uint64_t guid, const char* name, float* values, uint64_t* texture);
		// Returns 0 when the shader declares the property with an incompatible type.
		int      (*Material_SetProperty)(uint64_t guid, const char* name, int type, const float* values, uint64_t texture);
		uint64_t (*SpriteRenderer_GetMaterial)(uint64_t entityID);
		void     (*SpriteRenderer_SetMaterial)(uint64_t entityID, uint64_t materialGuid);

		// ── Camera3D skybox material (appended for binary compat) ──
		uint64_t (*Camera3D_GetSkyboxMaterial)(uint64_t entityID);
		void     (*Camera3D_SetSkyboxMaterial)(uint64_t entityID, uint64_t materialGuid);

		// ── Image 9-slice (appended for binary compat) ──
		// values: type, borderLeft, borderBottom, borderRight, borderTop, borderScale (6).
		void     (*Image_GetSlicing)(uint64_t entityID, float* values, int count);
		void     (*Image_SetSlicing)(uint64_t entityID, const float* values, int count);

		// ── Touch (appended for binary compat) ──
		int      (*Input_GetTouchCount)();
		// values: x, y, startX, startY (viewport-local pixels). Returns 0 when index is out of range.
		int      (*Input_GetTouch)(int index, int64_t* id, int* phase, float* values);

		// ── Image material (appended for binary compat) ──
		uint64_t (*Image_GetMaterial)(uint64_t entityID);
		void     (*Image_SetMaterial)(uint64_t entityID, uint64_t materialGuid);

		// ── Editor windows from C# (appended for binary compat) ──
		// Only draw inside EditorWindow.OnGUI in the editor; elsewhere they do nothing and return the value passed in.
		void     (*EditorGUI_Text)(const char* text, int style);
		int      (*EditorGUI_Button)(const char* label, float width, float height);
		int      (*EditorGUI_Toggle)(const char* label, int value);
		float    (*EditorGUI_Slider)(const char* label, float value, float min, float max, const char* format);
		float    (*EditorGUI_VerticalSlider)(const char* label, float width, float height, float value, float min, float max, const char* format);
		float    (*EditorGUI_FloatField)(const char* label, float value, float speed);
		// Edits the UTF-8 text in buffer (capacity bytes incl. terminator); 1 when it changed.
		int      (*EditorGUI_TextField)(const char* label, char* buffer, int capacity);
		void     (*EditorGUI_ProgressBar)(float fraction, float width, float height, const char* overlay);
		// op: EditorGuiLayoutOp; value: spacing for SameLine, width for Indent/Unindent.
		void     (*EditorGUI_Layout)(int op, float value);
		void     (*EditorGUI_PushId)(const char* id);
		// what: EditorGuiQuery.
		float    (*EditorGUI_Query)(int what);

		// ── Animator (appended for binary compat) ──
		// op: 0 float, 1 int, 2 bool, 3 trigger, 4 reset trigger. Returns 0 without an Animator that can play.
		int      (*Animator_SetParameter)(uint64_t entityID, const char* name, int op, float value);
		float    (*Animator_GetParameter)(uint64_t entityID, const char* name, int op);
		int      (*Animator_HasParameter)(uint64_t entityID, const char* name);
		// crossFade < 0 jumps to the state; otherwise blends over that many seconds.
		int      (*Animator_Play)(uint64_t entityID, const char* state, float normalizedTime, float crossFade);
		// which: 0 current state, 1 crossfade target.
		int      (*Animator_GetStateBuffer)(uint64_t entityID, int which, char* outBuffer, int capacity);
		// values: normalizedTime, inTransition, transitionProgress (3).
		void     (*Animator_GetPlayback)(uint64_t entityID, float* values, int count);
		// which: 0 Controller, 1 Clip.
		uint64_t (*Animator_GetAsset)(uint64_t entityID, int which);
		void     (*Animator_SetAsset)(uint64_t entityID, int which, uint64_t guid);
		float    (*Animator_GetSpeed)(uint64_t entityID);
		void     (*Animator_SetSpeed)(uint64_t entityID, float speed);

		// ── Camera3D screen <-> world (appended for binary compat) ──
		// Screen points are viewport pixels, origin top-left (Input.MousePosition). values: origin xyz, direction xyz (6).
		int      (*Camera3D_ScreenPointToRay)(uint64_t entityID, float screenX, float screenY, float* values, int count);
		// values: screen x, y, depth (3). Returns 1 when the point is in front of the camera.
		int      (*Camera3D_WorldToScreenPoint)(uint64_t entityID, float x, float y, float z, float* values, int count);

		// ── Dev tools (appended for binary compat) ──
		// Isolated player-data profile name ("" = the player's real saves).
		int      (*Application_GetPrefsProfileBuffer)(char* outBuffer, int capacity);
		// Runs a console line (native and C# commands); returns bytes written incl. terminator, output truncated.
		int      (*DevConsole_Execute)(const char* line, char* outBuffer, int capacity);
		// bit 0: the build offers the console, bit 1: it is open.
		int      (*DevConsole_GetState)();

		// ── Java bridge (appended for binary compat) ──
		// Android: calls `static String method(String)` on a packaged Java class. Returns the answer's byte count
		// (read it with Java_ReadResult), -1 when the call failed and off Android.
		int      (*Java_Call)(const char* className, const char* method, const char* argument);
		// Pops the next FunkeBridge.send message as "channel and message separated by a null byte"; returns its byte count, -1 when none is queued.
		int      (*Java_PollMessage)();
		// Copies the calling thread's last Java_Call / Java_PollMessage answer; returns the bytes copied.
		int      (*Java_ReadResult)(char* outBuffer, int capacity);

		// ── SkinnedMeshRenderer (appended for binary compat) ──
		// Packed: speed, loop, playOnAwake, time, playing (read-only), lit, castShadows, color rgba.
		void     (*SkinnedMeshRenderer_Get)(uint64_t entityID, float* values, int count);
		void     (*SkinnedMeshRenderer_Set)(uint64_t entityID, const float* values, int count);
		// which: 0 = model, 1 = material.
		uint64_t (*SkinnedMeshRenderer_GetAsset)(uint64_t entityID, int which);
		void     (*SkinnedMeshRenderer_SetAsset)(uint64_t entityID, int which, uint64_t guid);
		void     (*SkinnedMeshRenderer_Play)(uint64_t entityID, const char* clip, float crossFade);
		// op: 0 = pause, 1 = resume, 2 = stop.
		void     (*SkinnedMeshRenderer_Control)(uint64_t entityID, int op);
		int      (*SkinnedMeshRenderer_GetClip)(uint64_t entityID, char* outBuffer, int capacity);
		int      (*SkinnedMeshRenderer_GetClipCount)(uint64_t entityID);
		int      (*SkinnedMeshRenderer_GetClipName)(uint64_t entityID, int index, char* outBuffer, int capacity);
		float    (*SkinnedMeshRenderer_GetClipDuration)(uint64_t entityID, int index);
		// 9 floats: world position, forward, up. Returns 0 for an unknown bone.
		int      (*SkinnedMeshRenderer_GetBone)(uint64_t entityID, const char* bone, float* values, int count);

		// ── Game localization (appended for binary compat) ──
		// Translation of key (current language, then fallback, then the key itself); returns the bytes needed.
		int      (*Localization_GetBuffer)(const char* key, char* outBuffer, int capacity);
		int      (*Localization_HasKey)(const char* key);
		// which: 0 = current, 1 = fallback, 2 = OS UI language.
		int      (*Localization_GetLanguageBuffer)(int which, char* outBuffer, int capacity);
		// 1 when the game has the language (it is then active), 0 otherwise.
		int      (*Localization_SetLanguage)(const char* code);
		// JSON array of {"code","name"}, fallback first; returns the bytes needed.
		int      (*Localization_GetLanguagesBuffer)(char* outBuffer, int capacity);
		// Bumped by every language switch or table reload.
		uint32_t (*Localization_GetRevision)();
		int      (*LocalizedText_GetKeyBuffer)(uint64_t entityID, char* outBuffer, int capacity);
		void     (*LocalizedText_SetKey)(uint64_t entityID, const char* key);

		// ── Image slice (appended for binary compat) ──
		int      (*Image_GetSpriteNameBuffer)(uint64_t entityID, char* outBuffer, int capacity);
		void     (*Image_SetSpriteName)(uint64_t entityID, const char* name);

		// ── Texture quality and anti-aliasing settings (appended for binary compat) ──
		void     (*RenderSettings_GetQuality)(int* textureQuality, int* anisotropicFiltering, int* antiAliasing, int* antiAliasingQuality);
		int      (*RenderSettings_ApplyQuality)(int textureQuality, int anisotropicFiltering, int antiAliasing, int antiAliasingQuality);

		// ── Animation culling (appended for binary compat) ──
		// values: cullingMode, distanceRate, halfRateDistance, quarterRateDistance.
		void     (*Animator_GetCulling)(uint64_t entityID, float* values, int count);
		void     (*Animator_SetCulling)(uint64_t entityID, const float* values, int count);
		// values: distanceRateEnabled (0/1), halfRateDistance, quarterRateDistance.
		void     (*RenderSettings_GetAnimation)(float* values, int count);
		int      (*RenderSettings_ApplyAnimation)(const float* values, int count);

		// ── Script platform (appended for binary compat) ──
		// Funke.Platform value; in the editor the active build profile's platform.
		int      (*Application_GetPlatform)();

		// ── Spatial audio (appended for binary compat) ──
		// values: spatial (0/1), minDistance, maxDistance, rolloff, panning, dopplerLevel.
		void     (*AudioSource_GetSpatial)(uint64_t entityID, float* values, int count);
		void     (*AudioSource_SetSpatial)(uint64_t entityID, const float* values, int count);
		// values: x, y, z, volume, minDistance, maxDistance, rolloff, panning, dopplerLevel.
		uint64_t (*Audio_PlayOneShotAt)(uint64_t assetId, const float* values, int count);

		// ── Spawn-time scripts, master volume, automated runs, text effects (appended for binary compat) ──
		void     (*Entity_CreateScriptInstances)(uint64_t entityID);
		float    (*Audio_GetMasterVolume)();
		void     (*Audio_SetMasterVolume)(float volume);
		int      (*Application_IsAutomatedRun)();
		// values: outlineWidth, outline r g b a, shadowOffsetX, shadowOffsetY, shadow r g b a.
		void     (*TextRenderer_GetEffects)(uint64_t entityID, float* values, int count);
		void     (*TextRenderer_SetEffects)(uint64_t entityID, const float* values, int count);

		// ── 2D joints, collider density, polygon paths, gravity (appended for binary compat) ──
		// kind: 0 = Revolute, 1 = Prismatic, 2 = Weld, 3 = Distance, 4 = Wheel. Packed field order: ComponentsPhysics2D.cs. Get returns the count written.
		int      (*Joint2D_Get)(uint64_t entityID, int kind, float* values, int count);
		void     (*Joint2D_Set)(uint64_t entityID, int kind, const float* values, int count);
		uint64_t (*Joint2D_GetConnectedBody)(uint64_t entityID, int kind);
		void     (*Joint2D_SetConnectedBody)(uint64_t entityID, int kind, uint64_t connectedID);
		// values: created (0/1), reaction force x, y, reaction torque, angle or translation, speed, motor torque or force.
		void     (*Joint2D_GetState)(uint64_t entityID, int kind, float* values, int count);
		float    (*Collider2D_GetDensity)(uint64_t entityID, int colliderType);
		void     (*Collider2D_SetDensity)(uint64_t entityID, int colliderType, float density);
		int      (*PolygonCollider2D_GetPathCount)(uint64_t entityID);
		// Returns the path's point count; writes at most maxPoints x,y pairs.
		int      (*PolygonCollider2D_GetPath)(uint64_t entityID, int index, float* outPoints, int maxPoints);
		// points: every path back to back as x,y pairs; counts: points per path.
		void     (*PolygonCollider2D_SetPaths)(uint64_t entityID, const float* points, const int* counts, int pathCount);
		void     (*Physics2D_GetGravity)(float* outX, float* outY);
		void     (*Physics2D_SetGravity)(float x, float y);

		// ── Terrain renderer 2D (appended for binary compat) ──
		// values: fill r g b a, fill tile x y, fill mapping, fill depth, edge r g b a, edge thickness, edge offset,
		// edge tile length, sorting layer, sorting order, edge sorting order (18).
		void     (*TerrainRenderer2D_Get)(uint64_t entityID, float* values, int count);
		void     (*TerrainRenderer2D_Set)(uint64_t entityID, const float* values, int count);
		// Returns the point count; writes at most maxPoints x,y pairs.
		int      (*TerrainRenderer2D_GetPoints)(uint64_t entityID, float* outPoints, int maxPoints);
		void     (*TerrainRenderer2D_SetPoints)(uint64_t entityID, const float* points, int pointCount);
		// which: 0 = fill, 1 = edge.
		uint64_t (*TerrainRenderer2D_GetTexture)(uint64_t entityID, int which);
		void     (*TerrainRenderer2D_SetTexture)(uint64_t entityID, int which, uint64_t assetId);

		// ── Rigidbody2D dynamics (appended for binary compat) ──
		// values: linear damping, angular damping, bullet (0/1), inertia, local centre x y, world centre x y, interpolate (0/1) (9).
		void     (*Rigidbody2D_GetDynamics)(uint64_t entityID, float* values, int count);
		// values: linear damping, angular damping, bullet (0/1), optionally interpolate (0/1).
		void     (*Rigidbody2D_SetDynamics)(uint64_t entityID, const float* values, int count);
		// kind: 0 = force, 1 = impulse; at a world point.
		void     (*Rigidbody2D_ApplyAtPoint)(uint64_t entityID, int kind, float x, float y, float pointX, float pointY, int wake);
		// kind: 0 = torque, 1 = angular impulse.
		void     (*Rigidbody2D_ApplyAngular)(uint64_t entityID, int kind, float value, int wake);
		int      (*Collider2D_GetGroupIndex)(uint64_t entityID, int colliderType);
		void     (*Collider2D_SetGroupIndex)(uint64_t entityID, int colliderType, int group);

		uint64_t (*Scene_BeginLoadAsync)(const char* sceneName, int additive);
		uint64_t (*Scene_BeginLoadByGuidAsync)(uint64_t sceneGuid, int additive);
		int      (*Scene_CancelLoadAsync)(uint64_t operationId);
		int      (*EditorGUI_Popup)(const char* label, int selectedIndex, const char* options, int optionsBytes);
		int      (*EditorGUI_Selectable)(const char* label, int selected);
		int      (*Entity_AddComponentByTypeId)(uint64_t entityID, uint32_t typeId);
		int      (*Entity_RemoveComponentByTypeId)(uint64_t entityID, uint32_t typeId);
		int      (*Entity_HasComponentByTypeId)(uint64_t entityID, uint32_t typeId);
		uint64_t (*Asset_BeginLoadAsync)(uint64_t assetId);
		int      (*Asset_GetLoadStatus)(uint64_t operationId);
		int      (*Asset_CancelLoadAsync)(uint64_t operationId);
		void     (*Asset_ReleaseLoad)(uint64_t operationId);
		int      (*Ecb_PlaybackWithMode)(const uint8_t* buffer, int length,
			uint64_t* outRuntimeIds, int maxOut, int mode);
		uint64_t (*Asset_LoadTyped)(const char* path, uint64_t assetId, int expectedKind);
		uint64_t (*Asset_BeginLoadTypedAsync)(const char* path, uint64_t assetId, int expectedKind);
		void     (*Asset_CancelLoads)(const uint64_t* operationIds, int count, int release);
		int (*Camera2D_GetPostProcessingEnabled)(uint64_t entityID);
		void (*Camera2D_SetPostProcessingEnabled)(uint64_t entityID, int enabled);
		int (*Camera3D_GetPostProcessingEnabled)(uint64_t entityID);
		void (*Camera3D_SetPostProcessingEnabled)(uint64_t entityID, int enabled);
		uint64_t (*Scene_PreloadAsync)(const char* sceneName);
		uint64_t (*Scene_PreloadByGuidAsync)(uint64_t sceneGuid);
		int (*Scene_ActivatePreloaded)(uint64_t operationId, int additive);
		int (*Scene_GetLoadProgress)(uint64_t operationId, int* phase, float* progress);
		uint64_t (*Entity_GetOwningSceneId)(uint64_t entityID);
		int (*TextRenderer_GetRichText)(uint64_t entityID);
		void (*TextRenderer_SetRichText)(uint64_t entityID, int enabled);
		int (*TextRenderer_GetBold)(uint64_t entityID);
		void (*TextRenderer_SetBold)(uint64_t entityID, int enabled);
		int (*TextRenderer_GetItalic)(uint64_t entityID);
		void (*TextRenderer_SetItalic)(uint64_t entityID, int enabled);
		// Window appearance and measured frame rate (append-only native table).
		void (*Window_GetTitlebarColor)(float* r, float* g, float* b, float* a);
		void (*Window_SetTitlebarColor)(float r, float g, float b, float a);
		float (*Application_GetFps)();

		// 3D gizmos (appended; order matches NativeBindingsStruct).
		void (*Gizmo_DrawLine3D)(float x1, float y1, float z1, float x2, float y2, float z2);
		void (*Gizmo_DrawBox)(float x, float y, float z, float sx, float sy, float sz, float rx, float ry, float rz);
		void (*Gizmo_DrawSphere)(float x, float y, float z, float radius, int segments);
		// Development-only snapshot; null/zero probes availability, exact byte size required for a copy.
		int (*DebugStats_GetSnapshot)(void* snapshot, int size);
		// Named physics layers (append-only; matches NativeBindingsStruct).
		int (*PhysicsLayer_GetName)(uint64_t index, char* outBuffer, int capacity);
		int (*PhysicsLayer_GetIndex)(const char* name);
		uint64_t (*Entity_GetLayer)(uint64_t entityID);
		void (*Entity_SetLayer)(uint64_t entityID, uint64_t mask);
		int (*Physics3D_RaycastMasked)(float ox, float oy, float oz, float dx, float dy, float dz, float maxDistance, uint64_t mask, int includeTriggers, uint64_t* hitEntityID, float* hitValues, int count);
		int (*Physics3D_CheckSphere)(float x, float y, float z, float radius, uint64_t mask, int includeTriggers);
		uint64_t (*Scene_BeginQueryBorrow)(const char* sceneName);
		void (*Scene_EndQueryBorrow)(uint64_t token);
		int (*Entity_CaptureComponent)(uint64_t entityId, const char* name, uint64_t* identity);
		int (*Entity_TransferComponent)(uint64_t entityId, const char* name, const uint64_t* identity, void* value, int size, int write);
		uint64_t (*Scene_BeginJobQueryBorrow)(const char* sceneName, const char* writes, const char* reads);
		void (*Scene_EndJobQueryBorrow)(uint64_t token);
        // Per-material model overrides (0 = static renderer, 1 = skinned renderer).
        int (*MeshRenderer_GetMaterialSlotCount)(uint64_t entityID, int rendererKind);
        int (*MeshRenderer_GetMaterialSlotName)(uint64_t entityID, int rendererKind, int slot, char* output, int capacity);
        uint64_t (*MeshRenderer_GetMaterialSlotOverride)(uint64_t entityID, int rendererKind, int slot);
        int (*MeshRenderer_SetMaterialSlotOverride)(uint64_t entityID, int rendererKind, int slot, uint64_t materialGuid);


		void (*Transform3D_GetRight)(uint64_t id, float* x, float* y, float* z);
		void (*Transform3D_GetUp)(uint64_t id, float* x, float* y, float* z);
		int (*PlayerPrefs_Access)(const char* path, int op, const char* key, int keyBytes, uint64_t* value, char* text, int capacity);

		uint64_t (*CameraFollowRig_GetTarget)(uint64_t id);
		int (*CameraFollowRig_SetTarget)(uint64_t id, uint64_t target);
		void (*CameraFollowRig_GetOffset)(uint64_t id, float* x, float* y, float* z);
		void (*CameraFollowRig_SetOffset)(uint64_t id, float x, float y, float z);
		float (*CameraFollowRig_GetDamping)(uint64_t id);
		void (*CameraFollowRig_SetDamping)(uint64_t id, float value);
		int (*CameraFollowRig_GetOrbit)(uint64_t id);
		void (*CameraFollowRig_SetOrbit)(uint64_t id, int value);
		float (*CameraFollowRig_GetYaw)(uint64_t id);
		void (*CameraFollowRig_SetYaw)(uint64_t id, float value);
		float (*CameraFollowRig_GetPitch)(uint64_t id);
		void (*CameraFollowRig_SetPitch)(uint64_t id, float value);
		float (*CameraFollowRig_GetDistance)(uint64_t id);
		void (*CameraFollowRig_SetDistance)(uint64_t id, float value);
		int (*CameraFollowRig_GetLookAtTarget)(uint64_t id);
		void (*CameraFollowRig_SetLookAtTarget)(uint64_t id, int value);
		void (*CameraFollowRig_Reset)(uint64_t id);
		int (*RuntimePoints_Create)(uint64_t* ids, int count);
		int (*RuntimePoints_Translate)(const uint64_t* ids, int count, float dx, float dy);
		int (*RuntimePoints_Read)(const uint64_t* ids, int count, float* positions);
		int (*RuntimePoints_Destroy)(const uint64_t* ids, int count);
		int (*Audio_SetOneShotVolume)(uint64_t oneShotId, float volume);
		int (*Audio_StopOneShot)(uint64_t oneShotId);
		int (*Audio_IsOneShotActive)(uint64_t oneShotId);
		// 1 when the player window's swap chain encodes to sRGB on write; always 0 in the editor (Game View is Unorm).
		int (*Graphics_PresentsSrgb)();
		// Number of mesh renderers under the entity queued for shader/pipeline/resource warm-up.
		int (*Renderer3D_Prewarm)(uint64_t entityID);
		// Every renderer of the loaded scene with this name; 0 when it has none or is not loaded.
		int (*Renderer3D_PrewarmScene)(const char* sceneName);
		int (*RenderSettings_GetShadowCascades)();
		int (*RenderSettings_ApplyShadowCascades)(int cascades);
		// 3D ray/shape casts and overlaps. kind 0 ray, 1 sphere, 2 capsule, 3 box; shape layout in ScriptBindingsPhysics3D.cpp.
		// flags bit 0 = include triggers, bit 1 = every hit. hits = PackedHit3D[capacity]; returns the total hit count.
		int (*Physics3D_Cast)(int kind, const float* shape, float dx, float dy, float dz, float maxDistance, uint64_t mask, int flags, uint64_t ignoreEntity, void* hits, int capacity);
		int (*Physics3D_Overlap)(int kind, const float* shape, uint64_t mask, int flags, uint64_t ignoreEntity, uint64_t* hitEntityIDs, int capacity);
		// Character Controller 3D: packed settings and runtime state, layouts in ScriptBindingsPhysics3D.cpp.
		void (*CharacterController3D_Get)(uint64_t entityID, float* values, int count);
		void (*CharacterController3D_Set)(uint64_t entityID, const float* values, int count);
		void (*CharacterController3D_Move)(uint64_t entityID, float x, float y, float z);
		int (*CharacterController3D_Jump)(uint64_t entityID, float speed);
		int (*CharacterController3D_GetState)(uint64_t entityID, float* values, int count);
		// 1 when the OS accepted the URL; automated runs only log it and return 0.
		int (*Application_OpenUrl)(const char* url);
		// Rigidbody batches over entity IDs, one call per batch; layouts in ScriptBindingsPhysics2D/3D.cpp. Return the bodies found.
		int (*Rigidbody2D_ReadBatch)(const uint64_t* ids, int count, float* positions, float* velocities);
		int (*Rigidbody2D_WriteBatch)(const uint64_t* ids, int count, int op, const float* values, int wake);
		int (*Rigidbody3D_ReadBatch)(const uint64_t* ids, int count, float* positions, float* linearVelocities, float* angularVelocities);
		int (*Rigidbody3D_WriteBatch)(const uint64_t* ids, int count, int op, int mode, const float* values);
		// Runtime 2D meshes (MeshRenderer2D); layouts in ScriptBindings2D.cpp.
		uint64_t (*Mesh2D_Create)();
		int (*Mesh2D_SetData)(uint64_t id, const float* positions, const float* uvs, const float* colors, int vertexCount,
			const uint32_t* indices, int indexCount);
		int (*Mesh2D_GetInfo)(uint64_t id, float* values, int count);
		int (*Mesh2D_GetData)(uint64_t id, float* positions, float* uvs, float* colors, int vertexCapacity,
			uint32_t* indices, int indexCapacity);
		int (*Mesh2D_Destroy)(uint64_t id);
		uint64_t (*Mesh2D_CreateCopy)(uint64_t sourceId);
		// Video files (VideoPlayers); GetInfo flags: 1 video, 2 audio. GetState flags: 1 playing, 2 at end, 4 has frame.
		uint32_t (*VideoPlayer_Open)(const char* path);
		void (*VideoPlayer_Close)(uint32_t player);
		int (*VideoPlayer_Play)(uint32_t player);
		void (*VideoPlayer_Pause)(uint32_t player);
		void (*VideoPlayer_Stop)(uint32_t player);
		int (*VideoPlayer_GetInfo)(uint32_t player, int* width, int* height, float* length, int* flags);
		int (*VideoPlayer_GetState)(uint32_t player, float* time);
		void (*VideoPlayer_Seek)(uint32_t player, float seconds);
		void (*VideoPlayer_SetVolume)(uint32_t player, float volume);
		float (*VideoPlayer_GetVolume)(uint32_t player);
		void (*VideoPlayer_SetLoop)(uint32_t player, int loop);
		uint64_t (*VideoPlayer_GetTexture)(uint32_t player);
		uint32_t (*VideoPlayer_OpenAudio)(const char* path);
		// 3D joints (Fixed/Hinge/Distance Joint 3D); layouts in ScriptBindingsPhysics3D.cpp.
		int (*Joint3D_Get)(uint64_t entityID, int kind, float* values, int count);
		void (*Joint3D_Set)(uint64_t entityID, int kind, const float* values, int count);
		uint64_t (*Joint3D_GetConnectedBody)(uint64_t entityID, int kind);
		void (*Joint3D_SetConnectedBody)(uint64_t entityID, int kind, uint64_t connectedID);
		void (*Joint3D_GetState)(uint64_t entityID, int kind, float* values, int count);
		int (*Camera_ExchangeOutput)(uint64_t entityID, int dimension, int write, float* values, int count);
		uint64_t (*Camera_FindAt)(int dimension, float x, float y);
		// Raycast that also names the hit collider: ids[0] body entity, ids[1] collider entity; values: x, y, nx, ny, distance.
		int (*Physics2D_RaycastCollider)(float originX, float originY, float dirX, float dirY, float distance, uint64_t* ids, float* values);
		// Controller identity per slot (0 = empty slot); field: 0 name, 1 GUID, 2 serial, 3 path. VendorProduct = vendor << 16 | product.
		uint32_t (*Input_GetGamepadInstanceId)(int gamepadIndex);
		int (*Input_GetGamepadDeviceStringBuffer)(int gamepadIndex, int field, char* outBuffer, int capacity);
		uint32_t (*Input_GetGamepadVendorProduct)(int gamepadIndex);
		// values: quality (AmbientOcclusionQualityLevel), radius, intensity, then indirect diffuse quality
		// (IndirectDiffuseQualityLevel), intensity, radius, then ScreenSpaceReflectionsQualityLevel and
		// SoftShadowsQualityLevel, HDR scene colour, VolumetricFogQualityLevel; shorter counts leave the rest unchanged.
		void (*RenderSettings_GetAmbientOcclusion)(float* values, int count);
		int (*RenderSettings_ApplyAmbientOcclusion)(const float* values, int count);
		// GPU compute (ComputeShader.hpp). RenderTexture format: 0 R32Float, 1 RGBA16Float, 2 RGBA32Float; property
		// types are ShaderPropertyType values; resource = texture GUID, RenderTexture or ComputeBuffer id; kernel null = first.
		uint64_t (*RenderTexture_Create)(int width, int height, int format);
		int (*RenderTexture_GetInfo)(uint64_t id, int* width, int* height, int* format);
		uint64_t (*ComputeBuffer_Create)(int count, int stride);
		int (*ComputeBuffer_SetData)(uint64_t id, const void* data, int64_t bytes, int64_t byteOffset);
		void (*Compute_DestroyResource)(uint64_t id);
		uint64_t (*ComputeShader_Create)(uint64_t shaderGuid);
		void (*ComputeShader_Destroy)(uint64_t instance);
		int (*ComputeShader_SetProperty)(uint64_t instance, const char* name, int type, const float* values, uint64_t resource);
		int (*ComputeShader_Dispatch)(uint64_t instance, const char* kernel, int x, int y, int z);
		int (*ComputeShader_GetKernelSize)(uint64_t instance, const char* kernel, int* size);
		// Camera textures (CameraTextures.hpp). op 0 info (values: width, height, mode, acquired, render count),
		// 1 acquire (values: width, height, mode), 2 render once, 3 release, 4 view point (values: u, v in; 2 or 6 out).
		int (*Camera_ExchangeTexture)(uint64_t entityID, int dimension, int op, float* values, int count, uint64_t* texture);
		// OS file dialogs and file drops (ScriptBindingsFiles.cpp). kind: 0 open, 1 save, 2 folder; filters "Name|png;jpg"
		// lines; Poll returns the newline-separated paths' byte length and the FileDialog::Status.
		int (*FileDialog_IsSupported)(int kind);
		uint64_t (*FileDialog_Show)(int kind, const char* filters, const char* defaultPath, const char* title, int multiple);
		int (*FileDialog_Poll)(uint64_t id, int* status, char* outBuffer, int capacity);
		void (*FileDialog_Release)(uint64_t id);
		int (*FileDialog_Download)(const char* fileName, const uint8_t* data, int size, const char* mimeType);
		int (*FileDrop_GetHover)(float* x, float* y);
		uint64_t (*FileDrop_GetLatestSerial)();
		int (*FileDrop_Get)(uint64_t serial, float* x, float* y, int* flags, char* outBuffer, int capacity);
		float (*DirectionalLight_GetAngularSize)(uint64_t entityID);
		void (*DirectionalLight_SetAngularSize)(uint64_t entityID, float degrees);
		void (*Input_ConsumeKey)(int keyCode);
		void (*Input_ConsumeGamepadButton)(int button, int gamepadIndex);
		// Morph targets in file order; split meshes repeat a name.
		int (*SkinnedMeshRenderer_GetMorphCount)(uint64_t entityID);
		int (*SkinnedMeshRenderer_GetMorphName)(uint64_t entityID, int index, char* outBuffer, int capacity);
		// The drawn weight; returns 0 when the model has no target of that name.
		int (*SkinnedMeshRenderer_GetMorphWeight)(uint64_t entityID, const char* name, float* outWeight);
		// Returns 1 when the model has a target of that name (the weight is kept either way).
		int (*SkinnedMeshRenderer_SetMorphWeight)(uint64_t entityID, const char* name, float weight);
		// Null name = every target.
		void (*SkinnedMeshRenderer_ClearMorphWeight)(uint64_t entityID, const char* name);
		// Per-instance shader values of an entity; name = HashShaderPropertyName, values = 4 floats.
		void (*MaterialInstance_Set)(uint64_t entityID, uint64_t name, const float* values);
		int (*MaterialInstance_Get)(uint64_t entityID, uint64_t name, float* outValues);
		// Name 0 = every value.
		void (*MaterialInstance_Reset)(uint64_t entityID, uint64_t name);
		// Mixing buses (AudioBuses); 0 = the output.
		uint32_t (*AudioBus_Create)(uint32_t parent, float volume, float lowPassHz);
		int (*AudioBus_Configure)(uint32_t bus, uint32_t parent, float volume, float lowPassHz);
		int (*AudioBus_Destroy)(uint32_t bus);
		int (*AudioBus_IsValid)(uint32_t bus);
		uint64_t (*Audio_PlayOneShotOnBus)(uint64_t assetId, float volume, uint32_t bus);
		int (*Audio_SetOneShotBus)(uint64_t oneShotId, uint32_t bus);
		void (*AudioSource_SetBus)(uint64_t entityID, uint32_t bus);
		uint32_t (*AudioSource_GetBus)(uint64_t entityID);
		void (*AudioStream_SetBus)(uint32_t stream, uint32_t bus);
		uint32_t (*AudioStream_GetBus)(uint32_t stream);
		void (*WorldOrigin_Get)(double* outX, double* outY, double* outZ);
		uint32_t (*WorldOrigin_GetEpoch)();
		int (*WorldOrigin_Request)(double x, double y, double z);

	};

	/// Layout must match C# ManagedCallbacksStruct exactly.
	struct ManagedCallbacks
	{
		int32_t (*CreateScriptInstance)(const char* className, uint64_t entityID);
		void    (*DestroyScriptInstance)(int32_t handle);
		void    (*InvokeStart)(int32_t handle);
		void    (*InvokeUpdate)(int32_t handle);
		void    (*InvokeOnDestroy)(int32_t handle);
		void    (*InvokeOnEnable)(int32_t handle);
		void    (*InvokeOnDisable)(int32_t handle);
		void    (*InvokeCollisionEnter2D)(int32_t handle, uint64_t selfEntityID, uint64_t otherEntityID, uint64_t entityAID, uint64_t entityBID, float contactPointX, float contactPointY, uint64_t selfColliderID, uint64_t otherColliderID);
		void    (*InvokeCollisionStay2D)(int32_t handle, uint64_t selfEntityID, uint64_t otherEntityID, uint64_t entityAID, uint64_t entityBID, float contactPointX, float contactPointY, uint64_t selfColliderID, uint64_t otherColliderID);
		void    (*InvokeCollisionExit2D)(int32_t handle, uint64_t selfEntityID, uint64_t otherEntityID, uint64_t entityAID, uint64_t entityBID, float contactPointX, float contactPointY, uint64_t selfColliderID, uint64_t otherColliderID);
		int     (*ClassExists)(const char* className);
		int     (*LoadUserAssembly)(const char* path); // 1 loaded, -1 previous retained, 0 unavailable.
		void    (*UnloadUserAssembly)();
		const char* (*GetScriptFields)(int32_t handle);
		void    (*SetScriptField)(int32_t handle, const char* fieldName, const char* value);
		const char* (*GetClassFieldDefs)(const char* className);
		void    (*RaiseApplicationStart)();
		void    (*RaiseApplicationPaused)();
		void    (*RaiseApplicationQuit)();
		void    (*RaiseFocusChanged)(int focused);
		void    (*RaiseKeyDown)(int key);
		void    (*RaiseKeyUp)(int key);
		void    (*RaiseMouseDown)(int button);
		void    (*RaiseMouseUp)(int button);
		void    (*RaiseMouseScroll)(float delta);
		void    (*RaiseMouseMove)(float x, float y);
		void    (*RaiseBeforeSceneLoaded)(const char* sceneName);
		void    (*RaiseSceneLoaded)(const char* sceneName);
		void    (*RaiseBeforeSceneUnloaded)(const char* sceneName);
		void    (*RaiseSceneUnloaded)(const char* sceneName);
		int32_t (*CreateSceneSystemInstance)(const char* className, const char* sceneName);
		void    (*DestroySceneSystemInstance)(int32_t handle);
		void    (*InvokeSceneSystemStart)(int32_t handle);
		void    (*InvokeSceneSystemUpdate)(int32_t handle);
		void    (*InvokeSceneSystemEnable)(int32_t handle);
		void    (*InvokeSceneSystemDisable)(int32_t handle);
		void    (*InvokeSceneSystemDestroy)(int32_t handle);
		int     (*SceneSystemClassExists)(const char* className);
		int32_t (*CreateGlobalSystemInstance)(const char* className);
		void    (*DestroyGlobalSystemInstance)(int32_t handle);
		void    (*InvokeGlobalSystemInitialize)(int32_t handle);
		void    (*InvokeGlobalSystemUpdate)(int32_t handle);
		void    (*InvokeGlobalSystemEnable)(int32_t handle);
		void    (*InvokeGlobalSystemDisable)(int32_t handle);
		int     (*GlobalSystemClassExists)(const char* className);

		// ── New lifecycle slots (appended for binary compat) ──
		void    (*InvokeAwake)(int32_t handle);
		void    (*InvokeFixedUpdate)(int32_t handle);
		void    (*InvokeSceneSystemAwake)(int32_t handle);
		void    (*InvokeSceneSystemFixedUpdate)(int32_t handle);
		void    (*InvokeGlobalSystemFixedUpdate)(int32_t handle);

		// ── SceneSystem field reflection (appended for binary compat) ──
		const char* (*GetSceneSystemFields)(int32_t handle);
		void        (*SetSceneSystemField)(int32_t handle, const char* fieldName, const char* value);

		// ── UI event dispatch (appended for binary compat) ──
		void        (*RaiseUiEventDispatch)();

		// ── Coroutine pump (appended for binary compat) ──
		void        (*PumpCoroutinesUpdate)(float deltaTime);
		void        (*PumpCoroutinesFixedUpdate)();

		// ── Inspector event bindings (appended for binary compat) ──
		// Each entry encoded as "<name>:<argKind>"; methods with >1 param or unsupported types filtered out. Returns 1 on success, 0 if method not on class.
		int         (*GetInvokableMethodsBuffer)(const char* className, char* outBuffer, int capacity);
		int         (*InvokeScriptMethodByName)(int32_t handle, const char* methodName,
			uint8_t argKind, const char* argValue);

		// ── Window events (appended for binary compat) ──
		void        (*RaiseWindowResize)();
		void        (*RaiseEnterChar)(uint32_t codepoint);

		// ── Play-mode lifecycle (appended for binary compat) ──
		// Called before scene snapshot restore; strips static-event subscribers that would otherwise keep firing in edit mode.
		void        (*OnPlayModeExited)();

		// ── DataAsset (appended for binary compat) ──
		// Order must match C# ManagedCallbacksStruct exactly.
		int32_t     (*CreateDataAssetInstance)(const char* typeName, uint64_t guid);
		void        (*DestroyDataAssetInstance)(uint64_t guid);
		const char* (*GetDataAssetFields)(uint64_t guid);
		void        (*SetDataAssetField)(uint64_t guid, const char* fieldName, const char* value);
		int         (*DataAssetClassExists)(const char* typeName);
		int         (*GetDataAssetTypes)(char* outBuffer, int capacity);

		// ── Native→managed entity invalidation (appended for binary compat) ──
		// Engine-side destruction (DestroyEntityInternal / ClearEntities / scene
		// unload) calls this so the C# component store drops cached wrappers for the
		// dead UUID instead of leaking them until the next assembly unload.
		void        (*NotifyEntityDestroyed)(uint64_t entityID);

		// ── Sensor overlaps (appended for binary compat) ──
		// phase: 0 = Enter, 1 = Stay, 2 = Exit.
		void        (*InvokeTrigger2D)(int32_t handle, int32_t phase, uint64_t selfEntityID, uint64_t otherEntityID, uint64_t entityAID, uint64_t entityBID, uint64_t selfColliderID, uint64_t otherColliderID);

		// ── 3D contacts (appended for binary compat) ──
		// phase: 0 = Enter, 1 = Stay, 2 = Exit; isTrigger routes to OnTrigger*3D; the normal points from other toward self.
		void        (*InvokeCollision3D)(int32_t handle, int32_t phase, int32_t isTrigger, uint64_t selfEntityID, uint64_t otherEntityID,
			float contactX, float contactY, float contactZ, float normalX, float normalY, float normalZ,
			float relativeVelocityX, float relativeVelocityY, float relativeVelocityZ);

		// ── Editor windows from C# (appended for binary compat) ──
		// JSON array of {"type","title","menu"} for every EditorWindow subclass in the user and package assemblies;
		// returns the bytes needed (incl. terminator), so a too-small buffer can be retried.
		int         (*GetEditorWindowTypes)(char* outBuffer, int capacity);
		// Calls OnGUI of the window of that type (created and OnOpen'ed on first use).
		// 1 = drawn, 0 = type not found (assembly not loaded or class removed), -1 = OnGUI threw.
		int         (*DrawEditorWindow)(const char* typeName);
		void        (*CloseEditorWindow)(const char* typeName);

		// ── Dev console (appended for binary compat) ──
		// JSON array of {"name","usage","description"} for [DevCommand] methods and DevConsole.Register handlers;
		// returns the bytes needed (incl. terminator), so a too-small buffer can be retried.
		int         (*GetDevCommands)(char* outBuffer, int capacity);
		// Runs one command (no ';'): 0 = no C# command of that name, 1 = ran, 2 = failed (bad arguments or it threw).
		// The output is truncated to capacity: the command must never run twice.
		int         (*ExecuteDevCommand)(const char* line, char* outBuffer, int capacity);

		// ── Script callback mask (appended for binary compat) ──
		// ScriptCallback bits the instance's class overrides (ScriptInstance.hpp); -1 when unknown.
		int32_t     (*GetScriptCallbackMask)(int32_t handle);

		// ── Game localization (appended for binary compat) ──
		// The player's saved language (PlayerPrefs) or ""; returns the bytes needed incl. terminator.
		int         (*GetSavedLanguage)(char* outBuffer, int capacity);
		// After the game language changed or its tables were reloaded.
		void        (*RaiseLanguageChanged)();

		// ── Package scripts (appended for binary compat) ──
		// JSON array of {"name","kind","assembly"} for the scripts, components and systems in package assemblies (Pkg.*.dll);
		// kind is script, component, sceneSystem or globalSystem and name is what a scene stores. Returns the bytes needed
		// (incl. terminator), so a too-small buffer can be retried.
		int         (*GetPackageScriptTypes)(char* outBuffer, int capacity);
		void        (*SceneLoadCompleted)(uint64_t operationId, int status, const char* sceneName, uint64_t sceneGuid);
		void        (*PumpSceneLoadRequests)();
		void        (*NotifyComponentRemoved)(uint64_t entityID, uint32_t typeId);
		void        (*NotifyEntitiesDestroyed)(const uint64_t* entityIDs, int count);
		void        (*NotifyComponentsRemoved)(const uint64_t* entityIDs, int count, uint32_t typeId);
		void        (*AssetLoadsCompleted)(const uint64_t* operationIds, const uint64_t* assetIds, const int* statuses, int count);
		void (*PlatformEvent)(int event, const char* channel, int channelBytes, const char* message, int messageBytes);
		void (*RaiseGamepadConnection)(int connected, uint32_t instanceId, int slot);
		void (*RaiseWorldOriginShifted)(double oldX, double oldY, double oldZ, double newX, double newY, double newZ);
		void (*QueryManagedMemory)(uint64_t* outHeapBytes, uint64_t* outCommittedBytes);

	};

} // namespace Funke
