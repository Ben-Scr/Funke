#include "pch.hpp"
#include "Physics/PhysicsLayers.hpp"
#include "Scripting/ManagedStringBuffer.hpp"
#include "Diagnostics/DebugStats.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Scripting/ScriptBindingGuard.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Core/Application.hpp"
#include "Core/Engine.hpp"
#include "Core/Input.hpp"
#include "Core/Time.hpp"
#include "Core/Window.hpp"
#include "Core/Log.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/File.hpp"
#include "Project/ProjectManager.hpp"
#include "Project/FunkeBuildProfile.hpp"
#include "Project/FunkeProject.hpp"
#include "Scripting/ScriptSystem.hpp"
#include <Systems/AudioUpdateSystem.hpp>
#include "Scene/ComponentRegistry.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/General/NameComponent.hpp"
#include "Components/Audio/AudioSourceComponent.hpp"
#include "Components/Tags.hpp"
#include "Audio/AudioManager.hpp"
#include "Audio/AudioStreams.hpp"
#include "Video/VideoPlayers.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Core/Platform.hpp"
#include "Graphics/TextureManager.hpp"
#include "Graphics/Gizmo.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/RenderSettings.hpp"
#include "Graphics/Backend/WebGPUBackend.hpp"
#include "Core/Version.hpp"
#include "DevTools/DevConsole.hpp"
#include "DevTools/RunAutomation.hpp"

#include <algorithm>
#include <cstring>

namespace Funke {
	EntityHandle ToEntityHandle(uint64_t id);
	uint64_t FromEntityHandle(EntityHandle handle);
	uint64_t GetEntityScriptId(const Scene& scene, EntityHandle handle);
	bool TryResolveEntityByUUID(const Scene& scene, uint64_t entityID, EntityHandle& outHandle);
	bool ResolveEntityReference(uint64_t entityID, Scene*& outScene, EntityHandle& outHandle);
	Scene* GetScene();

	// ── Application Bindings ────────────────────────────────────────────

	static float Funke_Application_GetDeltaTime()
	{
		return Time::GetDeltaTime();
	}

	static float Funke_Application_GetTime()
	{
		return Time::GetElapsedTime();
	}

	// The surface Input.MousePosition, touches and UI layout refer to: the editor's Game View (whose main viewport
	// is the whole editor window), an aspect-locked sub-rect, otherwise the main viewport.
	static Vec2Int GetScriptScreenSize()
	{
		const Window::UIRegion region = Window::GetUIRegion();
		if (region.IsActive()) return { region.Width, region.Height };
		auto* window = Application::GetWindow();
		return window ? window->GetSize() : Vec2Int{ 0, 0 };
	}

	static int Funke_Application_GetScreenWidth()
	{
		return GetScriptScreenSize().x;
	}

	static void Funke_Application_GetSafeAreaInsets(float* left, float* top, float* right, float* bottom)
	{
		const Window::SafeAreaInsets insets = Window::GetSafeAreaInsets();
		if (left) *left = insets.Left;
		if (top) *top = insets.Top;
		if (right) *right = insets.Right;
		if (bottom) *bottom = insets.Bottom;
	}

	static int Funke_Application_GetScreenHeight()
	{
		return GetScriptScreenSize().y;
	}

	static float Funke_Application_GetTargetFrameRate() { return Application::GetTargetFramerate(); }
	static float Funke_Application_GetFps() { return Time::GetFrameRate(); }
	static void  Funke_Application_SetTargetFrameRate(float fps) { Application::SetTargetFramerate(fps); }

	static void Funke_Application_Quit() {
		Application* app = Application::GetInstance();
		if (!app) return;
		if (Application::IsEditor()) {
			// In editor: scripted Quit routes to RequestEditorStopPlay instead of closing the editor window; the flag is drained in the pre-render pass.
			Application::RequestEditorStopPlay();
			return;
		}
		Application::Quit();
	}

	static void Funke_Application_Reload() {
		Application* app = Application::GetInstance();
		if (!app) return;
		if (Application::IsEditor()) {
			// In editor: scripted Reload routes to RequestEditorStopPlay to avoid tearing down the editor process.
			Application::RequestEditorStopPlay();
			return;
		}
		Application::Reload();
	}

	static void Funke_Application_Restart() {
		Application* app = Application::GetInstance();
		if (!app) return;
		if (Application::IsEditor()) {
			Application::RequestEditorStopPlay();
			return;
		}
		Application::Restart();
	}

	static void Funke_RenderSettings_Get(float* renderScale, int* upscaleFilter,
		int* postProcessingEnabled, int* postProcessingQuality, int* particleQuality) {
		const GraphicsSettings settings = RenderSettings::Get();
		if (renderScale) *renderScale = settings.RenderScale;
		if (upscaleFilter) *upscaleFilter = static_cast<int>(settings.UpscaleFilter);
		if (postProcessingEnabled) *postProcessingEnabled = settings.PostProcessingEnabled ? 1 : 0;
		if (postProcessingQuality) *postProcessingQuality = static_cast<int>(settings.PostProcessingQuality);
		if (particleQuality) *particleQuality = static_cast<int>(settings.ParticleQuality);
	}

	static int Funke_RenderSettings_Apply(float renderScale, int upscaleFilter,
		int postProcessingEnabled, int postProcessingQuality, int particleQuality) {
		// Starts from the requested settings so the 3D fields (applied through RenderSettings_Apply3D) survive.
		GraphicsSettings settings = RenderSettings::Get();
		settings.RenderScale = renderScale;
		settings.UpscaleFilter = static_cast<UpscaleFilterMode>(std::clamp(upscaleFilter, 0, 1));
		settings.PostProcessingEnabled = std::clamp(postProcessingEnabled, 0, 1) != 0;
		settings.PostProcessingQuality = static_cast<PostProcessingQualityLevel>(
			std::clamp(postProcessingQuality, 0, 2));
		settings.ParticleQuality = static_cast<ParticleQualityLevel>(
			std::clamp(particleQuality, 0, 3));
		return static_cast<int>(RenderSettings::Apply(settings));
	}

	static void Funke_RenderSettings_Get3D(int* shadowQuality, float* shadowDistance, int* maxLights,
		float* exposure, int* toneMapping) {
		const GraphicsSettings settings = RenderSettings::Get();
		if (shadowQuality) *shadowQuality = static_cast<int>(settings.ShadowQuality);
		if (shadowDistance) *shadowDistance = settings.ShadowDistance;
		if (maxLights) *maxLights = settings.MaxLights;
		if (exposure) *exposure = settings.Exposure;
		if (toneMapping) *toneMapping = static_cast<int>(settings.ToneMapping);
	}

	static int Funke_RenderSettings_Apply3D(int shadowQuality, float shadowDistance, int maxLights,
		float exposure, int toneMapping) {
		GraphicsSettings settings = RenderSettings::Get();
		settings.ShadowQuality = static_cast<ShadowQualityLevel>(std::clamp(shadowQuality, 0, 3));
		settings.ShadowDistance = shadowDistance;
		settings.MaxLights = maxLights;
		settings.Exposure = exposure;
		settings.ToneMapping = static_cast<ToneMappingMode>(std::clamp(toneMapping, 0, 2));
		return static_cast<int>(RenderSettings::Apply(settings));
	}

	static int Funke_RenderSettings_GetShadowCascades() {
		return RenderSettings::GetShadowCascades();
	}

	static int Funke_RenderSettings_ApplyShadowCascades(int cascades) {
		return static_cast<int>(RenderSettings::SetShadowCascades(cascades));
	}

	static int Funke_RenderSettings_ResetToDefaults() {
		return static_cast<int>(RenderSettings::ResetToDefaults());
	}

	static void Funke_RenderSettings_GetQuality(int* textureQuality, int* anisotropicFiltering, int* antiAliasing,
		int* antiAliasingQuality) {
		const GraphicsSettings settings = RenderSettings::Get();
		if (textureQuality) *textureQuality = static_cast<int>(settings.TextureQuality);
		if (anisotropicFiltering) *anisotropicFiltering = static_cast<int>(settings.AnisotropicFiltering);
		if (antiAliasing) *antiAliasing = static_cast<int>(settings.AntiAliasing);
		if (antiAliasingQuality) *antiAliasingQuality = static_cast<int>(settings.AntiAliasingQuality);
	}

