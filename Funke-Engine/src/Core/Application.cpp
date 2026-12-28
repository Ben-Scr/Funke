#include "pch.hpp"
#include "Graphics/GameViews.hpp"
#include "Graphics/CameraTextures.hpp"
#include "Diagnostics/DebugStats.hpp"
#include "Application.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Scene/ProjectSceneLoader.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/WorldOrigin.hpp"
#include "Core/Window.hpp"
#include "Graphics/GLInitSpecifications.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/ComputeShader.hpp"
#if defined(FNK_PLATFORM_WEB) && FUNKE_WITH_RENDER
#include "Graphics/CustomShaderLibrary.hpp"
#endif
#include "Graphics/RenderStatistics.hpp"
#include "Graphics/IRenderer.hpp"
#include "Physics/IPhysicsEngine.hpp"
#if FUNKE_WITH_2D
#include "Components/Graphics/Camera2DComponent.hpp"
#include "Graphics/Renderer2D.hpp"
#if FUNKE_WITH_PHYSICS2D
#include "Physics/PhysicsSystem2D.hpp"
#endif
#endif
#if FUNKE_WITH_3D
#include "Graphics/MeshAsset.hpp"
#include "Graphics/Renderer3D.hpp"
#endif
#include "Graphics/GizmoRenderer.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Graphics/ShaderManager.hpp"
#include "Graphics/TextureManager.hpp"
#include "Core/PackageHost.hpp"
#include "Core/Platform.hpp"
#include "Core/PlatformShortcuts.hpp"
#include "DevTools/DevConsole.hpp"
#include "DevTools/PhysicsDebugOverlay.hpp"
#include "DevTools/RunAutomation.hpp"
#include "DevTools/ScreenCapture.hpp"
#include "Gui/GuiRenderer.hpp"
#include "Gui/UIWindow.hpp"
#include "Systems/UILayoutSystem.hpp"
#include "Math/Math.hpp"
#include "Core/SingleInstance.hpp"
#include "Audio/AudioManager.hpp"
#include "Video/VideoPlayers.hpp"
#include "Events/EventDispatcher.hpp"
#include "Events/WindowEvents.hpp"
#include "Graphics/Text/FontManager.hpp"
#include "Graphics/TextureManager.hpp"
#include "Jobs/JobSystem.hpp"
#include "Assets/AssetLoader.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Memory/FrameArenas.hpp"
#include "Profiling/Profiler.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
#include "Scene/Scene.hpp"
#include "Scripting/ScriptEngine.hpp"
#include "Scripting/ScriptLanguageHost.hpp"
#include "Serialization/Path.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/SceneAssetReferences.hpp"
#include <future>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_hints.h>
#include "Utils/Process.hpp"

#ifdef FNK_PLATFORM_WINDOWS
// winmm: timeBeginPeriod for 1ms timer resolution (frame-cap accuracy).
#  include <windows.h>
#  include "Core/Platform/Win32FramePriority.hpp"
#  include <timeapi.h>
#  include <SDL3/SDL_timer.h>
#  pragma comment(lib, "winmm.lib")
#  ifdef FUNKE_PROFILER_ENABLED
#    include <psapi.h>
#    pragma comment(lib, "psapi.lib")
#  endif
#endif
#include <Utils/Timer.hpp>
#include <Utils/StringHelper.hpp>

#include "Input.hpp"
#include "Project/ProjectManager.hpp"
#include "Core/EngineModules.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/SplashAssetResolve.hpp"

namespace Funke {

	const float Application::k_PausedTargetFrameRate = 10;

	Application* Application::s_Instance = nullptr;
	Application::CommandLineArgs Application::s_CommandLineArgs{};
	bool Application::s_IsEditorHostProcess = false;

	Application::Application()
		: m_SceneManager(std::make_unique<SceneManager>())
		, m_FixedUpdateAccumulator{ 0 }
	{
		// A second Application would silently rebind s_Instance; all subsystems keyed off Get() would dispatch to the new instance mid-frame.
		FNK_VERIFY(s_Instance == nullptr,
			"Application: a second instance was constructed while one is still alive — "
			"only one Application is permitted per process.");
		m_MainThreadId = std::this_thread::get_id();
		Application::s_Instance = this;
		Input::SetCurrent(&m_Input);
		Time::SetCurrent(&m_Time);
	}

	static void RenderCameraTextures(Application& app) {
#if FUNKE_WITH_RENDER && (FUNKE_WITH_2D || FUNKE_WITH_3D)
		if (app.GetRenderer2D() || app.GetRenderer3D() || RenderApi::IsHeadless()) CameraTextures::Render(app.GetRenderer2D(), app.GetRenderer3D());
#else
		(void)app;
#endif
	}

	// Without a scene renderer drawing into the window, clears what the UI draws over.
	static void ClearWindowTarget() {
		RenderApi::BindDefaultFramebuffer();
		RenderApi::SetClearColor(Color::Background());
		RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
	}

	static bool SkipsWindowScene(Application& app) {
#if FUNKE_WITH_2D
		return app.GetRenderer2D() && app.GetRenderer2D()->SkipsBeginFrameRender();
#else
		(void)app;
		return false;
#endif
	}

	static bool RenderGameViews(Application& app) {
#if FUNKE_WITH_RENDER && (FUNKE_WITH_2D || FUNKE_WITH_3D)
		if (!Application::IsEditor() && (app.GetRenderer2D() || app.GetRenderer3D())) {
			return GameViews::Render([](const auto& render) { SceneManager::ForeachLoadedScene(render); },
				app.GetRenderer2D(), app.GetRenderer3D(), app.GetGuiRenderer());
		}
#endif
		return false;
	}

	// What the renderers do besides drawing and scripts can observe.
	static void SettleUndrawnFrame() {
		SceneManager::ForeachLoadedScene([](Scene& scene) {
#if FUNKE_WITH_2D
			const Camera2DComponent* main = Camera2DComponent::GetMain();
			for (auto&& [entity, camera] : scene.GetRegistry().view<Camera2DComponent>(entt::exclude<DisabledTag>).each())
				if (&camera == main || camera.Output.Target != CameraTarget::Automatic) camera.UpdateViewport();
#endif
#if FUNKE_WITH_RENDER
			UpdateUILayout(scene);
#endif
		});
#if FUNKE_WITH_RENDER
		FontManager::PollAsync();
#endif
	}

	Renderer2D* Application::GetRenderer2D() {
#if FUNKE_WITH_2D
		return static_cast<Renderer2D*>(m_Renderer2D.get());
#else
		return nullptr;
#endif
	}

	bool Application::IsGameplayPaused() {
		return s_Instance && s_Instance->m_IsGameplayPaused;
	}

	GraphicsApplyStatus Application::ApplyGraphicsSettings(const GraphicsSettings& settings) {
		if (!IsMainThread()) return GraphicsApplyStatus::WrongThread;
		if (!m_HasInitialized) return GraphicsApplyStatus::NotInitialized;
		if (m_IsShuttingDown) return GraphicsApplyStatus::ShuttingDown;
		const GraphicsSettings clamped = ClampGraphicsSettings(settings);
		if (clamped == m_RequestedGraphicsSettings) return GraphicsApplyStatus::Unchanged;

		m_RequestedGraphicsSettings = clamped;
		m_GraphicsSettingsPending = true;
		return GraphicsApplyStatus::Applied;
	}

	GraphicsApplyStatus Application::ResetGraphicsSettingsToDefaults() {
		if (!IsMainThread()) return GraphicsApplyStatus::WrongThread;
		return ApplyGraphicsSettings(m_DefaultGraphicsSettings);
	}

	void Application::CommitGraphicsSettings() {
		if (!m_GraphicsSettingsPending) return;
		m_EffectiveGraphicsSettings = m_RequestedGraphicsSettings;
		m_GraphicsSettingsPending = false;
		Texture2D::SetSceneSampling(m_EffectiveGraphicsSettings.TextureQuality, m_EffectiveGraphicsSettings.AnisotropicFiltering);
#if FUNKE_WITH_2D
		if (Renderer2D* renderer = GetRenderer2D()) {
			renderer->SetGraphicsSettings(m_EffectiveGraphicsSettings);
		}
#endif
#if FUNKE_WITH_3D
		if (m_Renderer3D) {
			m_Renderer3D->SetGraphicsSettings(m_EffectiveGraphicsSettings);
		}
#endif
	}

	Scene* Application::GetActiveScene() {
		return m_SceneManager ? m_SceneManager->GetActiveSceneImpl() : nullptr;
	}

	Application::~Application()
	{
		// Guard for hosts that never call Run() (unit tests, init-time exceptions); Run()'s normal path already calls Shutdown which resets m_IsShuttingDown.
		if (!m_IsShuttingDown && m_Window) {
			Shutdown(false, true);
		}

		if (s_Instance == this) {
			Time::SetCurrent(nullptr);
			Input::SetCurrent(nullptr);
			s_Instance = nullptr;
		}
	}

	namespace {
#ifdef FNK_PLATFORM_WINDOWS
		thread_local FramePriorityPacing g_FramePriorityPacing;
#endif
#if FUNKE_WITH_RENDER && FNK_PLATFORM_HAS_THREADS
		// The runtime loads its startup scene only once the splash is gone; decode that scene's textures
		// while the splash shows, so the load after it only uploads them. No scene or script is touched.
		struct StartupTextureWarmup {
			bool Started = false;
			bool Applied = false;
			std::future<std::vector<uint64_t>> Ids;
		};
		StartupTextureWarmup g_StartupTextureWarmup;

