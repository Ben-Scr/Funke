#include "UILauncher.hpp"
#include "Core/Application.hpp"
#include "Core/Input.hpp"
#include "Core/KeyCode.hpp"
#include "Core/MouseButton.hpp"
#include "Core/Time.hpp"
#include "Core/Version.hpp"
#include "Core/Window.hpp"
#include "Graphics/ImageProcessing.hpp"
#include "Graphics/TextureManager.hpp"
#include "Gui/ScreenOverlay.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneManager.hpp"
#include "Systems/UIFocusSystem.hpp"

#include <algorithm>

namespace Funke {
	namespace Glyph = UI::Kit::Icons;

	void UILauncher::OnUpdate(Application& app, float dt) {
		LauncherController::OnUpdate(app, dt);
		auto scene = SceneManager::GetLoadedScene("UILauncher").lock();
		if (!scene || !scene->IsLoaded()) return;
		if (!m_Document) {
			if (m_Settings.Theme == ThemeSetting::Custom) m_Settings.Theme = ThemeSetting::Auto;
			m_Document = UI::Mount(*scene);
			if (!m_Document) return;
			m_Document->SetScrollbarArrows(true);
			m_Document->SetFlatControls(true);
			scene->DisableSystem<UIFocusSystem>();
		}
		const auto* viewport = Window::GetMainViewport();
		if (!viewport) return;
		const Vec2 mouse = Input::GetMousePosition();
		const bool shift = Input::GetKey(KeyCode::LeftShift) || Input::GetKey(KeyCode::RightShift);
		const bool tab = Input::GetKeyDown(KeyCode::Tab);
		ScreenInput frame{ float(viewport->GetWidth()), float(viewport->GetHeight()), mouse.x, mouse.y,
			Input::ScrollValue(), Time::GetUnscaledDeltaTime(), true,
			Input::GetMouseDown(MouseButton::Left), Input::GetMouse(MouseButton::Left), Input::GetMouseUp(MouseButton::Left),
			tab && !shift, tab && shift, Input::GetKeyDown(KeyCode::Left), Input::GetKeyDown(KeyCode::Right),
			Input::GetKeyDown(KeyCode::Enter) || Input::GetKeyDown(KeyCode::KpEnter), Input::GetKeyDown(KeyCode::Esc) };
		m_Clock += Time::GetUnscaledDeltaTime();
		const bool menuOpen = m_Context.IsOpen() || m_MenuOwner != 0;
		if (m_Context.IsOpen()) {
			UI::Kit::Keys keys;
			UI::Kit::ReadEngineKeys(keys);
			m_Context.HandleKeys(*m_Document, keys);
			frame.Activate = frame.Cancel = false;
		}
		const auto focus = m_Document->Focused();
		UI::DropdownState dropdown;
		const bool popup = menuOpen || m_Modal || (focus && m_Document->GetDropdown(focus, dropdown) && dropdown.Highlighted >= 0);
		const bool shortcut = !popup && frame.Activate;
		m_CreateRequested = shortcut && m_ActivePage == LauncherPage::NewProject
			&& (!focus || focus == ProjectNameField || focus == ProjectLocationField);
		for (auto* overlay : ScreenOverlay::All(*scene)) overlay->Update(frame);
		m_Context.Update(*m_Document, Time::GetUnscaledDeltaTime());
		std::array<UI::Event, 64> events;
		while (const size_t count = m_Document->Poll(events)) {
			m_LastInteraction = m_Clock;
			for (size_t i = 0; i < count; ++i) {
				auto e = events[i];
				if (m_Context.HandleEvent(*m_Document, e)) continue;
				if (e.Id == m_MenuOwner && e.Type == UI::EventType::Select && size_t(e.Value) < m_Menu.size()) {
					m_Menu[size_t(e.Value)].second();
				} else if (e.Id == m_MenuOwner && e.Type == UI::EventType::Closed) {
					m_Menu.clear();
					m_MenuOwner = 0;
				} else {
					// Right clicks can land on the thumbnail or label inside a card.
					if (e.Type == UI::EventType::ContextMenu) {
						UI::Widget spec;
						while (e.Id && !m_Handlers.contains(e.Id) && m_Document->GetWidget(e.Id, spec)) e.Id = spec.Parent;
					}
					if (auto it = m_Handlers.find(e.Id); it != m_Handlers.end()) it->second(e);
				}
			}
			if (count < events.size()) break;
		}
		if (shortcut && !focus && m_ActivePage == LauncherPage::Projects) {
			if (const auto* project = GetSelectedProject()) OpenProject(*project);
		}
		if (frame.Cancel && !popup && !m_IsCreating && !m_Document->FocusedField())
			EndCreateProject();

		PollProjectTemplates();
		PumpPreviews();
		m_LibraryThumbnails.Pump();
		if (m_StartupWorkDone) {
			PollTasks();
			if (m_PendingCreatedProjectOpen) {
				OpenProject(*m_PendingCreatedProjectOpen);
				m_PendingCreatedProjectOpen.reset();
			}
			if (!m_AutomationDialog.empty() && m_AutomationDialog != "project-menu") RunAutomationDialog();
			UpdateProgressPopup();
		}
		if (m_CloseDuplicatePopup) m_OpenDuplicatePopup = m_CloseDuplicatePopup = false;
		if (m_CloseRefreshTemplatePopup) m_OpenRefreshTemplatePopup = m_CloseRefreshTemplatePopup = false;
		Theme();
		const float scale = std::max(.01f, UI::GetScale(*m_Document));
		UIEditor::EditorIcons::SetScale(scale);
		m_Width = viewport->GetWidth() / scale;
		m_Height = viewport->GetHeight() / scale;
		m_SkeletonCount = 0;
		Build();
		if (!m_Tree.Submit(*m_Document)) {
			FNK_CORE_ERROR_TAG("UILauncher", "Widget submission failed");
			return;
		}
		AnimateSkeletons();
		if (m_ActivePage == LauncherPage::Settings && m_StartupWorkDone) {
			using UIEditor::EditorIcons::Get;
			const uint64_t icons[] = { Get("monitor", 16).Texture, Get("theme_dark", 16).Texture, Get("theme_light", 16).Texture };
			m_Document->SetDropdownIcons(ThemeField, icons);
		}
		if (m_Focus) {
			if (m_Document->SetFocus(m_Focus)) m_Document->Edit(UI::EditAction::SelectAll);
			m_Focus = 0;
		}
		const auto cursor = m_Document->GetCursor();
		app.GetWindow()->SetSystemCursor(cursor == UI::Cursor::Text ? SystemCursor::Text :
			cursor == UI::Cursor::Pointer ? SystemCursor::Pointer : SystemCursor::None);
		const Vec2 delta = Input::GetMouseDelta();
		if (delta.x || delta.y || Input::GetMouse(MouseButton::Left)) m_LastInteraction = m_Clock;
		if (!m_SkeletonCount && m_Clock - m_LastInteraction > 1.25 && Window::GetSecondsSinceUserEvent() > 1.25) app.RequestIdleWait(45);
	}

