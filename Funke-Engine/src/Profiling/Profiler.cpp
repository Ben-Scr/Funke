#include "pch.hpp"
#include "Profiling/Profiler.hpp"

#include "Core/Application.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <unordered_map>

// Belt-and-braces: premake also removefiles this TU when the profiler is stripped.
#ifdef FUNKE_PROFILER_ENABLED

namespace Funke {

	namespace {
		// unique_ptr: pointer stability across push_back (caching path holds raw pointers).
		std::vector<std::unique_ptr<ProfilerModule>> g_Modules;
		struct ModuleNameHash {
			using is_transparent = void;
			size_t operator()(std::string_view s) const noexcept { return std::hash<std::string_view>{}(s); }
		};
		// Transparent so the per-scope string_view lookup doesn't allocate a std::string.
		std::unordered_map<std::string, size_t, ModuleNameHash, std::equal_to<>> g_Index;

		// Brief per-call lock; held to allow future worker-thread pushes without a rewrite.
		std::mutex g_Mutex;

		// Gates: (PanelVisible || BackgroundTracking) && IsPlaying && !IsPaused.
		bool g_PanelVisible = false;
		bool g_BackgroundTracking = false;
		// Mirrors (g_PanelVisible || g_BackgroundTracking); written under g_Mutex, read lock-free.
		std::atomic<bool> g_Armed{ false };
		std::atomic<bool> g_FrameCapture{ false };
		struct FrameTotal { double Sum = 0; uint64_t Calls = 0; };
		std::vector<FrameTotal> g_FrameTotals;

		void UpdateArmedLocked() {
			g_Armed.store(g_PanelVisible || g_BackgroundTracking || g_FrameCapture.load(std::memory_order_relaxed), std::memory_order_relaxed);
		}

		int g_SamplingHz = 60;
		int g_TrackingSpan = 200;

		bool IsCollectingNow() {
			if (!g_PanelVisible && !g_BackgroundTracking) return false;

			// Tests run without an Application; skip the play/pause check there.
			if (Application::GetInstance() != nullptr) {
				if (!Application::GetIsPlaying()) return false;
				if (Application::IsPaused() || Application::IsGameplayPaused()) return false;
			}

			return true;
		}

		// Per-module timestamp; a shared timestamp would starve modules after the first.
		bool ShouldAcceptModuleSample(ProfilerModule& m) {
			if (!IsCollectingNow()) return false;
			if (g_SamplingHz <= 0) return true;

			using namespace std::chrono;
			const auto now = steady_clock::now();
			const auto interval = duration_cast<microseconds>(
				duration<double>(1.0 / static_cast<double>(g_SamplingHz)));
			if (now - m.LastPushTime < interval) return false;
			m.LastPushTime = now;
			return true;
		}

		// Maintains CurrentValue, RunningSum (incremental), Avg, Min/Max (rescan only on extremum eviction).
		void RecordSample(ProfilerModule& m, float value) {
			m.CurrentValue = value;

			if (m.Samples.size() != static_cast<size_t>(g_TrackingSpan)) {
				m.Samples.assign(g_TrackingSpan, 0.0f);
				m.Head = 0;
				m.Count = 0;
				m.RunningSum = 0.0;
			}

			const bool full = m.Count == m.Samples.size();
			const float overwritten = full ? m.Samples[m.Head] : 0.0f;

			m.Samples[m.Head] = value;
			m.Head = (m.Head + 1) % m.Samples.size();
			if (m.Count < m.Samples.size()) {
				m.Count++;
			}
			m.RunningSum += value - overwritten;
			m.AvgValue = m.Count > 0 ? static_cast<float>(m.RunningSum / m.Count) : 0.0f;

			// A repeated counter (often zero) can replace an extremum without losing it.
			const bool needRescan = full && value != overwritten &&
				(overwritten == m.MinValue || overwritten == m.MaxValue);
			if (m.Count == 1) {
				m.MinValue = value;
				m.MaxValue = value;
			}
			else if (needRescan) {
				auto begin = m.Samples.begin();
				auto end = begin + static_cast<std::ptrdiff_t>(m.Count);
				const auto [mn, mx] = std::minmax_element(begin, end);
				m.MinValue = *mn;
				m.MaxValue = *mx;
			}
			else {
				m.MinValue = std::min(m.MinValue, value);
				m.MaxValue = std::max(m.MaxValue, value);
			}
		}

