#include "Systems/LauncherLayer.hpp"
#include "Gui/LauncherUI.hpp"
#include "Gui/ImGuiDialog.hpp"
#include "Localization/Localization.hpp"
#include "Core/Log.hpp"
#include "Serialization/Path.hpp"
#include "Core/Version.hpp"
#include "Serialization/Json.hpp"
#include "Utils/Hash.hpp"
#include "Utils/PackageToolPath.hpp"
#include "Utils/Process.hpp"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <format>
#include <sstream>
#include <stdexcept>

namespace Funke {
	using namespace LauncherUI;

	void LauncherLayer::RenderAssetLibraryTab() {
		bool fetchInFlight = false;
		bool indexLoaded = false;
		// Keep the immutable index alive while drawing, even if a refresh publishes a new one.
		std::shared_ptr<const AssetLibraryIndex::EntriesList> snapshot;
		{
			std::scoped_lock lock(m_AssetLibraryTask.Mutex);
			fetchInFlight = m_AssetLibrary.FetchInFlight;
			indexLoaded = m_AssetLibrary.Loaded;
			snapshot = m_AssetLibrary.Entries;
		}

		const LauncherPalette pal = GetLauncherPalette();
		const float em = ImGui::GetFontSize();
		const float startX = ImGui::GetCursorPosX();
		const float availW = ImGui::GetContentRegionAvail().x;

		// Header: title + subtitle, Refresh right-aligned. Fetch failures surface in the error window, not inline.
		const float headerTop = ImGui::GetCursorPosY();
		const float headerH = PageHeader(FNK_TR("launcher.asset_library.title"),
			fetchInFlight ? FNK_TR("launcher.asset_library.progress.fetching_manifest")
				: FNK_TR("launcher.asset_library.subtitle"));
		const float headerBottom = ImGui::GetCursorPosY();

		const std::string refreshLabel = FNK_TR("launcher.asset_library.refresh");
		const float buttonH = std::round(ImGui::GetFrameHeight() + em * 0.35f);
		const float refreshW = IconButtonWidth(refreshLabel);
		ImGui::SetCursorPos(ImVec2(startX + availW - refreshW,
			headerTop + std::max(0.0f, (headerH - buttonH) * 0.5f)));
		if (fetchInFlight) ImGui::BeginDisabled();
		if (Icons::ButtonWithIcon(Icons::Type::Refresh, refreshLabel.c_str(), ImVec2(refreshW, buttonH), true)) {
			StartFetchAssetLibraryIndex();
		}
		if (fetchInFlight) ImGui::EndDisabled();

		ImGui::SetCursorPos(ImVec2(startX, headerBottom + em * 0.6f));

		ImGui::BeginChild("##AssetLibraryList", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None);

		if (snapshot->empty()) {
			if (indexLoaded && !fetchInFlight) {
				ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ImGui::GetContentRegionAvail().y * 0.3f);
				CenteredText(FNK_TR("launcher.asset_library.coming_soon").c_str(), pal.TextDim);
			}
			ImGui::EndChild();
			return;
		}

