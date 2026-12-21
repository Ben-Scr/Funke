#include "UILauncher.hpp"
#include "Core/Version.hpp"
#include "Utils/CaseInsensitiveSearch.hpp"

#include <algorithm>
#include <set>

namespace Funke {
	// Match the UIShowcase skeletons with a pair of gradients clipped to each placeholder.
	static constexpr float ShineWidth = 160;
	void UILauncher::Skeleton(Key parent, float height, float widthPercent) {
		const Key id = SkeletonBase + 4 * m_SkeletonCount++;
		auto& shape = Add(id, parent, Kind::Stack);
		shape.Height = height;
		shape.WidthPercent = widthPercent;
		const bool dark = m_LastAppliedDarkTheme.value_or(true);
		shape.Background = dark ? 0x363636ff : m_Colors.Surface;
		shape.Radius = 6;
		shape.Options = UI::ClipChildren | UI::ExcludeSemantics;
		auto& band = Add(id + 1, id, Kind::Row);
		band.Width = ShineWidth;
		band.X = -ShineWidth;
		const uint32_t shine = dark ? 0xffffff1c : 0xffffffaa;
		auto& left = Add(id + 2, id + 1, Kind::Box);
		left.Background = 0xffffff01;
		left.BackgroundEnd = shine;
		auto& right = Add(id + 3, id + 1, Kind::Box);
		right.Background = shine;
		right.BackgroundEnd = 0xffffff01;
	}

	void UILauncher::AnimateSkeletons() {
		m_SkeletonWidths.resize(m_SkeletonCount);
		for (size_t i = 0; i < m_SkeletonCount; ++i) {
			const Key id = SkeletonBase + 4 * i;
			UI::Rect box;
			if (!m_Document->GetBounds(id, box) || m_SkeletonWidths[i] == box.Width) continue;
			if (m_SkeletonWidths[i]) m_Document->Animate(id + 1, { .Duration = 0, .Channels = UI::ChannelX });
			m_SkeletonWidths[i] = box.Width;
			m_Document->Animate(id + 1, { .To = { .X = box.Width + ShineWidth }, .Duration = 1.3f,
				.Easing = UI::Curve::Linear, .Cycles = 0, .Channels = UI::ChannelX });
		}
	}

	void UILauncher::Library(Key parent) {
		std::shared_ptr<const AssetLibraryIndex::EntriesList> entries;
		bool fetching, loaded, busy;
		{
			std::scoped_lock lock(m_AssetLibraryTask.Mutex);
			fetching = m_AssetLibrary.FetchInFlight;
			loaded = m_AssetLibrary.Loaded;
			busy = m_AssetLibraryTask.Running;
			entries = m_AssetLibrary.Entries;
		}
		if (!loaded && !fetching && !busy && !m_AssetLibraryAutoFetchAttempted) {
			m_AssetLibraryAutoFetchAttempted = true;
			StartFetchAssetLibraryIndex();
			fetching = true;
		}
		const auto header = Group(parent, Kind::Row, 52, 10);
		Header(header, FNK_TR("launcher.asset_library.title"), FNK_TR(fetching ?
			"launcher.asset_library.progress.fetching_manifest" : "launcher.asset_library.subtitle"));
		Button(header, 500, FNK_TR("launcher.asset_library.refresh"), [this] { StartFetchAssetLibraryIndex(); },
			116, Tone::Normal, UI::Kit::Icons::Refresh, !fetching && !busy);
		if (entries->empty() && !fetching) {
			Text(parent, FNK_TR(loaded ? "launcher.asset_library.coming_soon" : "launcher.asset_library.fetch_failed"),
				16, m_Colors.Muted, 0, false, UI::TextAlign::Center);
			return;
		}
		std::set<std::string> allTags;
		for (const auto& item : *entries) allTags.insert(item.Tags.begin(), item.Tags.end());
		std::vector<std::string> tags{ FNK_TR("launcher.create.template.all") };
		tags.insert(tags.end(), allTags.begin(), allTags.end());
		auto filters = Group(parent, Kind::Row, 34, 8);
		Search(filters, 501, m_LibrarySearch, FNK_TR("launcher.asset_library.title"));
		const auto tag = std::find(tags.begin(), tags.end(), m_AssetLibrarySelectedTag);
		Dropdown(filters, 503, tags, tag == tags.end() ? 0 : int(tag - tags.begin()), [this, tags](int i) {
			m_AssetLibrarySelectedTag = i ? tags[i] : "";
		}, 135, "Tags");
		auto list = Scroll(parent, 504);
		CaseInsensitiveSearch query(m_LibrarySearch);
		const int columns = std::max(1, int(m_ContentWidth / 240));
		auto loadingBorder = [](UI::Widget& card) {
			card.BorderSweep = .45f;
			card.BorderColorEnd = 0xf2c14eff;
		};
		if (entries->empty()) {
			for (int row = 0; row < 2; ++row) {
				const auto line = Group(list, Kind::Row, 222, 10);
				for (int col = 0; col < columns; ++col) {
					const auto body = Group(line, Kind::Column, 0, 12, 10);
					auto& card = m_Tree.MutableNodes().back();
					card.Background = m_Colors.Card;
					card.BorderWidth = 1;
					card.BorderColor = m_Colors.Border;
					card.Radius = 9;
					card.Options = UI::ExcludeSemantics;
					loadingBorder(card);
					Skeleton(body, 114);
					Skeleton(body, 15, 54);
					Skeleton(body, 11, 94);
					Skeleton(body, 10, 36);
				}
			}
			return;
		}
		size_t count = 0;
		Key line = 0;
		for (const auto& item : *entries) {
			if (!query.Contains(item.Name) && !query.Contains(item.Author) && !query.Contains(item.ShortDescription)) continue;
			if (!m_AssetLibrarySelectedTag.empty() && std::find(item.Tags.begin(), item.Tags.end(), m_AssetLibrarySelectedTag) == item.Tags.end()) continue;
			if (count++ % columns == 0) line = Group(list, Kind::Row, 222, 10);
			const Key id = 100000 + count;
			Card(line, id, item.Name, false, [this, item] { m_Detail = item; m_OpenAssetLibraryDetailPopup = true; }, [] {}, {});
			// Leave the bounded thumbnail cache available to cards in view as the library grows.
			UI::Rect bounds;
			const bool visible = m_Document->GetBounds(id, bounds);
			const auto texture = fetching || !visible ? 0 : m_LibraryThumbnails.RequestRuntime(item.ThumbnailUrl, item.Version);
			const bool loading = visible && !texture && !item.ThumbnailUrl.empty() &&
				(fetching || m_LibraryThumbnails.GetState(item.ThumbnailUrl, item.Version) != LibraryThumbnails::State::Failed);
			if (loading) loadingBorder(m_Tree.MutableNodes().back());
			auto body = Group(id, Kind::Column, 0, 5, 10);
			if (!visible && !item.ThumbnailUrl.empty()) Group(body, Kind::Box, 114);
			else if (loading) Skeleton(body, 114);
			else Picture(body, item.Name, texture, 0, 114);
			Text(body, item.Name, 18, 0, 24);
			Text(body, item.ShortDescription, 14, m_Colors.Muted);
			Text(body, item.Author + "   " + item.Version, 13, m_Colors.Muted, 20);
		}
		if (!count) Note(list, FNK_TR("launcher.asset_library.empty"));
		if (count % columns)
			for (size_t i = count % columns; i < size_t(columns); ++i) Group(line, Kind::Spacer);
	}