		void ClearRingBuffer(ProfilerModule& m) {
			std::fill(m.Samples.begin(), m.Samples.end(), 0.0f);
			m.Head = 0;
			m.Count = 0;
			m.RunningSum = 0.0;
			m.CurrentValue = 0.0f;
			m.AvgValue = 0.0f;
			m.MinValue = 0.0f;
			m.MaxValue = 0.0f;
			// Reset cadence so the next push isn't gated by a stale timestamp.
			m.LastPushTime = std::chrono::steady_clock::time_point{};
		}
	} // namespace

	void Profiler::Initialize() {
		std::scoped_lock lock(g_Mutex);
		g_Modules.clear();
		g_Index.clear();
		g_FrameCapture.store(false, std::memory_order_relaxed);
		g_FrameTotals.clear();
		UpdateArmedLocked();
		const char* names[] = {
			// Internal: hidden from panel, used to derive "Others" residual.
			"Frame Time",

			// CPU Usage category
			"Rendering",
			"Scripts",
			"Physics",
			"VSync",
			"Others",

			// Rendering category
			"Batches",
			"Triangles",
			"Vertices",
			"Rendered Sprites",

			// Memory category
			"Total Memory",
			"Texture Memory",
			"Entity Count",

			// Audio category
			"Playing Sources",

			// GPU category
			"GPU",
			"GPU.QueueSubmits", "GPU.TextureUploadBytes", "GPU.TexturesCreated",
			"Text.GeometryAndSubmit", "Text.GlyphRaster", "Text.GlyphUpload", "Text.GlyphsUploaded", "Text.AtlasUploadBytes",
			"UI.CollectAndDraw", "Physics2D.BodyTransforms",
			"Renderer2D.InstanceCopyBytes", "Renderer2D.UploadBytes", "Renderer2D.SceneDrawGrowths",
			"Scripts.Snapshot", "Scripts.SnapshotBytes", "Scripts.SnapshotAllocations",
			"Scripts.FixedUpdate", "Physics2D.Sync", "Physics2D.Step", "Physics2D.Callbacks",
			"Physics2D.ContactEvents", "Assets.Request", "Assets.Decode", "Assets.Publish", "Assets.TextureAllocate", "Assets.TextureTransfer", "Assets.TextureMips", "Assets.Release",
            "Scene.Pump", "Scene.PrepareWorker", "Scene.Header", "Scene.Entity", "Scene.Materialize",
            "Scene.PrefabPrepare", "Scene.PrefabEntity", "Scene.PrefabParent", "Scene.PrefabFixups",
            "Scene.Finalize", "Scene.LoadCallback", "Scene.Activation", "Scene.Release",
            "Scene.LifecycleCallback", "Scene.AwakeCallback", "Scene.DestroyCallback", "Scene.EntitiesRelease",
			"Assets.Complete", "Assets.Pump", "Scene.Teardown", "Scene.Activate",
			"Hierarchy Panel", "Editor PreRender", "Editor.AssetBrowser", "Editor.ProfilerPanel",

			"UpdateScenes",
			"OnPreRenderScenes",
			"Renderer2D.Begin",
			"GuiRenderer.Begin",
			"GizmoRenderer.Begin",
			"Renderer2D.End",
			"GuiRenderer.End",
			"GizmoRenderer.End",
			"Renderer2D.Collect",
			"Renderer2D.Sort",
			"Renderer2D.Upload",
			"Renderer2D.UploadSetup",
			"Renderer2D.Encode",
			"Renderer2D.WriteBuffer",
			"Renderer2D.Submit",
			"Renderer3D.RenderScene",
			"Renderer3D.JointUploadBytes", "Renderer3D.InstanceUploadBytes",
			"Renderer3D.Lights", "Renderer3D.OffscreenCasters",
			"Renderer3D.Cull",
			"Renderer3D.SkinningPose",
			"Renderer3D.SkinningFallback",
			"Renderer3D.SkinningDispatch",
			"Renderer3D.Shadows",
			"Renderer3D.LocalShadows", "Renderer3D.LocalShadowTiles", "Renderer3D.LocalShadowsDropped",
			"Renderer3D.Sky",
			"Renderer3D.Particles",
			"Layer.OnUpdate",
			"Layer.OnPreRender",
			"Layer.OnPostRender",
			"SwapBuffers",
			"GPU.SurfaceAcquire",
			"GPU.FrameSubmit",
			"GPU.SurfacePresent",
			"Screenshot.Capture",

			"Editor.HierarchyRebuild",
			"TransformHierarchy",
			"UILayout",
			"UIEvent.Update",
			"ParticleUpdate",
			"UIFocus",
			"ManagedSceneSystem",

			"UIEvent.RefResolve",
			"UIEvent.HitTest",
			"UIEvent.Visuals",
			"UIEvent.Widgets",

			// Animation category: time, and how many animations wrote / held their pose this frame (culling, distance rate).
			"Animator",
			"Animator Poses",
			"SkinnedMeshAnimation",
			"Skinned Poses"
		};
		for (const char* name : names) {
			auto m = std::make_unique<ProfilerModule>();
			m->Name = name;
			m->Samples.assign(g_TrackingSpan, 0.0f);
			g_Index[name] = g_Modules.size();
			g_Modules.push_back(std::move(m));
		}
	}

