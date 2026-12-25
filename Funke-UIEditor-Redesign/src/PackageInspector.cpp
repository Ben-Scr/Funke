#include "Gui/ImGuiFonts.hpp"
#include "PackageInspector.hpp"
#include "EditorContext.hpp"
#include "Core/Application.hpp"
#include "Core/Platform.hpp"
#include "Core/Window.hpp"
#include "Editor/PackageAutoRebuildTask.hpp"
#include "Gui/ImGuiContextSetup.hpp"
#include "Project/ProjectManager.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/SceneManager.hpp"
#include "Serialization/Path.hpp"

#include <imgui.h>
#include <FunkeUIKit.hpp>
#include <algorithm>
#include <utility>

namespace Funke::UIEditor {
	namespace {
		namespace Backend = EditorRuntime::ImGuiContextSetup;
		namespace Rebuild = PackageAutoRebuildTask;

		struct Inspection {
			EditorContext* Context = nullptr;
			Scene* Owner = nullptr;
			uint32_t TypeId = 0;
			std::vector<EntityHandle> Handles;
			std::unique_ptr<StructureEditRecorder> Undo;
			std::function<bool()> Valid;
			std::function<void()> Closed;
			bool Available() const { return Valid ? Valid() : Context->GetEditedScene() == Owner; }
		};
		Inspection s_Edit;

		bool DrawInspector() {
			if (!s_Edit.Available()) return false;
			const auto* info = SceneManager::GetComponentRegistry().GetByTypeId(s_Edit.TypeId);
			if (!info || !info->IsModuleActive() || !info->drawInspector) return false;
			std::vector<Entity> targets;
			for (auto handle : s_Edit.Handles) {
				if (!s_Edit.Owner->IsValid(handle)) return false;
				auto entity = s_Edit.Owner->GetEntity(handle);
				if (info->has && !info->has(entity)) return false;
				targets.push_back(entity);
			}
			auto& io = ImGui::GetIO();
			ImGui::SetNextWindowPos({ io.DisplaySize.x / 2, io.DisplaySize.y / 2 }, ImGuiCond_Appearing, { .5f, .5f });
			ImGui::SetNextWindowSize({ std::min(560.f, io.DisplaySize.x * .85f), io.DisplaySize.y * .6f }, ImGuiCond_Appearing);
			ImGui::GetBackgroundDrawList()->AddRectFilled({ 0, 0 }, io.DisplaySize, IM_COL32(0, 0, 0, 90));
			bool open = true;
			if (ImGui::Begin((info->displayName + "###PackageInspector").c_str(), &open, ImGuiWindowFlags_NoCollapse)) {
				ImGui::BeginChild("Fields", { 0, -ImGui::GetFrameHeightWithSpacing() });
				info->drawInspector(targets);
				ImGui::EndChild();
				if (ImGui::Button("Close", { 96, 0 }) || ImGui::IsKeyPressed(ImGuiKey_Escape)) open = false;
			}
			ImGui::End();
			return open;
		}

		bool s_FailureShown = false;