	void UILauncher::Theme() {
		const bool dark = IsEffectiveThemeDark();
		if (m_LastAppliedDarkTheme != dark) {
			Application::GetWindow()->SetTitlebarDarkMode(dark);
			m_LastAppliedDarkTheme = dark;
		}
		m_Colors = dark
			? Palette{ 0x181818ff, 0x131313ff, 0xecececff, 0xa7a7a7ff, 0x292929ff, 0x212121ff,
				0xffffff20, 0x1e97e7ff, 0x0866abff, 0x183348ff, 0xf47b77ff }
			: Palette{ 0xf2f3f5ff, 0xfcfcfcff, 0x1e2025ff, 0x626671ff, 0xe3e5e9ff, 0xffffffff,
				0x1a243823, 0x2f6bdbff, 0x265fc3ff, 0xdde9fcff, 0xb32629ff };
		UI::Theme t;
		t.FontSize = 15;
		t.Foreground = m_Colors.Text;
		t.Surface = m_Colors.Surface;
		t.Accent = t.Focus = t.Link = m_Colors.Accent;
		t.Hover = dark ? 0x353535ff : 0xd7dbe0ff;
		t.Pressed = dark ? 0x404040ff : 0xcacdd5ff;
		t.Border = m_Colors.Border;
		t.ScrollbarWidth = 8.5f;
		t.Scrollbar = dark ? 0x464646ff : 0xa8b3c2ff;
		t.ScrollbarHover = dark ? 0x6e6e6eff : 0x7a8a9eff;
		t.Radius = 6;
		t.Transition = .1f;
		m_Document->SetTheme(t);
		auto palette = dark ? UI::Kit::Palette::FunkeEditorDark() : UI::Kit::Palette::FunkeEditorLight();
		palette.Popup = m_Colors.Card;
		palette.Text = m_Colors.Text;
		palette.Highlight = m_Colors.Tint;
		palette.Border = m_Colors.Border;
		m_Context.Apply(palette);
		UI::SetScaling(*m_Document, { UI::ScaleMode::Display, GetEffectiveFontScale() });
	}

