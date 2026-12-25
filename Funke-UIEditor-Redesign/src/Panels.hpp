#pragma once
// The editor shell's panels on the Funke.UI control kit. Each panel draws into its DockSpace content and owns a key
// range of its own (see k_*First below); the shell routes keys, events and frame updates to every panel.
#include "Gui/WidgetEditState.hpp"
#include "EditorContext.hpp"
#include "EditorIcons.hpp"

#include <FunkeUIKit.hpp>

#include <atomic>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Funke { struct ComponentInfo; }

namespace Funke::UIEditor {
	using UI::Key;
	namespace Kit = UI::Kit;

	// Key ranges; no two may overlap.
	inline constexpr Key k_RootKey = 1, k_OverlayKey = 2, k_ChromeKey = 3, k_DockHostKey = 4;
	inline constexpr Key k_ToastKey = 14, k_ToastIconKey = 15, k_ToastTextKey = 16;
	inline constexpr Key k_MenuFirst = 10'000, k_ToolbarFirst = 20'000, k_StatusFirst = 25'000, k_ContextFirst = 30'000;
	inline constexpr Key k_DockFirst = 100'000;
	inline constexpr Key k_HierarchyFirst = 200'000, k_InspectorFirst = 300'000, k_GameViewFirst = 400'000, k_EditorViewFirst = 410'000;
	inline constexpr Key k_ProjectFirst = 500'000, k_LogFirst = 600'000, k_AnimationFirst = 700'000;
	// The Animation panel's controls reach about 2'005'000; the Animator panel's span four 2^20 ranges from here.
	inline constexpr Key k_AnimatorFirst = 3'000'000;
	inline constexpr Key k_ProfilerFirst = 8'000'000, k_StringsFirst = 10'000'000;
	inline constexpr Key k_TreeFirst = Key(1) << 26, k_GridFirst = Key(1) << 28, k_AssetsFirst = Key(1) << 30, k_LogListFirst = Key(1) << 32;

	inline constexpr uint32_t k_EntityDragGroup = 0xE171, k_ComponentDragGroup = 0xC0E7;

	// Capture the row at pickup. The visible row index can change while scrolling or filtering.
	struct EntityDrag {
		Key Source = 0;
		Scene* Owner = nullptr;
		EntityHandle Handle = entt::null;
		uint64_t PersistentId = 0;
		EntityHandle Resolve(EditorContext& context, Key source) const;
	};

	enum class StatusTone : uint8_t { Info, Warning, Error };

	// What panels ask of the shell: a rebuild, a status message, the shared context menu and the active palette.
	class ShellHost {
	public:
		EntityDrag DraggedEntity;
		WidgetEditState WidgetEdit;
		struct AssetPreview {
			std::string Path, Name;
			bool Material = false;
			bool Active() const { return !Path.empty(); }
		} Preview;
		virtual ~ShellHost() = default;
		// Workers handle disk I/O. Their completion runs on the editor thread before editing resumes.
		using Completion = std::function<void()>;
		using FileWork = std::function<Completion(std::atomic<int>&)>;
		// After the worker finishes, optionally advance main-thread-only registry work
		// one frame at a time before publishing the result.
		using FileIndex = std::function<bool(std::atomic<int>&)>;
		virtual bool StartFileWork(std::string title, FileWork work, FileIndex index = {}) = 0;
		// Copies files for the asset history while the editor stays usable; requests run one after another. Clicking the
		// status bar item cancels, and the completion runs either way.
		using HistoryWork = std::function<Completion(AssetFileHistory::Progress&)>;
		virtual void StartHistoryWork(HistoryWork work) = 0;
		virtual EditorContext& Context() = 0;
		virtual const Kit::Palette& Palette() const = 0;
		// Rebuilds the widget tree after this frame's events.
		virtual void Invalidate() = 0;
		// A message in the status bar for a few seconds, also written to the log.
		virtual void ShowStatus(std::string text, StatusTone tone = StatusTone::Info) = 0;
		// Opens the shared context menu at (x, y) in canvas units.
		virtual void OpenContextMenu(std::vector<Kit::MenuItem> items, float x, float y) = 0;
		// Shows a panel (opens it if closed and chooses its tab).
		virtual void FocusPanel(const std::string& key) = 0;
		virtual bool IsPanelShown(const std::string& key) const = 0;
		// Loads another scene of the project into the editor (after this frame), asking first about unsaved changes.
		virtual void RequestSceneLoad(const std::string& sceneName) = 0;
		// Runs a named command of any panel or the shell ("view.frame"); true when one ran it.
		virtual bool RunCommand(std::string_view command) = 0;
		// A modal question: OK runs done (Cancel and Escape do nothing).
		virtual void Confirm(std::string title, std::string message, std::string ok, std::function<void()> done) = 0;
		// A modal text field: OK runs done with the text.
		virtual void AskText(std::string title, std::string message, std::string text, std::function<void(const std::string&)> done, bool multiline = false) = 0;
	};

