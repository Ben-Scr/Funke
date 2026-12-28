#include "pch.hpp"
#include "Scripting/ScriptBindingsInternal.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Assets/AssetLoader.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/DataAssetManager.hpp"
#include "Core/Application.hpp"
#include "Scene/SceneManager.hpp"
#include "Systems/AudioUpdateSystem.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/File.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"
#include "Components/Audio/AudioSourceComponent.hpp"
#include "Audio/AudioBuses.hpp"
#include "Audio/AudioManager.hpp"
#include "Audio/AudioStreams.hpp"
#include "Graphics/TextureManager.hpp"
#include "Graphics/Text/FontManager.hpp"
#include "Graphics/Gizmo.hpp"
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <limits>
#include <utility>

namespace Funke {
	using namespace ScriptBindingDetail;

	static int Funke_Asset_IsValid(uint64_t assetId)
	{
		return AssetRegistry::Exists(assetId) ? 1 : 0;
	}

	static uint64_t Funke_Asset_GetOrCreateUUIDFromPath(const char* path)
	{
		if (!path || path[0] == '\0') {
			return 0;
		}

		return AssetRegistry::GetOrCreateAssetUUID(path);
	}

	static int Funke_Asset_GetPathBuffer(uint64_t assetId, char* outBuffer, int capacity)
	{
		FNK_BINDING_TRY {
			const std::string path = AssetRegistry::ResolvePath(assetId);
			return CopyCStringToBuffer(path.c_str(), outBuffer, capacity);
		} FNK_BINDING_CATCH(CopyCStringToBuffer("", outBuffer, capacity));
	}

	static int Funke_Asset_GetDisplayNameBuffer(uint64_t assetId, char* outBuffer, int capacity)
	{
		FNK_BINDING_TRY {
			const std::string name = AssetRegistry::GetDisplayName(assetId);
			return CopyCStringToBuffer(name.c_str(), outBuffer, capacity);
		} FNK_BINDING_CATCH(CopyCStringToBuffer("", outBuffer, capacity));
	}

	static int Funke_Asset_GetKind(uint64_t assetId)
	{
		return static_cast<int>(AssetRegistry::GetKind(assetId));
	}

	static int Funke_DataAsset_EnsureLoaded(uint64_t guid)
	{
		return DataAssetManager::Load(guid) ? 1 : 0;
	}

	static int Funke_Asset_FindAllBuffer(const char* pathPrefix, int kind, char* outBuffer, int capacity)
	{
		FNK_BINDING_TRY {
			// C# and Bolt ask for the size, then copy immediately. Consume the
			// pending result once, even when the next call changes the query.
			struct PendingQuery {
				std::string Prefix, Root, Json;
				int Kind = 0;
				uint64_t Version = 0, Build = 0;
			};
			static thread_local PendingQuery pending;
			auto previous = std::exchange(pending, {});
			const std::string prefix = pathPrefix ? pathPrefix : "";
			const auto* project = ProjectManager::GetCurrentProject();
			const bool sizing = !outBuffer || capacity <= 0;
			if (!sizing && project && !previous.Json.empty() && previous.Kind == kind
				&& previous.Prefix == prefix && previous.Root == project->AssetsDirectory
				&& !AssetRegistry::IsDirty() && previous.Version == AssetRegistry::GetChangeVersion()
				&& previous.Build == AssetRegistry::GetRebuildCount())
				return ScriptInterop::CopyStringToBuffer(previous.Json, outBuffer, capacity);

			const auto records = AssetRegistry::FindAllForLoad(static_cast<AssetKind>(kind), prefix);
			// GUIDs are decimal strings in both script APIs, including values above 2^53.
			std::string json;
			json.reserve(2 + records.size() * 23);
			json += '[';
			for (const auto& record : records) {
				if (json.size() > 1) json += ',';
				char digits[20];
				const auto end = std::to_chars(digits, digits + sizeof(digits), record.Id).ptr;
				json += '"';
				json.append(digits, end);
				json += '"';
			}
			json += ']';
			const int length = ScriptInterop::CopyStringToBuffer(json, outBuffer, capacity);
			if (sizing && project && json.size() <= 1024 * 1024) {
				pending = { prefix, project->AssetsDirectory, std::move(json), kind,
					AssetRegistry::GetChangeVersion(), AssetRegistry::GetRebuildCount() };
			}
			return length;
		} FNK_BINDING_CATCH(CopyCStringToBuffer("[]", outBuffer, capacity));
	}

