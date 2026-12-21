#include "ToolWidgets.hpp"
#include "Core/Application.hpp"
#include "Core/Window.hpp"
#include "Diagnostics/LoadingDiagnostics.hpp"
#include "Gui/ProfilerLayout.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Profiling/Profiler.hpp"
#include "Project/FunkeProject.hpp"
#include "Project/ProjectManager.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>

namespace Funke::UIEditor {
	namespace {
		using namespace Funke::UI;
		using ProfilerLayout::ModuleDisplay;
		enum : Key {
			Viewport = k_ProfilerFirst, Root, Toolbar, Category, State, CaptureTab, Settings, Background, RateLabel, Rate, SpanLabel,
			Span, Modules, Capture, Clear, Copy, Hint, Memory, Empty, FirstModule = k_ProfilerFirst + 100,
			FirstPhase = k_ProfilerFirst + 10000
		};

		std::string Number(double value, int decimals = 2) {
			char buffer[64];
			std::snprintf(buffer, sizeof(buffer), "%.*f", decimals, value);
			return buffer;
		}

		// Traverse the ring oldest first. Preserve spikes even when many samples land in the same column.
		std::string Plot(const ProfilerModule& module, float width) {
			if (!module.Count || width <= 4) return {};
			const size_t count = module.Count, capacity = module.Samples.size();
			const size_t start = (module.Head + capacity - count) % capacity;
			const float range = module.MaxValue - module.MinValue;
			const size_t columns = std::min(count, size_t(std::min(320.f, width)));
			std::string path;
			auto point = [&](size_t i, float value) {
				const float y = range > 0 ? (module.MaxValue - value) / range : .5f;
				if (!std::isfinite(y)) return;
				path += path.empty() ? 'M' : 'L';
				path += std::to_string(int(2 + (width - 4) * float(i) / float(std::max<size_t>(1, count - 1))));
				path += ' ';
				path += std::to_string(int(4 + 35 * std::clamp(y, 0.f, 1.f)));
			};
			for (size_t c = 0; c < columns; ++c) {
				const size_t first = c * count / columns, end = (c + 1) * count / columns;
				auto sample = [&](size_t i) { return module.Samples[(start + i) % capacity]; };
				size_t low = first, high = first;
				for (size_t i = first + 1; i < end; ++i) {
					if (sample(i) < sample(low)) low = i;
					if (sample(i) > sample(high)) high = i;
				}
				if (high < low) std::swap(low, high);
				point(low, sample(low));
				if (high != low) point(high, sample(high));
			}
			if (count == 1) point(1, module.CurrentValue);
			return path;
		}

		class ProfilerPanel final : public Panel {
		public:
			explicit ProfilerPanel(ShellHost& host) : Panel(host) {
				if (const auto* project = ProjectManager::GetCurrentProject()) {
					const auto& config = project->Profiler;
					m_Background = config.TrackInBackground;
					m_Hz = std::clamp(config.SamplingHz, 1, 1000);
					m_Span = std::clamp(config.TrackingSpan, 8, 16384);
					Profiler::SetBackgroundTracking(m_Background);
					Profiler::SetSamplingHz(m_Hz);
					if (Profiler::GetTrackingSpan() != m_Span) Profiler::SetTrackingSpan(m_Span);
					for (const auto& [name, enabled] : config.ModuleEnabled) Profiler::SetModuleEnabled(name, enabled);
				}
			}

			~ProfilerPanel() override {
				Profiler::SetPanelVisible(false);
				if (m_StartedCapture) LoadingDiagnostics::SetEnabled(false);
			}

			void Update(Document& doc, float dt) override {
				const bool visible = m_Host.IsPanelShown("Profiler");
				if (visible != m_Visible) {
					m_Visible = visible;
					Profiler::SetPanelVisible(visible);
					m_Timer = 0;
				}
				if (!visible || (m_Timer -= dt) > 0) return;
				m_Timer = m_Loading ? .5f : .1f;
				if (m_Loading) {
					if (LoadingDiagnostics::IsEnabled()) m_Host.Invalidate();
					return;
				}
				Profiler::AllModules(m_Modules);
				doc.SetText(State, Status());
				if (m_ModuleIds.size() != Layout().size()) return;
				for (size_t i = 0; i < m_ModuleIds.size(); ++i) {
					const size_t index = m_ModuleIds[i];
					if (index >= m_Modules.size()) continue;
					const auto& module = m_Modules[index];
					const Key id = FirstModule + i * 10;
					doc.SetText(id + 3, Stats(module, Layout()[i].Unit));
					Rect bounds{};
					if (doc.GetBounds(id + 5, bounds)) doc.SetText(id + 5, Plot(module, bounds.Width));
				}
				if (m_Memory) doc.SetText(Memory, MemoryStatus());
			}