		void PumpStartupTextureWarmup() {
			auto& warmup = g_StartupTextureWarmup;
			if (!warmup.Started) {
				warmup.Started = true;
				const FunkeProject* project = ProjectManager::GetCurrentProject();
				if (!project) return;
				const std::string& scene = !project->StartupScene.empty() ? project->StartupScene : project->LastOpenedScene;
				const std::string path = scene.empty() ? std::string{} : project->GetSceneFilePath(scene);
				if (path.empty()) return;
				warmup.Ids = std::async(std::launch::async, [path] {
					std::vector<uint64_t> ids;
					Json::Value root;
					if (SceneSerializer::PrepareFile(path, root)) SceneAssetReferences::CollectAssetIdCandidates(root, ids);
					return ids;
				});
				return;
			}
			if (warmup.Applied || !warmup.Ids.valid() || warmup.Ids.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
			warmup.Applied = true;
			TextureManager::PrefetchByUUID(warmup.Ids.get());
		}
#endif

		// The browser paces frames with requestAnimationFrame; sleeping there would only add latency.
#if defined(FNK_PLATFORM_WEB)
		constexpr bool k_PaceFramesInLoop = false;
#else
		constexpr bool k_PaceFramesInLoop = true;
#endif
	}

	int Application::Run()
	{
		if (!BeginRun()) return GetRunExitCode();
		do {
			while (RunFrame()) {}
		} while (FinishRunCycle());
		return GetRunExitCode();
	}

	bool Application::BeginRun()
	{
		m_MainThreadId = std::this_thread::get_id();
		m_RunLoop = RunLoopState{};
		for (int i = 1; i < s_CommandLineArgs.Count; ++i) {
			const char* value = s_CommandLineArgs[i];
			if (!value) continue;
			const std::string_view arg(value);
			if (arg == "--ci-smoke-test") {
				m_RunLoop.CiSmokeTest = true;
			}
			else if (arg.rfind("--quit-after=", 0) == 0) {
				try {
					m_RunLoop.QuitAfterSeconds = std::max(0.0f, std::stof(std::string(arg.substr(13))));
				}
				catch (...) {
					FNK_WARN_TAG("Application", "Ignoring invalid {}", arg);
				}
			}
		}
		// Every host: DevConsole.Execute from scripts and input-script commands need them, not only the console window.
		DevConsole::RegisterBuiltInCommands();
		RunAutomation::Configure(RunAutomation::ParseOptions(s_CommandLineArgs.Count, s_CommandLineArgs.Values));

		if (m_ForceSingleInstance) {
			static SingleInstance instance(m_Name);
			FNK_ASSERT(!instance.IsAlreadyRunning(), FunkeErrorCode::Undefined, "An Instance of this app is already running!");
		}

		return StartRunCycle();
	}

	bool Application::StartRunCycle()
	{
		FNK_INFO_TAG("Application", "Initializing...");
		AssetLoader::Initialize();
		Timer timer = Timer();
		try {
			Initialize();
		}
		catch (const std::exception& e) {
			FNK_ERROR_TAG("Application", std::string("Initialization failed: ") + e.what());
			Shutdown(false, true);
			m_RunLoop.ExitCode = 1;
			return false;
		}
		catch (...) {
			FNK_ERROR_TAG("Application", "Initialization failed with unknown exception");
			Shutdown(false, true);
			m_RunLoop.ExitCode = 1;
			return false;
		}
		FNK_INFO_TAG("Application", "Full Initialization took " + StringHelper::ToString(timer));

		try {
			Start();
		}
		catch (const std::exception& e) {
			FNK_ERROR_TAG("Application", std::string("Start failed: ") + e.what());
			Shutdown(true, true);
			m_RunLoop.ExitCode = 1;
			return false;
		}
		catch (...) {
			FNK_ERROR_TAG("Application", "Start failed with unknown exception");
			Shutdown(true, true);
			m_RunLoop.ExitCode = 1;
			return false;
		}
		m_LastFrameTime = Clock::now();
		// Absolute schedule, not "last frame + period": a late wake-up shortens the next wait instead of lowering the average rate.
		m_RunLoop.FrameDeadline = m_LastFrameTime;
		return true;
	}