	static int Funke_Texture_LoadAsset(uint64_t assetId)
	{
		return TextureManager::LoadTextureByUUID(assetId).IsValid() ? 1 : 0;
	}

	static int Funke_Texture_GetWidth(uint64_t assetId)
	{
		TextureHandle handle = TextureManager::LoadTextureByUUID(assetId);
		Texture2D* texture = TextureManager::GetTexture(handle);
		return texture ? static_cast<int>(texture->GetWidth()) : 0;
	}

	static int Funke_Texture_GetHeight(uint64_t assetId)
	{
		TextureHandle handle = TextureManager::LoadTextureByUUID(assetId);
		Texture2D* texture = TextureManager::GetTexture(handle);
		return texture ? static_cast<int>(texture->GetHeight()) : 0;
	}

	// ── Runtime / procedural textures ───────────────────────────────────
	// rgba is width*height*4 RGBA8 bytes owned by the C# side. Returns the
	// synthetic UUID (0 on failure) which the script assigns to a
	// SpriteRenderer / Image like any other texture.
	static uint64_t Funke_Texture_CreateRuntime(int width, int height, const uint8_t* rgba, int filter)
	{
		return TextureManager::CreateRuntimeTexture(width, height, rgba,
			static_cast<Filter>(filter), Wrap::Clamp, Wrap::Clamp);
	}
	// Re-upload the full image (byteCount must be width*height*4). Returns 1 on success.
	static int Funke_Texture_UpdateRuntime(uint64_t runtimeUuid, const uint8_t* rgba, int byteCount)
	{
		if (byteCount < 0) return 0;
		return TextureManager::UpdateRuntimeTexture(runtimeUuid, rgba,
			static_cast<size_t>(byteCount)) ? 1 : 0;
	}
	static void Funke_Texture_DestroyRuntime(uint64_t runtimeUuid)
	{
		TextureManager::DestroyRuntimeTexture(runtimeUuid);
	}
	static int Funke_Texture_IsRuntime(uint64_t uuid)
	{
		return TextureManager::IsRuntimeTextureUUID(uuid) ? 1 : 0;
	}

	static uint64_t Funke_Texture_GetDefaultAssetUUID(uint8_t which)
	{
		// Cap is exclusive of any future enum entries — `Invisible` is the
		// last documented value. Anything beyond gets a zero GUID so the
		// C# layer surfaces the missing-asset as null.
		if (which > static_cast<uint8_t>(DefaultTexture::Invisible)) {
			return 0;
		}
		TextureHandle handle = TextureManager::GetDefaultTexture(static_cast<DefaultTexture>(which));
		if (!handle.IsValid()) {
			return 0;
		}
		return TextureManager::GetTextureAssetUUID(handle);
	}

	static int Funke_Audio_LoadAsset(uint64_t assetId)
	{
		return AudioManager::LoadAudioByUUID(assetId).IsValid() ? 1 : 0;
	}

	static uint64_t Funke_Asset_BeginLoadAsync(uint64_t assetId) { return AssetLoader::LoadAsync(assetId); }
	static int Funke_Asset_GetLoadStatus(uint64_t operationId) { return static_cast<int>(AssetLoader::GetResult(operationId).Status); }
	static int Funke_Asset_CancelLoadAsync(uint64_t operationId) { return AssetLoader::Cancel(operationId) ? 1 : 0; }
	static void Funke_Asset_ReleaseLoad(uint64_t operationId) { AssetLoader::Release(operationId); }

	static int Funke_Font_LoadAsset(uint64_t assetId)
	{
		// DO NOT bake an atlas here — atlas slots are per (uuid, pixelSize); TextRenderer bakes at FontSize on first draw.
		return assetId != 0 && AssetRegistry::IsFont(assetId) ? 1 : 0;
	}

	static uint64_t Funke_Audio_PlayOneShotAsset(uint64_t assetId, float volume)
	{
		AudioHandle handle = AudioManager::LoadAudioByUUID(assetId);
		return handle.IsValid() ? AudioManager::PlayOneShot(handle, volume) : 0;
	}