			void Build(WidgetTree& tree, Key content) override {
				const auto& p = m_Host.Palette();
				ToolWidgets ui{ tree, p };
				ui.Workspace(Viewport, Root, content);
				ui.Group(Toolbar, Root, Kind::Row, 30, 12);
				std::string choices = "Overview";
				for (const auto& category : ProfilerLayout::GetCategoryLayout()) choices += std::string("\n") + category.Header;
				auto drop = MakeWidget(Category, Toolbar, Kind::Dropdown);
				drop.Accent = p.Accent;
				drop.Width = 178;
				drop.Value = float(m_Category);
				drop.FontSize = 14;
				drop.Foreground = p.Text;
				drop.Background = p.Surface;
				drop.Padding = 8;
				drop.Radius = p.IsPill() ? 15.f : 6.f;
				if (m_Loading) drop.Options = Disabled;
				tree.Add(drop, choices, "Module group", "Choose which profiler modules to display");
				ui.Label(State, Toolbar, Status(), p.MutedText);
				ui.Button(CaptureTab, Toolbar, m_Loading ? "Back to modules" : "Loading capture", 136,
					m_Loading ? "Return to the live graphs" : "Inspect load steps and frame timing", true, m_Loading);
				if (m_Loading) { BuildCapture(ui); return; }
#ifndef FUNKE_PROFILER_ENABLED
				BuildEmptyState(tree, Empty, Root, p, Kit::Icons::Info, "Profiler disabled", "Build the editor with profiler support to collect samples.");
#else
				ui.Group(Settings, Root, Kind::Row, 30, 10);
				ui.Check(Background, Settings, "Track in background", m_Background, 170, "Keep sampling in Play mode when the Profiler is hidden");
				ui.Label(RateLabel, Settings, "Sampling Hz", p.MutedText, -1);
				ui.Field(Rate, Settings, m_Editing == Rate ? m_Draft : std::to_string(m_Hz), "Hz", 68, false, true);
				ui.Label(SpanLabel, Settings, "Tracking span", p.MutedText, -1);
				ui.Field(Span, Settings, m_Editing == Span ? m_Draft : std::to_string(m_Span), "Samples", 84, false, true);
				ui.Group(Modules, Root, Kind::Scroll, 0, 8);
				if (m_Modules.empty()) Profiler::AllModules(m_Modules);
				m_ModuleIds.clear();
				for (const auto& entry : Layout()) {
					const auto it = std::find_if(m_Modules.begin(), m_Modules.end(), [&](const auto& module) { return module.Name == entry.RegisteredName; });
					const Key id = FirstModule + m_ModuleIds.size() * 10;
					m_ModuleIds.push_back(size_t(it - m_Modules.begin()));
					if (it == m_Modules.end()) continue;
					ui.Group(id, Modules, Kind::Column, 72, 4);
					ui.Group(id + 1, id, Kind::Row, 24);
					ui.Check(id + 2, id + 1, entry.DisplayLabel, it->Enabled, 205, it->Enabled ? "Disable this module and clear its history" : "Enable this module");
					ui.Label(id + 3, id + 1, Stats(*it, entry.Unit), p.MutedText);
					auto bg = MakeWidget(id + 4, id, Kind::Stack);
					bg.Background = Kit::Fade(p.MutedText, 0x11);
					bg.Radius = 6;
					bg.Height = 44;
					tree.Add(bg);
					auto graph = MakeWidget(id + 5, id + 4, Kind::Path);
					graph.Options = ExcludeSemantics;
					graph.BorderWidth = 1.6f;
					graph.BorderColor = p.Accent;
					Rect bounds{};
					m_Host.Context().GetDocument()->GetBounds(graph.Id, bounds);
					tree.Add(graph, Plot(*it, bounds.Width));
				}
				m_Memory = m_Category && std::string_view(ProfilerLayout::GetCategoryLayout()[m_Category - 1].Header) == "Memory";
				if (m_Memory) ui.Label(Memory, Modules, MemoryStatus(), p.MutedText);
#endif
			}