	static int Funke_RenderSettings_ApplyQuality(int textureQuality, int anisotropicFiltering, int antiAliasing,
		int antiAliasingQuality) {
		GraphicsSettings settings = RenderSettings::Get();
		settings.TextureQuality = static_cast<TextureQualityLevel>(std::clamp(textureQuality, 0, 2));
		settings.AnisotropicFiltering = static_cast<AnisotropicFilteringLevel>(std::clamp(anisotropicFiltering, 0, 4));
		settings.AntiAliasing = static_cast<AntiAliasingMode>(std::clamp(antiAliasing, 0, static_cast<int>(AntiAliasingMode::MSAA4x)));
		settings.AntiAliasingQuality = static_cast<AntiAliasingQualityLevel>(std::clamp(antiAliasingQuality, 0, 2));
		return static_cast<int>(RenderSettings::Apply(settings));
	}

	// values: distanceRateEnabled (0/1), halfRateDistance, quarterRateDistance
	static void Funke_RenderSettings_GetAnimation(float* values, int count) {
		if (!values) return;
		const GraphicsSettings settings = RenderSettings::Get();
		const float packed[3] = { settings.AnimationDistanceRateEnabled ? 1.0f : 0.0f, settings.AnimationHalfRateDistance,
			settings.AnimationQuarterRateDistance };
		for (int i = 0; i < count && i < 3; ++i) values[i] = packed[i];
	}

	static int Funke_RenderSettings_ApplyAnimation(const float* values, int count) {
		GraphicsSettings settings = RenderSettings::Get();
		if (values && count > 0) settings.AnimationDistanceRateEnabled = values[0] != 0.0f;
		if (values && count > 1) settings.AnimationHalfRateDistance = values[1];
		if (values && count > 2) settings.AnimationQuarterRateDistance = values[2];
		return static_cast<int>(RenderSettings::Apply(settings));
	}

	// values: ambient occlusion quality (AmbientOcclusionQualityLevel), radius, intensity, then indirect diffuse quality
	// (IndirectDiffuseQualityLevel), intensity, radius, then ScreenSpaceReflectionsQualityLevel and
	// SoftShadowsQualityLevel, then HDR scene colour (0/1) and VolumetricFogQualityLevel. Older callers pass fewer.
	static void Funke_RenderSettings_GetAmbientOcclusion(float* values, int count) {
		if (!values) return;
		const GraphicsSettings settings = RenderSettings::Get();
		const float packed[] = { static_cast<float>(settings.AmbientOcclusion), settings.AmbientOcclusionRadius,
			settings.AmbientOcclusionIntensity, static_cast<float>(settings.IndirectDiffuse), settings.IndirectDiffuseIntensity,
			settings.IndirectDiffuseRadius, static_cast<float>(settings.ScreenSpaceReflections),
			static_cast<float>(settings.SoftShadows), settings.HdrSceneColor ? 1.0f : 0.0f,
			static_cast<float>(settings.VolumetricFog) };
		for (int i = 0; i < count && i < static_cast<int>(std::size(packed)); ++i) values[i] = packed[i];
	}

	static int Funke_RenderSettings_ApplyAmbientOcclusion(const float* values, int count) {
		GraphicsSettings settings = RenderSettings::Get();
		if (values && count > 0) {
			const float quality = std::isnan(values[0]) ? 0.0f : std::clamp(values[0], 0.0f, static_cast<float>(AmbientOcclusionQualityLevel::High));
			settings.AmbientOcclusion = static_cast<AmbientOcclusionQualityLevel>(static_cast<int>(quality));
		}
		if (values && count > 1) settings.AmbientOcclusionRadius = values[1];
		if (values && count > 2) settings.AmbientOcclusionIntensity = values[2];
		if (values && count > 3) {
			const float quality = std::isnan(values[3]) ? 0.0f : std::clamp(values[3], 0.0f, static_cast<float>(IndirectDiffuseQualityLevel::High));
			settings.IndirectDiffuse = static_cast<IndirectDiffuseQualityLevel>(static_cast<int>(quality));
		}
		if (values && count > 4) settings.IndirectDiffuseIntensity = values[4];
		if (values && count > 5) settings.IndirectDiffuseRadius = values[5];
		if (values && count > 6) {
			const float quality = std::isnan(values[6]) ? 0.0f : std::clamp(values[6], 0.0f, static_cast<float>(ScreenSpaceReflectionsQualityLevel::High));
			settings.ScreenSpaceReflections = static_cast<ScreenSpaceReflectionsQualityLevel>(static_cast<int>(quality));
		}
		if (values && count > 7) {
			const float quality = std::isnan(values[7]) ? 0.0f : std::clamp(values[7], 0.0f, static_cast<float>(SoftShadowsQualityLevel::High));
			settings.SoftShadows = static_cast<SoftShadowsQualityLevel>(static_cast<int>(quality));
		}
		if (values && count > 8) settings.HdrSceneColor = values[8] > 0.5f;
		if (values && count > 9) {
			const float quality = std::isnan(values[9]) ? 0.0f : std::clamp(values[9], 0.0f, static_cast<float>(VolumetricFogQualityLevel::High));
			settings.VolumetricFog = static_cast<VolumetricFogQualityLevel>(static_cast<int>(quality));
		}
		return static_cast<int>(RenderSettings::Apply(settings));
	}

	static int Funke_Application_IsEditor() {
		return Application::IsEditor() ? 1 : 0;
	}

	int ScriptBindings::ToManagedPlatform(BuildPlatform platform) {
		switch (platform) {
			case BuildPlatform::Windows:  return 1;
			case BuildPlatform::Linux:    return 2;
			case BuildPlatform::MacOS:    return 3;
			case BuildPlatform::Android:  return 4;
			case BuildPlatform::IOS:      return 5;
			case BuildPlatform::Web:      return 6;
			case BuildPlatform::VisionOS: return 7;
		}
		return 0;
	}

	// The editor plays scripts as its active build profile's platform; a game reports the one it runs on.
	static int Funke_Application_GetPlatform() {
		std::optional<BuildPlatform> platform;
		if (Application::IsEditor()) {
			if (const FunkeProject* project = ProjectManager::GetCurrentProject()) {
				platform = project->GetEditorScriptTarget().Platform;
			}
		}
		if (!platform) {
#if defined(FNK_PLATFORM_WINDOWS)
			platform = BuildPlatform::Windows;
#elif defined(FNK_PLATFORM_LINUX)
			platform = BuildPlatform::Linux;
#elif defined(FNK_PLATFORM_MACOS)
			platform = BuildPlatform::MacOS;
#elif defined(FNK_PLATFORM_ANDROID)
			platform = BuildPlatform::Android;
#elif defined(FNK_PLATFORM_IOS)
			platform = BuildPlatform::IOS;
#elif defined(FNK_PLATFORM_WEB)
			platform = BuildPlatform::Web;
#endif
		}
		return platform ? ScriptBindings::ToManagedPlatform(*platform) : 0;
	}

	static int Funke_Application_IsAutomatedRun() {
		return RunAutomation::IsAutomatedRun() ? 1 : 0;
	}

	static float Funke_Audio_GetMasterVolume() {
		return AudioManager::GetMasterVolume();
	}

	static void Funke_Audio_SetMasterVolume(float volume) {
		AudioManager::SetMasterVolume(std::isfinite(volume) ? volume : 1.0f);
	}

	static void Funke_Application_RequestPermission(const char* permission) {
		Platform::RequestPermission(permission ? permission : "");
	}

	static int Funke_Application_GetPermissionState(const char* permission) {
		return static_cast<int>(Platform::GetPermissionState(permission ? permission : ""));
	}

	static int Funke_Application_OpenUrl(const char* url) {
		if (!url || !*url) return 0;
		// Tests and agent runs must not pop browsers or other apps on the machine.
		if (RunAutomation::IsAutomatedRun()) {
			FNK_CORE_INFO_TAG("Application", "OpenUrl skipped in an automated run: {}", url);
			return 0;
		}
		return Platform::OpenUrl(url) ? 1 : 0;
	}

	// ── Audio Stream Bindings ───────────────────────────────────────────

	static uint32_t Funke_AudioStream_Open(const char* path) {
		return path ? AudioStreams::Open(path) : 0;
	}

	static void Funke_Audio_SetPlayInBackground(int enabled) { AudioManager::SetPlayInBackground(enabled != 0); }
	static int Funke_Audio_GetPlayInBackground() { return AudioManager::GetPlayInBackground() ? 1 : 0; }

