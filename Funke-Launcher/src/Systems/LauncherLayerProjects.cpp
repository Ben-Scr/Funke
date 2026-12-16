#include "Systems/LauncherLayer.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Gui/ViewportTooltip.hpp"
#include "Gui/LauncherUI.hpp"
#include "Gui/ImGuiDialog.hpp"
#include "Localization/Localization.hpp"
#include "Core/Log.hpp"
#include "Serialization/Path.hpp"
#include "Core/Platform.hpp"
#include "Utils/LocalTime.hpp"
#include "Utils/StringHelper.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <limits>
#include <sstream>

namespace Funke {
	using namespace LauncherUI;

	static void AddSaturating(std::uintmax_t& total, std::uintmax_t value) {
		const std::uintmax_t maxValue = std::numeric_limits<std::uintmax_t>::max();
		total = value > maxValue - total ? maxValue : total + value;
	}

	static std::uintmax_t CalculateProjectDirectorySize(const std::filesystem::path& root, std::string& errorMessage, const OwnedTask::StopToken& stop) {
		std::error_code ec;
		if (!std::filesystem::exists(root, ec) || ec) {
			errorMessage = ec ? ec.message() : "Project folder not found.";
			return 0;
		}

		if (!std::filesystem::is_directory(root, ec) || ec) {
			errorMessage = ec ? ec.message() : "Project path is not a folder.";
			return 0;
		}

		std::uintmax_t total = 0;
		std::vector<std::filesystem::path> pendingDirectories;
		pendingDirectories.push_back(root);

		while (!pendingDirectories.empty() && !stop.stop_requested()) {
			std::filesystem::path current = std::move(pendingDirectories.back());
			pendingDirectories.pop_back();

			ec.clear();
			std::filesystem::directory_iterator it(
				current,
				std::filesystem::directory_options::skip_permission_denied,
				ec);
			if (ec) {
				if (current == root) {
					errorMessage = ec.message();
					return 0;
				}
				continue;
			}

			const std::filesystem::directory_iterator end;
			while (it != end && !stop.stop_requested()) {
				const std::filesystem::directory_entry& entry = *it;

				std::error_code entryError;
				if (entry.is_symlink(entryError) && !entryError) {
					// Avoid counting linked directories outside the project or following cycles.
				}
				else {
					entryError.clear();
					if (entry.is_directory(entryError) && !entryError) {
						pendingDirectories.push_back(entry.path());
					}
					else {
						entryError.clear();
						if (entry.is_regular_file(entryError) && !entryError) {
							entryError.clear();
							const std::uintmax_t fileSize = entry.file_size(entryError);
							if (!entryError) {
								AddSaturating(total, fileSize);
							}
						}
					}
				}

				ec.clear();
				it.increment(ec);
				if (ec) {
					break;
				}
			}
		}

		return total;
	}

	// Unix seconds the project folder was created; 0 when it can't be read.
	static std::int64_t ProjectCreatedAtUnix(const std::string& projectPath) {
#ifdef FNK_PLATFORM_WINDOWS
		WIN32_FILE_ATTRIBUTE_DATA data{};
		if (!GetFileAttributesExW(Path::FromUtf8(projectPath).c_str(), GetFileExInfoStandard, &data)) return 0;
		ULARGE_INTEGER ticks{};
		ticks.LowPart = data.ftCreationTime.dwLowDateTime;
		ticks.HighPart = data.ftCreationTime.dwHighDateTime;
		// FILETIME counts 100 ns steps from 1601; shift to the Unix epoch.
		constexpr std::uint64_t k_UnixEpochTicks = 116444736000000000ULL;
		return ticks.QuadPart > k_UnixEpochTicks ? static_cast<std::int64_t>((ticks.QuadPart - k_UnixEpochTicks) / 10000000ULL) : 0;
#else
		// No portable birth time; the folder's modification time is the closest stand-in.
		std::error_code ec;
		const auto fileTime = std::filesystem::last_write_time(Path::FromUtf8(projectPath), ec);
		if (ec) return 0;
		return std::chrono::duration_cast<std::chrono::seconds>(
			std::chrono::file_clock::to_sys(fileTime).time_since_epoch()).count();
#endif
	}

#if defined(FNK_PLATFORM_MACOS)
	static constexpr const char* k_RevealKey = "launcher.context.reveal_in_finder";
#elif defined(FNK_PLATFORM_LINUX)
	static constexpr const char* k_RevealKey = "launcher.context.show_in_file_manager";
#else
	static constexpr const char* k_RevealKey = "launcher.context.open_in_explorer";
#endif