	void UILauncher::Build() {
		m_Tree.Clear();
		m_Handlers.clear();
		m_Next = 1ull << 60;
		const auto previousModal = std::exchange(m_Modal, 0);
		auto& root = Add(1, 0, Kind::Stack);
		root.Background = m_Colors.Canvas;
		if (!m_StartupWorkDone) {
			const auto logo = UIEditor::EditorIcons::Get("funke_brand", 86);
			UI::Kit::AddIcon(m_Tree, ++m_Next, 1, logo, 86, m_Colors.Text);
			m_Tree.MutableNodes().back().AlignX = .5f;
			return;
		}
		const auto row = Group(1, Kind::Row);
		m_Compact = m_Width < 810 || m_Height < 420;
		const float side = m_Compact ? 58.f : 184.f;
		const auto sidebar = Group(row, Kind::Column, 0, 6, m_Compact ? 9.f : 8.f, side);
		m_Tree.MutableNodes().back().Background = m_Colors.Sidebar;
		Sidebar(sidebar);
		Group(row, Kind::Box, 0, 0, 0, 1);
		m_Tree.MutableNodes().back().Background = m_Colors.Border;
		const float pad = m_Compact ? 10.f : 24.f;
		m_ContentWidth = m_Width - side - 1 - 2 * pad;
		const bool create = !m_Compact && m_ActivePage == LauncherPage::NewProject;
		if (create) Group(row, Kind::Spacer, 0, 0, 0, 4);
		const auto content = Group(row, Kind::Column, 0, 12, create ? 20.f : pad, 0, 10 + Key(m_ActivePage));
		if (create) Group(row, Kind::Spacer, 0, 0, 0, 4);
		switch (m_ActivePage) {
			case LauncherPage::Projects: Projects(content); break;
			case LauncherPage::Settings: Settings(content); break;
			case LauncherPage::Templates: Templates(content); break;
			case LauncherPage::NewProject: NewProject(content); break;
			case LauncherPage::AssetLibrary: Library(content); break;
		}
		Dialogs();
		if (m_Modal != previousModal) {
			switch (m_Modal) {
				case 610: m_Focus = 710; break;
				case 612: m_Focus = 712; break;
				case 620: case 621: m_Focus = 720; break;
			}
		}
		if (m_Modal) m_Context.Close();
		else if (m_Context.IsOpen()) m_Context.BuildPopup(m_Tree, 1);
	}

