#pragma once
#include "Systems/LauncherController.hpp"
#include "Localization/Localization.hpp"
#include "Serialization/Path.hpp"
#include "EditorIcons.hpp"
#include <WidgetTree.hpp>

namespace Funke {
	class UILauncher final : public LauncherController {
	public:
		UILauncher() : LauncherController("UILauncher") { m_LibraryThumbnails.UseRuntimeTextures(); }
		void OnUpdate(Application& app, float dt) override;
		void OnDetach(Application& app) override;
		void Shutdown();

	private:
		using Key = UI::Key;
		using Kind = UI::Kind;
		using Icon = UI::Kit::Icon;
		using Action = std::function<void()>;
		using Handler = std::function<void(const UI::Event&)>;
		using Choices = std::vector<std::pair<std::string, Action>>;
		enum class Tone { Normal, Primary, Danger, Selected, Quiet };
		struct Palette {
			uint32_t Canvas, Sidebar, Text, Muted, Surface, Card, Border, Accent, Primary, Tint, Error;
		};
		void Theme();
		void Build();
		void Sidebar(Key parent);
		void Projects(Key parent);
		void ProjectMenu(LauncherProjectEntry entry, float x, float y);
		void Templates(Key parent);
		void TemplatePicker(Key parent, float width);
		void TemplateMenu(ProjectTemplate item, float x, float y);
		void NewProject(Key parent);
		void Library(Key parent);
		void Skeleton(Key parent, float height, float widthPercent = 100);
		void AnimateSkeletons();
		static constexpr Key SkeletonBase = 1ull << 59;
		size_t m_SkeletonCount = 0;
		std::vector<float> m_SkeletonWidths;
		void Settings(Key parent);
		static constexpr Key ThemeField = 405;
		static constexpr Key ProjectNameField = 323, ProjectLocationField = 324;
		bool m_CreateRequested = false;
#if defined(FNK_PLATFORM_MACOS)
		static constexpr auto RevealKey = "launcher.context.reveal_in_finder";
#elif defined(FNK_PLATFORM_LINUX)
		static constexpr auto RevealKey = "launcher.context.show_in_file_manager";
#else
		static constexpr auto RevealKey = "launcher.context.open_in_explorer";
#endif
		void Dialogs();
		void ProjectDialogs();
		void TemplateDialogs();
		void LibraryDialogs();
		void InvalidatePreview(const std::string& path) override;
		uint64_t Preview(const std::string& path);
		void PumpPreviews();

		UI::Widget& Add(Key id, Key parent, Kind type, std::string_view text = {}, std::string_view name = {}, std::string_view hint = {});
		Key Group(Key parent, Kind kind, float height = 0, float gap = 0, float padding = 0, float width = 0, Key id = 0, std::string_view tip = {});
		Key Scroll(Key parent, Key id, float gap = 10);
		void Text(Key parent, std::string_view label, float size = 15, uint32_t color = 0, float height = 0,
			bool wrap = false, UI::TextAlign align = UI::TextAlign::Left);
		void Note(Key parent, std::string_view label, uint32_t color = 0);
		void Header(Key parent, const std::string& title, const std::string& subtitle);
		UI::Widget& Button(Key parent, Key id, std::string_view label, Action click, float width = 0,
			Tone tone = Tone::Normal, Icon icon = {}, bool enabled = true, std::string_view tip = {}, float height = 34);
		void Chip(Key parent, std::string_view label);
		void Field(Key parent, Key id, std::string_view value, std::string_view hint,
			std::function<void(std::string)> change, Action commit = {}, float height = 34);
		template<size_t N>
		void InputBox(Key parent, Key id, char (&value)[N], std::string label, bool browse = false, float height = 34,
			std::string_view hint = {}) {
			const bool compact = height < 30;
			if (compact && label.ends_with(':')) label.pop_back();
			Text(parent, label, compact ? 13.5f : 14.f, m_Colors.Muted, compact ? 18.f : 19.f);
			const auto row = Group(parent, Kind::Row, height, 6);
			auto set = [&value](const std::string& s) { std::snprintf(value, N, "%s", s.c_str()); };
			Field(row, id, value, hint.empty() ? std::string_view(label) : hint, set, {}, height);
			if (compact) m_Tree.MutableNodes().back().Style = UI::CustomFocus;
			if (browse) Button(row, id + 1, {}, [label, set] {
				if (const auto path = PickFolder(label); !path.empty()) set(path);
			}, height, Tone::Normal, UIEditor::EditorIcons::Get("open_folder", compact ? 15.f : 18.f, UI::Kit::Icons::FolderOpen),
				true, FNK_TR("launcher.settings.browse"), height);
		}
		void Search(Key parent, Key id, std::string& value, const std::string& hint, float height = 34);
		void Dropdown(Key parent, Key id, const std::vector<std::string>& choices, int current, std::function<void(int)> changed,
			float width = 0, std::string_view name = {});
		void ProjectChoices(Key owner, Choices actions);
		void Context(float x, float y, Choices actions, std::initializer_list<Icon> icons);
		void Card(Key parent, Key id, std::string_view name, bool selected, Action choose, Action open, Action more);
		void Picture(Key parent, std::string_view name, uint64_t texture, float width, float height);
		void BeginDialog(Key id, const std::string& title, bool busy = false);
		void Footer(bool& visible, const std::string& cancel, const std::string& confirm = {}, Action action = {},
			bool enabled = true, Tone tone = Tone::Primary);
		template<class T>
		void Progress(Key parent, T& task) {
			std::scoped_lock lock(task.Mutex);
			auto& bar = Add(0, parent, Kind::Progress);
			bar.Height = 6;
			bar.Value = task.Progress;
			bar.Accent = m_Colors.Accent;
			Note(parent, task.Stage);
		}

		UI::Document* m_Document = nullptr;
		UI::WidgetTree m_Tree;
		std::unordered_map<Key, Handler> m_Handlers;
		Palette m_Colors{};
		Key m_Next = 0, m_Modal = 0, m_Body = 0, m_DialogFooter = 0, m_Focus = 0;
		Key m_MenuOwner = 0, m_LastClick = 0;
		double m_Clock = 0, m_ClickAt = 0;
		bool m_Busy = false, m_Compact = false;
		float m_Width = 0, m_Height = 0, m_ContentWidth = 0;
		UI::Kit::ContextMenu m_Context{ 20000 };
		Choices m_Menu;
		std::string m_LibrarySearch;
		std::optional<AssetLibraryEntry> m_Detail;
		struct Image {
			uint64_t Texture = 0;
			double Checked = -10, Used = 0;
			std::filesystem::file_time_type Stamp{};
			std::future<std::unique_ptr<ImageData>> Pending;
		};
		std::unordered_map<std::string, Image> m_Images;
		size_t m_Decoding = 0;
	};
}