			bool HandleEvent(Document& doc, const UI::Event& e) override {
				if (e.Id < Root || e.Id >= k_StringsFirst) return false;
				if (e.Type == UI::EventType::Change) {
					if (e.Id == Category) {
						if (e.Value >= 0 && e.Value <= float(ProfilerLayout::GetCategoryLayout().size())) m_Category = size_t(e.Value);
						doc.SetScroll(Modules, 0);
					} else if (e.Id == Background) {
						m_Background = e.Value > .5f;
						Profiler::SetBackgroundTracking(m_Background);
						SaveSettings();
					} else if (e.Id == Capture) {
						m_StartedCapture = e.Value > .5f;
						LoadingDiagnostics::SetEnabled(m_StartedCapture);
					} else if (e.Id >= FirstModule && (e.Id - FirstModule) / 10 < m_ModuleIds.size()) {
						const size_t index = m_ModuleIds[(e.Id - FirstModule) / 10];
						if (index >= m_Modules.size()) return false;
						auto& module = m_Modules[index];
						Profiler::SetModuleEnabled(module.Name, e.Value > .5f);
						Profiler::AllModules(m_Modules);
						SaveSettings();
					} else return false;
				} else if (e.Id == Rate || e.Id == Span) {
					if (e.Type == UI::EventType::Edited) {
						std::string_view text;
						if (!doc.GetText(e.Id, text)) return false;
						// Other controls can rebuild the shell while this field still has the caret.
						m_Draft = text;
						m_Editing = e.Id;
						return true;
					}
					if (m_Editing != e.Id || (e.Type != UI::EventType::Blur && e.Type != UI::EventType::Submitted)) return false;
					m_Editing = 0;
					const std::string_view text = m_Draft;
					int value = 0;
					const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
					int& setting = e.Id == Rate ? m_Hz : m_Span;
					if (error == std::errc{} && end == text.data() + text.size()) {
						value = e.Id == Rate ? std::clamp(value, 1, 1000) : std::clamp(value, 8, 16384);
						if (setting != value) {
							setting = value;
							if (e.Id == Rate) Profiler::SetSamplingHz(value);
							else Profiler::SetTrackingSpan(value);
							SaveSettings();
						}
					}
					doc.SetText(e.Id, std::to_string(setting));
				} else if (e.Type == UI::EventType::Click) {
					if (e.Id == CaptureTab) m_Loading = !m_Loading;
					else if (e.Id == Clear) LoadingDiagnostics::Reset();
					else if (e.Id == Copy) {
						if (auto* window = Application::GetWindow()) {
							window->SetClipboardString(LoadingDiagnostics::StatisticsCsv());
							m_Host.ShowStatus("Copied loading statistics as CSV");
						}
					} else return false;
				} else return false;
				m_Timer = 0;
				m_Host.Invalidate();
				return true;
			}

			void ListParts(std::vector<std::pair<std::string, Key>>& parts) override {
				parts.emplace_back("profiler:category", Category);
				parts.emplace_back("profiler:background", Background);
				parts.emplace_back("profiler:rate", Rate);
				parts.emplace_back("profiler:span", Span);
				parts.emplace_back("profiler:loading", CaptureTab);
				parts.emplace_back("profiler:capture", Capture);
				parts.emplace_back("profiler:clear", Clear);
				parts.emplace_back("profiler:copy", Copy);
			}

		private:
			const std::vector<ModuleDisplay>& Layout() const {
				static const std::vector<ModuleDisplay> overview{
					{"Frame Time", "Frame time", "ms"}, {"Rendering", "Rendering", "ms"}, {"Scripts", "Scripts", "ms"},
					{"Physics", "Physics", "ms"}, {"Total Memory", "Working set", "MB"}, {"Entity Count", "Entities", ""}
				};
				return m_Category ? ProfilerLayout::GetCategoryLayout()[m_Category - 1].Modules : overview;
			}