	void UILauncher::Sidebar(Key parent) {
		const auto brand = Group(parent, Kind::Row, m_Compact ? 38.f : 58.f, 10);
		const auto logo = UIEditor::EditorIcons::Get("funke_brand", 36);
		UI::Kit::AddIcon(m_Tree, ++m_Next, brand, logo, 36, m_Colors.Text);
		if (!m_Compact) {
			const auto col = Group(brand, Kind::Column, 42);
			m_Tree.MutableNodes().back().AlignY = .5f;
			Text(col, "Funke", 21, 0, 23);
			Text(col, FNK_VERSION, 14, m_Colors.Muted, 19);
		}
		auto nav = [&](LauncherPage page, const std::string& label, Icon icon) {
			const bool selected = (m_ActivePage == LauncherPage::NewProject ? m_CreateReturnPage : m_ActivePage) == page;
			const Key id = 100 + Key(page);
			auto& tab = Button(parent, id, {}, [this, page] {
				if (m_ActivePage == LauncherPage::Settings) SaveProjectDefaults();
				if (page == LauncherPage::Templates) RefreshProjectTemplates();
				m_ActivePage = page;
			}, 0, selected ? Tone::Selected : Tone::Quiet, {}, true, label, 35);
			const bool dark = m_LastAppliedDarkTheme.value_or(true);
			if (selected) tab.Background = 0x00000001;
			const auto row = Group(id, m_Compact ? Kind::Stack : Kind::Row, 0, 9);
			if (selected) {
				auto& fill = m_Tree.MutableNodes().back();
				fill.Background = dark ? 0x303030ff : 0xe4e4e4ff;
				fill.Radius = 6;
			}
			if (!m_Compact) Group(row, Kind::Spacer, 0, 0, 0, 1);
			UI::Kit::AddIcon(m_Tree, ++m_Next, row, icon, 18, selected ? m_Colors.Text : dark ? 0x808080ff : 0x676767ff);
			if (!m_Compact) Text(row, label);
		};
		// Filled 20-unit paths from the original launcher's NavigationIcon.
		constexpr Icon folder{ "M0 0M20 20M2 5Q2 3 4 3H8L10.5 5.5H16Q18 5.5 18 7.5V15Q18 17 16 17H4Q2 17 2 15Z", true };
		constexpr Icon layout{ "M0 0M20 20M1 3.5Q1 2 2.5 2H17.5Q19 2 19 3.5V6.5Q19 8 17.5 8H2.5Q1 8 1 6.5Z"
			"M1 11.5Q1 10 2.5 10H6.5Q8 10 8 11.5V16.5Q8 18 6.5 18H2.5Q1 18 1 16.5Z"
			"M10 11.5Q10 10 11.5 10H17.5Q19 10 19 11.5V16.5Q19 18 17.5 18H11.5Q10 18 10 16.5Z", true };
		constexpr Icon package{ "M0 0M20 20M10 1.5L18 5.5L10 9.5L2 5.5ZM2 7.5L9 11.1V19L2 15.5ZM11 11.1L18 7.5V15.5L11 19Z", true };
		nav(LauncherPage::Projects, FNK_TR("launcher.nav.projects"), folder);
		nav(LauncherPage::Templates, FNK_TR("launcher.nav.templates"), layout);
		nav(LauncherPage::AssetLibrary, FNK_TR("launcher.nav.asset_library"), package);
		Group(parent, Kind::Spacer);
		nav(LauncherPage::Settings, FNK_TR("launcher.nav.settings"), UIEditor::EditorIcons::Get("launcher_gear", 18, Glyph::Gear));
	}

	uint64_t UILauncher::Preview(const std::string& path) {
		if (path.empty()) return 0;
		auto& image = m_Images[path];
		image.Used = m_Clock;
		if (m_Decoding >= 2 || image.Pending.valid() || m_Clock - image.Checked < 2) return image.Texture;
		image.Checked = m_Clock;
		std::error_code ec;
		const auto stamp = std::filesystem::last_write_time(Path::FromUtf8(path), ec);
		if (ec) {
			if (image.Texture) TextureManager::DestroyRuntimeTexture(std::exchange(image.Texture, 0));
			image.Stamp = {};
			return 0;
		}
		if (stamp == image.Stamp) return image.Texture;
		image.Stamp = stamp;
		image.Pending = std::async(std::launch::async, [path] {
			try { return ImageProcessing::LoadTexturePreview(path.c_str(), 768, false); }
			catch (...) { return std::unique_ptr<ImageData>{}; }
		});
		++m_Decoding;
		return image.Texture;
	}

	void UILauncher::InvalidatePreview(const std::string& path) {
		if (auto it = m_Images.find(path); it != m_Images.end()) {
			it->second.Stamp = {};
			it->second.Checked = -10;
		}
	}

	void UILauncher::PumpPreviews() {
		std::erase_if(m_Images, [this](auto& pair) {
			auto& image = pair.second;
			if (image.Pending.valid()) {
				if (image.Pending.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return false;
				--m_Decoding;
				auto data = image.Pending.get();
				if (image.Texture) TextureManager::DestroyRuntimeTexture(std::exchange(image.Texture, 0));
				if (data) image.Texture = TextureManager::CreateRuntimeTexture(data->Width, data->Height, data->Pixels, Filter::Bilinear);
			}
			if (m_Clock - image.Used < 5) return false;
			if (image.Texture) TextureManager::DestroyRuntimeTexture(image.Texture);
			return true;
		});
	}

	void UILauncher::Shutdown() {
		if (m_Document) UI::Unmount(*m_Document);
		m_Document = nullptr;
		m_LibraryThumbnails.Shutdown();
		for (auto& [_, image] : m_Images) if (image.Texture) TextureManager::DestroyRuntimeTexture(image.Texture);
		m_Images.clear();
		UIEditor::EditorIcons::Shutdown();
	}

	void UILauncher::OnDetach(Application& app) {
		Shutdown();
		LauncherController::OnDetach(app);
	}
}