	void LauncherLayer::RenderMyProjectsTab() {
		const LauncherPalette pal = GetLauncherPalette();
		const ImGuiStyle& style = ImGui::GetStyle();
		const float em = ImGui::GetFontSize();
		const float startX = ImGui::GetCursorPosX();
		const float availW = ImGui::GetContentRegionAvail().x;

		// Header: title + count, primary actions right-aligned.
		const size_t projectCount = m_Registry.GetProjects().size();
		const std::string countText = projectCount == 1
			? FNK_TR("launcher.projects.count_one")
			: Localization::Format("launcher.projects.count", std::to_string(projectCount));
		const float headerTop = ImGui::GetCursorPosY();
		const float headerH = PageHeader(FNK_TR("launcher.nav.projects"), countText);
		const float headerBottom = ImGui::GetCursorPosY();

		const std::string newLabel = FNK_TR("launcher.action.new_blank");
		const std::string openLabel = FNK_TR("launcher.action.open_existing");
		const float buttonH = std::round(ImGui::GetFrameHeight() + em * 0.35f);
		const float newW = IconButtonWidth(newLabel);
		const float openW = IconButtonWidth(openLabel);
		ImGui::SetCursorPos(ImVec2(startX + availW - newW - openW - style.ItemSpacing.x,
			headerTop + std::max(0.0f, (headerH - buttonH) * 0.5f)));
		if (Icons::ButtonWithIcon(Icons::Type::OpenFolder, openLabel.c_str(), ImVec2(openW, buttonH), true)) {
			BrowseForExistingProject();
		}
		if (ImGui::IsItemHovered()) {
			EditorRuntime::ShowTooltip(FNK_TR("launcher.action.open_existing_tooltip").c_str());
		}
		ImGui::SameLine();
		if (AccentButtonWithIcon(Icons::Type::Plus, newLabel, ImVec2(newW, buttonH))) {
			BeginCreateProject();
		}

		ImGui::SetCursorPos(ImVec2(startX, headerBottom + em * 0.6f));
		RenderPrerequisiteBanner();
		ImGui::SetCursorPosX(startX);

		// Toolbar: search field with inline icon, sort combo, direction + refresh.
		const float frameH = ImGui::GetFrameHeight();
		const float sortW = std::round(em * 10.0f);
		const float searchW = std::max(em * 8.0f, availW - sortW - frameH * 4.0f - style.ItemSpacing.x * 5.0f);
		SearchField("##LauncherSearch", FNK_TR("launcher.search.projects_placeholder"), m_LauncherSearch, searchW);

		ImGui::SameLine();
		ImGui::SetNextItemWidth(sortW);
		const std::string sortLastOpened = FNK_TR("launcher.sort.mode.last_opened");
		const std::string sortName = FNK_TR("launcher.sort.mode.name");
		const std::string sortCreated = FNK_TR("launcher.sort.mode.created");
		const char* k_SortLabels[] = { sortLastOpened.c_str(), sortName.c_str(), sortCreated.c_str() };
		int sortMode = static_cast<int>(m_Settings.Sort);
		if (ImGui::Combo("##LauncherSort", &sortMode, k_SortLabels, IM_ARRAYSIZE(k_SortLabels))) {
			m_Settings.Sort = static_cast<SortMode>(sortMode);
			m_Settings.Save();
		}
		if (ImGui::IsItemHovered()) {
			EditorRuntime::ShowTooltip(FNK_TR("launcher.sort.label").c_str());
		}
		ImGui::SameLine();
		const Icons::Type sortArrow = m_Settings.SortReverse ? Icons::Type::ArrowUp : Icons::Type::ArrowDown;
		if (Icons::IconButton("##SortReverse", sortArrow, ImVec2(frameH, frameH))) {
			m_Settings.SortReverse = !m_Settings.SortReverse;
			m_Settings.Save();
		}
		if (ImGui::IsItemHovered()) {
			EditorRuntime::ShowTooltip(m_Settings.SortReverse
				? FNK_TR("launcher.sort.tooltip.ascending").c_str()
				: FNK_TR("launcher.sort.tooltip.descending").c_str());
		}
		ImGui::SameLine();
		if (Icons::IconButton("##LauncherRefresh", Icons::Type::Refresh, ImVec2(frameH, frameH))) {
			RefreshProjectsList();
		}
		if (ImGui::IsItemHovered()) {
			EditorRuntime::ShowTooltip(FNK_TR("launcher.sort.tooltip.refresh").c_str());
		}
		ImGui::SameLine();
		if (ViewModeButton("##ViewList", /*grid=*/false, m_Settings.ProjectView == ProjectViewMode::List, pal)) {
			m_Settings.ProjectView = ProjectViewMode::List;
			m_Settings.Save();
		}
		if (ImGui::IsItemHovered()) {
			EditorRuntime::ShowTooltip(FNK_TR("launcher.view.list").c_str());
		}
		ImGui::SameLine();
		if (ViewModeButton("##ViewGrid", /*grid=*/true, m_Settings.ProjectView == ProjectViewMode::Grid, pal)) {
			m_Settings.ProjectView = ProjectViewMode::Grid;
			m_Settings.Save();
		}
		if (ImGui::IsItemHovered()) {
			EditorRuntime::ShowTooltip(FNK_TR("launcher.view.grid").c_str());
		}

		ImGui::Dummy(ImVec2(0.0f, em * 0.2f));

		ImGui::BeginChild("##ProjectList", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);
		RenderProjectList();
		ImGui::EndChild();

		// Enter opens the selected project when nothing else wants the key.
		if (!m_SelectedProjectPath.empty() && !ImGui::IsAnyItemActive()
			&& !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel)
			&& ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows)
			&& (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)))
		{
			if (const auto* selected = GetSelectedProject()) OpenProject(*selected);
		}
	}

	const LauncherLayer::ProjectCard& LauncherLayer::GetProjectCard(const LauncherProjectEntry& entry) {
		if (m_CardRevision != m_Registry.GetRevision()) {
			m_ProjectCards.clear();
			m_CardRevision = m_Registry.GetRevision();
		}
		auto [it, inserted] = m_ProjectCards.try_emplace(entry.Path);
		auto& card = it->second;
		if (inserted) {
			card.ThumbnailPath = Path::Combine(entry.Path, ".funke", "thumbnail.png");
			card.LastOpened = ParseProjectTime(entry.LastOpened);
		}
		if (!card.LastOpened) return card;
		const auto now = std::time(nullptr);
		if (card.UpdatedAt != now) {
			card.RelativeTime = FormatRelativeTime(*card.LastOpened, now);
			card.UpdatedAt = now;
		}
		return card;
	}

	void LauncherLayer::PumpThumbnailDecodes() {
		// Publish only between frames. ImGui retains texture handles until submission.
		const size_t first = m_NextThumbnailDecode;
		for (size_t offset = 0; offset < m_ThumbnailDecodes.size(); ++offset) {
			const size_t index = (first + offset) % m_ThumbnailDecodes.size();
			auto& decode = m_ThumbnailDecodes[index];
			if (!decode.Image.valid() || decode.Image.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
				continue;
			auto image = decode.Image.get();
			const auto found = m_ProjectThumbnails.find(decode.Path);
			if (found == m_ProjectThumbnails.end() || found->second.Pending != &decode) continue;

			auto& slot = found->second;
			slot.Pending = nullptr;
			slot.Stamp = decode.Stamp;
			slot.CheckedAt = std::chrono::steady_clock::now();
			slot.Texture = Texture2D();
			if (image) {
				slot.Texture.SetSampler(Filter::Bilinear, Wrap::Clamp, Wrap::Clamp);
				slot.Texture.LoadFromImage(*image, decode.Path, true, false, true);
				m_TrimThumbnails = true;
				// Large uploads also build a mip chain. Give the other decoder first turn next frame.
				if (size_t(slot.Texture.GetWidth()) * size_t(slot.Texture.GetHeight()) >= 512 * 512) {
					m_NextThumbnailDecode = (index + 1) % m_ThumbnailDecodes.size();
					break;
				}
			}
		}

		// 48 MiB of RGBA8 base levels is about 64 MiB with mipmaps. Bound missing files too.
		constexpr size_t maxBytes = 48 * 1024 * 1024;
		constexpr size_t maxEntries = 128;
		if (!m_TrimThumbnails && m_ProjectThumbnails.size() <= maxEntries) return;
		auto bytes = [](const ProjectThumbnail& slot) -> size_t {
			if (!slot.Texture.IsValid()) return 0;
			return size_t(slot.Texture.GetWidth()) * size_t(slot.Texture.GetHeight()) * 4;
		};
		size_t total = 0;
		for (const auto& [path, slot] : m_ProjectThumbnails) total += bytes(slot);
		auto overBudget = [&] { return total > maxBytes || m_ProjectThumbnails.size() > maxEntries; };
		m_TrimThumbnails = false;
		if (!overBudget()) return;

		// Keep the last visible set and in-flight decodes, even if they alone exceed the budget.
		const int lastFrame = ImGui::GetFrameCount() - 1;
		std::vector<decltype(m_ProjectThumbnails)::iterator> candidates;
		for (auto it = m_ProjectThumbnails.begin(); it != m_ProjectThumbnails.end(); ++it) {
			if (!it->second.Pending && it->second.LastUsedFrame < lastFrame) candidates.push_back(it);
		}
		std::sort(candidates.begin(), candidates.end(), [](auto a, auto b) {
			return a->second.LastUsedFrame < b->second.LastUsedFrame;
		});
		for (auto it : candidates) {
			total -= bytes(it->second);
			m_ProjectThumbnails.erase(it);
			if (!overBudget()) return;
		}
		m_TrimThumbnails = true;
	}

	const Texture2D* LauncherLayer::GetCachedImage(const std::string& filePath) {
		ProjectThumbnail& slot = m_ProjectThumbnails[filePath];
		slot.LastUsedFrame = ImGui::GetFrameCount();
		const auto* current = slot.Texture.IsValid() ? &slot.Texture : nullptr;
		if (slot.Pending) return current;
		// Defer filesystem probes while both decoders are busy. Otherwise every queued card
		// repeats the same stat each frame until a slot opens.
		const auto decode = std::find_if(m_ThumbnailDecodes.begin(), m_ThumbnailDecodes.end(),
			[](const ThumbnailDecode& task) { return !task.Image.valid(); });
		if (decode == m_ThumbnailDecodes.end()) return current;
		const auto now = std::chrono::steady_clock::now();
		// Stagger periodic filesystem checks for visible cards.
		if (slot.CheckedAt != std::chrono::steady_clock::time_point{}) {
			const auto age = now - slot.CheckedAt;
			if (age < std::chrono::seconds(2) ||
				(m_LastThumbnailRefreshFrame == ImGui::GetFrameCount() && age < std::chrono::milliseconds(2500))) {
				return current;
			}
			m_LastThumbnailRefreshFrame = ImGui::GetFrameCount();
		}
		std::error_code ec;
		const auto stamp = std::filesystem::last_write_time(Path::FromUtf8(filePath), ec);
		if (ec) {
			slot.CheckedAt = now;
			slot.Texture = Texture2D();
			return nullptr;
		}
		if (current && stamp == slot.Stamp) {
			slot.CheckedAt = now;
			return current;
		}
		decode->Path = filePath;
		decode->Stamp = stamp;
		decode->Image = std::async(std::launch::async, [filePath] {
			// Project and template cards only need a preview. Bound the base upload to 4 MiB.
			try { return ImageProcessing::LoadTexturePreview(filePath.c_str(), 1024, true); }
			catch (...) { return std::unique_ptr<ImageData>{}; }
		});
		slot.Pending = &*decode;
		return current;
	}

	void LauncherLayer::RenderProjectContextMenu(const LauncherProjectEntry& entry, size_t index, std::string& removePath) {
		if (m_AutomationDialog == "project-menu" && m_StartupWorkDone) {
			m_AutomationDialog.clear();
			m_SelectedProjectPath = entry.Path;
			const ImVec2 origin = ImGui::GetItemRectMin();
			const float em = ImGui::GetFontSize();
			ImGui::SetNextWindowPos(ImVec2(origin.x + em * 5, origin.y + em * 2), ImGuiCond_Appearing);
			ImGui::OpenPopup("##ProjectCtx");
		}
		const bool active = ImGui::IsItemActive();
		const bool open = BeginContextMenu("##ProjectCtx");
		if (active || open) {
			m_ActiveCardIndex = index;
			m_ActiveCardPath = entry.Path;
		}
		if (!open) return;

		if (ProjectInfoAction(entry, GetCachedImage(GetProjectCard(entry).ThumbnailPath))) {
			m_PendingInfoProject = entry;
			m_OpenInfoPopup = true;
		}

		ContextMenuSeparator();
		if (ContextAction(Icons::Type::Monitor, FNK_TR("launcher.context.open_in_editor"))) OpenProject(entry);
		if (ContextAction(Icons::Type::PlayOutline, FNK_TR("launcher.context.execute_project"))) ExecuteProject(entry);

		ContextMenuSeparator();
		if (ContextAction(Icons::Type::FileManager, FNK_TR(k_RevealKey))) OpenProjectInExplorer(entry);
		if (ContextAction(Icons::Type::Link, FNK_TR("launcher.context.copy_path"))) ImGui::SetClipboardText(entry.Path.c_str());

		ContextMenuSeparator();
		if (ContextAction(Icons::Type::Pen, FNK_TR("launcher.context.rename"))) RequestProjectRename(entry);
		if (ContextAction(Icons::Type::Copy, FNK_TR("launcher.context.duplicate"))) RequestProjectDuplicate(entry);
		if (ContextAction(Icons::Type::Templates, FNK_TR("launcher.context.save_as_template"))) RequestSaveAsTemplate(entry);

		ContextMenuSeparator();
		if (ContextAction(Icons::Type::Minus, FNK_TR("launcher.context.remove_from_list"))) removePath = entry.Path;
		if (ContextAction(Icons::Type::Delete, FNK_TR("launcher.context.delete_project"))) RequestProjectDelete(entry);
		EndContextMenu();
	}

	void LauncherLayer::RenderProjectList() {
		const auto& sortedProjects = GetSortedProjectsView();
		const LauncherPalette pal = GetLauncherPalette();
		const float em = ImGui::GetFontSize();

		if (sortedProjects.empty()) {
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetContentRegionAvail().y * 0.28f);
			ImGui::PushFont(nullptr, BaseFontSize() * 1.25f);
			CenteredText(FNK_TR("launcher.list.empty.title").c_str(), ImGui::GetColorU32(ImGuiCol_Text));
			ImGui::PopFont();
			CenteredText(FNK_TR("launcher.list.empty.subtitle").c_str(), pal.TextDim);
			ImGui::Dummy(ImVec2(0.0f, em * 0.6f));
			const std::string newLabel = FNK_TR("launcher.action.new_blank");
			const float w = IconButtonWidth(newLabel);
			ImGui::SetCursorPosX(ImGui::GetCursorPosX() + std::max(0.0f, (ImGui::GetContentRegionAvail().x - w) * 0.5f));
			if (AccentButtonWithIcon(Icons::Type::Plus, newLabel,
				ImVec2(w, std::round(ImGui::GetFrameHeight() + em * 0.35f)))) {
				BeginCreateProject();
			}
			return;
		}

		const auto& shown = m_ProjectView.Filter(m_LauncherSearch);
		std::string removePath;
		if (m_Settings.ProjectView == ProjectViewMode::Grid) {
			RenderProjectGrid(shown, removePath);
		}
		else {
			RenderProjectRows(shown, removePath);
		}

		if (shown.empty() && !m_LauncherSearch.empty()) {
			ImGui::SetCursorPosY(ImGui::GetCursorPosY() + em * 2.0f);
			CenteredText(FNK_TR("launcher.asset_library.empty").c_str(), pal.TextDim);
		}

		// Deferred: keyed by path because the view's indices don't map to registry storage.
		if (!removePath.empty()) {
			for (const auto& e : m_Registry.GetProjects()) {
				if (e.Path == removePath) {
					RemoveProjectFromList(e);
					break;
				}
			}
		}
	}

	// Keep an active card or its context menu alive when scrolling. Other controls
	// (including the search field) never need the entire project list submitted.
	void LauncherLayer::BeginProjectRows(ImGuiListClipper& clipper, const LauncherProjectView::Entries& projects,
		size_t columns, float stride) {
		clipper.Begin(static_cast<int>((projects.size() + columns - 1) / columns), stride);
		if (m_ActiveCardPath.empty()) return;
		if (m_ActiveCardIndex >= projects.size() || projects[m_ActiveCardIndex]->Path != m_ActiveCardPath) {
			const auto found = std::find_if(projects.begin(), projects.end(),
				[&](const auto* project) { return project->Path == m_ActiveCardPath; });
			m_ActiveCardIndex = static_cast<size_t>(found - projects.begin());
		}
		if (m_ActiveCardIndex < projects.size())
			clipper.IncludeItemByIndex(static_cast<int>(m_ActiveCardIndex / columns));
		m_ActiveCardPath.clear();
	}

	static float ProjectContentWidth() {
		const float gutter = ImGui::GetScrollMaxY() > 0.0f ? std::round(ImGui::GetFontSize() * 0.8f) : 0.0f;
		return std::max(1.0f, ImGui::GetContentRegionAvail().x - gutter);
	}

	void LauncherLayer::RenderProjectRows(const std::vector<const LauncherProjectEntry*>& projects, std::string& removePath) {
		const LauncherPalette pal = GetLauncherPalette();
		const float em = ImGui::GetFontSize();
		const float cardH = std::round(em * 4.0f);
		const float pad = std::round(em * 0.7f);
		const float thumbH = cardH - pad * 2.0f;
		const float thumbW = std::round(thumbH * 16.0f / 9.0f);
		const float gap = std::round(em * 0.5f);
		const float rounding = std::round(em * 0.6f);
		ImDrawList* dl = ImGui::GetWindowDrawList();

		ImGuiListClipper clipper;
		const float rowWidth = ProjectContentWidth();
		BeginProjectRows(clipper, projects, 1, cardH + gap);
		while (clipper.Step()) for (int i = clipper.DisplayStart; i < clipper.DisplayEnd; ++i) {
			const LauncherProjectEntry& entry = *projects[i];
			ImGui::PushID(entry.Path.c_str());

			const ImVec2 p0 = ImGui::GetCursorScreenPos();
			const ImVec2 p1(p0.x + rowWidth, p0.y + cardH);

			// Overlap allowed so the per-card Open / Run / More buttons can sit on top of the row.
			ImGui::SetNextItemAllowOverlap();
			ImGui::InvisibleButton("##Row", ImVec2(rowWidth, cardH));
			const bool visible = ImGui::IsItemVisible();
			const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem);
			// While Open / Run is held it is the active item and plain hover reports false; the buttons
			// must stay submitted until release or an unselected row never registers the click.
			const bool showActions = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem
				| ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
			if (ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
				m_SelectedProjectPath = entry.Path;
			}
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
				m_SelectedProjectPath = entry.Path;
				OpenProject(entry);
			}
			RenderProjectContextMenu(entry, i, removePath);

			if (!visible && !showActions) {
				ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y + gap));
				ImGui::PopID();
				continue;
			}

			const auto& card = GetProjectCard(entry);
			const auto& timeStr = card.RelativeTime;
			const std::string sizeStr = GetProjectSizeDisplayText(entry);
			const bool selected = (m_SelectedProjectPath == entry.Path);
			dl->AddRectFilled(p0, p1, selected ? pal.CardSelected : hovered ? pal.CardHover : pal.Card, rounding);
			dl->AddRect(p0, p1, selected ? pal.Accent : pal.CardBorder, rounding, 0, selected ? 1.5f : 1.0f);

			const ImVec2 t0(p0.x + pad, p0.y + pad);
			DrawProjectThumbnail(dl, t0, ImVec2(t0.x + thumbW, t0.y + thumbH), entry,
				GetCachedImage(card.ThumbnailPath), rounding * 0.8f, 1.2f);

			// Right side: actions on hover/selection, then metadata chips.
			const float centerY = p0.y + cardH * 0.5f;
			float right = p1.x - pad;
			if (showActions || selected) {
				const float bh = ImGui::GetFrameHeight();
				const float by = p0.y + (cardH - bh) * 0.5f;

				right -= bh;
				ImGui::SetCursorScreenPos(ImVec2(right, by));
				if (MoreButton("##More", bh)) {
					m_SelectedProjectPath = entry.Path;
					m_ActiveCardIndex = i;
					m_ActiveCardPath = entry.Path;
					ImGui::OpenPopup("##ProjectCtx");
				}
				if (ImGui::IsItemHovered()) {
					EditorRuntime::ShowTooltip(FNK_TR("launcher.list.more").c_str());
				}

				right -= bh + em * 0.4f;
				ImGui::SetCursorScreenPos(ImVec2(right, by));
				if (Icons::IconButton("##Run", Icons::Type::Play, ImVec2(bh, bh))) {
					m_SelectedProjectPath = entry.Path;
					ExecuteProject(entry);
				}
				if (ImGui::IsItemHovered()) {
					EditorRuntime::ShowTooltip(FNK_TR("launcher.context.execute_project").c_str());
				}

				const std::string openLabel = FNK_TR("launcher.list.open");
				const float openW = IconButtonWidth(openLabel);
				right -= openW + em * 0.4f;
				ImGui::SetCursorScreenPos(ImVec2(right, by));
				if (AccentButtonWithIcon(Icons::Type::Pen, openLabel, ImVec2(openW, bh))) {
					m_SelectedProjectPath = entry.Path;
					OpenProject(entry);
				}
				right -= em * 0.8f;
			}

			// Chips only when the name/path keep enough room; the actions take priority on narrow windows.
			const float textX = t0.x + thumbW + em * 0.9f;
			ImGui::PushFont(nullptr, BaseFontSize() * 0.9f);
			{
				const float chipEm = ImGui::GetFontSize();
				float chipsW = ImGui::CalcTextSize(sizeStr.c_str()).x + chipEm * 1.1f + em * 0.8f;
				if (!timeStr.empty()) chipsW += ImGui::CalcTextSize(timeStr.c_str()).x + chipEm * 1.1f + em * 0.4f;
				if (right - chipsW - textX >= em * 12.0f) {
					if (!timeStr.empty()) {
						right = DrawChipRightAligned(dl, right, centerY, timeStr.c_str(), pal) - em * 0.4f;
					}
					right = DrawChipRightAligned(dl, right, centerY, sizeStr.c_str(), pal) - em * 0.8f;
				}
			}
			ImGui::PopFont();

			// Name + path, clipped before the chips.
			dl->PushClipRect(ImVec2(textX, p0.y), ImVec2(std::max(textX, right), p1.y), true);
			ImGui::PushFont(nullptr, BaseFontSize() * 1.1f);
			const float nameH = ImGui::GetTextLineHeight();
			ImGui::PopFont();
			const float pathH = ImGui::GetTextLineHeight();
			const float textTop = centerY - (nameH + pathH + em * 0.15f) * 0.5f;
			ImGui::PushFont(nullptr, BaseFontSize() * 1.1f);
			dl->AddText(ImVec2(textX, textTop), ImGui::GetColorU32(ImGuiCol_Text), entry.Name.c_str());
			ImGui::PopFont();
			dl->AddText(ImVec2(textX, textTop + nameH + em * 0.15f), pal.TextDim, entry.Path.c_str());
			dl->PopClipRect();

			ImGui::SetCursorScreenPos(ImVec2(p0.x, p1.y + gap));
			ImGui::PopID();
		}
		ImGui::Dummy(ImVec2(0.0f, 0.0f));
	}

	void LauncherLayer::RenderProjectGrid(const std::vector<const LauncherProjectEntry*>& projects, std::string& removePath) {
		const LauncherPalette pal = GetLauncherPalette();
		const float em = ImGui::GetFontSize();
		const float gap = std::round(em * 0.8f);
		const float listW = ProjectContentWidth();
		const int columns = std::max(1, static_cast<int>((listW + gap) / (em * 14.0f + gap)));
		const float tileW = std::floor((listW - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns));
		const float previewH = std::round(tileW * 9.0f / 16.0f);
		const float pad = std::round(em * 0.75f);
		const float tileH = previewH + std::round(em * 4.6f);
		const float rounding = std::round(em * 0.6f);
		ImDrawList* dl = ImGui::GetWindowDrawList();

		// Tiles are placed explicitly: the hover buttons drawn on top would otherwise become SameLine's anchor.
		const ImVec2 origin = ImGui::GetCursorScreenPos();
		const size_t rows = (projects.size() + columns - 1) / static_cast<size_t>(columns);
		ImGuiListClipper clipper;
		BeginProjectRows(clipper, projects, columns, tileH + gap);
		while (clipper.Step()) for (size_t i = size_t(clipper.DisplayStart) * columns;
			i < std::min(projects.size(), size_t(clipper.DisplayEnd) * columns); ++i) {
			const LauncherProjectEntry& entry = *projects[i];
			const size_t col = i % static_cast<size_t>(columns);
			const size_t row = i / static_cast<size_t>(columns);
			ImGui::PushID(entry.Path.c_str());

			const ImVec2 p0(origin.x + col * (tileW + gap), origin.y + row * (tileH + gap));
			const ImVec2 p1(p0.x + tileW, p0.y + tileH);
			ImGui::SetCursorScreenPos(p0);
			ImGui::SetNextItemAllowOverlap();
			ImGui::InvisibleButton("##Tile", ImVec2(tileW, tileH));
			const bool visible = ImGui::IsItemVisible();
			const bool hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem);
			// See RenderProjectRows: keep the actions submitted while one of them is held.
			const bool showActions = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem
				| ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
			if (ImGui::IsItemClicked(ImGuiMouseButton_Left) || ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
				m_SelectedProjectPath = entry.Path;
			}
			if (ImGui::IsItemHovered() && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
				m_SelectedProjectPath = entry.Path;
				OpenProject(entry);
			}
			RenderProjectContextMenu(entry, i, removePath);

			if (!visible && !showActions) {
				ImGui::PopID();
				continue;
			}

			const auto& card = GetProjectCard(entry);
			const bool selected = (m_SelectedProjectPath == entry.Path);
			dl->AddRectFilled(p0, p1, selected ? pal.CardSelected : hovered ? pal.CardHover : pal.Card, rounding);
			DrawProjectThumbnail(dl, p0, ImVec2(p1.x, p0.y + previewH), entry,
				GetCachedImage(card.ThumbnailPath), rounding, 2.0f, ImDrawFlags_RoundCornersTop);
			dl->AddRect(p0, p1, selected ? pal.Accent : pal.CardBorder, rounding, 0, selected ? 1.5f : 1.0f);

			// Name, path and metadata under the preview.
			dl->PushClipRect(ImVec2(p0.x + pad, p0.y + previewH), ImVec2(p1.x - pad, p1.y), true);
			float y = p0.y + previewH + pad * 0.7f;
			ImGui::PushFont(nullptr, BaseFontSize() * 1.1f);
			dl->AddText(ImVec2(p0.x + pad, y), ImGui::GetColorU32(ImGuiCol_Text), entry.Name.c_str());
			y += ImGui::GetTextLineHeight();
			ImGui::PopFont();
			dl->AddText(ImVec2(p0.x + pad, y), pal.TextDim, entry.Path.c_str());
			dl->PopClipRect();

			const auto& timeStr = card.RelativeTime;
			const std::string sizeStr = GetProjectSizeDisplayText(entry);
			ImGui::PushFont(nullptr, BaseFontSize() * 0.9f);
			{
				const float chipY = p1.y - pad * 0.6f - ImGui::GetFontSize() * 0.75f;
				float right = p1.x - pad;
				if (!timeStr.empty()) {
					right = DrawChipRightAligned(dl, right, chipY, timeStr.c_str(), pal) - em * 0.4f;
				}
				if (right - (p0.x + pad) > ImGui::CalcTextSize(sizeStr.c_str()).x + em * 1.2f) {
					DrawChipRightAligned(dl, right, chipY, sizeStr.c_str(), pal);
				}
			}
			ImGui::PopFont();

			// Actions float over the preview's bottom-right corner on hover / selection.
			if (showActions || selected) {
				const float bh = ImGui::GetFrameHeight();
				const float by = p0.y + previewH - bh - pad * 0.6f;
				float right = p1.x - pad * 0.6f - bh;
				ImGui::SetCursorScreenPos(ImVec2(right, by));
				if (MoreButton("##More", bh)) {
					m_SelectedProjectPath = entry.Path;
					m_ActiveCardIndex = i;
					m_ActiveCardPath = entry.Path;
					ImGui::OpenPopup("##ProjectCtx");
				}
				if (ImGui::IsItemHovered()) {
					EditorRuntime::ShowTooltip(FNK_TR("launcher.list.more").c_str());
				}
				right -= bh + em * 0.35f;
				ImGui::SetCursorScreenPos(ImVec2(right, by));
				if (Icons::IconButton("##Run", Icons::Type::Play, ImVec2(bh, bh))) {
					m_SelectedProjectPath = entry.Path;
					ExecuteProject(entry);
				}
				if (ImGui::IsItemHovered()) {
					EditorRuntime::ShowTooltip(FNK_TR("launcher.context.execute_project").c_str());
				}
				const std::string openLabel = FNK_TR("launcher.list.open");
				const float openW = IconButtonWidth(openLabel);
				right -= openW + em * 0.35f;
				ImGui::SetCursorScreenPos(ImVec2(right, by));
				if (AccentButtonWithIcon(Icons::Type::Pen, openLabel, ImVec2(openW, bh))) {
					m_SelectedProjectPath = entry.Path;
					OpenProject(entry);
				}
			}

			ImGui::PopID();
		}
		ImGui::SetCursorScreenPos(ImVec2(origin.x, origin.y + rows * (tileH + gap)));
		ImGui::Dummy(ImVec2(0.0f, 0.0f));
	}

	std::shared_ptr<LauncherLayer::ProjectSizeTaskState> LauncherLayer::GetOrStartProjectSizeTask(const LauncherProjectEntry& entry) {
		auto existing = m_ProjectSizeTasks.find(entry.Path);
		if (existing != m_ProjectSizeTasks.end()) {
			return existing->second;
		}

		auto slot = std::find_if(m_ActiveSizeScans.begin(), m_ActiveSizeScans.end(), [](const auto& weak) {
			auto active = weak.lock();
			return !active || active->Finished.load(std::memory_order_acquire);
		});
		if (slot == m_ActiveSizeScans.end()) return {};

		auto task = std::make_shared<ProjectSizeTaskState>();
		task->Worker.Start([state = task.get(), path = entry.Path](OwnedTask::StopToken stop) {
			struct Publish {
				ProjectSizeTaskState* State;
				~Publish() { State->Finished.store(true, std::memory_order_release); }
			} publish{state};
			std::string error;
			const auto bytes = CalculateProjectDirectorySize(Path::FromUtf8(path), error, stop);
			if (stop.stop_requested() || !error.empty()) return;
			const std::uintmax_t maxSize = std::numeric_limits<std::size_t>::max();
			state->DisplayText = StringHelper::ToIEC(static_cast<std::size_t>(std::min(bytes, maxSize)));
		});
		*slot = task;
		m_ProjectSizeTasks.emplace(entry.Path, task);
		return task;
	}

	std::string LauncherLayer::GetProjectSizeDisplayText(const LauncherProjectEntry& entry) {
		const auto task = GetOrStartProjectSizeTask(entry);
		if (!task || !task->Finished.load(std::memory_order_acquire)) return "calculating...";
		return task->DisplayText;
	}

	void LauncherLayer::RequestProjectDelete(const LauncherProjectEntry& entry) {
		m_PendingDeleteProject = entry;
		m_DeleteError.clear();
		m_OpenDeleteConfirmPopup = true;
		m_OpenDeleteFinalConfirmPopup = false;
	}

	void LauncherLayer::RequestProjectRename(const LauncherProjectEntry& entry) {
		m_PendingRenameProject = entry;
		// Pre-fill the editable buffer with the current name so a user who
		// just wants to tweak the casing or fix a typo doesn't have to retype.
		std::snprintf(m_RenameBuffer, sizeof(m_RenameBuffer), "%s", entry.Name.c_str());
		m_OpenRenamePopup = true;
	}

	void LauncherLayer::RemoveProjectFromList(const LauncherProjectEntry& entry) {
		// Copy path before mutating: entry may reference a string inside m_Registry's vector (invalidated by remove_if).
		const std::string path = entry.Path;
		m_Registry.RemoveProject(path);
		m_Registry.Save();
		m_ProjectSizeTasks.erase(path);
		m_CreatedAtCache.erase(path);
		m_EngineVersionCache.erase(path);
		if (m_SelectedProjectPath == path) {
			m_SelectedProjectPath.clear();
		}
	}

	const LauncherProjectEntry* LauncherLayer::GetSelectedProject() const {
		if (m_SelectedProjectPath.empty()) return nullptr;
		for (const auto& entry : m_Registry.GetProjects()) {
			if (entry.Path == m_SelectedProjectPath) return &entry;
		}
		return nullptr;
	}

	void LauncherLayer::OpenProjectInExplorer(const LauncherProjectEntry& entry) {
		std::error_code ec;
		if (!std::filesystem::exists(entry.Path, ec) || ec) {
			ShowError(ec ? "Project folder could not be checked: " + ec.message() : "Project folder not found");
			return;
		}

		if (!Platform::OpenPath(Path::FromUtf8(entry.Path))) {
			ShowError("Failed to open project in the file manager");
		}
	}

	void LauncherLayer::BrowseForExistingProject() {
		const std::string path = PickFolder("Select Funke Project Folder");
		if (path.empty()) return;
		if (!FunkeProject::Validate(path)) {
			ShowError("Not a valid Funke project (missing project.json or Assets/)");
			return;
		}
		FunkeProject project;
		std::string loadError;
		if (FunkeProject::TryLoad(path, project, &loadError, false)) {
			m_Registry.AddProject(project.Name, project.RootDirectory);
			m_Registry.Save();
		}
		else {
			ShowError(loadError);
		}
	}


	const LauncherProjectView::Entries& LauncherLayer::GetSortedProjectsView() {
		const uint64_t revision = m_Registry.GetRevision();
		if (m_CreationDates.valid() && m_CreationDates.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
			auto dates = m_CreationDates.get();
			if (m_CreationDatesRevision == revision) {
				m_CreatedAtCache.merge(dates);
				m_ProjectView = {};
			}
		}
		if (m_Settings.Sort == LauncherSettings::SortMode::CreatedAt && !m_CreationDates.valid()
			&& m_CreationDatesRevision != revision) {
			// Pass owned paths, never pointers into a registry that can be replaced during the scan.
			CreationDates missing;
			for (const auto& entry : m_Registry.GetProjects()) {
				if (!m_CreatedAtCache.contains(entry.Path)) missing.try_emplace(entry.Path, 0);
			}
			m_CreationDatesRevision = revision;
			if (!missing.empty()) {
				m_CreationDates = std::async(std::launch::async, [dates = std::move(missing)]() mutable {
					for (auto& [path, timestamp] : dates) timestamp = ProjectCreatedAtUnix(path);
					return std::move(dates);
				});
			}
		}
		return m_ProjectView.Sorted(m_Registry, m_Settings, [&](const LauncherProjectEntry* entry) -> std::int64_t {
			const auto found = m_CreatedAtCache.find(entry->Path);
			return found == m_CreatedAtCache.end() ? 0 : found->second;
		});
	}

	void LauncherLayer::RefreshProjectsList() {
		StartProjectValidation();
	}

	static std::string FormatLocalDateTime(std::int64_t secondsSinceEpoch) {
		if (secondsSinceEpoch <= 0) return "unknown";
		std::time_t t = static_cast<std::time_t>(secondsSinceEpoch);
		std::tm tm{};
		if (!LocalTime::TryConvert(t, tm)) return "unknown";
		std::ostringstream ss;
		ss << std::put_time(&tm, "%Y-%m-%d %H:%M");
		return ss.str();
	}

	void LauncherLayer::RenderProjectInfoPopup() {
		constexpr const char* k_InfoId = "###LauncherProjectInfo";

		if (m_OpenInfoPopup) {
			ImGui::OpenPopup(k_InfoId);
			m_OpenInfoPopup = false;
		}

		bool close = false;
		if (!BeginDialog(k_InfoId, FNK_TR("launcher.info.title"), 34.0f, &close)) {
			return;
		}

		if (!m_PendingInfoProject.has_value()) {
			// Nothing to show — close defensively so the modal can't get stuck.
			ImGui::CloseCurrentPopup();
			EndDialog();
			return;
		}

		const LauncherProjectEntry& entry = *m_PendingInfoProject;
		const auto& card = GetProjectCard(entry);

		auto versionIt = m_EngineVersionCache.find(entry.Path);
		if (versionIt == m_EngineVersionCache.end()) {
			std::string version;
			if (FunkeProject::Validate(entry.Path)) {
				FunkeProject project;
				if (FunkeProject::TryLoad(entry.Path, project, nullptr, false)) {
					version = project.EngineVersion;
				}
			}
			// Cache an empty sentinel rather than the translated "unknown"
			// string — that way hot-reloading the language picks up the new
			// translation on next frame without invalidating the cache.
			versionIt = m_EngineVersionCache.emplace(entry.Path, std::move(version)).first;
		}
		const std::string engineVersion = versionIt->second.empty() ? FNK_TR("launcher.info.unknown") : versionIt->second;

		auto createdIt = m_CreatedAtCache.find(entry.Path);
		if (createdIt == m_CreatedAtCache.end()) {
			createdIt = m_CreatedAtCache.emplace(entry.Path, ProjectCreatedAtUnix(entry.Path)).first;
		}
		const std::string createdStr = createdIt->second > 0 ? FormatLocalDateTime(createdIt->second) : FNK_TR("launcher.info.unknown");

		// "3h ago · 2026-12-09 17:31": the relative form first, the exact minute for whoever needs it.
		std::string lastOpened = FNK_TR("launcher.info.never");
		if (!entry.LastOpened.empty()) {
			std::string exact = entry.LastOpened.substr(0, 16);
			std::replace(exact.begin(), exact.end(), 'T', ' ');
			const auto& relative = card.RelativeTime;
			lastOpened = relative.empty() ? exact : relative + "  \xC2\xB7  " + exact;
		}

		const LauncherPalette pal = GetLauncherPalette();
		const float em = ImGui::GetFontSize();
		BeginDialogBody("##ProjectDetails");
		ImDrawList* dl = ImGui::GetWindowDrawList();
		const float bodyW = ImGui::GetContentRegionAvail().x;

		// Identity block: preview next to name and folder.
		{
			const float thumbH = std::round(em * 4.5f);
			const float thumbW = std::round(thumbH * 16.0f / 9.0f);
			const ImVec2 p0 = ImGui::GetCursorScreenPos();
			DrawProjectThumbnail(dl, p0, ImVec2(p0.x + thumbW, p0.y + thumbH), entry,
				GetCachedImage(card.ThumbnailPath), std::round(em * 0.45f), 1.4f);
			dl->AddRect(p0, ImVec2(p0.x + thumbW, p0.y + thumbH), pal.CardBorder, std::round(em * 0.45f));

			const float textX = p0.x + thumbW + em;
			const float textW = p0.x + bodyW - textX;
			ImGui::PushFont(nullptr, BaseFontSize() * 1.3f);
			const float nameH = ImGui::GetTextLineHeight();
			ImGui::PopFont();
			// Same chips as the project list: size and how long ago it was opened.
			std::vector<std::string> chips{ GetProjectSizeDisplayText(entry) };
			if (!card.RelativeTime.empty()) chips.push_back(card.RelativeTime);
			const float chipH = std::round(ImGui::GetTextLineHeight() * 0.9f + em * 0.36f);
			const float blockH = nameH + em * 0.35f + chipH;
			ImGui::SetCursorScreenPos(ImVec2(textX, p0.y + (thumbH - blockH) * 0.5f));
			ImGui::PushFont(nullptr, BaseFontSize() * 1.3f);
			TextTailEllipsis(entry.Name, textW, ImGui::GetColorU32(ImGuiCol_Text));
			ImGui::PopFont();
			ImGui::SetCursorScreenPos(ImVec2(textX, p0.y + (thumbH - blockH) * 0.5f + nameH + em * 0.35f));
			ChipFlow(chips, textW, pal);
			ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + thumbH));
			ImGui::Dummy(ImVec2(bodyW, em * 0.5f));
		}

		// Label column sized to the longest label, so translations never wrap or collide with the values.
		const std::string labels[] = { FNK_TR("launcher.info.path"), FNK_TR("launcher.info.created"),
			FNK_TR("launcher.info.last_opened"), FNK_TR("launcher.info.size"), FNK_TR("launcher.info.engine_version") };
		float labelW = 0.0f;
		for (const std::string& label : labels) labelW = std::max(labelW, ImGui::CalcTextSize(label.c_str()).x);
		labelW = std::min(labelW + em * 1.5f, bodyW * 0.45f);

		auto separator = [&]() {
			const ImVec2 p = ImGui::GetCursorScreenPos();
			dl->AddLine(p, ImVec2(p.x + bodyW, p.y), ImGui::GetColorU32(ImGuiCol_Border));
			ImGui::Dummy(ImVec2(0.0f, 1.0f));
		};
		auto row = [&](const std::string& label, const std::string& value) {
			separator();
			InfoRowLabel(label, labelW);
			ImGui::AlignTextToFramePadding();
			TextTailEllipsis(value, bodyW - labelW, ImGui::GetColorU32(ImGuiCol_Text));
		};

		// Path row carries its two actions: copy and reveal.
		separator();
		InfoRowLabel(labels[0], labelW);
		{
			const float buttonW = ImGui::GetFrameHeight();
			const float gap = ImGui::GetStyle().ItemInnerSpacing.x;
			ImGui::AlignTextToFramePadding();
			TextTailEllipsis(entry.Path, bodyW - labelW - (buttonW + gap) * 2.0f, ImGui::GetColorU32(ImGuiCol_Text));
			ImGui::SameLine(ImGui::GetCursorStartPos().x + bodyW - buttonW * 2.0f - gap);
			if (Icons::IconButton("##InfoCopyPath", Icons::Type::Copy, ImVec2(buttonW, buttonW))) {
				ImGui::SetClipboardText(entry.Path.c_str());
			}
			if (ImGui::IsItemHovered()) EditorRuntime::ShowTooltip(FNK_TR("launcher.context.copy_path").c_str());
			ImGui::SameLine(0.0f, gap);
			if (Icons::IconButton("##InfoReveal", Icons::Type::OpenFolder, ImVec2(buttonW, buttonW))) {
				OpenProjectInExplorer(entry);
			}
			if (ImGui::IsItemHovered()) EditorRuntime::ShowTooltip(FNK_TR(k_RevealKey).c_str());
		}
		row(labels[1], createdStr);
		row(labels[2], lastOpened);
		row(labels[3], GetProjectSizeDisplayText(entry));
		row(labels[4], engineVersion);
		EndDialogBody();

		const int action = DialogFooter({ FNK_TR("launcher.info.close"), FNK_TR("launcher.context.open_in_editor") }, 1);
		if (action == 1) {
			const LauncherProjectEntry opened = entry;
			m_PendingInfoProject.reset();
			ImGui::CloseCurrentPopup();
			EndDialog();
			OpenProject(opened);
			return;
		}
		if (action == 0 || close) {
			m_PendingInfoProject.reset();
			ImGui::CloseCurrentPopup();
		}

		EndDialog();
	}
}