	bool Application::RunFrame()
	{
		if (m_ShouldQuit || (m_Window && m_Window->ShouldClose())) {
			return false;
		}

		const float targetFps = Max(GetTargetFramerate(), 0.0f);
		DurationChrono targetFrameTime{};
		if (targetFps > 0.0f) {
			targetFrameTime = std::chrono::duration_cast<DurationChrono>(std::chrono::duration<double>(1.0 / targetFps));
		}
		auto now = Clock::now();

		// VSync bucket: gap between last frame's render end and now (covers SwapBuffers + frame-cap idle).
		const auto vsyncStart = m_LastFrameEndTime != Clock::time_point{}
			? m_LastFrameEndTime
			: now;

		// Headless has no swap-chain vsync so the cap runs unconditionally when UseTargetFrameRateForMainLoop is set.
		// Undrawn frames never wait for a display; with a fixed step nothing depends on the wall clock either.
		const bool drawing = m_Configuration.EnableDrawing;
		const bool paceToTarget = m_Configuration.UseTargetFrameRateForMainLoop && targetFps > 0.0f
			&& (drawing || RunAutomation::GetFixedStep() <= 0.0f)
			&& (!m_Window || !drawing || !m_Window->IsVsync() || IsEnginePaused());
		const int idleWaitMs = std::exchange(m_RunLoop.IdleWaitMs, 0);
		// Before pacing and whatever paces the frame: VSync alone would keep an idle UI redrawing at the display's rate.
		const bool idleWait = k_PaceFramesInLoop && idleWaitMs > 0 && m_Window && !IsEnginePaused()
			&& (drawing || RunAutomation::GetFixedStep() <= 0.0f);
		if (idleWait) {
			// Leaves the event in SDL's queue for PollEvents.
			SDL_WaitEventTimeout(nullptr, idleWaitMs);
			now = Clock::now();
		}
		if (paceToTarget && !k_PaceFramesInLoop)
		{
			// requestAnimationFrame cannot wait, so ticks that arrive before the next scheduled frame are skipped.
			// A quarter-frame allowance keeps 60 fps on displays whose refresh is not a multiple of the cap;
			// the absolute schedule keeps the average at or below the target.
			auto nextFrameTime = m_RunLoop.FrameDeadline + targetFrameTime;
			if (nextFrameTime + targetFrameTime < now) {
				nextFrameTime = now;
			}
			if (now + targetFrameTime / 4 < nextFrameTime) {
				return true;
			}
			m_RunLoop.FrameDeadline = nextFrameTime;
		}
		else if (k_PaceFramesInLoop && paceToTarget)
		{
			auto nextFrameTime = m_RunLoop.FrameDeadline + targetFrameTime;
			// More than a frame behind (hitch, pause, breakpoint): restart the schedule rather than burst to catch up.
			if (nextFrameTime + targetFrameTime < now) {
				nextFrameTime = now;
			}

			// Restart the schedule at wakeup so input after a long idle wait never triggers catch-up frames.
			if (idleWait) nextFrameTime = std::max(nextFrameTime, now);

#ifdef FNK_PLATFORM_WINDOWS
			// Windows timer wakeups can be about half a millisecond late. Limit the
			// yield window at high frame rates and avoid extending it for headless runs.
			const auto spinMargin = IsEnginePaused() ? DurationChrono::zero() :
				std::min(targetFrameTime / 12, std::chrono::duration_cast<DurationChrono>(
					std::chrono::microseconds(m_Window ? 550 : 200)));
			if (now + spinMargin < nextFrameTime) {
				const auto delay = std::chrono::duration_cast<std::chrono::nanoseconds>(nextFrameTime - now - spinMargin);
				SDL_DelayNS(static_cast<Uint64>(delay.count()));
			}
#else
			const auto spinMargin = std::chrono::microseconds(IsEnginePaused() ? 0 : 1500);
			if (now + spinMargin < nextFrameTime) {
				std::this_thread::sleep_until(nextFrameTime - spinMargin);
			}
#endif
			while (Clock::now() < nextFrameTime) {
				std::this_thread::yield();
			}
			m_RunLoop.FrameDeadline = nextFrameTime;
		}
		else {
			m_RunLoop.FrameDeadline = Clock::now();
		}


		auto frameStart = Clock::now();
		const float vsyncMs = std::chrono::duration<float, std::milli>(frameStart - vsyncStart).count();
		float deltaTime = std::chrono::duration<float>(frameStart - m_LastFrameTime).count();
        Diagnostics::DebugStats::BeginFrame(static_cast<double>(deltaTime) * 1000.0);
        LoadingDiagnostics::Record("Frame.Interval", static_cast<double>(deltaTime) * 1000.0);

		// --fixed-step: identical game time per frame however long the frame really took (reproducible test runs).
		const bool repeatDelta = std::exchange(m_RepeatDeltaNextFrame, false);
		if (const float automationStep = RunAutomation::GetFixedStep(); automationStep > 0.0f) {
			deltaTime = automationStep;
		}
		else if (repeatDelta) {
			// The gap since the game-start frame holds its loading work (scene snapshot, Start callbacks).
			deltaTime = m_Time.m_DeltaTime > 0.0f ? m_Time.m_DeltaTime : NominalFrameDelta();
			m_DeltaSnapDebt = 0.0;
		}
		else if (deltaTime >= 0.25f) {
			ResetTimePoints();
			deltaTime = 0.0f;
			m_DeltaSnapDebt = 0.0;
		}
		else if (m_Window && drawing && m_Window->IsVsync() && !IsEnginePaused()) {
			deltaTime = SnapVsyncDelta(deltaTime);
		}

		try {
			FUNKE_PROFILE_SCOPE("Frame");

			Profiler::PushFrameDelta(deltaTime);

			m_Time.m_FollowsFrames = !drawing && RunAutomation::GetFixedStep() > 0.0f;
			m_Time.Update(deltaTime);

			// Synthetic input goes into SDL's queue, so it reaches Input, C# events and ImGui like real input.
			// The game clock only advances on frames the game actually updates (not minimized/paused).
			RunAutomation::BeginFrame(m_StartupLoadComplete && !IsEnginePaused());

			// Headless: skip input entirely — there is no SDL video/gamepad subsystem without a window.
			if (m_Window) {
				// Snapshot prev-state BEFORE polling so GetKeyDown/Up reflect events from this frame.
				m_Input.Update();
#if FUNKE_WITH_RENDER
				UIWindow::BeginInput();
#endif
				Window::PollEvents();
				// PostPoll AFTER PollEvents so derived state (gamepads, axis) sees this
				// frame's input, not last frame's.
				m_Input.PostPoll();
#if FUNKE_WITH_RENDER
				// Secondary windows' documents see their input before the layers poll their events.
				FUNKE_TRY_CATCH_LOG(UIWindow::UpdateAll(Time::GetUnscaledDeltaTime()));
#endif
			}
			m_IsRenderingFrame = true;
			CoreInput();

			// Pause changes from callbacks apply next loop so fixed, update, and render stay paired.
			const bool enginePausedForFrame = IsEnginePaused();
			// Poll-time refreshes need the previous Gizmo base until an active frame starts.
			if (m_GizmoRenderer2D && !enginePausedForFrame) m_GizmoRenderer2D->BeginCommandFrame();
			// MUST NOT TryCompleteQuitRequest here — must run AFTER OnPreRender so layers (save-before-quit dialog) can call CancelQuit before the request auto-completes.

			// TimeScale controls step frequency via the accumulator; the step quantum stays unscaled so Box2D's solver gets a constant dt.
			// A paused game holds its fixed-step phase instead of draining it, so the steps after a resume don't depend
			// on how many frames the pause lasted.
			// Between two frames nothing reads positions: no fixed step, script or draw sees half of a shifted world.
			FUNKE_TRY_CATCH_LOG(WorldOrigin::ApplyPending());
			if (!m_IsGameplayPaused) m_FixedUpdateAccumulator += Time::GetDeltaTime();
			const double fixedDt = Time::GetUnscaledFixedDeltaTime();
			if (fixedDt <= 0.0) {
				// Misconfigured fixed-step: a zero/negative step would make the
				// accumulator loop infinite. Drop accumulated time and skip the
				// FixedUpdate dispatch this frame.
				m_FixedUpdateAccumulator = 0.0;
			} else if (!m_IsGameplayPaused) {
				// Cap catch-up so a slow frame or high TimeScale can't spiral; excess simulated time is dropped.
				// The time floor keeps high tick rates (240 Hz) from slowing down at ordinary low frame rates.
				constexpr double k_MaxFixedStepsPerFrame = 8.0;
				constexpr double k_MinCatchUpSeconds = 0.1;
				const double maxAccumulated = std::max(fixedDt * k_MaxFixedStepsPerFrame, k_MinCatchUpSeconds);
				if (m_FixedUpdateAccumulator > maxAccumulated) {
					m_FixedUpdateAccumulator = maxAccumulated;
				}
				while (m_FixedUpdateAccumulator >= fixedDt) {
					if (!enginePausedForFrame && !m_IsGameplayPaused) {
						BeginFixedFrame();
						// Dispatch guard defers any PopLayer/PopOverlay to the end of
						// the snapshot so a popped sibling's memory stays alive while
						// we're still iterating raw pointers into it.
						LayerDispatchGuard dispatchGuard(m_LayerStack);
						for (Layer* layer : SnapshotLayerOrder()) {
							if (m_LayerStack.IsPendingPop(layer)) continue;
							layer->OnFixedUpdate(*this, Time::GetUnscaledFixedDeltaTime());
						}
						EndFixedFrame();
					}

					m_FixedUpdateAccumulator -= fixedDt;
				}
			}

			{
#ifdef FNK_PLATFORM_WINDOWS
				ScopedFramePriority priority(!enginePausedForFrame && !idleWaitMs && drawing && m_Window && m_Window->IsFocused(), &g_FramePriorityPacing);
#endif
				BeginFrame(enginePausedForFrame);
				EndFrame(enginePausedForFrame);
			}
            Diagnostics::DebugStats::EndFrame();
			TryCompleteQuitRequest();

			m_LastFrameTime = frameStart;
			m_Time.AdvanceFrameCount();
			RunAutomation::EndFrame(deltaTime);
			if (m_RunLoop.CiSmokeTest && !m_RunLoop.SmokeQuitRequested && m_StartupLoadComplete && --m_RunLoop.SmokeFramesRemaining <= 0) {
				const std::string assets = Path::ResolveFunkeAssets("");
				if (assets.empty()) {
					FNK_ERROR_TAG("Application", "CI smoke test failed: FunkeAssets unresolved from content base '{}'", Path::ExecutableDir());
					m_RunLoop.ExitCode = 1;
				}
				else {
					FNK_INFO_TAG("Application", "CI smoke test resources resolved to: '{}'", assets);
				}
				FNK_INFO_TAG("Application", "CI smoke test reached a stable frame; requesting graceful shutdown.");
				RequestQuit();
				m_RunLoop.SmokeQuitRequested = true;
			}
			// Automation: run the loaded game for N real seconds, then quit gracefully (scripts' OnDestroy/OnQuit still run).
			if (m_RunLoop.QuitAfterSeconds >= 0.0f && !m_RunLoop.QuitAfterRequested && m_StartupLoadComplete) {
				if (!m_RunLoop.HasQuitAfterStart) {
					m_RunLoop.QuitAfterStart = Clock::now();
					m_RunLoop.HasQuitAfterStart = true;
					if (m_Window && !enginePausedForFrame) {
						const auto submitted = std::chrono::system_clock::now().time_since_epoch();
						FNK_INFO_TAG("Application", "First gameplay frame submitted (Unix us) {}",
							std::chrono::duration_cast<std::chrono::microseconds>(submitted).count());
					}
				}
				else if (std::chrono::duration<float>(Clock::now() - m_RunLoop.QuitAfterStart).count() >= m_RunLoop.QuitAfterSeconds) {
					FNK_INFO_TAG("Application", "--quit-after {}s elapsed; requesting graceful shutdown.", m_RunLoop.QuitAfterSeconds);
					RequestQuit();
					m_RunLoop.QuitAfterRequested = true;
				}
			}

#ifdef FUNKE_PROFILER_ENABLED
			FUNKE_PROFILE_VALUE("VSync", vsyncMs);

			if (const float workingSetMb = Platform::GetProcessMemoryMiB(); workingSetMb > 0.0f) {
				TracyPlot("Working Set", double(workingSetMb));
				Profiler::PushValue("Total Memory", workingSetMb);
			}
			{
				const std::size_t textureBytes = TextureManager::GetTotalTextureMemoryBytes();
				FUNKE_PROFILE_VALUE("Texture Memory", float(textureBytes / (1024 * 1024)));
			}

			{
				std::size_t totalEntities = 0;
				if (m_SceneManager) {
					m_SceneManager->ForeachLoadedSceneImpl([&totalEntities](Scene& scene) {
						totalEntities += scene.GetEntityCount();
					});
				}
				FUNKE_PROFILE_VALUE("Entity Count", float(totalEntities));
			}

			FUNKE_PROFILE_VALUE("Playing Sources", float(AudioManager::GetActiveSoundCount()));

			{
				// Everything drawn since the previous frame ended, whichever view drew it.
				static RenderGeometryStats s_PreviousGeometryTotals;
				const RenderGeometryStats geometryTotals = CaptureRenderGeometryTotals();
				const RenderGeometryStats frameGeometry = geometryTotals - s_PreviousGeometryTotals;
				s_PreviousGeometryTotals = geometryTotals;
				FUNKE_PROFILE_VALUE("Triangles", float(frameGeometry.Triangles));
				FUNKE_PROFILE_VALUE("Vertices", float(frameGeometry.Vertices));
			}

			// "Others" residual: Frame Time minus the four named CPU buckets.
			{
				const float frameMs    = Profiler::GetCurrentValue("Frame Time");
				const float renderMs   = Profiler::GetCurrentValue("Rendering");
				const float scriptsMs  = Profiler::GetCurrentValue("Scripts");
				const float physicsMs  = Profiler::GetCurrentValue("Physics");
				const float others = frameMs - renderMs - scriptsMs - physicsMs - vsyncMs;
				FUNKE_PROFILE_VALUE("Others", std::max(0.0f, others));
			}
#endif

			FUNKE_PROFILE_FRAME("Frame");

			// MUST be last in try-block — anything after eats into next frame's VSync bucket.
			m_LastFrameEndTime = Clock::now();
		}
		catch (const std::exception& e) {
			m_IsRenderingFrame = false;
			FNK_ERROR_TAG("Application", "Unhandled frame exception: {}", e.what());
			m_RunLoop.ExitCode = 1;
			m_ShouldQuit = true;
			NotifyUnhandledFrameException(e.what());
		}
		catch (...) {
			m_IsRenderingFrame = false;
			FNK_ERROR_TAG("Application", "Unhandled frame exception: unknown exception");
			m_RunLoop.ExitCode = 1;
			m_ShouldQuit = true;
			NotifyUnhandledFrameException("unknown exception");
		}

		return true;
	}

	bool Application::FinishRunCycle()
	{
		// Reloads also start while the user works in another app (script/asset changes): only keep
		// focus when the editor already had it, never take it from someone else's window.
		const bool keepFocus = m_CanReload && IsEditor() && m_Window && Window::IsAppForeground();
		// Reload can be accepted from a native dialog or detached editor panel. Hand focus
		// back to the main window before those platform windows are destroyed.
		if (keepFocus) m_Window->Focus();
		Shutdown();

		if (!m_CanReload) return false;
		m_CanReload = false;
		m_RestartWindow = false;
		// A full restart recreates and shows the window, which would activate it.
		const bool quietShow = IsEditor() && !keepFocus && !RunAutomation::IsBackground();
		if (quietShow) SDL_SetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN, "0");
		const bool started = StartRunCycle();
		if (quietShow) SDL_ResetHint(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN);
		if (!started) return false;
		// Window::Focus also respects background automation.
		if (keepFocus && m_Window) m_Window->Focus();
		return true;
	}