		const float gap = std::round(em * 0.8f);
		const float listW = ImGui::GetContentRegionAvail().x;
		const int columns = std::max(1, static_cast<int>((listW + gap) / (em * 15.0f + gap)));
		const float tileW = std::floor((listW - gap * static_cast<float>(columns - 1)) / static_cast<float>(columns));
		const float previewH = std::round(tileW * 0.45f);
		const float tileH = previewH + std::round(em * 5.6f);
		const float pad = std::round(em * 0.8f);
		const float rounding = std::round(em * 0.6f);
		ImDrawList* dl = ImGui::GetWindowDrawList();

		ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(gap, gap));
		ImGuiListClipper clipper;
		clipper.Begin(static_cast<int>((snapshot->size() + columns - 1) / columns), tileH + gap);
		while (clipper.Step()) for (size_t i = size_t(clipper.DisplayStart) * columns;
			i < std::min(snapshot->size(), size_t(clipper.DisplayEnd) * columns); ++i) {
			const AssetLibraryEntry& entry = (*snapshot)[i];
			if (i % static_cast<size_t>(columns) != 0) {
				ImGui::SameLine(0.0f, gap);
			}

			ImGui::PushID(entry.Id.c_str());
			const ImVec2 p0 = ImGui::GetCursorScreenPos();
			if (ImGui::InvisibleButton("##tile", ImVec2(tileW, tileH))) {
				m_AssetLibraryDetailEntryId = entry.Id;
				m_AssetLibraryDetailScreenshot = 0;
				m_OpenAssetLibraryDetailPopup = true;
			}
			const bool hovered = ImGui::IsItemHovered();
			const ImVec2 p1(p0.x + tileW, p0.y + tileH);

			dl->AddRectFilled(p0, p1, hovered ? pal.CardHover : pal.Card, rounding);

			// Keep the fallback visible until a thumbnail is uploaded.
			dl->AddRectFilled(p0, ImVec2(p1.x, p0.y + previewH), ProjectThumbColor(entry.Name),
				rounding, ImDrawFlags_RoundCornersTop);
			const Texture2D* thumbnail = ImGui::IsItemVisible() && !fetchInFlight ? m_LibraryThumbnails.Request(entry.ThumbnailUrl, entry.Version) : nullptr;
			if (thumbnail) {
				dl->AddRectFilled(p0, ImVec2(p1.x, p0.y + previewH), pal.Card, rounding, ImDrawFlags_RoundCornersTop);
				const float scale = std::min(tileW / thumbnail->GetWidth(), previewH / thumbnail->GetHeight());
				const ImVec2 size(thumbnail->GetWidth() * scale, thumbnail->GetHeight() * scale);
				const ImVec2 start(p0.x + (tileW - size.x) * 0.5f, p0.y + (previewH - size.y) * 0.5f);
				dl->AddImage(static_cast<ImTextureID>(thumbnail->GetHandle()), start, ImVec2(start.x + size.x, start.y + size.y));
			} else
			{
				const std::string initials = ProjectInitials(entry.Name);
				ImGui::PushFont(nullptr, BaseFontSize() * 2.0f);
				const ImVec2 isz = ImGui::CalcTextSize(initials.c_str());
				dl->AddText(ImVec2(p0.x + (tileW - isz.x) * 0.5f, p0.y + (previewH - isz.y) * 0.5f),
					IM_COL32(255, 255, 255, 230), initials.c_str());
				ImGui::PopFont();
			}
			dl->AddRect(p0, p1, hovered ? pal.Accent : pal.CardBorder, rounding, 0, hovered ? 1.5f : 1.0f);

			dl->PushClipRect(ImVec2(p0.x + pad, p0.y + previewH), ImVec2(p1.x - pad, p1.y - pad * 0.5f), true);
			float y = p0.y + previewH + pad * 0.8f;
			ImGui::PushFont(nullptr, BaseFontSize() * 1.1f);
			dl->AddText(ImVec2(p0.x + pad, y), ImGui::GetColorU32(ImGuiCol_Text), entry.Name.c_str());
			y += ImGui::GetTextLineHeight();
			ImGui::PopFont();

			std::string meta;
			if (!entry.Author.empty()) meta = Localization::Format("launcher.asset_library.author_prefix", entry.Author);
			if (!entry.Version.empty()) {
				if (!meta.empty()) meta += "  ·  ";
				meta += "v" + entry.Version;
			}
			if (!meta.empty()) {
				dl->AddText(ImVec2(p0.x + pad, y), pal.TextDim, meta.c_str());
				y += ImGui::GetTextLineHeight();
			}

			if (!entry.ShortDescription.empty()) {
				y += em * 0.35f;
				dl->AddText(ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(p0.x + pad, y),
					ImGui::GetColorU32(ImGuiCol_Text, 0.85f), entry.ShortDescription.c_str(), nullptr,
					tileW - pad * 2.0f);
			}
			dl->PopClipRect();

			ImGui::PopID();
		}
		ImGui::PopStyleVar();

		ImGui::EndChild();
	}

	void LauncherLayer::RenderAssetLibraryDetailModal() {
		constexpr const char* k_DetailId = "###AssetLibraryDetail";
		if (m_OpenAssetLibraryDetailPopup) {
			ImGui::OpenPopup(k_DetailId);
			m_OpenAssetLibraryDetailPopup = false;
		}

		bool close = false;
		if (!BeginDialog(k_DetailId, FNK_TR("launcher.asset_library.title"), 40.0f, &close)) {
			return;
		}

		AssetLibraryEntry entry;
		bool found = false;
		{
			std::scoped_lock lock(m_AssetLibraryTask.Mutex);
			if (auto* e = FindAssetLibraryEntry(m_AssetLibraryDetailEntryId)) {
				entry = *e;
				found = true;
			}
		}
		if (!found) {
			ImGui::TextDisabled("%s", FNK_TR("launcher.asset_library.empty").c_str());
			if (DialogFooter({ FNK_TR("launcher.asset_library.close") }, 0) == 0 || close) {
				ImGui::CloseCurrentPopup();
			}
			EndDialog();
			return;
		}

		const LauncherPalette pal = GetLauncherPalette();
		const float em = ImGui::GetFontSize();
		const bool engineOK = entry.EngineMinVersion.empty()
			|| Version::IsAtLeast(FNK_VERSION, entry.EngineMinVersion);

		BeginDialogBody("##LibraryDetails");
		ImGui::PushFont(nullptr, BaseFontSize() * 1.3f);
		ImGui::TextUnformatted(entry.Name.c_str());
		ImGui::PopFont();
		if (!entry.Author.empty()) {
			ImGui::TextDisabled("by %s", entry.Author.c_str());
		}

		// Facts as chips: version, license, engine requirement, packages.
		std::vector<std::string> facts;
		if (!entry.Version.empty()) facts.push_back("v" + entry.Version);
		if (!entry.License.empty()) facts.push_back(entry.License);
		if (!entry.EngineMinVersion.empty() && engineOK) facts.push_back("Funke " + entry.EngineMinVersion + "+");
		for (const std::string& package : entry.RequiredPackages) facts.push_back(package);
		if (!facts.empty()) {
			ImGui::Dummy(ImVec2(0.0f, em * 0.1f));
			ChipFlow(facts, ImGui::GetContentRegionAvail().x, pal);
		}
		if (!engineOK) {
			ImGui::TextColored(pal.Error, "Requires Funke %s (you have %s)", entry.EngineMinVersion.c_str(), FNK_VERSION);
		}

		if (!entry.Description.empty()) {
			ImGui::Dummy(ImVec2(0.0f, em * 0.3f));
			const ImVec2 p = ImGui::GetCursorScreenPos();
			ImGui::GetWindowDrawList()->AddLine(p, ImVec2(p.x + ImGui::GetContentRegionAvail().x, p.y), ImGui::GetColorU32(ImGuiCol_Border));
			ImGui::Dummy(ImVec2(0.0f, em * 0.3f));
			ImGui::TextUnformatted(entry.Description.c_str());
		}
		EndDialogBody();

		bool downloadInFlight = false;
		{
			std::scoped_lock lock(m_AssetLibraryTask.Mutex);
			downloadInFlight = m_AssetLibraryTask.Running;
		}

		const int action = DialogFooter({ FNK_TR("launcher.asset_library.close"), FNK_TR("launcher.asset_library.download") },
			1, engineOK && !downloadInFlight);
		if (action == 1) {
			StartAssetLibraryDownload(entry);
			ImGui::CloseCurrentPopup();
		}
		else if (action == 0 || close) {
			ImGui::CloseCurrentPopup();
		}

		EndDialog();
	}

	void LauncherLayer::RenderAssetLibraryDoneModal() {
		constexpr const char* k_DoneId = "###AssetLibraryDone";

		if (m_OpenAssetLibraryDonePopup) {
			ImGui::OpenPopup(k_DoneId);
			m_OpenAssetLibraryDonePopup = false;
		}

		bool close = false;
		if (!BeginDialog(k_DoneId, FNK_TR("launcher.asset_library.done.title"), 28.0f, &close)) {
			return;
		}

		BeginDialogBody("##DoneBody");
		ImGuiDialog::Message("##Result", FNK_TR("launcher.asset_library.done.body").c_str());
		EndDialogBody();
		if (DialogFooter({ FNK_TR("launcher.asset_library.done.ok") }, 0) == 0 || close) {
			ImGui::CloseCurrentPopup();
		}

		EndDialog();
	}

	void LauncherLayer::RenderAssetLibraryTrustModal() {
		constexpr const char* k_TrustId = "###AssetLibraryTrust";
		if (m_OpenAssetLibraryTrustPopup) {
			ImGui::OpenPopup(k_TrustId);
			m_OpenAssetLibraryTrustPopup = false;
		}

		bool close = false;
		if (!BeginDialog(k_TrustId, FNK_TR("launcher.asset_library.trust.title"), 32.0f, &close)) {
			return;
		}

		BeginDialogBody("##TrustBody");
		ImGuiDialog::Message("##TrustDetails", FNK_TR("launcher.asset_library.trust.body").c_str());
		EndDialogBody();
		const int action = DialogFooter({ FNK_TR("launcher.asset_library.trust.cancel"),
			FNK_TR("launcher.asset_library.trust.acknowledge") }, 1);
		if (action == 1) {
			m_Settings.AssetLibraryTrustAck[ResolveAssetLibraryUrl()] = true;
			m_Settings.Save();

			if (m_PendingTrustedDownload.has_value()) {
				AssetLibraryEntry entry = std::move(*m_PendingTrustedDownload);
				m_PendingTrustedDownload.reset();
				ImGui::CloseCurrentPopup();
				StartAssetLibraryDownload(entry);
				EndDialog();
				return;
			}
			ImGui::CloseCurrentPopup();
		}
		else if (action == 0 || close) {
			m_PendingTrustedDownload.reset();
			ImGui::CloseCurrentPopup();
		}

		EndDialog();
	}
}