	class Panel {
	public:
		explicit Panel(ShellHost& host) : m_Host(host) {}
		virtual ~Panel() = default;
		Panel(const Panel&) = delete;
		Panel& operator=(const Panel&) = delete;
		// The panel's widgets under its dock content (a Stack).
		virtual void Build(UI::WidgetTree& tree, Key content) = 0;
		virtual void BuildPopup(UI::WidgetTree&, Key) {}
		virtual bool HandleEvent(UI::Document&, const UI::Event&) { return false; }
		virtual void HandleKeys(UI::Document&, const Kit::Keys&) {}
		// Commit live gestures before history, saving or switching play state.
		virtual void FinishEdits() {}
		// Rebind scene-dependent state before handling input for the new scene.
		virtual void OnSceneLoaded() {}
		// Every frame before input: pull scene, log or file changes into the controls.
		virtual void Update(UI::Document&, float) {}
		virtual void Apply(const Kit::Palette&) {}
		// A named command from a menu or shortcut ("entity.delete"); true when the panel ran it.
		virtual bool RunCommand(std::string_view) { return false; }
		// The state of a toggle command ("view.grid"), for check marks in menus; false when the panel has none.
		virtual bool QueryFlag(std::string_view, bool&) const { return false; }
		// After the tree was submitted: for work that needs the new widgets (focusing a rename field).
		virtual void AfterRebuild() {}
		// Debug and automation: named parts ("row:Crate") and their widget keys.
		virtual void ListParts(std::vector<std::pair<std::string, Key>>&) {}

	protected:
		ShellHost& m_Host;
	};

	// Entities shown in the panels are keyed by their persistent scene ID, as text.
	std::string EntityKey(const Scene& scene, EntityHandle entity);
	EntityHandle EntityFromKey(Scene& scene, const std::string& key);
	std::string EntityName(const Scene& scene, EntityHandle entity);
	// Resolve component icons before loading their textures. File icons keep their original art.
	std::string_view ComponentGlyph(std::string_view icon);
	std::string_view ComponentIconName(const ComponentInfo& info);
	uint32_t ComponentIconTint(std::string_view icon, const Kit::Palette& palette);
	Kit::Icon EntityIcon(const Scene& scene, EntityHandle entity, const Kit::Palette& palette, uint32_t& color, float size);
	// File type icon by extension (open_folder for folders); color is 0 for the colored file icons.
	std::string_view FileIconName(const std::filesystem::path& path, bool folder);
	Kit::Icon FileIcon(const std::filesystem::path& path, bool folder, const Kit::Palette& palette, uint32_t& color, float size);

	class StringTablesPanel : public Panel {
	public:
		using Panel::Panel;
		virtual bool Dirty() const = 0;
		virtual bool Save() = 0;
	};
	std::unique_ptr<StringTablesPanel> CreateStringTablesPanel(ShellHost& host);
	std::unique_ptr<Panel> CreateProfilerPanel(ShellHost& host);
	std::unique_ptr<Panel> CreateHierarchyPanel(ShellHost& host);
	std::unique_ptr<Panel> CreateInspectorPanel(ShellHost& host);
	std::unique_ptr<Panel> CreateViewportPanel(ShellHost& host, bool gameView);
	std::unique_ptr<Panel> CreateProjectPanel(ShellHost& host);
	std::unique_ptr<Panel> CreateLogPanel(ShellHost& host);
	std::unique_ptr<Panel> CreateAnimationPanel(ShellHost& host);
	std::unique_ptr<Panel> CreateAnimatorPanel(ShellHost& host);

	// Small widget helpers shared by the panels.
	UI::Widget MakeWidget(Key id, Key parent, UI::Kind kind);
	UI::Widget MakeLabel(Key id, Key parent, uint32_t color, float fontSize);
	// The message column fills the remaining panel space. Append an optional action to column.
	void BuildEmptyState(UI::WidgetTree& tree, Key column, Key parent, const Kit::Palette& palette, Kit::Icon icon,
		std::string_view title, std::string_view text);
}