	void Application::Initialize() {
        Diagnostics::DebugStats::Reset();
		Process::ResetCancellation();
#ifdef FNK_PLATFORM_WINDOWS
		// 1ms timer res for accurate sleep_until in the frame-cap path. Paired with timeEndPeriod in Shutdown.
		timeBeginPeriod(1);
#endif
		m_DeferredStartupScenes = false;
		m_SplashLayerActive = false;
		m_SplashStill = false;
		m_ScriptProgramsPreloaded = false;
		m_StartupLoadRequested = false;
		m_StartupLoadComplete = false;
		if (!m_SceneManager) {
			m_SceneManager = std::make_unique<SceneManager>();
		}

		m_Configuration = GetConfiguration();
		if (m_Configuration.EnableScenes) {
			using EntityTraits = entt::entt_traits<EntityHandle>;
			constexpr uint64_t kEntityCap = static_cast<uint64_t>(EntityTraits::entity_mask);
			constexpr uint64_t kVersionCount = static_cast<uint64_t>(EntityTraits::version_mask) + 1u;
			FNK_INFO_TAG("Scene",
				"Entity cap: {} live entities, {} versions per slot (entityBits in project.json controls this).",
				kEntityCap, kVersionCount);
		}
		m_Configuration.Graphics = ClampGraphicsSettings(m_Configuration.Graphics);
		m_DefaultGraphicsSettings = m_Configuration.Graphics;
		if (!m_HasInitializedOnce) {
			m_RequestedGraphicsSettings = m_DefaultGraphicsSettings;
		}
		m_EffectiveGraphicsSettings = m_RequestedGraphicsSettings;
		m_GraphicsSettingsPending = false;
		Time::SetTargetFramerate(m_Configuration.TargetFrameRate);
		m_RunInBackground = m_Configuration.RunInBackground;
		RefreshBackgroundPauseState();
		SetName(m_Configuration.WindowSpecification.Title);

		// Seed the fixed timestep from the project's default physics-world Hz (see
		// FunkeProject::PhysicsTickRate). Runs for every host, headless included, since
		// it only touches Time; scripts may override later via Time.fixedDeltaTime.
		if (const FunkeProject* project = ProjectManager::GetCurrentProject()) {
			Time::SetFixedDeltaTime(project->GetFixedDeltaTimeSeconds());
		}

		// Before renderers, systems and component registration: each asks which modules are active.
		if (const FunkeProject* project = ProjectManager::GetCurrentProject()) {
			EngineModules::Configure(project->Modules);
			for (const std::string& id : project->Modules) {
				const EngineModules::Status status = EngineModules::GetStatus(id, project->Modules);
				if (status == EngineModules::Status::Unknown || status == EngineModules::Status::NotCompiled) {
					FNK_WARN_TAG("Application", "{}", EngineModules::GetStatusMessage(id, status));
				}
			}
		}
		else {
			EngineModules::ActivateAllCompiled();
		}
		if (m_Configuration.EnableScripting && m_Configuration.EnableScenes) {
			for (ScriptLanguageHost* host : ScriptHosts::All()) host->PrewarmRuntime();
		}

		// Profiler first — no GL/window deps, lets later subsystems emit profile marks during init.
#ifdef FUNKE_PROFILER_ENABLED
		Profiler::Initialize();
#endif

		Timer timer = Timer();
		m_ThreadingSettings = {};
		m_ThreadingSettings.WorkerCount = m_Configuration.JobSystemWorkerCount > 0 ? m_Configuration.JobSystemWorkerCount : -1;
		if (const FunkeProject* project = ProjectManager::GetCurrentProject()) m_ThreadingSettings = project->Threading;
		m_ThreadingSettings.Clamp();
		if (!m_Configuration.EnableJobSystem) m_ThreadingSettings.WorkerCount = 0;
		JobSystem::SetParallelWorkloads(m_ThreadingSettings.GetParallelWorkloads());
		if (m_ThreadingSettings.WorkerCount != 0) {
			JobSystem::Initialize(JobSystemSpec{ m_ThreadingSettings.WorkerCount });
			FNK_INFO_TAG("JobSystem", "Initialization took " + StringHelper::ToString(timer));
		}

		if (m_Configuration.EnableFrameArenas) {
			timer.Reset();
			FrameArenas::Initialize(FrameArenasSpec{
				m_Configuration.FrameArenaCapacityBytes,
				m_Configuration.PersistentArenaCapacityBytes,
			});
			FNK_INFO_TAG("FrameArenas", "Initialization took " + StringHelper::ToString(timer));
		}

		if (m_Window && !m_Configuration.EnableWindow) {
			FNK_WARN_TAG("Application", "EnableWindow=false requires Restart(); preserving the current window for this reload.");
			m_Configuration.EnableWindow = true;
		}

		if (m_Configuration.EnableWindow) {
			timer.Reset();
			const bool drawing = m_Configuration.EnableDrawing;
			if (!drawing) {
				// The virtual display's size means nothing, so the configured window size is the screen.
				m_Configuration.WindowSpecification.Fullscreen = false;
				m_Configuration.WindowSpecification.CustomTitlebar = false;
				m_Configuration.SetWindowIcon = false;
				FNK_INFO_TAG("Application", "Headless run: no window and no GPU work; the virtual screen is {}x{}.",
					m_Configuration.WindowSpecification.Width, m_Configuration.WindowSpecification.Height);
			}
			if (!m_Window) {
				AppIdentity identity;
				if (const FunkeProject* project = ProjectManager::GetCurrentProject(); project && !IsEditor()) {
					identity.Name = project->Name;
					identity.Version = project->BuildVersion;
					identity.Identifier = project->GetApplicationIdentifier();
				}
				// Driver start-up and window creation take about equally long and don't need each other.
				if (drawing) RenderApi::BeginDeviceCreation();
				struct EndDeviceCreationOnFailure {
					int Exceptions = std::uncaught_exceptions();
					~EndDeviceCreationOnFailure() { if (std::uncaught_exceptions() > Exceptions) RenderApi::Shutdown(); }
				} endDeviceCreation;
				Window::Initialize(identity, !drawing);
				// No display (headless / detached RDP session) leaves SDL video uninitialized; creating a window would fail.
				if (!Window::IsInitialized()) {
					FNK_THROW(FunkeErrorCode::Undefined, "Window system failed to initialize (no primary monitor available)");
				}
				m_Window = std::make_unique<Window>(m_Configuration.WindowSpecification);
			}
			else {
				FNK_VERIFY(Window::IsInitialized(), "Application: preserved window requires initialized SDL video");
			}
			m_Window->SetVsync(m_Configuration.Vsync);
			m_Window->SetEventCallback([this](FunkeEvent& e) { DispatchEvent(e); });
			FNK_INFO_TAG("Window", "Initialization took " + StringHelper::ToString(timer));

			timer.Reset();
			GLInitSpecifications graphics(Color::Background(), GLCullingMode::Back);
			graphics.Headless = !drawing;
			if (!RenderApi::Init(graphics)) {
				FNK_THROW(FunkeErrorCode::LoadFailed, "Graphics backend failed to initialize");
			}
			FNK_INFO_TAG("RenderApi", "Initialization took " + StringHelper::ToString(timer));

			// MUST call after RenderApi::Init: ConfigureSurface resets the viewport to full surface dims; no resize event fires at startup so frame 0 would render stretched without this.
			m_Window->ResyncViewportAfterRenderApiInit();
		}
		else {
			auto disable = [](bool& flag, const char* name) {
				if (flag) {
					FNK_WARN_TAG("Application", "{} disabled because EnableWindow=false (headless mode).", name);
					flag = false;
				}
			};
			disable(m_Configuration.EnableSceneRendering,     "EnableSceneRendering");
			disable(m_Configuration.EnableGuiRenderer,    "EnableGuiRenderer");
			disable(m_Configuration.EnableGizmoRenderer,  "EnableGizmoRenderer");
			disable(m_Configuration.EnableTextureManager, "EnableTextureManager");
			disable(m_Configuration.EnableShaderManager,  "EnableShaderManager");
			disable(m_Configuration.SetWindowIcon,        "SetWindowIcon");
			FNK_INFO_TAG("Application", "Running headless (EnableWindow=false): no window, no graphics backend.");
		}

		Texture2D::SetSceneSampling(m_EffectiveGraphicsSettings.TextureQuality, m_EffectiveGraphicsSettings.AnisotropicFiltering);

		// MUST precede Renderer2D: Renderer2D::Initialize hard-asserts the default Square texture is registered (done in TextureManager::Initialize -> LoadDefaultTextures).
		if (m_Configuration.EnableTextureManager) {
			timer.Reset();
			TextureManager::Initialize();
			FNK_INFO_TAG("TextureManager", "Initialization took " + StringHelper::ToString(timer));
		}

		if (m_Configuration.EnableShaderManager) {
			timer.Reset();
			ShaderManager::Initialize();
			FNK_INFO_TAG("ShaderManager", "Initialization took " + StringHelper::ToString(timer));
		}

		if (m_Configuration.EnableSceneRendering && m_Configuration.EnableDrawing) {
#if FUNKE_WITH_2D
			if (EngineModules::IsActive(EngineModule::TwoD)) {
			timer.Reset();
			auto renderer = std::make_unique<Renderer2D>();
			renderer->Initialize();
			renderer->SetGraphicsSettings(m_EffectiveGraphicsSettings);
			renderer->SetSceneProvider([this](const std::function<void(Scene&)>& fn) {
				if (m_SceneManager) {
					m_SceneManager->ForeachLoadedSceneImpl(fn);
				}
				});
			m_Renderer2D = std::move(renderer);
			FNK_INFO_TAG("Renderer2D", "Initialization took " + StringHelper::ToString(timer));
			}
#endif

#if FUNKE_WITH_3D
			timer.Reset();
			auto renderer3D = EngineModules::IsActive(EngineModule::ThreeD) ? std::make_unique<Renderer3D>() : nullptr;
			if (renderer3D && renderer3D->Initialize()) {
				renderer3D->SetGraphicsSettings(m_EffectiveGraphicsSettings);
				renderer3D->SetSceneProvider([this](const std::function<void(Scene&)>& fn) {
					if (m_SceneManager) {
						m_SceneManager->ForeachLoadedSceneImpl(fn);
					}
					});
				m_Renderer3D = std::move(renderer3D);
				FNK_INFO_TAG("Renderer3D", "Initialization took " + StringHelper::ToString(timer));
			}
#endif
		}

		if (m_Configuration.EnableGizmoRenderer) {
			timer.Reset();
			m_GizmoRenderer2D = std::make_unique<GizmoRenderer2D>();
			// Uninitialized it draws nothing and still clears the gizmo commands scripts queue every frame.
			if (m_Configuration.EnableDrawing) m_GizmoRenderer2D->Initialize();
			FNK_INFO_TAG("GizmoRenderer", "Initialization took " + StringHelper::ToString(timer));
		}

		if (m_Configuration.EnableGuiRenderer && m_Configuration.EnableDrawing) {
			timer.Reset();
			m_GuiRenderer = std::make_unique<GuiRenderer>();
			m_GuiRenderer->Initialize();
			FNK_INFO_TAG("GuiRenderer", "Initialization took " + StringHelper::ToString(timer));
		}

		if (m_Configuration.EnablePhysics2D) {
			timer.Reset();
			// Construct the concrete default impl, then move into the
			// IPhysicsEngine-typed member — mirrors the renderer wiring.
#if FUNKE_WITH_PHYSICS2D
			auto physics = EngineModules::IsActive(EngineModule::Physics2D) ? std::make_unique<PhysicsSystem2D>() : nullptr;
			if (physics) {
				physics->Initialize();
				m_PhysicsSystem2D = std::move(physics);
				FNK_INFO_TAG("PhysicsSystem", "Initialization took " + StringHelper::ToString(timer));
			}
#endif
		}

		if (m_Configuration.EnableTextureManager && m_Configuration.EnableSceneRendering) {
			timer.Reset();
			FontManager::Initialize();
			FNK_INFO_TAG("FontManager", "Initialization took " + StringHelper::ToString(timer));
		}

		// MUST run after FontManager so the default font's hand-picked GUID wins over the auto-scan.
		if (m_Configuration.RegisterBuiltInAssets) {
			timer.Reset();
			const std::string funkeAssetsRoot = Path::ResolveFunkeAssets("");
			FNK_INFO_TAG("AssetRegistry", "FunkeAssets root resolved to: '{}'", funkeAssetsRoot);
			if (!funkeAssetsRoot.empty()) {
				const size_t before = AssetRegistry::GetBuiltInCount();
				AssetRegistry::RegisterBuiltInDirectory(funkeAssetsRoot);
				const size_t after = AssetRegistry::GetBuiltInCount();
				FNK_INFO_TAG("AssetRegistry", "Built-in scan registered {} files in {}", after - before, StringHelper::ToString(timer));
			} else {
				FNK_WARN_TAG("AssetRegistry", "FunkeAssets root not found - built-in assets won't appear in picker");
			}
		}

		if (m_Configuration.EnableAudio) {
			timer.Reset();
			if (AudioManager::Initialize()) {
				FNK_INFO_TAG("AudioManager", "Initialization took " + StringHelper::ToString(timer));
				if (RunAutomation::IsMuted()) {
					AudioManager::SetMuted(true);
					FNK_INFO_TAG("AudioManager", "Sound muted: {}", RunAutomation::IsAutomatedRun()
						? "automated run (--sound keeps it on)" : "--mute");
				}
			}
			else {
				FNK_ERROR_TAG("AudioManager", "Initialization failed. Continuing without audio.");
				m_Configuration.EnableAudio = false;
			}
		}

		if (m_Configuration.EnableScenes) {
			timer.Reset();
			ConfigureScenes();
			m_SceneManager->Initialize();
			FNK_INFO_TAG("SceneManager", "Initialization took " + StringHelper::ToString(timer));
		}
		ConfigureLayers();

		// Splash layers need a warmup pass before they can paint. Games without layers would present two blank frames.
		if (m_LayerStack.Size() != 0 || IsEditor()) {
			RenderOnceForRefresh();
			RenderOnceForRefresh();
		}

#if !FNK_PLATFORM_MOBILE
		if (m_Window) {
			FunkeProject* project = ProjectManager::GetCurrentProject();
			auto applyCursor = [&](const std::string& projectPath, Vec2Int hotspot, void (Window::*setter)(const Texture2D*, Vec2Int))
			{
				if (!project || projectPath.empty()) return;
				std::filesystem::path absPath(projectPath);
				if (!absPath.is_absolute()) {
					absPath = std::filesystem::path(project->RootDirectory) / projectPath;
				}
				if (!std::filesystem::exists(absPath)) {
					FNK_WARN_TAG("Application", "Cursor image not found: {}", absPath.string());
					return;
				}
				TextureHandle h = TextureManager::LoadTexture(absPath.string());
				if (Texture2D* tex = TextureManager::GetTexture(h); tex && tex->IsValid()) {
					(m_Window.get()->*setter)(tex, hotspot);
				}
			};
			if (project) {
				applyCursor(project->CursorImagePath, project->CursorHotspot, &Window::SetCursorImage);
				applyCursor(project->UIInteractableCursorImagePath, project->UIInteractableCursorHotspot, &Window::SetUICursorImage);
			}
		}
#endif

		if (m_Configuration.SetWindowIcon && m_Window) {
			// The editor keeps its own icon; AppIconPath is the shipped game's.
			const FunkeProject* project = IsEditor() ? nullptr : ProjectManager::GetCurrentProject();
			std::string iconPath = project ? SplashAssetResolve::Resolve(project->AppIconPath, project) : std::string{};
#if !defined(FNK_PLATFORM_WINDOWS)
			// Windows falls back to the executable's embedded icon; other desktops show none unless given one.
			if (iconPath.empty()) iconPath = SplashAssetResolve::DefaultLogoPath();
#endif
			if (!iconPath.empty()) {
				if (std::unique_ptr<ImageData> icon = ImageProcessing::LoadFile(std::filesystem::path(iconPath))) {
					m_Window->SetWindowIcon(*icon);
				}
				else {
					FNK_WARN_TAG("Application", "App icon could not be decoded: {}", iconPath);
					m_Window->SetEmbeddedWindowIcon();
				}
			}
			else {
				m_Window->SetEmbeddedWindowIcon();
			}
		}

		if (m_Configuration.EnablePackageHost) {
			// MUST run before InitializeStartupScenes so package-registered components exist for deserialization.
			PackageHost::LoadAll();
		}

		m_HasInitialized = true;
		m_HasInitializedOnce = true;

		// Startup scripts can dispatch compute immediately, before the first draw.
#if defined(FNK_PLATFORM_WEB) && FUNKE_WITH_RENDER
		if (m_Configuration.EnableScenes && CustomShaderLibrary::BeginWebValidation()) {
			m_DeferredStartupScenes = true;
			return;
		}
#endif
		if (m_SplashLayerActive) {
			m_DeferredStartupScenes = true;
			FNK_INFO_TAG("Application", "Startup scene load deferred behind splash.");
		}
		else {
			if (m_Configuration.EnableScenes) m_SceneManager->InitializeStartupScenes();
			ScriptEngine::RaiseApplicationStart();
			m_Time.MarkGameStart();
			m_StartupLoadComplete = true;
		}
	}