	void Profiler::Shutdown() {
		std::scoped_lock lock(g_Mutex);
		g_Modules.clear();
		g_Index.clear();
		g_PanelVisible = false;
		g_BackgroundTracking = false;
		g_FrameCapture.store(false, std::memory_order_relaxed);
		g_FrameTotals.clear();
		UpdateArmedLocked();
	}

	ProfilerModule* Profiler::Register(const std::string& name) {
		std::scoped_lock lock(g_Mutex);
		auto it = g_Index.find(name);
		if (it != g_Index.end()) return g_Modules[it->second].get();

		auto m = std::make_unique<ProfilerModule>();
		m->Name = name;
		m->Samples.assign(g_TrackingSpan, 0.0f);
		ProfilerModule* raw = m.get();
		g_Index[name] = g_Modules.size();
		g_Modules.push_back(std::move(m));
		return raw;
	}

	ProfilerModule* Profiler::Find(const std::string& name) {
		std::scoped_lock lock(g_Mutex);
		auto it = g_Index.find(name);
		if (it == g_Index.end()) return nullptr;
		return g_Modules[it->second].get();
	}

	std::vector<ProfilerModule> Profiler::AllModules() {
		std::scoped_lock lock(g_Mutex);
		std::vector<ProfilerModule> snapshot;
		snapshot.reserve(g_Modules.size());
		for (const auto& mod : g_Modules) {
			snapshot.push_back(*mod);
		}
		return snapshot;
	}

	void Profiler::AllModules(std::vector<ProfilerModule>& outBuffer) {
		// Buffer-fill overload — lets the editor reuse storage across frames
		// instead of allocating a fresh vector + per-module sample buffers
		// on every panel render.
		std::scoped_lock lock(g_Mutex);
		outBuffer.resize(g_Modules.size());
		for (size_t i = 0; i < g_Modules.size(); ++i) {
			outBuffer[i] = *g_Modules[i];
		}
	}

	float Profiler::GetCurrentValue(std::string_view name) {
		std::scoped_lock lock(g_Mutex);
		auto it = g_Index.find(name);
		if (it == g_Index.end()) return 0.0f;
		return g_Modules[it->second]->CurrentValue;
	}

	void Profiler::SetFrameCaptureEnabled(bool enabled) {
		std::scoped_lock lock(g_Mutex);
		g_FrameCapture.store(enabled, std::memory_order_relaxed);
		g_FrameTotals.assign(g_Modules.size(), {});
		UpdateArmedLocked();
	}

	bool Profiler::IsFrameCaptureEnabled() {
		return g_FrameCapture.load(std::memory_order_relaxed);
	}

	void Profiler::ConsumeFrameSamples(std::vector<ProfilerFrameSample>& outBuffer) {
		std::scoped_lock lock(g_Mutex);
		g_FrameTotals.resize(g_Modules.size());
		outBuffer.resize(g_Modules.size());
		for (size_t i = 0; i < g_Modules.size(); ++i) {
			outBuffer[i].Name = g_Modules[i]->Name;
			outBuffer[i].Sum = g_FrameTotals[i].Sum;
			outBuffer[i].Calls = g_FrameTotals[i].Calls;
			g_FrameTotals[i] = {};
		}
	}