	// Returns the decoded byte count (0 = not an image); pixels are written only when they fit in capacity.
	static int Funke_Image_Decode(const uint8_t* data, int size, int maxSize, uint8_t* outRgba, int capacity, int* outWidth, int* outHeight) {
		if (!data || size <= 0 || !outWidth || !outHeight) return 0;
		std::unique_ptr<ImageData> image = ImageProcessing::Decode({ data, static_cast<size_t>(size) });
		if (!image) return 0;
		const int longest = std::max(image->Width, image->Height);
		if (maxSize > 0 && longest > maxSize) {
			const float scale = static_cast<float>(maxSize) / static_cast<float>(longest);
			const int width = std::max(1, static_cast<int>(image->Width * scale + 0.5f));
			const int height = std::max(1, static_cast<int>(image->Height * scale + 0.5f));
			std::unique_ptr<ImageData> scaled = ImageProcessing::Resize(*image, width, height);
			if (!scaled) return 0;
			image = std::move(scaled);
		}
		*outWidth = image->Width;
		*outHeight = image->Height;
		const int bytes = image->Width * image->Height * 4;
		if (outRgba && capacity >= bytes) std::memcpy(outRgba, image->Pixels, static_cast<size_t>(bytes));
		return bytes;
	}

	static void Funke_Media_SetNowPlaying(const char* title, const char* artist, const char* album, float durationSeconds,
		const uint8_t* rgba, int width, int height)
	{
		Platform::SetMediaNowPlaying(title ? title : "", artist ? artist : "", album ? album : "", durationSeconds, rgba, width, height);
	}

	static void Funke_Media_SetPlaybackState(int playing, float positionSeconds) { Platform::SetMediaPlaybackState(playing != 0, positionSeconds); }

	static int Funke_Media_PollCommand(float* seekSeconds) {
		float seek = 0.0f;
		const Platform::MediaCommand command = Platform::PollMediaCommand(seek);
		if (seekSeconds) *seekSeconds = seek;
		return static_cast<int>(command);
	}

	static void Funke_AudioStream_Close(uint32_t stream) { AudioStreams::Close(stream); }
	static int Funke_AudioStream_Play(uint32_t stream) { return AudioStreams::Play(stream) ? 1 : 0; }
	static void Funke_AudioStream_Pause(uint32_t stream) { AudioStreams::Pause(stream); }
	static void Funke_AudioStream_Stop(uint32_t stream) { AudioStreams::Stop(stream); }
	static int Funke_AudioStream_IsPlaying(uint32_t stream) { return AudioStreams::IsPlaying(stream) ? 1 : 0; }
	static int Funke_AudioStream_IsAtEnd(uint32_t stream) { return AudioStreams::IsAtEnd(stream) ? 1 : 0; }
	static float Funke_AudioStream_GetCursor(uint32_t stream) { return AudioStreams::GetCursorSeconds(stream); }
	static float Funke_AudioStream_GetLength(uint32_t stream) { return AudioStreams::GetLengthSeconds(stream); }
	static void Funke_AudioStream_Seek(uint32_t stream, float seconds) { AudioStreams::Seek(stream, seconds); }

	static uint32_t Funke_VideoPlayer_Open(const char* path) {
		return path ? VideoPlayers::Open(path) : 0;
	}
	static uint32_t Funke_VideoPlayer_OpenAudio(const char* path) {
		return path ? VideoPlayers::Open(path, true) : 0;
	}
	static void Funke_VideoPlayer_Close(uint32_t player) { VideoPlayers::Close(player); }
	static int Funke_VideoPlayer_Play(uint32_t player) { return VideoPlayers::Play(player) ? 1 : 0; }
	static void Funke_VideoPlayer_Pause(uint32_t player) { VideoPlayers::Pause(player); }
	static void Funke_VideoPlayer_Stop(uint32_t player) { VideoPlayers::Stop(player); }
	static int Funke_VideoPlayer_GetInfo(uint32_t player, int* width, int* height, float* length, int* flags) {
		VideoPlayers::Info info;
		if (!VideoPlayers::GetInfo(player, info)) {
			return 0;
		}
		if (width) *width = info.Width;
		if (height) *height = info.Height;
		if (length) *length = info.Length;
		if (flags) *flags = (info.HasVideo ? 1 : 0) | (info.HasAudio ? 2 : 0);
		return 1;
	}
	static int Funke_VideoPlayer_GetState(uint32_t player, float* time) {
		if (time) *time = VideoPlayers::GetTime(player);
		return (VideoPlayers::IsPlaying(player) ? 1 : 0) | (VideoPlayers::IsAtEnd(player) ? 2 : 0)
			| (VideoPlayers::HasFrame(player) ? 4 : 0);
	}
	static void Funke_VideoPlayer_Seek(uint32_t player, float seconds) { VideoPlayers::Seek(player, seconds); }
	static void Funke_VideoPlayer_SetVolume(uint32_t player, float volume) { VideoPlayers::SetVolume(player, volume); }
	static float Funke_VideoPlayer_GetVolume(uint32_t player) { return VideoPlayers::GetVolume(player); }
	static void Funke_VideoPlayer_SetLoop(uint32_t player, int loop) { VideoPlayers::SetLooping(player, loop != 0); }
	static uint64_t Funke_VideoPlayer_GetTexture(uint32_t player) { return VideoPlayers::GetTexture(player); }
	static float Funke_AudioStream_GetVolume(uint32_t stream) { return AudioStreams::GetVolume(stream); }
	static void Funke_AudioStream_SetVolume(uint32_t stream, float volume) { AudioStreams::SetVolume(stream, volume); }
	static int Funke_AudioStream_GetLoop(uint32_t stream) { return AudioStreams::IsLooping(stream) ? 1 : 0; }
	static void Funke_AudioStream_SetLoop(uint32_t stream, int loop) { AudioStreams::SetLooping(stream, loop != 0); }

	static int Funke_Application_GetProcessorCount() {
		unsigned int hw = std::thread::hardware_concurrency();
		return hw > 0 ? static_cast<int>(hw) : 4;
	}

	static float Funke_Application_GetFixedDeltaTime() {
		return Time::GetFixedDeltaTime();
	}
	static void Funke_Application_SetFixedDeltaTime(float step) {
		// Time::SetFixedDeltaTime clamps to [1/240, 1] and warns on a
		// non-positive step (which would otherwise disable FixedUpdate).
		Time::SetFixedDeltaTime(step);
	}
	static float Funke_Application_GetUnscaledDeltaTime() {
		return Time::GetDeltaTimeUnscaled();
	}
	static float Funke_Application_GetFixedUnscaledDeltaTime() {
		return Time::GetUnscaledFixedDeltaTime();
	}
	static float Funke_Application_GetTimeScale() {
		return Time::GetTimeScale();
	}
	static void Funke_Application_SetTimeScale(float scale) {
		Time::SetTimeScale(scale);
	}

	static int Funke_Application_GetClipboardStringBuffer(char* outBuffer, int capacity)
	{
		auto* window = Application::GetWindow();
		const std::string clipboard = window ? window->GetClipboardString() : std::string{};
		return ScriptInterop::CopyStringToBuffer(clipboard, outBuffer, capacity);
	}

	static void Funke_Application_SetClipboardString(const char* value)
	{
		auto* window = Application::GetWindow();
		if (!window) return;
		window->SetClipboardString(value ? std::string(value) : std::string{});
	}

	static int Funke_Application_GetVsyncEnabled()
	{
		return Window::IsVsync() ? 1 : 0;
	}

	static void Funke_Application_SetVsyncEnabled(int enabled)
	{
		Window::SetVsync(enabled != 0);
	}

	static int Funke_Application_GetRunInBackground()
	{
		return Application::GetRunInBackground() ? 1 : 0;
	}

	static void Funke_Application_SetRunInBackground(int enabled)
	{
		// The editor must keep ticking while unfocused; only builds honor this.
		if (Application::IsEditor()) return;
		Application::SetRunInBackground(enabled != 0);
	}

	// ── Engine Bindings ─────────────────────────────────────────────────

	// Application.DataPath → current project's absolute Assets directory ("<root>/Assets"); empty when no project is loaded.
	static int Funke_Application_GetDataPathBuffer(char* outBuffer, int capacity)
	{
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		return ScriptInterop::CopyStringToBuffer(project ? std::string_view(project->AssetsDirectory) : std::string_view{}, outBuffer, capacity);
	}