	void Application::TickDeferredStartupScenes() {
		if (!m_DeferredStartupScenes) return;
#if defined(FNK_PLATFORM_WEB) && FUNKE_WITH_RENDER
		if (CustomShaderLibrary::WebValidationPending()) return;
#endif
		// Two triggers: legacy runtime splash loads once it detaches
		// (m_SplashLayerActive flips false); editor/launcher splash opts in via
		// RequestStartupLoad() so the load runs behind the still-visible splash.
		if (m_SplashLayerActive && !m_StartupLoadRequested) {
#if FUNKE_WITH_RENDER && FNK_PLATFORM_HAS_THREADS
			if (!IsEditor() && m_Configuration.EnableScenes) PumpStartupTextureWarmup();
#endif
			if (m_SplashStill && !m_ScriptProgramsPreloaded && !IsEditor() && m_Configuration.EnableScripting && m_Configuration.EnableScenes) {
				ScriptHosts::RegisterNativeStructs();
				m_ScriptProgramsPreloaded = true;
				for (ScriptLanguageHost* host : ScriptHosts::All()) m_ScriptProgramsPreloaded &= host->PreloadProgram();
			}
			return;
		}

		m_DeferredStartupScenes = false;

		auto complete = [this]() {
			ScriptEngine::RaiseApplicationStart();
			ResetTimePoints();
			StartGameClock();
			m_StartupLoadComplete = true;
		};
		if (m_SceneManager && m_Configuration.EnableScenes) {
			FNK_INFO_TAG("Application", "Loading startup scenes...");
			if (IsEditor()) {
				// The splash covers the window until this finishes: spend most of each frame loading instead of
				// the interactive 2 ms (the main thread otherwise sat ~80% idle in vsync for seconds).
				constexpr double k_SplashLoadBudgetMs = 24.0;
				const double assetBudget = AssetLoader::GetFrameBudget();
				const double sceneBudget = SceneManager::GetAsyncSceneLoadBudgetMs();
				const size_t sceneEntities = SceneManager::GetAsyncSceneLoadMaxEntities();
				AssetLoader::SetFrameBudget(std::max(assetBudget, k_SplashLoadBudgetMs));
				SceneManager::SetAsyncSceneLoadBudget(std::max(sceneBudget, k_SplashLoadBudgetMs), std::max<size_t>(sceneEntities, 4096));
				m_SceneManager->InitializeStartupScenesAsync([complete = std::move(complete), assetBudget, sceneBudget, sceneEntities]() mutable {
					AssetLoader::SetFrameBudget(assetBudget);
					SceneManager::SetAsyncSceneLoadBudget(sceneBudget, sceneEntities);
					complete();
				});
			}
			else { m_SceneManager->InitializeStartupScenes(); complete(); }
		}
		else complete();
	}