	void Profiler::PushValue(std::string_view name, float value) {
		if (!g_Armed.load(std::memory_order_relaxed)) return;
		std::scoped_lock lock(g_Mutex);
		// Adjacent draws often push the same counter. Check the name under the
		// existing lock so a reset or a different registration order is safe.
		static size_t lastIndex = 0;
		if (lastIndex >= g_Modules.size() || g_Modules[lastIndex]->Name != name) {
			const auto it = g_Index.find(name);
			if (it == g_Index.end()) return;
			lastIndex = it->second;
		}
		ProfilerModule& m = *g_Modules[lastIndex];
		if (g_FrameCapture.load(std::memory_order_relaxed)) {
			g_FrameTotals.resize(g_Modules.size());
			auto& total = g_FrameTotals[lastIndex];
			total.Sum += value;
			++total.Calls;
		}
		if (!m.Enabled) return;
		if (!ShouldAcceptModuleSample(m)) return;
		RecordSample(m, value);
	}

	void Profiler::PushSample(std::string_view name, float milliseconds) {
		PushValue(name, milliseconds);
	}

	void Profiler::OnFrameMark(std::string_view /*name*/) {
		// Reserved hook — no per-frame work today, but a single chokepoint for future per-frame logic.
	}

	void Profiler::PushFrameDelta(float deltaSeconds) {
		if (!g_Armed.load(std::memory_order_relaxed)) return;
		const float frameMs = deltaSeconds * 1000.0f;

		std::scoped_lock lock(g_Mutex);
		if (auto it = g_Index.find(std::string_view("Frame Time")); it != g_Index.end()) {
			ProfilerModule& m = *g_Modules[it->second];
			if (m.Enabled && ShouldAcceptModuleSample(m)) RecordSample(m, frameMs);
		}
	}

	void Profiler::SetPanelVisible(bool visible) {
		std::scoped_lock lock(g_Mutex);
		g_PanelVisible = visible;
		UpdateArmedLocked();
	}

	void Profiler::SetBackgroundTracking(bool enabled) {
		std::scoped_lock lock(g_Mutex);
		g_BackgroundTracking = enabled;
		UpdateArmedLocked();
	}

	bool Profiler::IsArmed() noexcept {
		return g_Armed.load(std::memory_order_relaxed);
	}

	bool Profiler::IsCollecting() {
		std::scoped_lock lock(g_Mutex);
		if (!g_PanelVisible && !g_BackgroundTracking) return false;
		if (Application::GetInstance() != nullptr) {
			if (!Application::GetIsPlaying()) return false;
			if (Application::IsPaused() || Application::IsGameplayPaused()) return false;
		}
		return true;
	}

	void Profiler::SetSamplingHz(int hz) {
		std::scoped_lock lock(g_Mutex);
		g_SamplingHz = std::max(0, hz);
	}

	void Profiler::SetTrackingSpan(int span) {
		std::scoped_lock lock(g_Mutex);
		g_TrackingSpan = std::max(1, span);
		// Eager resize keeps the panel from showing a partial buffer at the wrong scale.
		for (auto& m : g_Modules) {
			ClearRingBuffer(*m);
			m->Samples.assign(g_TrackingSpan, 0.0f);
		}
	}

	int Profiler::GetSamplingHz() {
		std::scoped_lock lock(g_Mutex);
		return g_SamplingHz;
	}

	int Profiler::GetTrackingSpan() {
		std::scoped_lock lock(g_Mutex);
		return g_TrackingSpan;
	}

	void Profiler::SetModuleEnabled(const std::string& name, bool enabled) {
		std::scoped_lock lock(g_Mutex);
		auto it = g_Index.find(name);
		if (it == g_Index.end()) return;
		ProfilerModule& m = *g_Modules[it->second];
		if (m.Enabled == enabled) return;
		m.Enabled = enabled;
		if (!enabled) {
			ClearRingBuffer(m);
		}
	}

} // namespace Funke

#endif // FUNKE_PROFILER_ENABLED
