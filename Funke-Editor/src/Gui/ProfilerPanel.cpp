#include "Gui/ProfilerPanel.hpp"

#include "Gui/EditorUI.hpp"
#include "Gui/ImGuiImplWebGPU.hpp"
#include "Gui/ImGuiUtils.hpp"

#include <imgui.h>

#ifdef FUNKE_PROFILER_ENABLED
#include "Profiling/GpuTimer.hpp"
#include "Profiling/Profiler.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
#include <sstream>
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#endif

namespace Funke {

#ifdef FUNKE_PROFILER_ENABLED

	void ProfilerPanel::Initialize() {
		// Defaults are read from the project on first Render() — by the time
		// Initialize runs, the active project may not be loaded yet.
		m_SettingsLoaded = false;
        LoadingDiagnostics::SetEnabled(false);
        LoadingDiagnostics::Reset();
	}

	void ProfilerPanel::Shutdown() {
        LoadingDiagnostics::SetEnabled(false);
		// Ensure modules stop collecting if the editor is closing while
		// the panel was visible.
		Profiler::SetPanelVisible(false);
	}

	void ProfilerPanel::LoadSettingsFromProject() {
		const FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) return;

		const auto& src = project->Profiler;
		m_SamplingHz = src.SamplingHz;
		m_TrackingSpan = src.TrackingSpan;
		m_TrackInBackground = src.TrackInBackground;

		Profiler::SetSamplingHz(m_SamplingHz);
		Profiler::SetTrackingSpan(m_TrackingSpan);
		Profiler::SetBackgroundTracking(m_TrackInBackground);