	// Application.Name → build Output Name (ExecutableName), falling back to the project name when empty; empty when no project.
	static int Funke_Application_GetNameBuffer(char* outBuffer, int capacity)
	{
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) {
			return ScriptInterop::CopyStringToBuffer(std::string_view{}, outBuffer, capacity);
		}
		// Bind a reference (not a copy) so the string_view stays valid for the synchronous CopyToManagedBuffer call.
		const std::string& name = project->ExecutableName.empty() ? project->Name : project->ExecutableName;
		return ScriptInterop::CopyStringToBuffer(std::string_view(name), outBuffer, capacity);
	}

	// Application.Version → build settings Version; empty when no project.
	static int Funke_Application_GetVersionBuffer(char* outBuffer, int capacity)
	{
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		return ScriptInterop::CopyStringToBuffer(project ? std::string_view(project->BuildVersion) : std::string_view{}, outBuffer, capacity);
	}

	// Application.Company → build settings Company; empty when no project.
	static int Funke_Application_GetCompanyBuffer(char* outBuffer, int capacity)
	{
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		return ScriptInterop::CopyStringToBuffer(project ? std::string_view(project->BuildCompany) : std::string_view{}, outBuffer, capacity);
	}

	// Application.PrefsProfile → project.json "prefsProfile", overridden by the runtime's --prefs-profile.
	static int Funke_Application_GetPrefsProfileBuffer(char* outBuffer, int capacity)
	{
		if (const auto& profile = RunAutomation::GetPrefsProfileOverride()) return ScriptInterop::CopyStringToBuffer(*profile, outBuffer, capacity);
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		return ScriptInterop::CopyStringToBuffer(project ? std::string_view(project->PrefsProfile) : std::string_view{}, outBuffer, capacity);
	}

	// No size-retry protocol here: a second call would run the command again, so the output is truncated instead.
	static int Funke_DevConsole_Execute(const char* line, char* outBuffer, int capacity)
	{
		const DevCommandResult result = DevConsole::Execute(line ? std::string_view(line) : std::string_view{});
		if (!outBuffer || capacity <= 0) return 0;
		const int bytes = static_cast<int>(std::min(result.Output.size(), static_cast<size_t>(capacity - 1)));
		if (bytes > 0) std::memcpy(outBuffer, result.Output.data(), static_cast<size_t>(bytes));
		outBuffer[bytes] = '\0';
		return bytes + 1;
	}

	static int Funke_DevConsole_GetState()
	{
		return (DevConsole::IsEnabled() ? 1 : 0) | (DevConsole::IsOpen() ? 2 : 0);
	}

	// Answers are stashed instead of using the size-retry protocol: asking again would call Java twice.
	static thread_local std::string t_JavaAnswer;

	static int StashJavaAnswer(std::string answer)
	{
		t_JavaAnswer = std::move(answer);
		return static_cast<int>(std::min(t_JavaAnswer.size(), static_cast<size_t>(std::numeric_limits<int>::max())));
	}

	static int Funke_Java_Call(const char* className, const char* method, const char* argument)
	{
		std::string answer;
		if (!Platform::CallJava(className ? className : "", method ? method : "", argument ? argument : "", answer)) return -1;
		return StashJavaAnswer(std::move(answer));
	}

	static int Funke_Java_PollMessage()
	{
		std::string channel, message;
		if (!Platform::PollJavaMessage(channel, message)) return -1;
		channel.push_back('\0');
		return StashJavaAnswer(channel + message);
	}

	static int Funke_Java_ReadResult(char* outBuffer, int capacity)
	{
		if (!outBuffer || capacity <= 0) return 0;
		const int bytes = static_cast<int>(std::min(t_JavaAnswer.size(), static_cast<size_t>(capacity)));
		if (bytes > 0) std::memcpy(outBuffer, t_JavaAnswer.data(), static_cast<size_t>(bytes));
		return bytes;
	}


	static int Funke_Window_GetWidth()
	{
		auto* window = Application::GetWindow();
		return window ? window->GetWidth() : 0;
	}

	static int Funke_Window_GetHeight()
	{
		auto* window = Application::GetWindow();
		return window ? window->GetHeight() : 0;
	}

	static int Funke_Window_GetTitleBuffer(char* outBuffer, int capacity)
	{
		auto* window = Application::GetWindow();
		const std::string title = window ? window->GetTitle() : std::string{};
		return ScriptInterop::CopyStringToBuffer(title, outBuffer, capacity);
	}

	// In the editor, scripts share the editor's own window; moving, resizing or fullscreening it would hijack the editor.
	static bool IgnoreWindowChangeInEditor(const char* api, bool& logged)
	{
		if (!Application::IsEditor()) return false;
		if (!logged) {
			logged = true;
			FNK_INFO_TAG("Window", "{} is ignored in the editor; it takes effect in the built game.", api);
		}
		return true;
	}

	static void Funke_Window_SetTitle(const char* title)
	{
		static bool s_Logged = false;
		if (IgnoreWindowChangeInEditor("Window.Title", s_Logged)) return;
		auto* window = Application::GetWindow();
		if (!window) return;
		window->SetTitle(title ? std::string(title) : std::string{});
	}

	static void Funke_Window_Minimize()
	{
		static bool s_Logged = false;
		if (IgnoreWindowChangeInEditor("Window.Minimize()", s_Logged)) return;
		auto* window = Application::GetWindow();
		if (window) window->MinimizeWindow();
	}

	static void Funke_Window_GetTitlebarColor(float* r, float* g, float* b, float* a)
	{
		const auto* window = Application::GetWindow();
		const Color color = window ? window->GetTitlebarColor() : Color{ 0.0f, 0.0f, 0.0f, 0.0f };
		if (r) *r = color.r;
		if (g) *g = color.g;
		if (b) *b = color.b;
		if (a) *a = color.a;
	}

	static void Funke_Window_SetTitlebarColor(float r, float g, float b, float a)
	{
		static bool s_Logged = false;
		if (IgnoreWindowChangeInEditor("Window.TitlebarColor", s_Logged)) return;
		auto* window = Application::GetWindow();
		if (window) window->SetTitlebarColor(Color{ r, g, b, a });
	}

	static void Funke_Window_Maximize()
	{
		static bool s_Logged = false;
		if (IgnoreWindowChangeInEditor("Window.Maximize()", s_Logged)) return;
		auto* window = Application::GetWindow();
		if (window) window->MaximizeWindow();
	}

	static void Funke_Window_Restore()
	{
		static bool s_Logged = false;
		if (IgnoreWindowChangeInEditor("Window.Restore()", s_Logged)) return;
		auto* window = Application::GetWindow();
		if (window) window->RestoreWindow();
	}

	static int Funke_Window_IsMaximized()
	{
		auto* window = Application::GetWindow();
		return (window && window->IsMaximized()) ? 1 : 0;
	}

	static int Funke_Window_IsFullScreen()
	{
		auto* window = Application::GetWindow();
		return (window && window->IsFullScreen()) ? 1 : 0;
	}

	static void Funke_Window_SetFullScreen(int enabled)
	{
		static bool s_Logged = false;
		if (IgnoreWindowChangeInEditor("Window.IsFullScreen", s_Logged)) return;
		auto* window = Application::GetWindow();
		if (window) window->SetFullScreen(enabled != 0);
	}

	static void Funke_Window_GetPosition(int* outX, int* outY)
	{
		auto* window = Application::GetWindow();
		const Vec2Int pos = window ? window->GetPosition() : Vec2Int{ 0, 0 };
		if (outX) *outX = pos.x;
		if (outY) *outY = pos.y;
	}

	static void Funke_Window_SetPosition(int x, int y)
	{
		static bool s_Logged = false;
		if (IgnoreWindowChangeInEditor("Window.Position", s_Logged)) return;
		auto* window = Application::GetWindow();
		if (window) window->SetPosition(Vec2Int{ x, y });
	}

	static void Funke_Window_Focus()
	{
		auto* window = Application::GetWindow();
		if (window) window->Focus();
	}

	// Desktop mode of the window's display — Window.ScreenCenter derives
	// its value from this (mirroring Window::GetScreenCenter).
	static void Funke_Window_GetScreenSize(int* outWidth, int* outHeight)
	{
		auto* window = Application::GetWindow();
		int w = 0, h = 0;
		if (window) {
			if (const std::optional<DisplayMode> mode = window->GetDisplayMode()) {
				w = mode->Width;
				h = mode->Height;
			}
		}
		if (outWidth)  *outWidth  = w;
		if (outHeight) *outHeight = h;
	}

	static int Funke_Cursor_GetMode()
	{
		auto* window = Application::GetWindow();
		return window ? window->GetCursorMode() : 0;
	}

	static void Funke_Cursor_SetMode(int mode)
	{
		auto* window = Application::GetWindow();
		if (window) window->SetCursorMode(mode);
	}

	static uint64_t Funke_Cursor_GetTexture()
	{
		auto* window = Application::GetWindow();
		return window ? window->GetCursorTextureAsset() : 0;
	}

	static void Funke_Cursor_SetTexture(uint64_t assetId, int hotspotX, int hotspotY)
	{
		auto* window = Application::GetWindow();
		if (!window) return;

		if (assetId == 0) {
			window->SetCursorImage(nullptr);
			window->SetCursorTextureAsset(0);
			return;
		}

		TextureHandle handle = TextureManager::LoadTextureByUUID(assetId);
		Texture2D* texture = TextureManager::GetTexture(handle);
		if (!texture || !texture->IsValid()) {
			FNK_WARN_TAG("Script", "Cursor texture asset {} could not be loaded", assetId);
			return;
		}

		window->SetCursorImage(texture, { std::max(0, hotspotX), std::max(0, hotspotY) });
		window->SetCursorTextureAsset(assetId);
	}

	static int Funke_Engine_GetVersionBuffer(char* outBuffer, int capacity)
	{
		return ScriptInterop::CopyStringToBuffer(FNK_VERSION, outBuffer, capacity);
	}

	static int Funke_Engine_GetVersionLongBuffer(char* outBuffer, int capacity)
	{
		return ScriptInterop::CopyStringToBuffer(Engine::GetVersionLong(), outBuffer, capacity);
	}

    static int Funke_DebugStats_GetSnapshot(void* buffer, int size) {
        using namespace Diagnostics;
        if (!buffer) return size == 0 && DebugStats::IsAvailable() ? 1 : 0;
        if (size != static_cast<int>(sizeof(DebugSnapshot))) return 0;
        DebugSnapshot snapshot{};
        const bool available = DebugStats::TryGetSnapshot(snapshot);
        std::memcpy(buffer, &snapshot, sizeof(snapshot));
        return available ? 1 : 0;
    }

	static int Funke_Engine_GetBuildConfiguration()
	{
		// Values of C# BuildConfiguration: Editor 0, Development 1, Release 2, Debug 3.
		if (Application::IsEditor()) return 0;
		auto* project = ProjectManager::GetCurrentProject();
		if (project && project->ActiveBuildProfile == FunkeProject::BuildProfile::Release) return 2;
		if (project && project->ActiveBuildProfile == FunkeProject::BuildProfile::Debug) return 3;
		return 1;
	}

	static int Funke_Engine_GetPlatformBuffer(char* outBuffer, int capacity)
	{
		return ScriptInterop::CopyStringToBuffer(FNK_PLATFORM_NAME, outBuffer, capacity);
	}

	static int Funke_Engine_GetGraphicsApiBuffer(char* outBuffer, int capacity)
	{
		// Returns the version string set by the active backend.
		// Empty until the renderer initializes.
		return ScriptInterop::CopyStringToBuffer(RenderApi::GetVersionString(), outBuffer, capacity);
	}

	static int Funke_Engine_GetGpuVendorBuffer(char* outBuffer, int capacity)
	{
		return ScriptInterop::CopyStringToBuffer(RenderApi::GetVendorString(), outBuffer, capacity);
	}

	static int Funke_Engine_GetGpuRendererBuffer(char* outBuffer, int capacity)
	{
		return ScriptInterop::CopyStringToBuffer(RenderApi::GetRendererString(), outBuffer, capacity);
	}

	// ── Time Bindings ───────────────────────────────────────────────────

	static int Funke_Time_GetFrameCount()
	{
		return Time::GetFrameCount();
	}

	static float Funke_Time_GetTimeSinceStartup()
	{
		return Time::GetTimeSinceStartup();
	}

	static float Funke_Time_GetRealtimeSinceStartup()
	{
		return Time::GetRealtimeSinceStartup();
	}

	// ── Log Bindings ────────────────────────────────────────────────────

	// Guard the managed message pointer: a null const char* converts to std::string_view
	// via std::char_traits::length (strlen) on nullptr -> AV read at 0x0. C# normally
	// coalesces null (InternalCalls.CallStringBinding does `message ??= ""`), but native
	// scripts/packages can call these directly, so never strlen an unchecked boundary pointer.
	static void Funke_Log_Trace(const char* message, const char* file, int line) { Log::PrintMessageTagAt({file, line, ""}, Log::Type::Client, Log::Level::Trace, "Script", message ? message : ""); }
	static void Funke_Log_Info(const char* message, const char* file, int line)  { Log::PrintMessageTagAt({file, line, ""}, Log::Type::Client, Log::Level::Info, "Script", message ? message : ""); }
	static void Funke_Log_Warn(const char* message, const char* file, int line)  { Log::PrintMessageTagAt({file, line, ""}, Log::Type::Client, Log::Level::Warn, "Script", message ? message : ""); }
	static void Funke_Log_Error(const char* message, const char* file, int line) { Log::PrintMessageTagAt({file, line, ""}, Log::Type::Client, Log::Level::Error, "Script", message ? message : ""); }

	// ── Input Bindings ──────────────────────────────────────────────────

	static bool CanReadScriptInput()
	{
		auto* app = Application::GetInstance();
		return app && ScriptBindings::IsScriptInputEnabled();
	}

	static int Funke_Input_GetKey(int keyCode)
	{
		auto* app = Application::GetInstance();
		return CanReadScriptInput() ? (app->GetInput().GetKey(static_cast<KeyCode>(keyCode)) ? 1 : 0) : 0;
	}

	static int Funke_Input_GetKeyDown(int keyCode)
	{
		auto* app = Application::GetInstance();
		return CanReadScriptInput() ? (app->GetInput().GetKeyDown(static_cast<KeyCode>(keyCode)) ? 1 : 0) : 0;
	}

	static int Funke_Input_GetKeyUp(int keyCode)
	{
		auto* app = Application::GetInstance();
		return CanReadScriptInput() ? (app->GetInput().GetKeyUp(static_cast<KeyCode>(keyCode)) ? 1 : 0) : 0;
	}

	static void Funke_Input_ConsumeKey(int keyCode) { Input::ConsumeKey(static_cast<KeyCode>(keyCode)); }
	static void Funke_Input_ConsumeGamepadButton(int button, int gamepadIndex) {
		Input::ConsumeGamepadButton(static_cast<GamepadButton>(button), gamepadIndex);
	}

	static int Funke_Input_GetAnyKey()
	{
		auto* app = Application::GetInstance();
		return CanReadScriptInput() ? (app->GetInput().GetAnyKey() ? 1 : 0) : 0;
	}

	static int Funke_Input_GetMouseButton(int button)
	{
		auto* app = Application::GetInstance();
		return CanReadScriptInput() ? (app->GetInput().GetMouse(static_cast<MouseButton>(button)) ? 1 : 0) : 0;
	}

	static int Funke_Input_GetMouseButtonDown(int button)
	{
		auto* app = Application::GetInstance();
		return CanReadScriptInput() ? (app->GetInput().GetMouseDown(static_cast<MouseButton>(button)) ? 1 : 0) : 0;
	}

	static int Funke_Input_GetMouseButtonUp(int button)
	{
		auto* app = Application::GetInstance();
		return CanReadScriptInput() ? (app->GetInput().GetMouseUp(static_cast<MouseButton>(button)) ? 1 : 0) : 0;
	}

	static void Funke_Input_GetMousePosition(float* outX, float* outY)
	{
		auto* app = Application::GetInstance();
		if (!CanReadScriptInput()) { *outX = 0.0f; *outY = 0.0f; return; }

		const Vec2 pos = app->GetInput().GetMousePosition();
		*outX = pos.x; *outY = pos.y;
	}

	static void Funke_Input_GetAxis(float* outX, float* outY) {
		auto* app = Application::GetInstance();
		if (CanReadScriptInput()) { Vec2 axis = app->GetInput().GetAxis(); *outX = axis.x; *outY = axis.y; }
		else { *outX = 0.0f; *outY = 0.0f; }
	}
	static void Funke_Input_GetMouseDelta(float* outX, float* outY) {
		auto* app = Application::GetInstance();
		if (CanReadScriptInput()) { Vec2 delta = app->GetInput().GetMouseDelta(); *outX = delta.x; *outY = delta.y; }
		else { *outX = 0.0f; *outY = 0.0f; }
	}
	static float Funke_Input_GetScrollWheelDelta() {
		auto* app = Application::GetInstance();
		return CanReadScriptInput() ? app->GetInput().ScrollValue() : 0.0f;
	}

	static int Funke_Input_IsGamepadConnected(int gamepadIndex) {
		return Input::IsGamepadConnected(gamepadIndex) ? 1 : 0;
	}
	static int Funke_Input_GetGamepadButton(int button, int gamepadIndex) {
		return CanReadScriptInput() && Input::GetGamepadButton(static_cast<GamepadButton>(button), gamepadIndex) ? 1 : 0;
	}
	static int Funke_Input_GetGamepadButtonDown(int button, int gamepadIndex) {
		return CanReadScriptInput() && Input::GetGamepadButtonDown(static_cast<GamepadButton>(button), gamepadIndex) ? 1 : 0;
	}
	static int Funke_Input_GetGamepadButtonUp(int button, int gamepadIndex) {
		return CanReadScriptInput() && Input::GetGamepadButtonUp(static_cast<GamepadButton>(button), gamepadIndex) ? 1 : 0;
	}
	static float Funke_Input_GetGamepadAxis(int axis, int gamepadIndex) {
		return CanReadScriptInput() ? Input::GetGamepadAxis(static_cast<GamepadAxis>(axis), gamepadIndex) : 0.0f;
	}
	// Identity stays readable while script input is gated (focus, console): it is not player input.
	static uint32_t Funke_Input_GetGamepadInstanceId(int gamepadIndex) {
		return Input::GetGamepadInstanceId(gamepadIndex);
	}
	static int Funke_Input_GetGamepadDeviceStringBuffer(int gamepadIndex, int field, char* outBuffer, int capacity) {
		GamepadDeviceInfo info;
		if (!Input::GetGamepadDeviceInfo(gamepadIndex, info)) return ScriptInterop::CopyStringToBuffer(std::string_view{}, outBuffer, capacity);
		const std::string* value = field == 0 ? &info.Name : field == 1 ? &info.Guid : field == 2 ? &info.Serial : field == 3 ? &info.Path : nullptr;
		return ScriptInterop::CopyStringToBuffer(value ? std::string_view(*value) : std::string_view{}, outBuffer, capacity);
	}
	static uint32_t Funke_Input_GetGamepadVendorProduct(int gamepadIndex) {
		GamepadDeviceInfo info;
		return Input::GetGamepadDeviceInfo(gamepadIndex, info) ? (uint32_t(info.VendorId) << 16) | info.ProductId : 0u;
	}
	static void Funke_Input_GetAcceleration(float* outX, float* outY, float* outZ) {
		const Vec3 v = CanReadScriptInput() ? Input::GetAcceleration() : Vec3{ 0.0f };
		*outX = v.x; *outY = v.y; *outZ = v.z;
	}
	static void Funke_Input_GetGyroscope(float* outX, float* outY, float* outZ) {
		const Vec3 v = CanReadScriptInput() ? Input::GetGyroscope() : Vec3{ 0.0f };
		*outX = v.x; *outY = v.y; *outZ = v.z;
	}
	static int Funke_Input_IsMotionSensorAvailable(int sensor) {
		switch (sensor) {
			case 0:  return Input::IsAccelerometerAvailable() ? 1 : 0;
			case 1:  return Input::IsGyroscopeAvailable() ? 1 : 0;
			default: return 0;
		}
	}
	static int Funke_Input_GetTouchCount() {
		return CanReadScriptInput() ? Input::GetTouchCount() : 0;
	}
	static int Funke_Input_GetTouch(int index, int64_t* outId, int* outPhase, float* outValues) {
		Touch touch;
		if (!CanReadScriptInput() || !Input::GetTouch(index, touch)) return 0;
		if (outId) *outId = touch.Id;
		if (outPhase) *outPhase = static_cast<int>(touch.Phase);
		if (outValues) {
			outValues[0] = touch.Position.x;
			outValues[1] = touch.Position.y;
			outValues[2] = touch.StartPosition.x;
			outValues[3] = touch.StartPosition.y;
		}
		return 1;
	}

	// ── Entity Bindings ─────────────────────────────────────────────────

	static int Funke_Entity_IsValid(uint64_t entityID)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		return ResolveEntityReference(entityID, scene, handle) ? 1 : 0;
	}

	static uint64_t Funke_Entity_FindByName(const char* name)
	{
		Scene* scene = GetScene();
		if (!scene || !name) return 0;
		std::string targetName(name);
		auto& registry = scene->GetRegistry();
		auto view = registry.view<NameComponent>();
		for (auto [entity, nameComp] : view.each())
			if (nameComp.Name == targetName) return GetEntityScriptId(*scene, entity);
		return 0;
	}

	static void Funke_Entity_Destroy(uint64_t entityID)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return;
		scene->DestroyEntity(handle);
	}

	static void Funke_Entity_DestroyDelayed(uint64_t entityID, float delay)
	{
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(entityID, scene, handle)) return;
		scene->DestroyEntity(handle, delay);
	}

	static uint64_t Funke_Entity_Create(const char* name)
	{
		Scene* scene = GetScene();
		if (!scene) return 0;
		Entity entity = scene->CreateRuntimeEntity(name ? name : "");
		return GetEntityScriptId(*scene, entity.GetHandle());
	}

	static int Funke_PhysicsLayer_GetName(uint64_t index, char* buffer, int capacity) {
		return ScriptInterop::CopyStringToBuffer(index < PhysicsLayerSettings::Count
			? GetPhysicsLayerSettings().Names[index] : std::string{}, buffer, capacity);
	}
	static int Funke_PhysicsLayer_GetIndex(const char* name) {
		return name ? GetPhysicsLayerSettings().FindIndex(name) : -1;
	}
	static uint64_t Funke_Entity_GetLayer(uint64_t id) {
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (!ResolveEntityReference(id, scene, handle)) return 0;
		return scene->GetEntity(handle).GetLayer();
	}
	static void Funke_Entity_SetLayer(uint64_t id, uint64_t mask) {
		Scene* scene = nullptr;
		EntityHandle handle = entt::null;
		if (ResolveEntityReference(id, scene, handle)) scene->GetEntity(handle).SetLayer(mask);
	}

	static int Funke_RuntimePoints_Create(uint64_t* ids, int count)
	{
		Scene* scene = Application::IsMainThread() ? GetScene() : nullptr;
		if (!scene || !ids || count <= 0) return 0;
		scene->CreateRuntimePoints({ids, static_cast<size_t>(count)});
		return count;
	}

	static int Funke_RuntimePoints_Translate(const uint64_t* ids, int count, float dx, float dy)
	{
		Scene* scene = Application::IsMainThread() ? GetScene() : nullptr;
		if (!scene || !ids || count <= 0) return 0;
		return scene->TranslateRuntimePoints({ids, static_cast<size_t>(count)}, dx, dy);
	}

	static int Funke_RuntimePoints_Read(const uint64_t* ids, int count, float* positions)
	{
		Scene* scene = Application::IsMainThread() ? GetScene() : nullptr;
		if (!scene || !ids || count <= 0) return 0;
		return scene->ReadRuntimePoints({ids, static_cast<size_t>(count)}, positions);
	}

	static int Funke_RuntimePoints_Destroy(const uint64_t* ids, int count)
	{
		Scene* scene = Application::IsMainThread() ? GetScene() : nullptr;
		if (!scene || !ids || count <= 0) return 0;
		return scene->DestroyRuntimePoints({ids, static_cast<size_t>(count)});
	}

	static int Funke_Graphics_PresentsSrgb()
	{
		// The editor's Game View renders into an RGBA8 Unorm texture whatever the editor window's swap chain uses.
		if (Application::IsEditor() || !WebGPUBackend::IsInitialized()) return 0;
		return WebGPUBackend::IsSrgbFormat(WebGPUBackend::GetSurfaceFormat()) ? 1 : 0;
	}

	void PopulateNonComponentBindings(NativeBindings& b)
	{
		b.Graphics_PresentsSrgb = FNK_GUARDED_BINDING(Funke_Graphics_PresentsSrgb);
		b.RuntimePoints_Create = FNK_GUARDED_BINDING(Funke_RuntimePoints_Create);
		b.RuntimePoints_Translate = FNK_GUARDED_BINDING(Funke_RuntimePoints_Translate);
		b.RuntimePoints_Read = FNK_GUARDED_BINDING(Funke_RuntimePoints_Read);
		b.RuntimePoints_Destroy = FNK_GUARDED_BINDING(Funke_RuntimePoints_Destroy);
		b.PhysicsLayer_GetName = FNK_GUARDED_BINDING(Funke_PhysicsLayer_GetName);
		b.PhysicsLayer_GetIndex = FNK_GUARDED_BINDING(Funke_PhysicsLayer_GetIndex);
		b.Entity_GetLayer = FNK_GUARDED_BINDING(Funke_Entity_GetLayer);
		b.Entity_SetLayer = FNK_GUARDED_BINDING(Funke_Entity_SetLayer);
		b.Application_GetDeltaTime = FNK_GUARDED_BINDING(Funke_Application_GetDeltaTime);
		b.Application_GetElapsedTime = FNK_GUARDED_BINDING(Funke_Application_GetTime);
		b.Application_GetScreenWidth = FNK_GUARDED_BINDING(Funke_Application_GetScreenWidth);
		b.Application_GetScreenHeight = FNK_GUARDED_BINDING(Funke_Application_GetScreenHeight);
		b.Application_GetSafeAreaInsets = FNK_GUARDED_BINDING(Funke_Application_GetSafeAreaInsets);
		b.Application_IsEditor = FNK_GUARDED_BINDING(Funke_Application_IsEditor);
		b.Application_GetProcessorCount = FNK_GUARDED_BINDING(Funke_Application_GetProcessorCount);
		b.Application_GetTargetFrameRate = FNK_GUARDED_BINDING(Funke_Application_GetTargetFrameRate);
		b.Application_GetFps = FNK_GUARDED_BINDING(Funke_Application_GetFps);
		b.Application_SetTargetFrameRate = FNK_GUARDED_BINDING(Funke_Application_SetTargetFrameRate);
		b.Application_Quit = FNK_GUARDED_BINDING(Funke_Application_Quit);
		b.Application_Reload = FNK_GUARDED_BINDING(Funke_Application_Reload);
		b.Application_Restart = FNK_GUARDED_BINDING(Funke_Application_Restart);
		b.RenderSettings_Get = FNK_GUARDED_BINDING(Funke_RenderSettings_Get);
		b.RenderSettings_Apply = FNK_GUARDED_BINDING(Funke_RenderSettings_Apply);
		b.RenderSettings_ResetToDefaults = FNK_GUARDED_BINDING(Funke_RenderSettings_ResetToDefaults);
		b.RenderSettings_Get3D = FNK_GUARDED_BINDING(Funke_RenderSettings_Get3D);
		b.RenderSettings_Apply3D = FNK_GUARDED_BINDING(Funke_RenderSettings_Apply3D);
		b.RenderSettings_GetQuality = FNK_GUARDED_BINDING(Funke_RenderSettings_GetQuality);
		b.RenderSettings_ApplyQuality = FNK_GUARDED_BINDING(Funke_RenderSettings_ApplyQuality);
		b.Application_GetPlatform = FNK_GUARDED_BINDING(Funke_Application_GetPlatform);
		b.Application_IsAutomatedRun = FNK_GUARDED_BINDING(Funke_Application_IsAutomatedRun);
		b.Audio_GetMasterVolume = FNK_GUARDED_BINDING(Funke_Audio_GetMasterVolume);
		b.Audio_SetMasterVolume = FNK_GUARDED_BINDING(Funke_Audio_SetMasterVolume);
		b.RenderSettings_GetAnimation = FNK_GUARDED_BINDING(Funke_RenderSettings_GetAnimation);
		b.RenderSettings_ApplyAnimation = FNK_GUARDED_BINDING(Funke_RenderSettings_ApplyAnimation);
		b.RenderSettings_GetShadowCascades = FNK_GUARDED_BINDING(Funke_RenderSettings_GetShadowCascades);
		b.RenderSettings_ApplyShadowCascades = FNK_GUARDED_BINDING(Funke_RenderSettings_ApplyShadowCascades);
		b.RenderSettings_GetAmbientOcclusion = FNK_GUARDED_BINDING(Funke_RenderSettings_GetAmbientOcclusion);
		b.RenderSettings_ApplyAmbientOcclusion = FNK_GUARDED_BINDING(Funke_RenderSettings_ApplyAmbientOcclusion);
		b.Application_RequestPermission = FNK_GUARDED_BINDING(Funke_Application_RequestPermission);
		b.Application_OpenUrl = FNK_GUARDED_BINDING(Funke_Application_OpenUrl);
		b.Application_GetPermissionState = FNK_GUARDED_BINDING(Funke_Application_GetPermissionState);
		b.AudioStream_Open = FNK_GUARDED_BINDING(Funke_AudioStream_Open);
		b.AudioStream_Close = FNK_GUARDED_BINDING(Funke_AudioStream_Close);
		b.AudioStream_Play = FNK_GUARDED_BINDING(Funke_AudioStream_Play);
		b.AudioStream_Pause = FNK_GUARDED_BINDING(Funke_AudioStream_Pause);
		b.AudioStream_Stop = FNK_GUARDED_BINDING(Funke_AudioStream_Stop);
		b.AudioStream_IsPlaying = FNK_GUARDED_BINDING(Funke_AudioStream_IsPlaying);
		b.AudioStream_IsAtEnd = FNK_GUARDED_BINDING(Funke_AudioStream_IsAtEnd);
		b.AudioStream_GetCursor = FNK_GUARDED_BINDING(Funke_AudioStream_GetCursor);
		b.AudioStream_GetLength = FNK_GUARDED_BINDING(Funke_AudioStream_GetLength);
		b.AudioStream_Seek = FNK_GUARDED_BINDING(Funke_AudioStream_Seek);
		b.AudioStream_GetVolume = FNK_GUARDED_BINDING(Funke_AudioStream_GetVolume);
		b.AudioStream_SetVolume = FNK_GUARDED_BINDING(Funke_AudioStream_SetVolume);
		b.AudioStream_GetLoop = FNK_GUARDED_BINDING(Funke_AudioStream_GetLoop);
		b.AudioStream_SetLoop = FNK_GUARDED_BINDING(Funke_AudioStream_SetLoop);
		b.VideoPlayer_Open = FNK_GUARDED_BINDING(Funke_VideoPlayer_Open);
		b.VideoPlayer_Close = FNK_GUARDED_BINDING(Funke_VideoPlayer_Close);
		b.VideoPlayer_Play = FNK_GUARDED_BINDING(Funke_VideoPlayer_Play);
		b.VideoPlayer_Pause = FNK_GUARDED_BINDING(Funke_VideoPlayer_Pause);
		b.VideoPlayer_Stop = FNK_GUARDED_BINDING(Funke_VideoPlayer_Stop);
		b.VideoPlayer_GetInfo = FNK_GUARDED_BINDING(Funke_VideoPlayer_GetInfo);
		b.VideoPlayer_GetState = FNK_GUARDED_BINDING(Funke_VideoPlayer_GetState);
		b.VideoPlayer_Seek = FNK_GUARDED_BINDING(Funke_VideoPlayer_Seek);
		b.VideoPlayer_SetVolume = FNK_GUARDED_BINDING(Funke_VideoPlayer_SetVolume);
		b.VideoPlayer_GetVolume = FNK_GUARDED_BINDING(Funke_VideoPlayer_GetVolume);
		b.VideoPlayer_SetLoop = FNK_GUARDED_BINDING(Funke_VideoPlayer_SetLoop);
		b.VideoPlayer_GetTexture = FNK_GUARDED_BINDING(Funke_VideoPlayer_GetTexture);
		b.VideoPlayer_OpenAudio = FNK_GUARDED_BINDING(Funke_VideoPlayer_OpenAudio);
		b.Audio_SetPlayInBackground = FNK_GUARDED_BINDING(Funke_Audio_SetPlayInBackground);
		b.Audio_GetPlayInBackground = FNK_GUARDED_BINDING(Funke_Audio_GetPlayInBackground);
		b.Image_Decode = FNK_GUARDED_BINDING(Funke_Image_Decode);
		b.Media_SetNowPlaying = FNK_GUARDED_BINDING(Funke_Media_SetNowPlaying);
		b.Media_SetPlaybackState = FNK_GUARDED_BINDING(Funke_Media_SetPlaybackState);
		b.Media_PollCommand = FNK_GUARDED_BINDING(Funke_Media_PollCommand);
		b.Application_GetFixedDeltaTime = FNK_GUARDED_BINDING(Funke_Application_GetFixedDeltaTime);
		b.Application_SetFixedDeltaTime = FNK_GUARDED_BINDING(Funke_Application_SetFixedDeltaTime);
		b.Application_GetUnscaledDeltaTime = FNK_GUARDED_BINDING(Funke_Application_GetUnscaledDeltaTime);
		b.Application_GetFixedUnscaledDeltaTime = FNK_GUARDED_BINDING(Funke_Application_GetFixedUnscaledDeltaTime);
		b.Application_GetTimeScale = FNK_GUARDED_BINDING(Funke_Application_GetTimeScale);
		b.Application_GetNameBuffer = FNK_GUARDED_BINDING(Funke_Application_GetNameBuffer);
		b.Application_GetVersionBuffer = FNK_GUARDED_BINDING(Funke_Application_GetVersionBuffer);
		b.Application_GetCompanyBuffer = FNK_GUARDED_BINDING(Funke_Application_GetCompanyBuffer);
		b.Application_SetTimeScale = FNK_GUARDED_BINDING(Funke_Application_SetTimeScale);
		b.Application_GetClipboardStringBuffer = FNK_GUARDED_BINDING(Funke_Application_GetClipboardStringBuffer);
		b.Application_SetClipboardString = FNK_GUARDED_BINDING(Funke_Application_SetClipboardString);
		b.Application_GetVsyncEnabled = FNK_GUARDED_BINDING(Funke_Application_GetVsyncEnabled);
		b.Application_SetVsyncEnabled = FNK_GUARDED_BINDING(Funke_Application_SetVsyncEnabled);
		b.Application_GetDataPathBuffer = FNK_GUARDED_BINDING(Funke_Application_GetDataPathBuffer);
		b.Application_GetRunInBackground = FNK_GUARDED_BINDING(Funke_Application_GetRunInBackground);
		b.Application_SetRunInBackground = FNK_GUARDED_BINDING(Funke_Application_SetRunInBackground);
		b.Application_GetPrefsProfileBuffer = FNK_GUARDED_BINDING(Funke_Application_GetPrefsProfileBuffer);
		b.DevConsole_Execute = FNK_GUARDED_BINDING(Funke_DevConsole_Execute);
		b.DevConsole_GetState = FNK_GUARDED_BINDING(Funke_DevConsole_GetState);
		b.Java_Call = FNK_GUARDED_BINDING(Funke_Java_Call);
		b.Java_PollMessage = FNK_GUARDED_BINDING(Funke_Java_PollMessage);
		b.Java_ReadResult = FNK_GUARDED_BINDING(Funke_Java_ReadResult);

		b.Window_GetWidth = FNK_GUARDED_BINDING(Funke_Window_GetWidth);
		b.Window_GetHeight = FNK_GUARDED_BINDING(Funke_Window_GetHeight);
		b.Window_GetTitleBuffer = FNK_GUARDED_BINDING(Funke_Window_GetTitleBuffer);
		b.Window_SetTitle = FNK_GUARDED_BINDING(Funke_Window_SetTitle);
		b.Window_GetTitlebarColor = FNK_GUARDED_BINDING(Funke_Window_GetTitlebarColor);
		b.Window_SetTitlebarColor = FNK_GUARDED_BINDING(Funke_Window_SetTitlebarColor);
		b.Window_Minimize = FNK_GUARDED_BINDING(Funke_Window_Minimize);
		b.Window_Maximize = FNK_GUARDED_BINDING(Funke_Window_Maximize);
		b.Window_Restore = FNK_GUARDED_BINDING(Funke_Window_Restore);
		b.Window_IsMaximized = FNK_GUARDED_BINDING(Funke_Window_IsMaximized);
		b.Window_IsFullScreen = FNK_GUARDED_BINDING(Funke_Window_IsFullScreen);
		b.Window_SetFullScreen = FNK_GUARDED_BINDING(Funke_Window_SetFullScreen);
		b.Window_GetPosition = FNK_GUARDED_BINDING(Funke_Window_GetPosition);
		b.Window_SetPosition = FNK_GUARDED_BINDING(Funke_Window_SetPosition);
		b.Window_Focus = FNK_GUARDED_BINDING(Funke_Window_Focus);
		b.Window_GetScreenSize = FNK_GUARDED_BINDING(Funke_Window_GetScreenSize);
		b.Cursor_GetMode = FNK_GUARDED_BINDING(Funke_Cursor_GetMode);
		b.Cursor_SetMode = FNK_GUARDED_BINDING(Funke_Cursor_SetMode);
		b.Cursor_GetTexture = FNK_GUARDED_BINDING(Funke_Cursor_GetTexture);
		b.Cursor_SetTexture = FNK_GUARDED_BINDING(Funke_Cursor_SetTexture);

		b.Engine_GetVersionBuffer = FNK_GUARDED_BINDING(Funke_Engine_GetVersionBuffer);
		b.Engine_GetVersionLongBuffer = FNK_GUARDED_BINDING(Funke_Engine_GetVersionLongBuffer);
		b.Engine_GetBuildConfiguration = FNK_GUARDED_BINDING(Funke_Engine_GetBuildConfiguration);
        b.DebugStats_GetSnapshot = FNK_GUARDED_BINDING(Funke_DebugStats_GetSnapshot);
		b.Engine_GetPlatformBuffer = FNK_GUARDED_BINDING(Funke_Engine_GetPlatformBuffer);
		b.Engine_GetGraphicsApiBuffer = FNK_GUARDED_BINDING(Funke_Engine_GetGraphicsApiBuffer);
		b.Engine_GetGpuVendorBuffer = FNK_GUARDED_BINDING(Funke_Engine_GetGpuVendorBuffer);
		b.Engine_GetGpuRendererBuffer = FNK_GUARDED_BINDING(Funke_Engine_GetGpuRendererBuffer);

		b.Time_GetFrameCount = FNK_GUARDED_BINDING(Funke_Time_GetFrameCount);
		b.Time_GetTimeSinceStartup = FNK_GUARDED_BINDING(Funke_Time_GetTimeSinceStartup);
		b.Time_GetRealtimeSinceStartup = FNK_GUARDED_BINDING(Funke_Time_GetRealtimeSinceStartup);

		b.Log_Trace = FNK_GUARDED_BINDING(Funke_Log_Trace);
		b.Log_Info = FNK_GUARDED_BINDING(Funke_Log_Info);
		b.Log_Warn = FNK_GUARDED_BINDING(Funke_Log_Warn);
		b.Log_Error = FNK_GUARDED_BINDING(Funke_Log_Error);

		b.Input_GetKey = FNK_GUARDED_BINDING(Funke_Input_GetKey);
		b.Input_GetKeyDown = FNK_GUARDED_BINDING(Funke_Input_GetKeyDown);
		b.Input_ConsumeKey = FNK_GUARDED_BINDING(Funke_Input_ConsumeKey);
		b.Input_ConsumeGamepadButton = FNK_GUARDED_BINDING(Funke_Input_ConsumeGamepadButton);
		b.Input_GetKeyUp = FNK_GUARDED_BINDING(Funke_Input_GetKeyUp);
		b.Input_GetAnyKey = FNK_GUARDED_BINDING(Funke_Input_GetAnyKey);
		b.Input_GetMouseButton = FNK_GUARDED_BINDING(Funke_Input_GetMouseButton);
		b.Input_GetMouseButtonDown = FNK_GUARDED_BINDING(Funke_Input_GetMouseButtonDown);
		b.Input_GetMouseButtonUp = FNK_GUARDED_BINDING(Funke_Input_GetMouseButtonUp);
		b.Input_GetMousePosition = FNK_GUARDED_BINDING(Funke_Input_GetMousePosition);
		b.Input_GetAxis = FNK_GUARDED_BINDING(Funke_Input_GetAxis);
		b.Input_GetMouseDelta = FNK_GUARDED_BINDING(Funke_Input_GetMouseDelta);
		b.Input_GetScrollWheelDelta = FNK_GUARDED_BINDING(Funke_Input_GetScrollWheelDelta);
		b.Input_IsGamepadConnected = FNK_GUARDED_BINDING(Funke_Input_IsGamepadConnected);
		b.Input_GetGamepadButton = FNK_GUARDED_BINDING(Funke_Input_GetGamepadButton);
		b.Input_GetGamepadButtonDown = FNK_GUARDED_BINDING(Funke_Input_GetGamepadButtonDown);
		b.Input_GetGamepadButtonUp = FNK_GUARDED_BINDING(Funke_Input_GetGamepadButtonUp);
		b.Input_GetGamepadAxis = FNK_GUARDED_BINDING(Funke_Input_GetGamepadAxis);
		b.Input_GetGamepadInstanceId = FNK_GUARDED_BINDING(Funke_Input_GetGamepadInstanceId);
		b.Input_GetGamepadDeviceStringBuffer = FNK_GUARDED_BINDING(Funke_Input_GetGamepadDeviceStringBuffer);
		b.Input_GetGamepadVendorProduct = FNK_GUARDED_BINDING(Funke_Input_GetGamepadVendorProduct);
		b.Input_GetAcceleration = FNK_GUARDED_BINDING(Funke_Input_GetAcceleration);
		b.Input_GetGyroscope = FNK_GUARDED_BINDING(Funke_Input_GetGyroscope);
		b.Input_IsMotionSensorAvailable = FNK_GUARDED_BINDING(Funke_Input_IsMotionSensorAvailable);
		b.Input_GetTouchCount = FNK_GUARDED_BINDING(Funke_Input_GetTouchCount);
		b.Input_GetTouch = FNK_GUARDED_BINDING(Funke_Input_GetTouch);

		b.Entity_IsValid = FNK_GUARDED_BINDING(Funke_Entity_IsValid);
		b.Entity_FindByName = FNK_GUARDED_BINDING(Funke_Entity_FindByName);
		b.Entity_Destroy = FNK_GUARDED_BINDING(Funke_Entity_Destroy);
		b.Entity_DestroyDelayed = FNK_GUARDED_BINDING(Funke_Entity_DestroyDelayed);
		b.Entity_Create = FNK_GUARDED_BINDING(Funke_Entity_Create);
	}

} // namespace Funke