	void Application::BeginFrame(bool enginePaused) {
		FUNKE_PROFILE_SCOPE("Application::BeginFrame");
		CommitGraphicsSettings();
		ScriptEngine::PumpSceneLoadRequests();
		AssetLoader::Pump();
		ScriptBindings::PumpAssetLoadCompletions();
		if (m_SceneManager) m_SceneManager->PumpAsyncSceneLoads();
		if (enginePaused != m_WasEnginePaused) {
			// Suspend the audio device while the engine is paused (background-pause/minimize) so playback
			// freezes in place instead of droning on a frozen sim; refocus resumes it from the same cursor.
			if (enginePaused) {
				if (m_Configuration.EnableAudio && !AudioManager::GetPlayInBackground()) AudioManager::PauseAll();
				ScriptEngine::RaiseApplicationPaused();
			}
			else if (m_Configuration.EnableAudio) {
				AudioManager::ResumeAll();
			}
		}
		m_WasEnginePaused = enginePaused;

		if (!enginePaused) {
			bool gameplayActive = m_IsPlaying && !m_IsGameplayPaused;

			if (gameplayActive && m_Configuration.EnableAudio) 
				AudioManager::Update();

			if (gameplayActive)
				VideoPlayers::Update(Time::GetUnscaledDeltaTime());

			if (gameplayActive)
				ScriptEngine::UpdateGlobalSystems();

			Update();

			{
				FUNKE_PROFILE_SCOPE("Layer.OnUpdate");
				// Dispatch guard defers PopLayer/PopOverlay to scope exit so popped
				// siblings stay live for the rest of this iteration.
				LayerDispatchGuard updateGuard(m_LayerStack);
				for (Layer* layer : SnapshotLayerOrder()) {
					// A layer popped earlier in this pass is already OnDetach'd; skip it.
					if (m_LayerStack.IsPendingPop(layer)) continue;
					layer->OnUpdate(*this, Time::GetDeltaTime());
				}
			}

			// MUST run before UpdateScenes/OnPreRenderScenes which require the active scene to exist.
			TickDeferredStartupScenes();

			// Re-read: a layer may have stopped Play this frame; updating the restored edit scenes would run their scripts' OnStart.
			gameplayActive = m_IsPlaying && !m_IsGameplayPaused;
			if (gameplayActive) {
				// Global continuations resolve implicit operations against the active scene, never the last updated scene.
				ScriptEngine::SetScene(nullptr);
				ScriptEngine::PumpCoroutinesUpdate(Time::GetDeltaTime());
				gameplayActive = m_IsPlaying && !m_IsGameplayPaused;
			}
#if FUNKE_WITH_PHYSICS2D
			// Before the scene update: transform propagation and scripts read the pose that gets drawn.
			if (gameplayActive && m_PhysicsSystem2D) PhysicsSystem2D::PresentInterpolated(GetFixedStepAlpha());
#endif
			if (gameplayActive && m_SceneManager) {
				FUNKE_PROFILE_SCOPE("UpdateScenes");
				m_SceneManager->UpdateScenes();
			}

			// Sync Transform2D into physics every frame (editor + play).
			if (m_PhysicsSystem2D) m_PhysicsSystem2D->Update();

			// Refresh renders rerun PreRender but not Update, so preserve only the completed update prefix.
			if (m_GizmoRenderer2D) m_GizmoRenderer2D->CaptureRefreshBase();

			if (m_SceneManager) {
				FUNKE_PROFILE_SCOPE("OnPreRenderScenes");
				m_SceneManager->OnPreRenderScenes();
			}
			// Script dispatches of this frame run before any camera (game views or the editor's, in OnPreRender) draws.
			if (m_Configuration.EnableSceneRendering) FUNKE_TRY_CATCH_LOG(ComputeShaders::FlushPendingDispatches());
			// Camera textures are ready before any view (editor panels, game views, UI) samples them.
			if (m_Configuration.EnableSceneRendering && m_SceneManager) FUNKE_TRY_CATCH_LOG(RenderCameraTextures(*this));
			{
				FUNKE_PROFILE_SCOPE("Layer.OnPreRender");
				LayerDispatchGuard preRenderGuard(m_LayerStack);
				for (Layer* layer : SnapshotLayerOrder()) {
					if (m_LayerStack.IsPendingPop(layer)) continue;
					FUNKE_TRY_CATCH_LOG(layer->OnPreRender(*this));
				}
			}
			FUNKE_TRY_CATCH_LOG(PhysicsDebugOverlay::QueueFrame());

			bool explicitViews = false;
			if (m_SceneManager) FUNKE_TRY_CATCH_LOG(explicitViews = RenderGameViews(*this));
			bool rendered3D = explicitViews;
#if FUNKE_WITH_3D
			if (!explicitViews && m_Renderer3D) {
				FUNKE_PROFILE_SCOPE("Renderer3D.Begin");
				FUNKE_TRY_CATCH_LOG(rendered3D = m_Renderer3D->BeginFrame());
			}
#endif

			if (!explicitViews && m_Renderer2D) {
				FUNKE_PROFILE_SCOPE("Renderer2D.Begin");
#if FUNKE_WITH_2D
				if (Renderer2D* renderer2D = GetRenderer2D()) renderer2D->SetComposeOverTarget(rendered3D);
#endif
				FUNKE_TRY_CATCH_LOG(m_Renderer2D->BeginFrame());
			}
			// No scene renderer drew this frame: no 2D module and no 3D camera, or an editor that draws its own views.
			if (RenderApi::IsHeadless()) FUNKE_TRY_CATCH_LOG(SettleUndrawnFrame());
			else if (!rendered3D && (!m_Renderer2D || SkipsWindowScene(*this)) && m_Window && m_Configuration.EnableSceneRendering)
				ClearWindowTarget();

			if (!explicitViews && m_GuiRenderer) {
				FUNKE_PROFILE_SCOPE("GuiRenderer.Begin");
				FUNKE_TRY_CATCH_LOG(m_GuiRenderer->BeginFrame());
			}

			if (m_GizmoRenderer2D) {
				FUNKE_PROFILE_SCOPE("GizmoRenderer.Begin");
				FUNKE_TRY_CATCH_LOG(m_GizmoRenderer2D->BeginFrame());
			}
		}
		else {
			// Background audio: a music player must still notice a track ending and start the next one, so scripts
			// and audio keep ticking (at the paused frame rate) while nothing is rendered.
			if (AudioManager::GetPlayInBackground() && !m_IsPaused && m_IsPlaying && !m_IsGameplayPaused) {
				if (m_Configuration.EnableAudio) AudioManager::Update();
				VideoPlayers::Update(Time::GetUnscaledDeltaTime(), false);
				ScriptEngine::UpdateGlobalSystems();
				if (m_IsPlaying && !m_IsGameplayPaused && !m_IsPaused) {
					ScriptEngine::SetScene(nullptr);
					ScriptEngine::PumpCoroutinesUpdate(Time::GetDeltaTime());
				}
				if (m_IsPlaying && !m_IsGameplayPaused && !m_IsPaused && m_SceneManager)
					m_SceneManager->UpdateScenes();
			}
			OnPaused();
		}
	}

	void Application::EndFrame(bool enginePaused) {
		FUNKE_PROFILE_SCOPE("Application::EndFrame");
		if (!enginePaused) {
			RenderPipelineOnly();
		}
		else if (m_GizmoRenderer2D) {
			// OnPaused cannot accumulate commands behind the frozen refresh base.
			FUNKE_TRY_CATCH_LOG(m_GizmoRenderer2D->EndFrame());
		}

		m_IsRenderingFrame = false;

#if FUNKE_WITH_3D
		if (m_Renderer3D) m_Renderer3D->PurgeUnusedMeshes();
		MeshLibrary::PurgeUnused();
#endif
		AssetRegistry::NotifyFrame();
		SceneSerializer::BeginPrefabReadFrame();
		SceneSerializer::PurgeUnusedCachedPrefabRoots();
		FrameArenas::OnEndFrame();
	}

	void Application::DispatchEvent(FunkeEvent& event) {
		EventDispatcher dispatcher(event);

		dispatcher.Dispatch<WindowCloseEvent>([this](WindowCloseEvent&) {
			RequestQuit();
			m_Window->SetShouldClose(false);
			return false;
			});

		dispatcher.Dispatch<WindowResizeEvent>([this](WindowResizeEvent& e) {
			m_IsMinimized = e.GetWidth() == 0 || e.GetHeight() == 0;
			if (!m_IsMinimized) {
				// Update camera projections: m_ProjMat is cached and not rebuilt automatically; without this sprites stretch on resize.
				if (m_SceneManager) {
#if FUNKE_WITH_2D
					m_SceneManager->ForeachLoadedSceneImpl([](Scene& scene) {
						auto view = scene.GetRegistry().view<Camera2DComponent>();
						for (EntityHandle entity : view) {
							view.get<Camera2DComponent>(entity).UpdateViewport();
						}
					});
#endif
				}
				ScriptEngine::RaiseWindowResize();
			}
			return false;
			});

		dispatcher.Dispatch<FileDropEvent>([this](FileDropEvent& e) {
			// Append rather than replace: the OS can deliver several drop batches in
			// the same frame (drag of N files split across batches), and the
			// previous assignment dropped earlier batches before TakePendingFileDrops ran.
			const auto& paths = e.GetPaths();
			m_PendingFileDrops.insert(m_PendingFileDrops.end(), paths.begin(), paths.end());
			return false;
			});

		// Dispatch guard so OnEvent that pushes/pops a sibling can't shift indices
		// or invalidate a sibling pointer mid-iteration.
		LayerDispatchGuard eventGuard(m_LayerStack);
		for (Layer* layer : SnapshotLayerOrderReversed()) {
			if (event.Handled) {
				break;
			}
			if (m_LayerStack.IsPendingPop(layer)) continue;
			layer->OnEvent(*this, event);
		}

		if (!event.Handled) {
			m_EventBus.Publish(event);
		}
	}

	void Application::Quit() {
		if (!s_Instance) {
			return;
		}

		s_Instance->m_QuitRequested = false;
		s_Instance->m_QuitRequestFrame = -1;
		s_Instance->m_ShouldQuit = true;
	}
	void Application::RequestQuit() {
		if (!s_Instance) {
			return;
		}

		s_Instance->m_QuitRequested = true;
		s_Instance->m_QuitRequestFrame = Time::GetFrameCount();
	}
	bool Application::IsQuitRequested() {
		return s_Instance ? s_Instance->m_QuitRequested : false;
	}
	void Application::CancelQuit() {
		if (!s_Instance) {
			return;
		}

		s_Instance->m_QuitRequested = false;
		s_Instance->m_QuitRequestFrame = -1;
	}
	void Application::ConfirmQuit() {
		Quit();
	}
	void Application::TryCompleteQuitRequest() {
		if (!m_QuitRequested || m_ShouldQuit) {
			return;
		}

		if (Time::GetFrameCount() <= m_QuitRequestFrame) {
			return;
		}

		Quit();
	}