		// Apply per-module enable overrides. Modules not in the saved list
		// stay at their default (enabled) state, so newly-added engine
		// modules don't need a settings migration.
		for (const auto& [name, enabled] : src.ModuleEnabled) {
			Profiler::SetModuleEnabled(name, enabled);
		}
	}

	void ProfilerPanel::SaveSettingsToProject() {
		FunkeProject* project = ProjectManager::GetCurrentProject();
		if (!project) return;

		auto& dst = project->Profiler;
		dst.SamplingHz = m_SamplingHz;
		dst.TrackingSpan = m_TrackingSpan;
		dst.TrackInBackground = m_TrackInBackground;

		dst.ModuleEnabled.clear();
		for (const auto& m : Profiler::AllModules()) {
			if (!m.Enabled) {
				dst.ModuleEnabled.emplace_back(m.Name, false);
			}
		}

		project->Save();
	}

	namespace {
		// Display labels can differ from persisted profiler module keys.
		struct ModuleDisplay {
			const char* RegisteredName;
			const char* DisplayLabel;
			const char* Unit; // "ms", "MB", or "" for counts
		};

		// Category layout. Order here is the panel's display order.
		struct Category {
			const char* Header;
			std::vector<ModuleDisplay> Modules;
		};

		const std::vector<Category>& GetCategoryLayout() {
			static const std::vector<Category> kLayout = {
				{
					"CPU Usage",
					{
						{ "Rendering", "Rendering",  "ms" },
						{ "Scripts",   "Scripts",    "ms" },
						{ "Physics",   "Physics",    "ms" },
						{ "VSync",     "VSync",      "ms" },
						{ "Others",    "Others",     "ms" },
					}
				},
				{
					"Rendering",
					{
						{ "Batches",          "Batches Count",          "" },
						{ "Triangles",        "Triangles Count",        "" },
						{ "Vertices",         "Vertices Count",         "" },
						{ "Rendered Sprites", "Rendered Sprites Count", "" },
					}
				},
				{
					"GPU",
					{
						{ "GPU", "Sprite Pass GPU Time", "ms" },
					}
				},
				{
					"Renderer 3D (CPU)",
					{
						{ "Renderer3D.RenderScene", "Render Scene", "ms" },
						{ "Renderer3D.Cull", "Culling", "ms" },
						{ "Renderer3D.SkinningPose", "Skinning Pose", "ms" },
						{ "Renderer3D.SkinningFallback", "Skinning CPU Fallback", "ms" },
						{ "Renderer3D.SkinningDispatch", "Skinning Dispatch", "ms" },
						{ "Renderer3D.Shadows", "Shadows", "ms" },
						{ "Renderer3D.Sky", "Sky", "ms" },
						{ "Renderer3D.Particles", "Particles", "ms" },
					}
				},
				{
					"Memory",
					{
						{ "Total Memory",   "Working Set",       "MB" },
						{ "Texture Memory", "Texture Memory",    "MB" },
						{ "Entity Count",   "Entity Count",      "" },
					}
				},
				{
					"Audio",
					{
						{ "Playing Sources", "Playing Audio Sources", "" },
					}
				},
				{
					"Animation",
					{
						{ "Animator",             "Animator",               "ms" },
						{ "Animator Poses",       "Animator Poses",         "" },
						{ "SkinnedMeshAnimation", "Skinned Mesh Animation", "ms" },
						{ "Skinned Poses",        "Skinned Poses",          "" },
					}
				},
				{
					"Frame Breakdown",
					{
						{ "Layer.OnUpdate",      "Layers Update",       "ms" },
						{ "UpdateScenes",        "Scene Updates",       "ms" },
						{ "OnPreRenderScenes",   "Scene PreRender",     "ms" },
						{ "Layer.OnPreRender",   "Layers PreRender",    "ms" },
						{ "Renderer2D.Begin",    "Renderer2D Begin",    "ms" },
						{ "GuiRenderer.Begin",   "GuiRenderer Begin",   "ms" },
						{ "GizmoRenderer.Begin", "GizmoRenderer Begin", "ms" },
						{ "Renderer2D.End",      "Renderer2D End",      "ms" },
						{ "GuiRenderer.End",     "GuiRenderer End",     "ms" },
						{ "GizmoRenderer.End",   "GizmoRenderer End",   "ms" },
						{ "Renderer2D.Collect",  "  R2D: Collect",      "ms" },
						{ "Renderer2D.Sort",     "  R2D: Sort",         "ms" },
						{ "Renderer2D.Upload",   "  R2D: Upload",       "ms" },
						{ "Renderer2D.UploadSetup", "    Setup / flush", "ms" },
						{ "Renderer2D.Encode",   "    Encode",          "ms" },
						{ "Renderer2D.WriteBuffer", "    Queue writes", "ms" },
						{ "Renderer2D.UploadBytes", "    Bytes written", "B" },
						{ "Renderer2D.Submit",   "  R2D: Submit",       "ms" },
						{ "Layer.OnPostRender",  "Layers PostRender",   "ms" },
						{ "SwapBuffers",         "Swap Buffers",        "ms" },
						{ "GPU.SurfaceAcquire",  "Surface Acquire",     "ms" },
						{ "GPU.FrameSubmit",     "Frame Submit (CPU)",  "ms" },
						{ "GPU.SurfacePresent",  "Surface Present",     "ms" },
						{ "Screenshot.Capture",  "Screenshot Capture",  "ms" },
					}
				},
				{
					"Gate Diagnostics",
					{
						{ "Editor.HierarchyRebuild", "Editor Hierarchy Rebuild", "ms" },
						{ "TransformHierarchy",      "Transform Hierarchy",      "ms" },
						{ "UILayout",                "UI Layout",                "ms" },
						{ "UIEvent.Update",          "UI Event Update",          "ms" },
						{ "ParticleUpdate",          "Particle Update",          "ms" },
						{ "UIFocus",                 "UI Focus",                 "ms" },
						{ "ManagedSceneSystem",       "Managed SceneSystem",       "ms" },
						{ "UIEvent.RefResolve",      "  UIEvent: RefResolve",    "ms" },
						{ "UIEvent.HitTest",         "  UIEvent: HitTest",       "ms" },
						{ "UIEvent.Visuals",         "  UIEvent: Visuals",       "ms" },
						{ "UIEvent.Widgets",         "  UIEvent: Widgets",       "ms" },
					}
				}
			};
			return kLayout;
		}
	}

	void ProfilerPanel::RenderModuleRow(const std::string& moduleName) {
		// Public single-row entry point. Looks up the display info from
		// the category layout (so unit + label stay in sync with the
		// structured panel rendering). No-op for unknown names.
		for (const auto& cat : GetCategoryLayout()) {
			for (const auto& m : cat.Modules) {
				if (moduleName == m.RegisteredName) {
					RenderModuleRowImpl(m.RegisteredName, m.DisplayLabel, m.Unit);
					return;
				}
			}
		}
	}

	void ProfilerPanel::RenderModuleRowImpl(const char* registeredName,
		const char* displayLabel,
		const char* unit) {
		ProfilerModule* m = Profiler::Find(registeredName);
		if (!m) return;

		ImGui::PushID(registeredName);

		bool enabled = m->Enabled;
		if (ImGuiUtils::ToggleSwitch("##enable", &enabled)) {
			Profiler::SetModuleEnabled(registeredName, enabled);
			SaveSettingsToProject();
		}
		ImGui::SameLine();
		ImGui::AlignTextToFramePadding();

		// One-line label: "Display Label    Cur X UNIT    Avg Y    Min Z    Max W"
		// Counts (no unit) format as integers; ms/MB format with one decimal.
		const bool isCount = unit[0] == '\0';
		const char* unavailableReason = std::strcmp(registeredName, "GPU") == 0
			? GpuTimer::GetUnavailableReason() : nullptr;
		char valueLabel[256];
		if (unavailableReason) {
			std::snprintf(valueLabel, sizeof(valueLabel), "%-22s  Unavailable: %s", displayLabel, unavailableReason);
		}
		else if (m->Count == 0) {
			std::snprintf(valueLabel, sizeof(valueLabel), "%-22s  No samples", displayLabel);
		}
		else if (isCount) {
			std::snprintf(valueLabel, sizeof(valueLabel),
				"%-22s  Cur %.0f    Avg %.0f    Min %.0f    Max %.0f",
				displayLabel,
				m->CurrentValue, m->AvgValue, m->MinValue, m->MaxValue);
		}
		else {
			std::snprintf(valueLabel, sizeof(valueLabel),
				"%-22s  Cur %.1f %s    Avg %.1f    Min %.1f    Max %.1f",
				displayLabel,
				m->CurrentValue, unit,
				m->AvgValue, m->MinValue, m->MaxValue);
		}
		ImGui::TextUnformatted(valueLabel);

		// Scrolling line graph. PlotLines accepts a head offset, so we don't
		// need to unwrap the ring buffer. The profiler already tracks the
		// extrema, so ImGui can skip scanning the complete history for scale.
		if (m->Count > 0 && !unavailableReason) {
			const bool validRange = m->MinValue <= m->MaxValue;
			ImGui::PlotLines("##graph",
				m->Samples.data(),
				static_cast<int>(m->Count),
				static_cast<int>(m->Head + m->Samples.size() - m->Count) % static_cast<int>(m->Samples.size()),
				nullptr,
				validRange ? m->MinValue : FLT_MAX, validRange ? m->MaxValue : FLT_MAX,
				ImVec2(-1.0f, 40.0f));
		}
		else {
			ImGui::Dummy(ImVec2(-1.0f, 40.0f));
		}

		ImGui::Separator();
		ImGui::PopID();
	}

	void ProfilerPanel::Render(bool* pOpen) {
		FUNKE_PROFILE_SCOPE("Editor.ProfilerPanel");
		if (pOpen && !*pOpen) {
			// Panel is hidden — make sure collection drops out.
			Profiler::SetPanelVisible(false);
			return;
		}

		ImGuiImplWebGPU::SetNextWindowAsNativeDialog();
		EditorUI::NextWindowDefaultSize();
		const bool windowOpen = ImGui::Begin("Profiler", pOpen);
		// `windowOpen == false` means the window is collapsed (still the
		// chrome is being drawn, but the body is skipped). Either case
		// means we don't want module collection running.
		Profiler::SetPanelVisible(windowOpen);

		if (!windowOpen) {
			ImGui::End();
			return;
		}

		// First render after open: hydrate state from the project.
		if (!m_SettingsLoaded) {
			LoadSettingsFromProject();
			m_SettingsLoaded = true;
		}

		// Toolbar — controls that apply to all modules.
		bool dirty = false;
		EditorUI::BeginToolbar("##ProfilerToolbar");
		if (ImGuiUtils::Switch("Track in Background", &m_TrackInBackground)) {
			Profiler::SetBackgroundTracking(m_TrackInBackground);
			dirty = true;
		}
		EditorUI::ToolbarSeparator();
		ImGui::SetNextItemWidth(80.0f);
		if (ImGui::InputInt("Sampling Hz", &m_SamplingHz, 0, 0)) {
			m_SamplingHz = std::max(1, m_SamplingHz);
			Profiler::SetSamplingHz(m_SamplingHz);
			dirty = true;
		}
		EditorUI::ToolbarSeparator();
		ImGui::SetNextItemWidth(100.0f);
		if (ImGui::InputInt("Tracking Span", &m_TrackingSpan, 0, 0)) {
			m_TrackingSpan = std::max(8, m_TrackingSpan);
			Profiler::SetTrackingSpan(m_TrackingSpan);
			dirty = true;
		}
		EditorUI::EndToolbar();
		if (dirty) {
			SaveSettingsToProject();
		}

        if (EditorUI::SectionScope section{"Loading capture", false}) {
            bool enabled = LoadingDiagnostics::IsEnabled();
            if (ImGui::Checkbox("Capture every load step and frame", &enabled)) LoadingDiagnostics::SetEnabled(enabled);
            ImGui::SameLine();
            const bool reset = EditorUI::Button("Clear capture");
            if (reset) LoadingDiagnostics::Reset();
            static std::vector<LoadingPhaseStatistics> samples;
            static auto next = std::chrono::steady_clock::time_point{};
            const auto now = std::chrono::steady_clock::now();
            if (reset || now >= next) { samples = LoadingDiagnostics::Snapshot(); next = now + std::chrono::milliseconds(500); }
            ImGui::TextWrapped("CPU wall time; texture transfer and mip timings include submission, not GPU execution. P95/P99 use the last 4096 calls per phase; maximum and counts cover the whole capture. Frame.Interval includes all frame work.");
            if (EditorUI::Button("Copy capture CSV")) {
                ImGui::SetClipboardText(LoadingDiagnostics::StatisticsCsv().c_str());
            }
            if (ImGui::BeginTable("Load phases", 7, ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollX)) {
                for (const char* label : { "Phase", "Calls", "P95 ms", "P99 ms", "Max ms", "Budget ms", "Over budget" }) ImGui::TableSetupColumn(label);
                ImGui::TableHeadersRow();
                for (const auto& s : samples) {
                    ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextUnformatted(s.Name.c_str());
                    ImGui::TableNextColumn(); ImGui::Text("%llu", static_cast<unsigned long long>(s.Calls));
                    ImGui::TableNextColumn(); ImGui::Text("%.3f", s.P95Ms);
                    ImGui::TableNextColumn(); ImGui::Text("%.3f", s.P99Ms);
                    ImGui::TableNextColumn(); ImGui::Text("%.3f", s.MaxMs);
                    ImGui::TableNextColumn(); if (s.LastBudgetMs >= 0) ImGui::Text("%.3f", s.LastBudgetMs); else ImGui::TextUnformatted("-");
                    ImGui::TableNextColumn(); ImGui::Text("%llu", static_cast<unsigned long long>(s.OverBudget));
                }
                ImGui::EndTable();
            }
        }

		for (const auto& category : GetCategoryLayout()) {
			if (EditorUI::SectionScope section{category.Header, true}) {
				ImGui::Indent();
				for (const auto& mod : category.Modules) {
					RenderModuleRowImpl(mod.RegisteredName, mod.DisplayLabel, mod.Unit);
				}
				if (std::strcmp(category.Header, "Memory") == 0) {
					const auto gpuMemoryMb = GpuTimer::QueryGpuMemoryMb();
					if (gpuMemoryMb < 0) {
						ImGui::TextDisabled("GPU Memory              Unavailable");
						EditorUI::Tooltip("GPU memory usage is not exposed by this graphics backend.");
					}
					else {
						ImGui::Text("GPU Memory              %lld MB", gpuMemoryMb);
					}
				}
				ImGui::Unindent();
			}
		}

		ImGui::End();
	}

#else // !FUNKE_PROFILER_ENABLED — stub so menu item still resolves

	void ProfilerPanel::Initialize() {}
	void ProfilerPanel::Shutdown()   {}
	void ProfilerPanel::RenderModuleRow(const std::string&) {}
	void ProfilerPanel::LoadSettingsFromProject() {}
	void ProfilerPanel::SaveSettingsToProject()   {}

	void ProfilerPanel::Render(bool* pOpen) {
		if (pOpen && !*pOpen) return;
		ImGui::SetNextWindowSize(ImVec2(360, 90), ImGuiCond_FirstUseEver);
		ImGuiImplWebGPU::SetNextWindowAsNativeDialog();
		if (ImGui::Begin("Profiler", pOpen)) {
			EditorUI::EmptyState("Profiler is disabled in this build.", "Rebuild without --no-profiler to enable.");
		}
		ImGui::End();
	}

#endif

} // namespace Funke