	static int Funke_Audio_SetOneShotVolume(uint64_t oneShotId, float volume) {
		return AudioManager::SetOneShotVolume(oneShotId, volume) ? 1 : 0;
	}

	static int Funke_Audio_StopOneShot(uint64_t oneShotId) {
		return AudioManager::StopOneShot(oneShotId) ? 1 : 0;
	}

	static int Funke_Audio_IsOneShotActive(uint64_t oneShotId) {
		return AudioManager::IsOneShotActive(oneShotId) ? 1 : 0;
	}

	static uint32_t Funke_AudioBus_Create(uint32_t parent, float volume, float lowPassHz) { return AudioBuses::Create(parent, { volume, lowPassHz }); }
	static int Funke_AudioBus_Configure(uint32_t bus, uint32_t parent, float volume, float lowPassHz) { return AudioBuses::Configure(bus, parent, { volume, lowPassHz }) ? 1 : 0; }
	static int Funke_AudioBus_Destroy(uint32_t bus) { return AudioBuses::Destroy(bus) ? 1 : 0; }
	static int Funke_AudioBus_IsValid(uint32_t bus) { return AudioBuses::IsValid(bus) ? 1 : 0; }
	static uint64_t Funke_Audio_PlayOneShotOnBus(uint64_t assetId, float volume, uint32_t bus) {
		const AudioHandle handle = AudioManager::LoadAudioByUUID(assetId);
		return handle.IsValid() ? AudioManager::PlayOneShot(handle, volume, bus) : 0;
	}
	static int Funke_Audio_SetOneShotBus(uint64_t oneShotId, uint32_t bus) { return AudioManager::SetOneShotBus(oneShotId, bus) ? 1 : 0; }
	static void Funke_AudioSource_SetBus(uint64_t entityID, uint32_t bus) { GET_COMPONENT(AudioSourceComponent, entityID, ); comp.SetBus(bus); }
	static uint32_t Funke_AudioSource_GetBus(uint64_t entityID) { GET_COMPONENT(AudioSourceComponent, entityID, 0); return comp.GetBus(); }
	static void Funke_AudioStream_SetBus(uint32_t stream, uint32_t bus) { AudioStreams::SetBus(stream, bus); }
	static uint32_t Funke_AudioStream_GetBus(uint32_t stream) { return AudioStreams::GetBus(stream); }

	// ── AudioSource ─────────────────────────────────────────────────────

	static void Funke_AudioSource_Play(uint64_t entityID) {
		GET_COMPONENT(AudioSourceComponent, entityID, );
		// Started from a script: begins at the entity now, not where the system saw it last frame.
		if (comp.IsSpatial()) AudioUpdateSystem::SyncPosition(scene->GetRegistry(), handle, comp, 0.0f);
		AudioManager::PlayAudioSource(comp);
	}
	static void Funke_AudioSource_Pause(uint64_t entityID) { GET_COMPONENT(AudioSourceComponent, entityID, ); AudioManager::PauseAudioSource(comp); }
	static void Funke_AudioSource_Stop(uint64_t entityID) { GET_COMPONENT(AudioSourceComponent, entityID, ); AudioManager::StopAudioSource(comp); }
	static void Funke_AudioSource_Resume(uint64_t entityID) { GET_COMPONENT(AudioSourceComponent, entityID, ); AudioManager::ResumeAudioSource(comp); }