	// With vsync, frames reach the screen at whole refresh intervals, but the measured gap between frames
	// jitters with present/wake-up timing (here ±25% at 144 Hz). Moving the game by the jittery value while
	// the display advances evenly makes all motion judder, so round to the refresh interval it matches.
	// The rounding difference is carried as debt and paid back once it reaches half an interval, so game
	// time never drifts from real time (e.g. a 143.9 Hz display reported as 144).
	float Application::SnapVsyncDelta(float deltaTime) {
		if (--m_RefreshQueryCountdown <= 0) {
			m_RefreshQueryCountdown = 240;
			const std::optional<DisplayMode> mode = m_Window->GetDisplayMode();
			m_RefreshInterval = mode && mode->RefreshRate >= 20.0f ? 1.0f / mode->RefreshRate : 0.0f;
		}
		if (m_RefreshInterval <= 0.0f || deltaTime <= 0.0f) return deltaTime;

		const float intervals = std::round(deltaTime / m_RefreshInterval);
		if (intervals < 1.0f || std::abs(deltaTime - intervals * m_RefreshInterval) > m_RefreshInterval * 0.45f) {
			m_DeltaSnapDebt = 0.0;
			return deltaTime; // Not vsync-paced right now (hitch, window being dragged): use the real gap.
		}

		float snapped = intervals * m_RefreshInterval;
		m_DeltaSnapDebt += static_cast<double>(deltaTime) - snapped;
		if (std::abs(m_DeltaSnapDebt) > m_RefreshInterval * 0.5) {
			snapped += static_cast<float>(m_DeltaSnapDebt);
			m_DeltaSnapDebt = 0.0;
		}
		return snapped;
	}

	float Application::GetFixedStepAlpha() {
		const double fixedDt = Time::GetUnscaledFixedDeltaTime();
		if (!s_Instance || fixedDt <= 0.0) return 1.0f;
		return static_cast<float>(std::clamp(s_Instance->m_FixedUpdateAccumulator / fixedDt, 0.0, 1.0));
	}

	void Application::BeginFixedFrame() {
		// A script or contact callback may ask for another scene; that waits until nothing of this step still runs.
		struct FixedStepScope {
			FixedStepScope() { ProjectSceneLoader::BeginFixedStep(); }
			~FixedStepScope() { ProjectSceneLoader::EndFixedStep(); }
		} fixedStepScope;
		FixedUpdate();

		if (!m_IsPlaying || m_IsGameplayPaused) return;

#if FUNKE_WITH_PHYSICS2D
		// Fixed-step code sees the exact physics pose, not the blend the last frame showed.
		if (m_PhysicsSystem2D) PhysicsSystem2D::RestoreStepPoses();
#endif
		ScriptEngine::SetScene(nullptr);
		ScriptEngine::PumpCoroutinesFixedUpdate();
		if (!m_IsPlaying || m_IsGameplayPaused) return;

		if (m_SceneManager) m_SceneManager->FixedUpdateScenes();
		// Step quantum is unscaled and constant. TimeScale already affected how many
		// times this fires per real second via the accumulator above.
		if (m_PhysicsSystem2D) m_PhysicsSystem2D->FixedUpdate(Time::GetUnscaledFixedDeltaTime());
		// Runs after physics so global systems observe transforms synced from the physics step.
		ScriptEngine::FixedUpdateGlobalSystems();
	}

	void Application::EndFixedFrame() { }

	void Application::RenderPipelineOnly() {
		if (m_Renderer2D) {
			FUNKE_PROFILE_SCOPE("Renderer2D.End");
			FUNKE_TRY_CATCH_LOG(m_Renderer2D->EndFrame());
		}

		// World gizmos before OnPostRender, so the runtime's ImGui overlays (dev console, logs) stay on top.
#if FUNKE_WITH_2D
		if (m_GizmoRenderer2D && Gizmo::GetShowInRuntime() && !GameViews::HasOutputs()) {
			FUNKE_PROFILE_SCOPE("GizmoRenderer.Render");
			if (Camera2DComponent* cam = Camera2DComponent::GetMain()) {
				FUNKE_TRY_CATCH_LOG(m_GizmoRenderer2D->RenderWithVP(cam->GetViewProjectionMatrix(),
					GizmoLayerMask::Shared | GizmoLayerMask::Debug));
			}
		}
#endif

		{
			FUNKE_PROFILE_SCOPE("Layer.OnPostRender");
			LayerDispatchGuard postRenderGuard(m_LayerStack);
			for (Layer* layer : SnapshotLayerOrder()) {
				if (m_LayerStack.IsPendingPop(layer)) continue;
				FUNKE_TRY_CATCH_LOG(layer->OnPostRender(*this));
			}
		}

		if (m_GuiRenderer) {
			FUNKE_PROFILE_SCOPE("GuiRenderer.End");
			FUNKE_TRY_CATCH_LOG(m_GuiRenderer->EndFrame());
		}
		if (m_GizmoRenderer2D) {
			FUNKE_PROFILE_SCOPE("GizmoRenderer.End");
			FUNKE_TRY_CATCH_LOG(m_GizmoRenderer2D->EndFrame());
		}

		// After every pass, so screenshots show exactly what is presented.
		FUNKE_TRY_CATCH_LOG(ScreenCapture::ProcessPending());
#if FUNKE_WITH_RENDER
		FUNKE_TRY_CATCH_LOG(UIWindow::RenderAll());
#endif

		if (m_Window) {
			FUNKE_PROFILE_SCOPE("SwapBuffers");
            Diagnostics::DebugStats::Scope presentTiming(Diagnostics::DebugStats::Timing::Present);
			m_Window->SwapBuffers();
		}

		// Safe to issue MapAsync here: SwapBuffers already ran Queue::Submit, so these reads won't race against the current frame's command buffer.
#if FUNKE_WITH_2D
		if (Renderer2D* r2d = GetRenderer2D()) {
			FUNKE_TRY_CATCH_LOG(r2d->OnAfterPresent());
		}
#endif
	}

	void Application::RenderOnceForRefresh(bool refreshWindowSize) {
		if (m_IsRenderingFrame || m_IsRenderingRefresh || !m_Window || m_ShouldQuit) {
			return;
		}

		struct RefreshRenderGuard {
			explicit RefreshRenderGuard(Application& application)
				: App(application)
			{
				App.m_IsRenderingRefresh = true;
			}

			~RefreshRenderGuard()
			{
				App.m_IsRenderingRefresh = false;
			}

			Application& App;
		};

		RefreshRenderGuard guard(*this);
#ifdef FNK_PLATFORM_WINDOWS
		ScopedFramePriority priority(m_Window->IsFocused() && !m_IsMinimized, &g_FramePriorityPacing);
#endif
		LayerDispatchGuard refreshGuard(m_LayerStack);

		// The native modal resize loop cannot drain SDL's queued pixel-size events. Dispatch the
		// current size before drawing, under the refresh guard so handlers cannot re-enter rendering.
		if (refreshWindowSize) m_Window->OnFramebufferResized();
		if (m_ShouldQuit) return;

		if (m_SceneManager) FUNKE_TRY_CATCH_LOG(m_SceneManager->OnPreRenderScenes());
		if (m_Configuration.EnableSceneRendering && m_SceneManager) FUNKE_TRY_CATCH_LOG(RenderCameraTextures(*this));
		for (Layer* layer : SnapshotLayerOrder()) {
			if (m_LayerStack.IsPendingPop(layer)) continue;
			FUNKE_TRY_CATCH_LOG(layer->OnPreRender(*this));
		}

		if (m_Renderer2D || GetRenderer3D()) CommitGraphicsSettings();
		bool explicitViews = false;
		if (m_SceneManager) FUNKE_TRY_CATCH_LOG(explicitViews = RenderGameViews(*this));
		if (m_Renderer2D) {
			if (!explicitViews) FUNKE_TRY_CATCH_LOG(m_Renderer2D->BeginFrame());
			if (!explicitViews && m_Window && SkipsWindowScene(*this)) ClearWindowTarget();
			FUNKE_TRY_CATCH_LOG(m_Renderer2D->EndFrame());
		}

		for (Layer* layer : SnapshotLayerOrder()) {
			if (m_LayerStack.IsPendingPop(layer)) continue;
			FUNKE_TRY_CATCH_LOG(layer->OnPostRender(*this));
		}

		if (m_GuiRenderer && m_SceneManager) {
			if (!explicitViews) FUNKE_TRY_CATCH_LOG(m_GuiRenderer->BeginFrame());
			FUNKE_TRY_CATCH_LOG(m_GuiRenderer->EndFrame());
		}

		if (m_GizmoRenderer2D) {
			FUNKE_TRY_CATCH_LOG(m_GizmoRenderer2D->BeginFrame());
#if FUNKE_WITH_2D
			if (!explicitViews && Gizmo::GetShowInRuntime()) {
				if (Camera2DComponent* cam = Camera2DComponent::GetMain()) {
					FUNKE_TRY_CATCH_LOG(m_GizmoRenderer2D->RenderWithVP(cam->GetViewProjectionMatrix(),
						GizmoLayerMask::Shared | GizmoLayerMask::Debug));
				}
			}
#endif
			FUNKE_TRY_CATCH_LOG(m_GizmoRenderer2D->EndFrame());
		}

#if FUNKE_WITH_RENDER
		// Live resizes of a secondary window arrive here too, while its modal size loop blocks the frame loop.
		FUNKE_TRY_CATCH_LOG(UIWindow::RenderAll());
#endif
		if (m_Window) m_Window->SwapBuffers();
	}