			std::string Status() const {
				if (m_Loading) return LoadingDiagnostics::IsEnabled() ? "Capturing load steps and frames" : "Capture stopped";
				if (!m_Host.Context().IsPlaying()) return "Enter Play mode to collect samples";
				return Profiler::IsCollecting() ? "Recording   ·   " + std::to_string(m_Hz) + " Hz" : "Paused";
			}

			static std::string Stats(const ProfilerModule& m, std::string_view unit) {
				if (!m.Enabled) return "Disabled";
				if (m.Name == "GPU") if (const char* reason = GpuTimer::GetUnavailableReason()) return reason;
				if (!m.Count) return "No samples";
				const int precision = unit.empty() || unit == "B" ? 0 : 2;
				return Number(m.CurrentValue, precision) + " " + std::string(unit) + "      Avg  " + Number(m.AvgValue, precision)
					+ "      Min  " + Number(m.MinValue, precision) + "      Max  " + Number(m.MaxValue, precision);
			}

			static std::string MemoryStatus() {
				const auto mb = GpuTimer::QueryGpuMemoryMb();
				return mb < 0 ? "GPU memory unavailable" : "GPU memory    " + std::to_string(mb) + " MB";
			}

			void SaveSettings() {
				auto* project = ProjectManager::GetCurrentProject();
				if (!project) return;
				auto& config = project->Profiler;
				config.TrackInBackground = m_Background;
				config.SamplingHz = m_Hz;
				config.TrackingSpan = m_Span;
				config.ModuleEnabled.clear();
				for (const auto& m : m_Modules) if (!m.Enabled) config.ModuleEnabled.emplace_back(m.Name, false);
				if (!project->Save()) m_Host.ShowStatus("Could not save profiler settings", StatusTone::Error);
			}

			void BuildCapture(ToolWidgets& ui) {
				const auto& p = ui.Colors;
				ui.Group(Settings, Root, Kind::Row, 30);
				ui.Check(Capture, Settings, "Capture load steps and frames", LoadingDiagnostics::IsEnabled(), 0, "Record CPU wall time for load steps and frames, even outside Play mode");
				ui.Button(Clear, Settings, "Clear", 70, "Clear the captured loading statistics");
				ui.Button(Copy, Settings, "Copy CSV", 92, "Copy loading statistics to the clipboard as CSV");
				ui.Label(Hint, Root, "CPU wall time in milliseconds. Percentiles cover the last 4,096 calls per phase.", p.MutedText, 0, 14, true);
				ui.Group(Modules, Root, Kind::Scroll, 0, 4);
				Key id = FirstPhase;
				auto row = [&](std::string_view name, const std::array<std::string, 6>& values, bool warning) {
					const Key parent = id++;
					ui.Group(parent, Modules, Kind::Row, 26, 6);
					ui.Label(id++, parent, name, parent == FirstPhase ? p.MutedText : p.Text);
					for (size_t i = 0; i < values.size(); ++i)
						ui.Label(id++, parent, values[i], i == 5 && warning ? p.Warning : p.MutedText, i == 5 ? 90.f : 66.f);
				};
				row("Phase", { "Calls", "P95", "P99", "Max", "Budget", "Over budget" }, false);
				for (const auto& s : LoadingDiagnostics::Snapshot())
					row(s.Name, { std::to_string(s.Calls), Number(s.P95Ms, 3), Number(s.P99Ms, 3), Number(s.MaxMs, 3),
						s.LastBudgetMs < 0 ? "—" : Number(s.LastBudgetMs, 3), std::to_string(s.OverBudget) }, s.OverBudget > 0);
			}

			bool m_Background = false, m_Visible = false, m_Loading = false, m_StartedCapture = false, m_Memory = false;
			Key m_Editing = 0;
			std::string m_Draft;
			int m_Hz = 60, m_Span = 200;
			size_t m_Category = 0;
			float m_Timer = 0;
			std::vector<ProfilerModule> m_Modules;
			std::vector<size_t> m_ModuleIds;
		};
	}

	std::unique_ptr<Panel> CreateProfilerPanel(ShellHost& host) { return std::make_unique<ProfilerPanel>(host); }
}