	static float Funke_AudioSource_GetVolume(uint64_t entityID) { GET_COMPONENT(AudioSourceComponent, entityID, 1.0f); return comp.GetVolume(); }
	static void  Funke_AudioSource_SetVolume(uint64_t entityID, float volume) { GET_COMPONENT(AudioSourceComponent, entityID, ); comp.SetVolume(std::clamp(volume, 0.0f, 1.0f)); }
	static float Funke_AudioSource_GetPitch(uint64_t entityID) { GET_COMPONENT(AudioSourceComponent, entityID, 1.0f); return comp.GetPitch(); }
	static void  Funke_AudioSource_SetPitch(uint64_t entityID, float pitch) { GET_COMPONENT(AudioSourceComponent, entityID, ); comp.SetPitch(std::clamp(pitch, 0.1f, 3.0f)); }
	static int   Funke_AudioSource_GetLoop(uint64_t entityID) { GET_COMPONENT(AudioSourceComponent, entityID, 0); return comp.IsLooping() ? 1 : 0; }
	static void  Funke_AudioSource_SetLoop(uint64_t entityID, int loop) { GET_COMPONENT(AudioSourceComponent, entityID, ); comp.SetLoop(loop != 0); }
	static int   Funke_AudioSource_IsPlaying(uint64_t entityID) { GET_COMPONENT(AudioSourceComponent, entityID, 0); return comp.IsPlaying() ? 1 : 0; }
	static int   Funke_AudioSource_IsPaused(uint64_t entityID) { GET_COMPONENT(AudioSourceComponent, entityID, 0); return comp.IsPaused() ? 1 : 0; }

	// values: spatial (0/1), minDistance, maxDistance, rolloff, panning, dopplerLevel, hrtf (0/1)
	static void Funke_AudioSource_GetSpatial(uint64_t entityID, float* values, int count) {
		if (!values) return;
		const AudioSourceComponent fallback;
		const AudioSourceComponent* source = &fallback;
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (ResolveEntityReference(entityID, scene, handle) && scene->IsValid(handle) && scene->HasComponent<AudioSourceComponent>(handle)) {
			source = &scene->GetComponent<AudioSourceComponent>(handle);
		}
		const AudioSpatialSettings& s = source->GetSpatialSettings();
		const float packed[7] = { source->IsSpatial() ? 1.0f : 0.0f, s.MinDistance, s.MaxDistance, static_cast<float>(s.Rolloff), s.Panning, s.DopplerLevel, s.Hrtf ? 1.0f : 0.0f };
		for (int i = 0; i < count && i < 7; ++i) values[i] = packed[i];
	}

	static void Funke_AudioSource_SetSpatial(uint64_t entityID, const float* values, int count) {
		GET_COMPONENT(AudioSourceComponent, entityID, );
		if (!values) return;
		AudioSpatialSettings s = comp.GetSpatialSettings();
		if (count > 1) s.MinDistance = values[1];
		if (count > 2) s.MaxDistance = values[2];
		if (count > 3) s.Rolloff = static_cast<AudioRolloff>(std::clamp(static_cast<int>(values[3]), 0, 1));
		if (count > 4) s.Panning = values[4];
		if (count > 5) s.DopplerLevel = values[5];
		if (count > 6) s.Hrtf = values[6] != 0.0f;
		comp.SetSpatialSettings(s);
		if (count > 0 && (values[0] != 0.0f) != comp.IsSpatial()) {
			if (values[0] != 0.0f) AudioUpdateSystem::SyncPosition(scene->GetRegistry(), handle, comp, 0.0f);
			comp.SetSpatial(values[0] != 0.0f);
		}
	}

	// values: x, y, z, volume, minDistance, maxDistance, rolloff, panning, dopplerLevel, hrtf (0/1), bus
	static uint64_t Funke_Audio_PlayOneShotAt(uint64_t assetId, const float* values, int count) {
		if (!values || count < 3) return 0;
		const AudioHandle audio = AudioManager::LoadAudioByUUID(assetId);
		if (!audio.IsValid()) return 0;
		AudioSpatialSettings s;
		const float volume = count > 3 ? values[3] : 1.0f;
		if (count > 4) s.MinDistance = values[4];
		if (count > 5) s.MaxDistance = values[5];
		if (count > 6) s.Rolloff = static_cast<AudioRolloff>(std::clamp(static_cast<int>(values[6]), 0, 1));
		if (count > 7) s.Panning = values[7];
		if (count > 8) s.DopplerLevel = values[8];
		if (count > 9) s.Hrtf = values[9] != 0.0f;
		// A float holds bus ids exactly up to 16 million.
		const uint32_t bus = count > 10 && values[10] > 0.0f ? static_cast<uint32_t>(values[10]) : 0;
		return AudioManager::PlayOneShotAt(audio, glm::vec3(values[0], values[1], values[2]), std::max(volume, 0.0f), s, bus);
	}