	void Application::CoreInput() {
		if (PlatformShortcuts::IsPressed(PlatformShortcuts::k_Minimize)) {
			if (m_Window) m_Window->MinimizeWindow();
		}
		if (m_Configuration.EnableFullscreenToggle && PlatformShortcuts::IsPressed(PlatformShortcuts::k_Fullscreen)) {
			if (m_Window) m_Window->SetFullScreen(!m_Window->IsFullScreen());
		}
	}

	void Application::StartGameClock() {
		Application* app = s_Instance;
		if (!app) return;
		app->m_Time.MarkGameStart();
		app->m_FixedUpdateAccumulator = 0.0;
		app->m_DeltaSnapDebt = 0.0;
		// This frame's delta was measured before the game existed; with a fixed step the game must still see that step.
		if (const float automationStep = RunAutomation::GetFixedStep(); automationStep > 0.0f) app->m_Time.m_DeltaTime = automationStep;
		app->m_RepeatDeltaNextFrame = true;
	}

	float Application::NominalFrameDelta() const {
		if (m_RefreshInterval > 0.0f) return m_RefreshInterval;
		const float targetFps = m_Time.m_TargetFPS;
		return targetFps > 0.0f ? 1.0f / targetFps : 1.0f / 60.0f;
	}

	void Application::ResetTimePoints() {
		m_LastFrameTime = Clock::now();
		m_FixedUpdateAccumulator = 0;
		// Reset to avoid treating the delta-spike interval as vsync wait time on the next frame's profiler bucket.
		m_LastFrameEndTime = Clock::time_point{};
	}

	void Application::EnterBackground() {
		Application* app = s_Instance;
		if (!app) return;
		app->m_IsMinimized = true;
		if (app->m_WasEnginePaused) return;
		if (AudioManager::GetPlayInBackground()) {
			FNK_CORE_INFO_TAG("Application", "Entering background: rendering paused, audio keeps playing");
		}
		else {
			FNK_CORE_INFO_TAG("Application", "Entering background: audio and game paused");
			if (app->m_Configuration.EnableAudio) AudioManager::PauseAll();
		}
		ScriptEngine::RaiseApplicationPaused();
		// BeginFrame sees the pause as already applied and resumes audio on the way back.
		app->m_WasEnginePaused = true;
	}

	void Application::EnterForeground() {
		SetWindowMinimized(false);
	}

	void Application::RefreshBackgroundPauseState() {
#if defined(FNK_PLATFORM_WEB)
		// Browsers already stop requestAnimationFrame for hidden tabs; losing focus to devtools or the
		// surrounding page must not freeze a visible game.
		m_IsBackgroundPaused = false;
#else
		// Scripted test runs keep going behind other windows; their game clock would stall otherwise.
		m_IsBackgroundPaused = !m_RunInBackground && !m_WindowHasFocus && !RunAutomation::IsActive() && !RunAutomation::IsBackground();
#endif
	}

	void Application::NotifyUnhandledFrameException(const std::string& message) {
		try {
			OnUnhandledFrameException(message);
		}
		catch (const std::exception& e) {
			FNK_ERROR_TAG("Application", "OnUnhandledFrameException failed: {}", e.what());
		}
		catch (...) {
			FNK_ERROR_TAG("Application", "OnUnhandledFrameException failed with an unknown exception");
		}
	}

	void Application::Shutdown(bool invokeOnQuit, bool forceWindowShutdown) {
        Diagnostics::DebugStats::Reset();
		m_IsShuttingDown = true;
		AssetRegistry::NotifyFramesStopped();
		SceneSerializer::EndPrefabReadFrames();
		ScreenCapture::WaitForWrites();
		// Workers may still use scenes and scripts; an exiting application cannot abandon the drain.
		while (!ScriptEngine::PrepareResourceRelease(false, true)) {}

		if (invokeOnQuit) {
			try {
				ScriptEngine::RaiseApplicationQuit();
				OnQuit();
			}
			catch (const std::exception& e) {
				FNK_ERROR_TAG("Application", std::string("OnQuit failed: ") + e.what());
			}
			catch (...) {
				FNK_ERROR_TAG("Application", "OnQuit failed with unknown exception");
			}
		}
		Process::CancelAll();
		if (m_Window) {
			m_Window->SetEventCallback({});
		}

		{
			LayerDispatchGuard detachGuard(m_LayerStack);
			std::vector<Layer*> detachOrder;
			detachOrder.reserve(m_LayerStack.Size());
			for (size_t i = m_LayerStack.Size(); i > 0; --i) {
				Layer* layer = m_LayerStack.At(i - 1);
				if (layer) detachOrder.push_back(layer);
			}
			for (Layer* layer : detachOrder) {
				if (m_LayerStack.IsPendingPop(layer)) {
					continue;
				}
				layer->OnDetach(*this);
			}
		}
		m_EventBus.Clear();
		m_LayerStack.Clear();
#if FUNKE_WITH_RENDER
		// Their scenes hold package documents and their surfaces the device: both go before scenes, packages and the GPU.
		try { UIWindow::Shutdown(); }
		catch (...) { FNK_CORE_ERROR_TAG("Application::Shutdown", "UIWindow::Shutdown threw"); }
#endif

		// Each unique_ptr is reset() in the same step as Shutdown — a throw must not leave the pointer non-null so a re-entrant path can't call into a half-torn object.
		auto guardedShutdownStatic = [](const char* name, auto&& fn) {
			try { fn(); }
			catch (const std::exception& e) {
				FNK_CORE_ERROR_TAG("Application::Shutdown", "{} threw: {}", name, e.what());
			}
			catch (...) {
				FNK_CORE_ERROR_TAG("Application::Shutdown", "{} threw unknown exception", name);
			}
		};
		auto guardedShutdownOwned = [&guardedShutdownStatic](const char* name, auto& ptr) {
			if (!ptr) return;
			guardedShutdownStatic(name, [&] { ptr->Shutdown(); });
			ptr.reset();  // null even on throw so render path can't reach a half-torn object
		};

		guardedShutdownStatic("AssetLoader", [] { AssetLoader::Shutdown(); });
		// Order matters: subsystems that hold package callbacks tear down BEFORE PackageHost::UnloadAll.
		if (m_SceneManager) {
			guardedShutdownStatic("SceneManager", [&]{ m_SceneManager->Shutdown(); });
		}
		guardedShutdownStatic("PrefabRootCache", []{ SceneSerializer::ClearCachedPrefabRoots(); });
		guardedShutdownStatic("ScriptEngine", []{ ScriptEngine::Shutdown(); });
		// Assembly unload unregisters dynamic components through the still-owned scene registry.
		m_SceneManager.reset();
		if (FontManager::IsInitialized()) guardedShutdownStatic("FontManager", []{ FontManager::Shutdown(); });
		if (m_Configuration.EnableTextureManager) guardedShutdownStatic("TextureManager", []{ TextureManager::Shutdown(); });
		if (ShaderManager::IsInitialized()) guardedShutdownStatic("ShaderManager", []{ ShaderManager::Shutdown(); });

		guardedShutdownOwned("PhysicsSystem2D", m_PhysicsSystem2D);
		guardedShutdownOwned("GuiRenderer", m_GuiRenderer);
		guardedShutdownOwned("GizmoRenderer2D", m_GizmoRenderer2D);
#if FUNKE_WITH_3D
		guardedShutdownOwned("Renderer3D", m_Renderer3D);
		guardedShutdownStatic("MeshLibrary", []{ MeshLibrary::Clear(); });
#endif
		guardedShutdownOwned("Renderer2D", m_Renderer2D);
		if (RenderApi::IsInitialized()) guardedShutdownStatic("RenderApi", []{ RenderApi::Shutdown(); });

		if (AudioManager::IsInitialized()) guardedShutdownStatic("AudioManager", []{ AudioManager::Shutdown(); });

		if (m_Configuration.EnablePackageHost) guardedShutdownStatic("PackageHost", []{ PackageHost::UnloadAll(); });

		const bool preserveWindow = m_Window && !forceWindowShutdown && m_CanReload && !m_RestartWindow;
		if (preserveWindow) {
			m_Window->SetCursorMode(0);
			m_Window->SetCursorOverUI(false);
			m_Window->SetGameCursorEnabled(!IsEditor());
			m_Window->SetCursorImage(nullptr);
			m_Window->SetUICursorImage(nullptr);
		}
		if (m_Window && !preserveWindow) {
			guardedShutdownStatic("Window::Destroy", [&]{
				m_Window->Destroy();
			});
		}
		if (!preserveWindow) {
			m_Input.CloseGamepads();
			m_Input.CloseSensors();
		}
		if (!preserveWindow && Window::IsInitialized()) guardedShutdownStatic("Window::Shutdown", []{ Window::Shutdown(); });

		if (!preserveWindow) m_Window.reset();

		// Drain the job system BEFORE freeing the frame arenas: JobSystem::Shutdown
		// runs any still-queued/in-flight jobs, and a fire-and-forget job may write
		// into frame-arena memory. Freeing the arenas first would make that a UAF.
		if (JobSystem::IsInitialized()) {
			JobSystem::Shutdown();
		}

		FrameArenas::Shutdown();

#ifdef FUNKE_PROFILER_ENABLED
		// Profiler last so subsystems above can still emit profile marks during teardown.
		RunAutomation::FinishFrameTrace();
		Profiler::Shutdown();
#endif

#ifdef FNK_PLATFORM_WINDOWS
		timeEndPeriod(1);
#endif

		m_ShouldQuit = false;
		m_QuitRequested = false;
		m_QuitRequestFrame = -1;
		m_IsPaused = false;
		if (!preserveWindow) {
			m_IsBackgroundPaused = false;
			m_IsMinimized = false;
			m_WindowHasFocus = true;
			m_Input.Reset();
		}
		m_IsGameplayPaused = false;
		m_IsScriptInputEnabled = true;
		m_HasInitialized = false;
		m_GraphicsSettingsPending = false;
		m_IsShuttingDown = false;
		m_WasEnginePaused = false;
		m_FixedUpdateAccumulator = 0.0;
		m_PendingFileDrops.clear();
	}
}