		void DrawRebuildFailure() {
			const Rebuild::Failure* failure = Rebuild::GetFailure();
			if (!failure) { s_FailureShown = false; return; }
			if (!std::exchange(s_FailureShown, true)) {
				ImGui::SetNextWindowFocus();
				ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
			}
			ImGui::SetNextWindowSizeConstraints(ImVec2(420.0f, 0.0f), ImVec2(900.0f, 600.0f));
			bool open = true;
			if (ImGui::Begin("Package rebuild failed", &open, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings
				| ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse)) {
				ImGui::TextWrapped(failure->Repeated
					? "%s could not be rebuilt for this engine the last time, and nothing changed since. The project is open without them."
					: "%s could not be rebuilt for this engine. The project is open without them.", failure->Names.c_str());
				if (!failure->Errors.empty()) {
					ImGui::Spacing();
					ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.45f, 0.4f, 1.0f));
					for (const std::string& line : failure->Errors) ImGui::TextWrapped("%s", line.c_str());
					ImGui::PopStyleColor();
				}
				ImGui::Spacing();
				ImGui::TextDisabled("Log: %s", failure->LogPath.c_str());
				const std::string command = "funke package build --project \"" + failure->ProjectRoot + "\"";
				ImGui::TextDisabled("Fix the error, then reopen the project or run: %s", command.c_str());
				ImGui::Spacing();
				if (!failure->LogPath.empty() && ImGui::Button("Open Log")) Platform::OpenPath(Path::FromUtf8(failure->LogPath));
				ImGui::SameLine();
				if (ImGui::Button("Copy Command")) ImGui::SetClipboardText(command.c_str());
				ImGui::SameLine();
				if (ImGui::Button("Close")) open = false;
			}
			ImGui::End();
			if (!open) Rebuild::DismissFailure();
		}
	}

	void PackageInspector::Open(EditorContext& context, const ComponentInfo& info, const std::vector<Entity>& targets) {
		if (Active() || targets.empty() || !info.drawInspector || !info.IsModuleActive() || context.NeedsHistoryRecovery()) return;
		context.GetAnimationPreview().EndFrame();
		Inspection edit;
		edit.Context = &context;
		edit.Owner = context.GetEditedScene();
		edit.TypeId = info.typeIdU32;
		for (const auto& target : targets) edit.Handles.push_back(target.GetHandle());
		if (!context.IsPlaying()) {
			try {
				edit.Undo = std::make_unique<StructureEditRecorder>(*edit.Owner, edit.Handles, "Edit " + info.displayName);
			} catch (const std::exception& e) {
				FNK_CORE_WARN_TAG("UIEditor", "Could not capture package inspector undo: {}", e.what());
			}
		}
		s_Edit = std::move(edit);
	}

	void PackageInspector::Open(EditorContext& context, const ComponentInfo& info, Entity& target, std::function<bool()> valid, std::function<void()> closed) {
		if (Active() || !target.IsValid() || !info.drawInspector || !info.IsModuleActive()) return;
		Inspection edit;
		edit.Context = &context;
		edit.Owner = target.GetScene();
		edit.TypeId = info.typeIdU32;
		edit.Handles = { target.GetHandle() };
		edit.Valid = std::move(valid);
		edit.Closed = std::move(closed);
		s_Edit = std::move(edit);
	}

	bool PackageInspector::Active() { return s_Edit.Context || Rebuild::GetFailure() != nullptr; }

	void PackageInspector::Close() {
		Rebuild::DismissFailure();
		Inspection edit = std::exchange(s_Edit, {});
		if (!edit.Context || !edit.Available()) return;
		if (edit.Closed) { edit.Closed(); return; }
		if (edit.Context->IsPlaying()) return;
		if (edit.Undo) {
			try {
				std::erase_if(edit.Handles, [&](EntityHandle h) { return !edit.Owner->IsValid(h); });
				if (auto command = edit.Undo->Finish(*edit.Owner, edit.Handles)) edit.Context->Record(std::move(command));
				return;
			} catch (const std::exception& e) {
				FNK_CORE_WARN_TAG("UIEditor", "Could not record package inspector undo: {}", e.what());
			}
		}
		edit.Context->MarkSceneChanged();
	}

	void PackageInspector::ApplyPalette(const UI::Kit::Palette& palette) {
		if (!ImGui::GetCurrentContext()) return;
		auto color = [](uint32_t c) {
			return ImVec4((c >> 24) / 255.f, ((c >> 16) & 255) / 255.f, ((c >> 8) & 255) / 255.f, (c & 255) / 255.f);
		};
		if (palette.IsDark) ImGui::StyleColorsDark();
		else ImGui::StyleColorsLight();
		auto* colors = ImGui::GetStyle().Colors;
		colors[ImGuiCol_Text] = color(palette.Text);
		colors[ImGuiCol_TextDisabled] = color(palette.MutedText);
		colors[ImGuiCol_WindowBg] = color(palette.Panel);
		colors[ImGuiCol_PopupBg] = color(palette.Popup);
		colors[ImGuiCol_Border] = color(palette.Border);
		colors[ImGuiCol_TitleBg] = colors[ImGuiCol_TitleBgActive] = color(palette.Background);
		colors[ImGuiCol_FrameBg] = colors[ImGuiCol_Button] = color(palette.Surface);
		colors[ImGuiCol_Header] = colors[ImGuiCol_ButtonHovered] = colors[ImGuiCol_FrameBgHovered] = color(palette.Highlight);
		colors[ImGuiCol_CheckMark] = colors[ImGuiCol_SliderGrab] = colors[ImGuiCol_PlotHistogram] =
			colors[ImGuiCol_ButtonActive] = color(palette.Accent);
	}

	void PackageInspector::OnAttach(Application&) {
		IMGUI_CHECKVERSION();
		ImGui::CreateContext();
		ImGui::GetIO().IniFilename = nullptr;
		ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
		const auto scale = Backend::CaptureDpiScale(Application::GetWindow()->GetNativeWindow());
		LoadFunkeImGuiFont(ImGui::GetIO(), scale);
		auto& style = ImGui::GetStyle();
		style.WindowPadding = { 12, 12 };
		style.FramePadding = { 8, 5 };
		style.FrameRounding = 5;
		style.WindowRounding = 8;
		style.ScaleAllSizes(scale);
		ApplyPalette(UI::Kit::Palette::FunkeEditorDark());
		Backend::PublishImGuiContextToPackages();
		Backend::InitBackends(Application::GetWindow()->GetNativeWindow());
		if (auto* project = ProjectManager::GetCurrentProject()) Rebuild::Begin(*project);
		m_Waiting = Rebuild::Pending();
		if (m_Waiting) Application::SignalSplashAttached();
	}

	void PackageInspector::OnUpdate(Application&, float) {
		if (m_Waiting && !Rebuild::HoldsStartup()) {
			m_Waiting = false;
			Application::SignalSplashDetached();
		}
	}

	void PackageInspector::OnPreRender(Application&) {
		if (!m_Waiting && !Active()) {
			ImGui::GetIO().ClearEventsQueue();
			return;
		}
		Backend::NewFrame();
		m_Frame = true;
		if (m_Waiting) {
			const auto size = ImGui::GetIO().DisplaySize;
			ImGui::SetNextWindowPos({ size.x / 2, size.y / 2 }, ImGuiCond_Always, { .5f, .5f });
			ImGui::SetNextWindowSize({ 480, 0 });
			ImGui::Begin("Rebuilding native packages", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoCollapse);
			ImGui::TextWrapped("%s", Rebuild::GetStatusText().c_str());
			ImGui::ProgressBar(Rebuild::GetProgress());
			ImGui::End();
		}
		else if (s_Edit.Context && !DrawInspector()) Close();
		DrawRebuildFailure();
	}

	void PackageInspector::OnPostRender(Application&) {
		if (std::exchange(m_Frame, false)) Backend::RenderAndPresent();
	}

	void PackageInspector::OnDetach(Application&) {
		Rebuild::Shutdown();
		Close();
		Backend::ShutdownBackends();
	}
}