	static uint64_t Funke_AudioSource_GetAudio(uint64_t entityID)
	{
		GET_COMPONENT(AudioSourceComponent, entityID, 0);

		// Cache UUID resolved from a loaded handle so subsequent calls are O(1).
		uint64_t assetId = static_cast<uint64_t>(comp.GetAudioAssetId());
		if (assetId == 0 && comp.GetAudioHandle().IsValid()) {
			assetId = AudioManager::GetAudioAssetUUID(comp.GetAudioHandle());
			if (assetId != 0) {
				comp.SetAudioAssetId(UUID(assetId));
			}
		}
		return assetId;
	}

	static void Funke_AudioSource_SetAudio(uint64_t entityID, uint64_t assetId)
	{
		GET_COMPONENT(AudioSourceComponent, entityID, );

		if (assetId == 0) {
			comp.SetAudioHandle(AudioHandle(), UUID(0));
			return;
		}

		comp.SetAudioHandle(AudioManager::LoadAudioByUUID(assetId), UUID(assetId));
	}

	// ── Gizmos ──────────────────────────────────────────────────────────

	static void Funke_Gizmo_DrawLine(float x1, float y1, float x2, float y2) { Gizmo::DrawLine({ x1, y1 }, { x2, y2 }); }
	static void Funke_Gizmo_DrawLine3D(float x1, float y1, float z1, float x2, float y2, float z2) {
		Gizmo::DrawLine(Vec3(x1, y1, z1), Vec3(x2, y2, z2));
	}
	static void Funke_Gizmo_DrawBox(float x, float y, float z, float sx, float sy, float sz, float rx, float ry, float rz) {
		Gizmo::DrawBox({ x, y, z }, { sx, sy, sz }, { rx, ry, rz });
	}
	static void Funke_Gizmo_DrawSphere(float x, float y, float z, float radius, int segments) {
		Gizmo::DrawSphere({ x, y, z }, radius, segments);
	}
	static void Funke_Gizmo_DrawWireSquare(float cx, float cy, float sx, float sy, float degrees) { Gizmo::DrawWireSquare({ cx, cy }, { sx, sy }, degrees); }
	static void Funke_Gizmo_DrawWireCircle(float cx, float cy, float radius, int segments) { Gizmo::DrawWireCircle({ cx, cy }, radius, segments); }
	static void Funke_Gizmo_DrawSquare(float cx, float cy, float sx, float sy, float degrees) { Gizmo::DrawSquare({ cx, cy }, { sx, sy }, degrees); }
	static void Funke_Gizmo_DrawCircle(float cx, float cy, float radius, int segments) { Gizmo::DrawCircle({ cx, cy }, radius, segments); }
	static void Funke_Gizmo_DrawText(const char* text, float x, float y, float rotation, float size) { Gizmo::DrawText(text ? text : "", { x, y }, rotation, size); }
	static void Funke_Gizmo_SetColor(float r, float g, float b, float a) { Gizmo::SetColor(Color(r, g, b, a)); }
	static void Funke_Gizmo_GetColor(float* r, float* g, float* b, float* a) { Color c = Gizmo::GetColor(); *r = c.r; *g = c.g; *b = c.b; *a = c.a; }
	static float Funke_Gizmo_GetLineWidth() { return Gizmo::GetLineWidth(); }
	static void Funke_Gizmo_SetLineWidth(float width) { Gizmo::SetLineWidth(width); }
	static void Funke_Gizmo_SetMaxVertices(int maxVertices) { Gizmo::SetMaxVertices(static_cast<size_t>(maxVertices < 0 ? 0 : maxVertices)); }
	static int Funke_Gizmo_GetMaxVertices() { return static_cast<int>(Gizmo::GetMaxVertices()); }
	static int Funke_Gizmo_GetRegisteredVertices() { return static_cast<int>(Gizmo::GetRegisteredVertices()); }
		static int Funke_Gizmo_GetEnabled() { return Gizmo::IsEnabled() ? 1 : 0; }
		static void Funke_Gizmo_SetEnabled(int enabled) { Gizmo::SetEnabled(enabled != 0); }