	void UILauncher::LibraryDialogs() {
		if (m_OpenAssetLibraryTrustPopup) {
			BeginDialog(550, FNK_TR("launcher.asset_library.trust.title"));
			Note(m_Body, FNK_TR("launcher.asset_library.trust.body"), m_Colors.Text);
			Footer(m_OpenAssetLibraryTrustPopup, FNK_TR("launcher.asset_library.trust.cancel"),
				FNK_TR("launcher.asset_library.trust.acknowledge"), [this] {
					if (!m_PendingTrustedDownload) return;
					m_Settings.AssetLibraryTrustAck[ResolveAssetLibraryUrl()] = true;
					m_Settings.Save();
					m_OpenAssetLibraryTrustPopup = false;
					StartAssetLibraryDownload(*m_PendingTrustedDownload);
					m_PendingTrustedDownload.reset();
				});
		} else if (m_OpenAssetLibraryDonePopup) {
			BeginDialog(551, FNK_TR("launcher.asset_library.done.title"));
			Note(m_Body, FNK_TR("launcher.asset_library.done.body"), m_Colors.Text);
			Footer(m_OpenAssetLibraryDonePopup, FNK_TR("launcher.asset_library.done.ok"));
		} else if (m_OpenAssetLibraryDetailPopup && m_Detail) {
			const auto& item = *m_Detail;
			BeginDialog(552, item.Name);
			Note(m_Body, Localization::Format("launcher.asset_library.author_prefix", item.Author));
			Note(m_Body, item.Version + "    " + item.License + "    " + item.Category);
			if (!item.EngineMinVersion.empty()) Note(m_Body, "Funke " + item.EngineMinVersion + "+");
			for (const auto& package : item.RequiredPackages) Note(m_Body, package);
			Note(m_Body, item.Description, m_Colors.Text);
			const bool compatible = item.EngineMinVersion.empty() || Version::IsAtLeast(FNK_VERSION, item.EngineMinVersion);
			if (!compatible) Note(m_Body, "Requires Funke " + item.EngineMinVersion, m_Colors.Error);
			std::scoped_lock lock(m_AssetLibraryTask.Mutex);
			Footer(m_OpenAssetLibraryDetailPopup, FNK_TR("launcher.asset_library.close"), FNK_TR("launcher.asset_library.download"),
				[this] { m_OpenAssetLibraryDetailPopup = false; StartAssetLibraryDownload(*m_Detail); }, compatible && !m_AssetLibraryTask.Running);
		}
	}
}