	void ScriptBindingDetail::PopulateMediaBindings(NativeBindings& b) {
		b.AudioSource_Play = FNK_GUARDED_BINDING(Funke_AudioSource_Play);
		b.AudioSource_Pause = FNK_GUARDED_BINDING(Funke_AudioSource_Pause);
		b.AudioSource_Stop = FNK_GUARDED_BINDING(Funke_AudioSource_Stop);
		b.AudioSource_Resume = FNK_GUARDED_BINDING(Funke_AudioSource_Resume);
		b.AudioSource_GetVolume = FNK_GUARDED_BINDING(Funke_AudioSource_GetVolume);
		b.AudioSource_SetVolume = FNK_GUARDED_BINDING(Funke_AudioSource_SetVolume);
		b.AudioSource_GetPitch = FNK_GUARDED_BINDING(Funke_AudioSource_GetPitch);
		b.AudioSource_SetPitch = FNK_GUARDED_BINDING(Funke_AudioSource_SetPitch);
		b.AudioSource_GetLoop = FNK_GUARDED_BINDING(Funke_AudioSource_GetLoop);
		b.AudioSource_SetLoop = FNK_GUARDED_BINDING(Funke_AudioSource_SetLoop);
		b.AudioSource_IsPlaying = FNK_GUARDED_BINDING(Funke_AudioSource_IsPlaying);
		b.AudioSource_IsPaused = FNK_GUARDED_BINDING(Funke_AudioSource_IsPaused);
		b.AudioSource_GetSpatial = FNK_GUARDED_BINDING(Funke_AudioSource_GetSpatial);
		b.AudioSource_SetSpatial = FNK_GUARDED_BINDING(Funke_AudioSource_SetSpatial);
		b.AudioSource_GetAudio = FNK_GUARDED_BINDING(Funke_AudioSource_GetAudio);
		b.AudioSource_SetAudio = FNK_GUARDED_BINDING(Funke_AudioSource_SetAudio);

		b.Asset_IsValid = FNK_GUARDED_BINDING(Funke_Asset_IsValid);
		b.Asset_GetOrCreateUUIDFromPath = FNK_GUARDED_BINDING(Funke_Asset_GetOrCreateUUIDFromPath);
		ScriptBindings::PopulateAssetBindings(b);
		b.Asset_BeginLoadAsync = FNK_GUARDED_BINDING(Funke_Asset_BeginLoadAsync);
		b.Asset_GetLoadStatus = FNK_GUARDED_BINDING(Funke_Asset_GetLoadStatus);
		b.Asset_CancelLoadAsync = FNK_GUARDED_BINDING(Funke_Asset_CancelLoadAsync);
		b.Asset_ReleaseLoad = FNK_GUARDED_BINDING(Funke_Asset_ReleaseLoad);
		b.Asset_GetPathBuffer = FNK_GUARDED_BINDING(Funke_Asset_GetPathBuffer);
		b.Asset_GetDisplayNameBuffer = FNK_GUARDED_BINDING(Funke_Asset_GetDisplayNameBuffer);
		b.Asset_GetKind = FNK_GUARDED_BINDING(Funke_Asset_GetKind);
		b.Asset_FindAllBuffer = FNK_GUARDED_BINDING(Funke_Asset_FindAllBuffer);
		b.DataAsset_EnsureLoaded = FNK_GUARDED_BINDING(Funke_DataAsset_EnsureLoaded);
		b.Texture_LoadAsset = FNK_GUARDED_BINDING(Funke_Texture_LoadAsset);
		b.Texture_GetWidth = FNK_GUARDED_BINDING(Funke_Texture_GetWidth);
		b.Texture_GetHeight = FNK_GUARDED_BINDING(Funke_Texture_GetHeight);
		b.Texture_GetDefaultAssetUUID = FNK_GUARDED_BINDING(Funke_Texture_GetDefaultAssetUUID);
		b.Texture_CreateRuntime = FNK_GUARDED_BINDING(Funke_Texture_CreateRuntime);
		b.Texture_UpdateRuntime = FNK_GUARDED_BINDING(Funke_Texture_UpdateRuntime);
		b.Texture_DestroyRuntime = FNK_GUARDED_BINDING(Funke_Texture_DestroyRuntime);
		b.Texture_IsRuntime = FNK_GUARDED_BINDING(Funke_Texture_IsRuntime);
		b.Audio_LoadAsset = FNK_GUARDED_BINDING(Funke_Audio_LoadAsset);
		b.Audio_PlayOneShotAsset = FNK_GUARDED_BINDING(Funke_Audio_PlayOneShotAsset);
		b.Audio_PlayOneShotAt = FNK_GUARDED_BINDING(Funke_Audio_PlayOneShotAt);
		b.Audio_SetOneShotVolume = FNK_GUARDED_BINDING(Funke_Audio_SetOneShotVolume);
		b.Audio_StopOneShot = FNK_GUARDED_BINDING(Funke_Audio_StopOneShot);
		b.Audio_IsOneShotActive = FNK_GUARDED_BINDING(Funke_Audio_IsOneShotActive);
		b.AudioBus_Create = FNK_GUARDED_BINDING(Funke_AudioBus_Create);
		b.AudioBus_Configure = FNK_GUARDED_BINDING(Funke_AudioBus_Configure);
		b.AudioBus_Destroy = FNK_GUARDED_BINDING(Funke_AudioBus_Destroy);
		b.AudioBus_IsValid = FNK_GUARDED_BINDING(Funke_AudioBus_IsValid);
		b.Audio_PlayOneShotOnBus = FNK_GUARDED_BINDING(Funke_Audio_PlayOneShotOnBus);
		b.Audio_SetOneShotBus = FNK_GUARDED_BINDING(Funke_Audio_SetOneShotBus);
		b.AudioSource_SetBus = FNK_GUARDED_BINDING(Funke_AudioSource_SetBus);
		b.AudioSource_GetBus = FNK_GUARDED_BINDING(Funke_AudioSource_GetBus);
		b.AudioStream_SetBus = FNK_GUARDED_BINDING(Funke_AudioStream_SetBus);
		b.AudioStream_GetBus = FNK_GUARDED_BINDING(Funke_AudioStream_GetBus);
		b.Font_LoadAsset = FNK_GUARDED_BINDING(Funke_Font_LoadAsset);


		b.Gizmo_DrawLine = FNK_GUARDED_BINDING(Funke_Gizmo_DrawLine);
		b.Gizmo_DrawLine3D = FNK_GUARDED_BINDING(Funke_Gizmo_DrawLine3D);
		b.Gizmo_DrawBox = FNK_GUARDED_BINDING(Funke_Gizmo_DrawBox);
		b.Gizmo_DrawSphere = FNK_GUARDED_BINDING(Funke_Gizmo_DrawSphere);
		b.Gizmo_DrawWireSquare = FNK_GUARDED_BINDING(Funke_Gizmo_DrawWireSquare);
		b.Gizmo_DrawWireCircle = FNK_GUARDED_BINDING(Funke_Gizmo_DrawWireCircle);
		b.Gizmo_DrawSquare = FNK_GUARDED_BINDING(Funke_Gizmo_DrawSquare);
		b.Gizmo_DrawCircle = FNK_GUARDED_BINDING(Funke_Gizmo_DrawCircle);
		b.Gizmo_DrawText = FNK_GUARDED_BINDING(Funke_Gizmo_DrawText);
		b.Gizmo_SetColor = FNK_GUARDED_BINDING(Funke_Gizmo_SetColor);
		b.Gizmo_GetColor = FNK_GUARDED_BINDING(Funke_Gizmo_GetColor);
		b.Gizmo_GetLineWidth = FNK_GUARDED_BINDING(Funke_Gizmo_GetLineWidth);
		b.Gizmo_SetLineWidth = FNK_GUARDED_BINDING(Funke_Gizmo_SetLineWidth);
		b.Gizmo_SetMaxVertices = FNK_GUARDED_BINDING(Funke_Gizmo_SetMaxVertices);
		b.Gizmo_GetMaxVertices = FNK_GUARDED_BINDING(Funke_Gizmo_GetMaxVertices);
		b.Gizmo_GetRegisteredVertices = FNK_GUARDED_BINDING(Funke_Gizmo_GetRegisteredVertices);
		b.Gizmo_GetEnabled = FNK_GUARDED_BINDING(Funke_Gizmo_GetEnabled);
		b.Gizmo_SetEnabled = FNK_GUARDED_BINDING(Funke_Gizmo_SetEnabled);
	}
} // namespace Funke
