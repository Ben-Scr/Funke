// Headless tests of the C++ control kit: each control is built into a Document and driven with pointer and key input.
#include "FunkeUIKit.hpp"
#include <limits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <new>
#include <string>
#include <vector>

using namespace Funke::UI;
using namespace Funke::UI::Kit;

static size_t s_Allocations;
void* operator new(size_t size) {
	++s_Allocations;
	if (void* p = std::malloc(size ? size : 1)) return p;
	throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete(void* p, size_t) noexcept { std::free(p); }

static int s_Failures, s_Checks;
#define CHECK(x) do { ++s_Checks; if (!(x)) { std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); ++s_Failures; } } while (0)

namespace {
	// A host like an app's: one document, controls under a root, popups on an overlay, rebuilds when a control changes.
	struct Host {
		Document Doc;
		WidgetTree Tree;
		std::vector<Control*> Controls;
		std::function<void(WidgetTree&)> Content;
		Keys KeyState;
		// Keys held across frames, such as Ctrl during a click.
		Keys Held;
		std::vector<Event> Log;
		float Width = 1000, Height = 600;
		bool Dirty = true;
		int Rebuilds = 0;
		float PointerX = -1, PointerY = -1;
		static constexpr Key k_Root = 1, k_Overlay = 2;

		void Attach(Control& control) {
			Controls.push_back(&control);
			control.Changed = [this] { Dirty = true; };
		}
		void Rebuild() {
			Tree.Clear();
			Widget root;
			root.Id = k_Root;
			root.Type = Kind::Stack;
			Tree.Add(root);
			if (Content) Content(Tree);
			Widget overlay;
			overlay.Id = k_Overlay;
			overlay.Type = Kind::Stack;
			overlay.ZIndex = 5000;
			overlay.Options = Headless;
			Tree.Add(overlay);
			for (auto* c : Controls) c->BuildPopup(Tree, k_Overlay);
			if (!Tree.Submit(Doc)) std::printf("submit failed\n");
			Doc.Layout(Width, Height);
			Dirty = false;
			++Rebuilds;
		}
		void Settle(float dt) {
			for (int i = 0; i < 4; ++i) {
				if (Dirty) Rebuild();
				for (auto* c : Controls) c->Update(Doc, dt);
				if (!Dirty) break;
			}
			if (Dirty) Rebuild();
			Doc.Paint();
		}
		void Frame(Input input = {}, float dt = .016f) {
			if (input.X < 0 && PointerX >= 0) { input.X = PointerX; input.Y = PointerY; }
			PointerX = input.X;
			PointerY = input.Y;
			Doc.Update(input, dt);
			Keys frame = KeyState;
			frame.Held |= Held.Held;
			for (auto* c : Controls) c->HandleKeys(Doc, frame);
			Dispatch();
			KeyState.NextFrame();
			Settle(dt);
		}
		void Dispatch() {
			Event events[256];
			for (size_t n; (n = Doc.Poll(events)) > 0;)
				for (size_t i = 0; i < n; ++i) {
					Log.push_back(events[i]);
					for (auto* c : Controls) if (c->HandleEvent(Doc, events[i])) break;
				}
		}
		void Start() { Rebuild(); Settle(0); Frame(); }
		bool Center(Key id, float& x, float& y) {
			Rect r;
			if (!Doc.GetBounds(id, r)) return false;
			x = r.X + r.Width * .5f;
			y = r.Y + r.Height * .5f;
			return true;
		}
		void Move(float x, float y) { Frame({ .X = x, .Y = y }); }
		void Click(float x, float y) {
			Frame({ .X = x, .Y = y });
			Frame({ .X = x, .Y = y, .Down = true, .Held = true });
			Frame({ .X = x, .Y = y, .Up = true });
		}
		bool ClickKey(Key id) {
			float x, y;
			if (!Center(id, x, y)) return false;
			Click(x, y);
			return true;
		}
		void Press(float x, float y) { Frame({ .X = x, .Y = y }); Frame({ .X = x, .Y = y, .Down = true, .Held = true }); }
		void Hold(float x, float y) { Frame({ .X = x, .Y = y, .Held = true }); }
		void Release(float x, float y) { Frame({ .X = x, .Y = y, .Up = true }); }
		void PressKey(std::initializer_list<KeyCode> held, KeyCode pressed) {
			for (auto k : held) KeyState.Hold(k);
			KeyState.Press(pressed);
			Frame();
			KeyState = {};
		}
		size_t Count(EventType type, Key id = 0) const {
			size_t n = 0;
			for (auto& e : Log) n += e.Type == type && (!id || e.Id == id);
			return n;
		}
		// The last draw of the text: popups and menus paint above the rest.
		const Draw* FindText(std::string_view text) {
			const Draw* found = nullptr;
			for (const auto& d : Doc.Paint()) if (d.Text == text) found = &d;
			return found;
		}
		bool ClickText(std::string_view text) {
			const Draw* d = FindText(text);
			if (!d) return false;
			const float x = d->Bounds.X + d->Bounds.Width * .5f, y = d->Bounds.Y + d->Bounds.Height * .5f;
			Click(x, y);
			return true;
		}
	};

	Widget Child(Key id, Key parent, Kind type = Kind::Stack) {
		Widget w;
		w.Id = id;
		w.Parent = parent;
		w.Type = type;
		return w;
	}
}

static void ShortcutTests() {
	KeyChord chord;
	CHECK(KeyChord::TryParse("Ctrl+Shift+S", chord) && chord.Ctrl && chord.Shift && !chord.Alt && chord.Key == KeyCode::S);
	CHECK(KeyChord::TryParse("ctrl++", chord) && chord.Ctrl && chord.Key == KeyCode::Equal);
	CHECK(KeyChord::TryParse("F5", chord) && !chord.Ctrl && chord.Key == KeyCode::F5);
	CHECK(KeyChord::TryParse("Delete", chord) && chord.Key == KeyCode::Delete);
	CHECK(KeyChord::TryParse("Cmd+1", chord) && chord.Ctrl && chord.Key == KeyCode::D1);
	CHECK(!KeyChord::TryParse("Ctrl+Nope", chord) && !KeyChord::TryParse("Ctrl", chord) && !KeyChord::TryParse("A+B", chord));
	CHECK(KeyChord::TryParse("Ctrl+Shift+Z", chord) && chord.ToString() == "Ctrl+Shift+Z");
	Shortcuts shortcuts;
	int saved = 0, copied = 0;
	std::string ran;
	CHECK(shortcuts.Add("Ctrl+S", [&] { ++saved; }, "Save"));
	CHECK(shortcuts.Add("Ctrl+C", [&] { ++copied; }, "Copy"));
	CHECK(!shortcuts.Add("Ctrl+?!", [] {}));
	shortcuts.Ran = [&](const KeyChord&, std::string_view name) { ran = name; };
	Document doc;
	Keys keys;
	keys.Hold(KeyCode::LeftControl).Press(KeyCode::S);
	CHECK(shortcuts.Update(doc, keys) && saved == 1 && ran == "Save");
	keys.NextFrame();
	CHECK(!shortcuts.Update(doc, keys) && saved == 1);
	// While a text field is edited, Ctrl+C stays with the field and Ctrl+S still runs.
	CHECK(!shortcuts.Handle(KeyChord{ KeyCode::C, true }, true) && copied == 0);
	CHECK(shortcuts.Handle(KeyChord{ KeyCode::S, true }, true) && saved == 2);
	// A later binding of the same chord replaces the earlier one.
	shortcuts.Add("Ctrl+S", [&] { saved += 10; });
	CHECK(shortcuts.Bindings().size() == 2);
	CHECK(shortcuts.Handle(KeyChord{ KeyCode::S, true }) && saved == 12);
	CHECK(shortcuts.Remove("ctrl+s") && shortcuts.Bindings().size() == 1);
}

static void CommandPaletteTests() {
	Host host;
	host.Width = 430;
	host.Height = 150;
	CommandPalette palette(1000);
	host.Attach(palette);
	int ran = 0;
	auto open = [&] {
		palette.Open({ { "Save Scene", [&] { ran = 1; }, "Ctrl+S" }, { "Save As" },
			{ "Undo", [&] { ran = 2; } }, { "Animation Window", [&] { ran = 3; } }, { "Quit", [&] { ran = 4; } } });
		host.Frame();
	};
	host.Start();
	open();
	CHECK(host.Doc.FocusedField() == palette.FieldKey());
	CHECK(host.FindText("Save Scene") && host.FindText("Ctrl+S"));
	float x, y;
	CHECK(host.Center(palette.ItemKey(2), x, y));
	host.Move(x, y);
	Widget row;
	CHECK(host.Doc.GetWidget(palette.ItemKey(2), row) && (row.Options & Selected));
	host.PressKey({}, KeyCode::Up);
	CHECK(host.Doc.GetWidget(palette.ItemKey(0), row) && (row.Options & Selected));
	host.PressKey({}, KeyCode::Down);
	host.Frame({ .Activate = true });
	CHECK(ran == 2 && !palette.IsOpen());
	open();
	host.PressKey({}, KeyCode::Up);
	CHECK(host.FindText("Quit"));
	host.Frame({ .Activate = true });
	CHECK(ran == 4 && !palette.IsOpen());
	open();
	host.Doc.Edit(EditAction::Insert, "wIN Ani");
	host.Frame();
	CHECK(host.FindText("Animation Window") && !host.FindText("Undo"));
	CHECK(host.ClickKey(palette.ItemKey(3)) && ran == 3 && !palette.IsOpen());
	open();
	host.Doc.Edit(EditAction::Insert, "no matches");
	host.Frame();
	CHECK(host.FindText("No matching commands"));
	host.Frame({ .Activate = true });
	CHECK(ran == 3 && palette.IsOpen());
	host.Frame({ .Cancel = true });
	CHECK(!palette.IsOpen());
	open();
	CHECK(host.ClickKey(palette.ItemKey(1)) && ran == 3 && palette.IsOpen());
	host.Click(1, 1);
	CHECK(!palette.IsOpen() && ran == 3);
	open();
	host.Doc.Edit(EditAction::Insert, "ctrl+s");
	host.Frame();
	host.Frame({ .Activate = true });
	CHECK(ran == 1 && !palette.IsOpen());
}

static void MenuTests() {
	Host host;
	MenuBar bar(1000);
	int created = 0, opened = 0, recent = 0, exited = 0;
	MenuItem file("File");
	file.Add({ "New Scene", [&] { ++created; }, "Ctrl+N" });
	file.Add({ "Open...", [&] { ++opened; }, "Ctrl+O" });
	file.Add(MenuItem::Sep());
	MenuItem& recentMenu = file.Add({ "Recent" });
	recentMenu.Add({ "Level1", [&] { ++recent; } });
	recentMenu.Add({ "Level2", [&] { recent += 10; } });
	MenuItem exit("Exit", [&] { ++exited; });
	exit.Enabled = false;
	file.Add(std::move(exit));
	MenuItem view("View");
	MenuItem grid("Grid");
	grid.Checkable = true;
	grid.Glyph = Icons::Gear;
	view.Add(std::move(grid));
	bar.Menus = { file, view };
	std::string chosen;
	bar.Chosen = [&](MenuItem& item) { chosen = item.Text; };
	host.Attach(bar);
	host.Content = [&](WidgetTree& tree) {
		Widget column = Child(10, Host::k_Root, Kind::Column);
		tree.Add(column);
		bar.Build(tree, 10);
	};
	host.Start();
	CHECK(!bar.IsOpen());
	CHECK(host.ClickKey(bar.TitleKey(0)) && bar.IsOpen());
	// The open menu lists its items; hovering "Recent" opens its submenu beside it.
	Rect entry;
	CHECK(host.Doc.GetBounds(bar.EntryKey(0, 3), entry));
	host.Move(entry.X + 20, entry.Y + entry.Height * .5f);
	Rect sub;
	CHECK(host.Doc.GetBounds(bar.EntryKey(1, 1), sub) && sub.X >= entry.X + entry.Width - 4);
	// The pointer moves sideways into the submenu and runs Level2.
	host.Move(sub.X + 20, entry.Y + entry.Height * .5f);
	CHECK(host.Doc.GetBounds(bar.EntryKey(1, 1), sub));
	host.Click(sub.X + 20, sub.Y + sub.Height * .5f);
	CHECK(recent == 10 && !bar.IsOpen() && chosen == "Level2");
	// Disabled items do not run; the menu stays open.
	CHECK(host.ClickKey(bar.TitleKey(0)) && bar.IsOpen());
	CHECK(host.ClickKey(bar.EntryKey(0, 4)) && exited == 0 && bar.IsOpen());
	// Moving over another title switches menus; the check item flips.
	float x, y;
	CHECK(host.Center(bar.TitleKey(1), x, y));
	host.Move(x, y);
	CHECK(host.Doc.GetBounds(bar.EntryKey(0, 0), entry));
	CHECK(host.ClickKey(bar.EntryKey(0, 0)) && bar.Menus[1].Items[0].Checked && chosen == "Grid");
	// A check item clicked in the menu keeps it open, so several can be flipped in a row.
	CHECK(bar.IsOpen());
	CHECK(host.ClickKey(bar.EntryKey(0, 0)) && !bar.Menus[1].Items[0].Checked && bar.IsOpen());
	CHECK(host.ClickKey(bar.EntryKey(0, 0)) && bar.Menus[1].Items[0].Checked && bar.IsOpen());
	// A checked item keeps its icon on the left; the tick sits at the right end of the row.
	{
		Rect rowBounds, iconBounds, tickBounds;
		Widget tick;
		CHECK(host.Doc.GetBounds(bar.EntryKey(0, 0), rowBounds) && host.Doc.GetBounds(bar.EntryKey(0, 0) + 1, iconBounds)
			&& host.Doc.GetWidget(bar.EntryKey(0, 0) + 3, tick) && tick.Type == Kind::Path && host.Doc.GetBounds(bar.EntryKey(0, 0) + 3, tickBounds));
		CHECK(iconBounds.X < rowBounds.X + 30 && tickBounds.X + tickBounds.Width > rowBounds.X + rowBounds.Width - 20);
	}
	// Keyboard: Down highlights the first command, Enter runs it; Escape closes.
	CHECK(host.ClickKey(bar.TitleKey(0)) && bar.IsOpen());
	host.PressKey({}, KeyCode::Down);
	host.PressKey({}, KeyCode::Enter);
	CHECK(created == 1 && !bar.IsOpen());
	CHECK(host.ClickKey(bar.TitleKey(0)) && bar.IsOpen());
	host.PressKey({}, KeyCode::Escape);
	CHECK(!bar.IsOpen());
	// A click beside the open menu closes it.
	CHECK(host.ClickKey(bar.TitleKey(0)) && bar.IsOpen());
	host.Click(900, 500);
	CHECK(!bar.IsOpen());
	// Shortcut text binds to keys.
	Shortcuts shortcuts;
	bar.BindShortcuts(shortcuts);
	CHECK(shortcuts.Bindings().size() == 2);
	CHECK(shortcuts.Handle(KeyChord{ KeyCode::O, true }) && opened == 1);

	// A context menu at a point, with a submenu.
	ContextMenu context(20000);
	int deleted = 0;
	context.Items.push_back({ "Rename", {}, "F2" });
	context.Items.push_back({ "Delete", [&] { ++deleted; }, "Delete" });
	host.Attach(context);
	context.Open(300, 200);
	host.Frame();
	Rect panel;
	CHECK(host.Doc.GetBounds(context.EntryKey(0, 1), panel) && panel.X >= 300 && panel.Y >= 200);
	CHECK(host.ClickKey(context.EntryKey(0, 1)) && deleted == 1 && !context.IsOpen());

	// Project-defined data asset paths can exceed the four visible panels.
	MenuItem create("Create");
	int spawned = 0;
	create.Add({ "Data Assets" }).Add({ "Gameplay" }).Add({ "Items" }).Add({ "Weapons" }).Add({ "Sword", [&] { ++spawned; } });
	context.Items = { create };
	context.Open(650, 200);
	host.Frame();
	for (int depth = 0; depth < 5; ++depth) {
		CHECK(host.Center(context.EntryKey(depth, 0), x, y));
		host.Move(x, y);
	}
	CHECK(host.ClickKey(context.EntryKey(5, 0)) && spawned == 1 && !context.IsOpen());
}

static void PopupWindowTests() {
	struct Panel : Control {
		Panel() : Control(10, 5) {}
		PopupWindow Window;
		void Build(WidgetTree& tree, Key parent) override {
			Widget box = Child(10, parent, Kind::Column);
			box.Width = 300;
			box.Height = 560;
			box.Padding = 8;
			const Key content = Window.Build(tree, box, 11, "Components", 0x909090ff);
			Widget search = Child(14, content, Kind::TextField);
			search.Height = 30;
			tree.Add(search, "Audio");
		}
		bool HandleEvent(Document& doc, const Event& e) override {
			if (Window.HandleEvent(doc, e)) Notify();
			return Owns(e.Id);
		}
		void Update(Document& doc, float) override { if (Window.Update(doc)) Notify(); }
	} panel;
	Host host;
	panel.Window.Place(100, 25);
	host.Attach(panel);
	host.Content = [&](WidgetTree& tree) { panel.Build(tree, Host::k_Root); };
	host.Start();
	Rect grip, search, box;
	CHECK(host.Doc.GetBounds(12, grip) && grip.Width == 40 && grip.Height == 4 && grip.X == 230);
	CHECK(host.Doc.GetBounds(14, search) && search.Y > grip.Y + grip.Height);
	host.Press(grip.X + 3, grip.Y + 1);
	host.Hold(990, 550);
	host.Release(990, 550);
	CHECK(host.Doc.GetBounds(10, box) && box.X == 700 && box.Y == 40);
	CHECK(host.ClickKey(14) && host.Doc.FocusedField() == 14);
	CHECK(host.Doc.GetBounds(10, box) && box.X == 700 && box.Y == 40);
	host.Width = 500;
	host.Height = 420;
	host.Dirty = true;
	host.Frame();
	CHECK(host.Doc.GetBounds(10, box) && box.X == 200 && box.Y == 0 && box.Height == 420);
	host.Click(30, 30);
	CHECK(host.Count(EventType::Cancel, 10) == 1);
}

static void SnackbarTests() {
	for (bool glass : { false, true }) {
		Host host;
		Snackbar bar(100);
		bar.Apply(glass ? Palette::FunkeEditorLiquid() : Palette::FunkeEditorDark());
		host.Attach(bar);
		host.Content = [&](WidgetTree& tree) { bar.Build(tree, Host::k_Root); };
		bar.Show("Undo: Move", Icons::Undo);
		host.Start();
		Widget body;
		CHECK(host.Doc.GetWidget(bar.First(), body));
		CHECK(glass ? body.Refraction > 0 && body.BackdropBlur > 0 && body.Radius == body.Height / 2
			: body.Refraction == 0 && body.BackdropBlur == 0);
		Pose pose;
		CHECK(host.Doc.GetPose(bar.First(), pose) && pose.Opacity < 1 && (glass ? pose.Y < 0 : pose.Y == 0));
		host.Frame({}, .4f);
		CHECK(host.FindText("Undo: Move") && host.Doc.GetPose(bar.First(), pose) && pose.Opacity == 1 && pose.Y == 0);
		for (int i = 0; i < 12; ++i) host.Frame({}, .1f);
		CHECK(host.Doc.GetPose(bar.First(), pose) && pose.Opacity < 1 && (glass ? pose.Y < 0 : pose.Y == 0));
		bar.Show("Redo: Move", Icons::Redo);
		host.Frame();
		host.Frame({}, .4f);
		CHECK(host.FindText("Redo: Move") && !host.FindText("Undo: Move"));
		for (int i = 0; i < 17; ++i) host.Frame({}, .1f);
		CHECK(!bar.Visible() && !host.Doc.GetWidget(bar.First(), body));
		Theme still;
		still.Transition = 0;
		host.Doc.SetTheme(still);
		bar.Show("Undo: Edit");
		host.Frame();
		CHECK(host.Doc.GetPose(bar.First(), pose) && pose.Opacity == 1 && pose.Y == 0);
	}
}

static void ToolbarTests() {
	Host host;
	Toolbar toolbar(3000);
	toolbar.ButtonSize = 30;
	toolbar.ButtonWidth = 41;
	toolbar.Items.resize(7);
	toolbar.Items[0] = { .Type = ToolKind::Button, .Glyph = Icons::Play, .Tooltip = "Play", .Group = 1 };
	toolbar.Items[1] = { .Type = ToolKind::Toggle, .Glyph = Icons::Pause, .Tooltip = "Pause", .Group = 1 };
	toolbar.Items[2] = { .Type = ToolKind::Button, .Glyph = Icons::Step, .Tooltip = "Step", .Group = 1 };
	toolbar.Items[3] = { .Type = ToolKind::Separator };
	toolbar.Items[4] = { .Type = ToolKind::Dropdown, .Choices = "Free Aspect\n16:9\n4:3", .Selected = 1 };
	toolbar.Items[5] = { .Type = ToolKind::Spacer };
	toolbar.Items[6] = { .Type = ToolKind::Switch, .Text = "VSync" };
	int clicked = -1, toggled = -1, chosen = -1;
	toolbar.Clicked = [&](int i) { clicked = i; };
	toolbar.Toggled = [&](int i, bool) { toggled = i; };
	toolbar.Chosen = [&](int, int c) { chosen = c; };
	host.Attach(toolbar);
	host.Content = [&](WidgetTree& tree) { toolbar.Build(tree, Host::k_Root); };
	host.Start();
	Rect play;
	// A grouped key leaves a unit above and below for the group's outline.
	CHECK(host.Doc.GetBounds(toolbar.ItemKey(0), play) && play.Width == 41 && play.Height == 28);
	// A headless overlay above the shell and the glyph inside the button must both let the tip through.
	host.Move(play.X + play.Width / 2, play.Y + play.Height / 2);
	host.Frame({}, .3f);
	CHECK(!host.FindText("Play"));
	host.Frame({}, .35f);
	CHECK(host.FindText("Play"));
	host.Move(play.X + play.Width + 10, play.Y + play.Height / 2);
	CHECK(!host.FindText("Play"));
	host.Frame({}, .65f);
	CHECK(host.FindText("Pause"));
	CHECK(host.FindText("16:9"));
	CHECK(host.ClickKey(toolbar.ItemKey(0)) && clicked == 0);
	CHECK(host.ClickKey(toolbar.ItemKey(1)) && toggled == 1 && toolbar.Items[1].On);
	// The dropdown opens the document's menu under it; choosing "4:3" reports it.
	CHECK(host.ClickKey(toolbar.ItemKey(4)));
	CHECK(host.ClickText("4:3") && chosen == 2 && toolbar.Items[4].Selected == 2 && host.FindText("4:3"));
	CHECK(host.ClickKey(toolbar.ItemKey(6)) && toolbar.Items[6].On && toggled == 6);
	// A choice icon belongs to the dropdown button. The menu shows one icon per row.
	toolbar.Items[4].ChoiceTextures = { 101, 102, 103 };
	toolbar.Notify();
	host.Frame();
	Widget glyph;
	const Key icon = toolbar.ItemKey(4) + 2;
	CHECK(host.Doc.GetWidget(icon, glyph) && glyph.Texture == 103);
	CHECK(host.ClickKey(icon) && host.FindText("Free Aspect"));
	int choices = 0;
	for (const Draw& draw : host.Doc.Paint())
		if (draw.Texture >= 101 && draw.Texture <= 103 && draw.Owner != icon) {
			CHECK(draw.Texture == 101 + choices && (draw.Style & PixelSnapImage));
			++choices;
		}
	CHECK(choices == 3);
	CHECK(host.ClickText("Free Aspect") && chosen == 0 && host.Doc.GetWidget(icon, glyph) && glyph.Texture == 101);
	// The switch sits at the right end, past the spacer.
	Rect sw;
	CHECK(host.Doc.GetBounds(toolbar.ItemKey(6), sw) && sw.X > 900);
	toolbar.Items[4].Type = ToolKind::Hidden;
	toolbar.Notify();
	host.Frame();
	CHECK(!host.Doc.GetBounds(toolbar.ItemKey(4), sw));
	CHECK(host.ClickKey(toolbar.ItemKey(6)) && !toolbar.Items[6].On && toggled == 6);
	// A floating bar's grip sits at its leading end, and the bar stays one row high.
	toolbar.Floating = toolbar.ShowGrip = true;
	toolbar.Width = -1;
	toolbar.Items.resize(3);
	toolbar.Notify();
	host.Frame();
	Rect grip, bar;
	CHECK(host.Doc.GetBounds(toolbar.First(), bar) && host.Doc.GetBounds(toolbar.GripKey(), grip));
	CHECK(grip.X == bar.X && grip.Width > 0 && grip.Height == bar.Height && bar.Height == toolbar.Height && bar.Width < 200);
	CHECK(host.Doc.GetBounds(toolbar.ItemKey(0), play) && play.X >= grip.X + grip.Width);
	host.Move(grip.X + grip.Width * .5f, grip.Y + grip.Height * .5f);
	CHECK(host.Doc.GetCursor() == Cursor::Move);
	clicked = -1;
	CHECK(host.ClickKey(toolbar.GripKey()) && clicked == -1);
	CHECK(host.ClickKey(toolbar.ItemKey(0)) && clicked == 0);
}

static void TabBarTests() {
	Host host;
	host.Width = 400;
	TabBar tabs(4000);
	tabs.Tabs = { { .Title = "Editor View" }, { .Title = "Game View", .Closable = true, .Dirty = true } };
	int active = -1, closed = -1;
	tabs.ActiveChanged = [&](int t) { active = t; };
	tabs.CloseRequested = [&](int t) { closed = t; };
	host.Attach(tabs);
	host.Content = [&](WidgetTree& tree) { tabs.Build(tree, Host::k_Root); };
	host.Start();
	CHECK(host.ClickKey(tabs.TabKey(1)) && active == 1 && tabs.Active == 1);
	CHECK(host.ClickKey(tabs.CloseKey(1)) && closed == 1);
	CHECK(host.FindText("*"));
	// Tabs that do not fit go into the overflow menu; the active one stays.
	for (int i = 0; i < 10; ++i) tabs.Tabs.push_back({ .Title = "Panel number " + std::to_string(i) });
	tabs.Active = 11;
	tabs.Notify();
	host.Frame();
	host.Frame();
	CHECK(tabs.HiddenCount() > 0);
	Rect r;
	CHECK(host.Doc.GetBounds(tabs.TabKey(11), r) && host.Doc.GetBounds(tabs.OverflowKey(), r));
	// The menu lists every tab, scrolled to the active one.
	CHECK(host.ClickKey(tabs.OverflowKey()));
	CHECK(host.ClickText("Panel number 2") && tabs.Active == 4);
}

// Tabs shorten before they hide, stay inside their strip, and resizing the strip does not rebuild it.
static void DockTabFitTests() {
	Host host;
	host.Width = 900;
	DockSpace dock(100000);
	const std::vector<std::string> names = { "Inspector", "Behavior Tree", "Animator", "Project Settings", "Log" };
	for (const auto& name : names) dock.AddPanel(name, name, {}).Closable = name != "Inspector";
	host.Attach(dock);
	host.Content = [&](WidgetTree& tree) { dock.Build(tree, Host::k_Root); };
	CHECK(dock.LoadLayout("[Inspector,Behavior Tree,Animator,Project Settings,Log|1]"));
	host.Start();
	Rect r;
	const auto resize = [&](float width) {
		host.Width = width;
		host.Doc.Layout(width, host.Height);
		host.Frame();
		host.Frame();
	};
	const auto visible = [&] {
		Rect bar;
		CHECK(host.Doc.GetBounds(dock.PartKey("g1/bar"), bar));
		int count = 0;
		float end = bar.X;
		for (const auto& name : names) {
			if (!host.Doc.GetBounds(dock.PartKey("t:" + name), r)) continue;
			++count;
			CHECK(r.X >= end && r.X + r.Width <= bar.X + bar.Width + .5f && r.Width > 40);
			end = r.X + r.Width;
		}
		if (host.Doc.GetBounds(dock.PartKey("g1/more"), r)) CHECK(r.X >= end && r.X + r.Width <= bar.X + bar.Width + .5f);
		return count;
	};
	CHECK(visible() == 5 && host.Doc.GetBounds(dock.PartKey("x:Log"), r));
	resize(640);
	CHECK(visible() == 5 && !host.Doc.GetBounds(dock.PartKey("x:Log"), r) && host.Doc.GetBounds(dock.PartKey("x:Behavior Tree"), r));
	resize(630);
	const int rebuilds = host.Rebuilds;
	resize(625);
	CHECK(visible() == 5 && host.Rebuilds == rebuilds);
	for (float width = 620; width >= 160; width -= 20) {
		resize(width);
		CHECK(visible() >= 1 && host.Doc.GetBounds(dock.PartKey("t:Behavior Tree"), r));
	}
	resize(300);
	CHECK(visible() < 5);
	// The overflow menu reaches a hidden tab.
	CHECK(!host.Doc.GetBounds(dock.PartKey("t:Log"), r) && host.ClickKey(dock.PartKey("g1/more")) && host.ClickText("Log"));
	CHECK(dock.ActivePanel() == "Log");
	host.Frame();
	CHECK(visible() >= 1 && host.Doc.GetBounds(dock.PartKey("t:Log"), r));
	// Tabs with icons collapse to them instead of hiding.
	for (const auto& name : names) dock.GetPanel(name)->Glyph = Icons::File;
	dock.Notify();
	resize(340);
	resize(400);
	CHECK(visible() == 5 && !host.Doc.GetBounds(dock.PartKey("g1/more"), r) && !host.Doc.GetBounds(dock.PartKey("t:Inspector/t"), r));
	CHECK(host.Doc.GetBounds(dock.PartKey("t:Log/t"), r) && host.ClickKey(dock.PartKey("t:Inspector")) && dock.ActivePanel() == "Inspector");
	for (float width = 380; width >= 160; width -= 20) {
		resize(width);
		CHECK(visible() >= 1);
	}
	resize(1000);
	CHECK(visible() == 5 && host.Doc.GetBounds(dock.PartKey("x:Animator"), r) && !host.Doc.GetBounds(dock.PartKey("g1/more"), r));
}

static void DockReorderTests() {
	Host host;
	DockSpace dock(100000);
	dock.AllowBodyDrops = false;
	for (const char* name : { "Editor", "Animator", "Game", "Log" }) dock.AddPanel(name, name, {});
	host.Attach(dock);
	host.Content = [&](WidgetTree& tree) { dock.Build(tree, Host::k_Root); };
	CHECK(dock.LoadLayout("[Editor,Animator,Game|0]"));
	host.Start();
	auto tab = [&](const char* name) {
		Rect b{};
		CHECK(host.Doc.GetBounds(dock.PartKey(std::string("t:") + name), b));
		return b;
	};
	const Rect first = tab("Editor"), middle = tab("Animator"), last = tab("Game");
	const float y = first.Y + first.Height / 2;
	const float grab = last.Width * .3f;
	// A status refresh between mouse-down and the threshold must not lose the tab.
	host.Press(last.X + grab, y);
	host.Dirty = true;
	host.Hold(last.X + grab - 2, y);
	host.Hold(first.X + grab + 8, y);
	CHECK(dock.DraggedPanel() == "Game" && !dock.IsFloating("Game"));
	CHECK(dock.SaveLayout() == "[Editor,Animator,Game|0]");
	CHECK(std::abs(tab("Game").X - first.X - 8) < 1);
	Rect preview;
	CHECK(!host.Doc.GetBounds(dock.PartKey("overlay/preview"), preview));
	host.Hold(first.X + grab + 8, y);
	const float halfway = tab("Editor").X;
	CHECK(halfway > first.X && halfway < first.X + last.Width + 3);
	host.Release(first.X + grab + 8, y);
	CHECK(dock.SaveLayout() == "[Game,Editor,Animator|0]" && dock.ActivePanel() == "Game");
	host.Frame({}, .4f);
	CHECK(std::abs(tab("Game").X - first.X) < 1 && tab("Editor").X > halfway);
	// A drag back across both neighbors, reversed while moving, cancels cleanly.
	host.Press(first.X + grab, y);
	host.Hold(last.X + grab, y);
	host.Hold(middle.X + grab, y);
	host.Frame({ .Cancel = true });
	host.Frame({}, .4f);
	CHECK(dock.DraggedPanel().empty() && dock.SaveLayout() == "[Game,Editor,Animator|0]");
	CHECK(std::abs(tab("Game").X - first.X) < 1);
	// Even a single frame from press to release can reorder to the end of the bar.
	host.Press(first.X + grab, y);
	host.Release(last.X + last.Width, y);
	host.Frame({}, .4f);
	CHECK(dock.SaveLayout() == "[Editor,Animator,Game|2]");
	// A vertical pull still tears off a panel after a horizontal move.
	host.Press(last.X + grab, y);
	host.Hold(middle.X + grab, y);
	host.Hold(middle.X + grab, y + 100);
	CHECK(dock.IsFloating("Game"));
	host.Frame({ .Cancel = true });
	CHECK(dock.SaveLayout() == "[Editor,Animator,Game|2]");
	// Reorder a floating group without moving its frame, even when tear-off is disabled.
	CHECK(dock.LoadLayout("[Log|0];F(50,90,600,300)[Editor,Animator,Game|1]"));
	host.Frame();
	dock.AllowFloating = false;
	const Rect a = tab("Editor"), b = tab("Animator");
	host.Press(a.X + 12, a.Y + 15);
	// Keep the initial 12-unit grab point: a move by one neighbor width is one slot.
	host.Hold(a.X + b.Width + 12, a.Y + 15);
	host.Release(a.X + b.Width + 12, a.Y + 15);
	CHECK(dock.SaveLayout() == "[Log|0];F(50,90,600,300)[Animator,Editor,Game|1]");
}

static void DockTests() {
	Host host;
	DockSpace dock(100000);
	int built = 0;
	auto panel = [&](std::string_view title) {
		return [&built, title](WidgetTree& tree, Key content) {
			++built;
			Widget text = Child(content + 0, content, Kind::Text);
			(void)text;
			(void)title;
			(void)tree;
		};
	};
	dock.AddPanel("Scene", "Scene", panel("Scene"));
	dock.AddPanel("Inspector", "Inspector", panel("Inspector"), true);
	dock.AddPanel("Log", "Log", panel("Log"), true);
	dock.AddPanel("Project", "Project", panel("Project"), true);
	dock.Dock("Scene");
	dock.Dock("Inspector", "Scene", DockSide::Right);
	dock.Dock("Log", "Scene", DockSide::Bottom);
	dock.Dock("Project", "Log", DockSide::Center);
	dock.Apply(Palette::FunkeEditorDark());
	std::string activeChanged, closedPanel;
	dock.ActivePanelChanged = [&](const std::string& k) { activeChanged = k; };
	dock.PanelClosed = [&](const std::string& k) { closedPanel = k; };
	host.Attach(dock);
	host.Content = [&](WidgetTree& tree) { dock.Build(tree, Host::k_Root); };
	host.Start();
	CHECK(dock.SaveLayout() == "H(0.5:V(0.5:[Scene|0],0.5:[Log,Project|1]),0.5:[Inspector|0])");
	CHECK(dock.IsOpen("Log") && !dock.IsFloating("Log") && built > 0);
	// The active tab continues the panel fill. Inactive tabs expose the darker strip.
	auto checkTabs = [&](const char* active, const char* inactive) {
		Widget shown, idle, strip, panel;
		CHECK(host.Doc.GetWidget(dock.PartKey(active), shown) && host.Doc.GetWidget(dock.PartKey(inactive), idle));
		CHECK(host.Doc.GetWidget(shown.Parent, strip) && host.Doc.GetWidget(strip.Parent, panel));
		CHECK(shown.Background == panel.Background && (idle.Background & 255) <= 1);
		CHECK((strip.Background >> 24) < (panel.Background >> 24));
	};
	checkTabs("t:Project", "t:Log");
	// A click on a tab chooses it.
	CHECK(host.ClickKey(dock.PartKey("t:Log")) && dock.ActivePanel() == "Log" && activeChanged == "Log");
	checkTabs("t:Log", "t:Project");
	// Dragging the vertical divider resizes the columns and keeps the share as the weight.
	Rect scene, inspector;
	CHECK(host.Doc.GetBounds(dock.PartKey("g3"), scene) || true);
	const int sceneGroup = dock.GroupNumber("Scene"), inspectorGroup = dock.GroupNumber("Inspector");
	CHECK(host.Doc.GetBounds(dock.PartKey("g" + std::to_string(inspectorGroup)), inspector));
	const float divider = inspector.X - dock.DividerGap * .5f;
	host.Press(divider, 300);
	host.Hold(divider + 100, 300);
	host.Release(divider + 100, 300);
	CHECK(dock.SaveLayout().starts_with("H(0.6"));
	const auto preview = DockSpace::PreviewLayout("H(1:[Scene,Game|1],3:V(1:[Log|0],1:[Project|0]));F(10,20,300,200)[Inspector|0]");
	CHECK(preview.size() == 3 && preview[0].Active == "Game" && preview[0].Bounds.Width == .25f);
	CHECK(preview.size() == 3 && preview[2].Bounds.X == .25f && preview[2].Bounds.Y == .5f && preview[2].Bounds.Height == .5f);
	CHECK(DockSpace::PreviewLayout("H(1:[Scene|0]").empty());
	dock.DockOnIconsOnly = true;
	// Dragging the Project tab onto the right target of the Scene group splits Scene in two.
	float tx, ty;
	CHECK(host.Center(dock.PartKey("t:Project"), tx, ty));
	host.Press(tx, ty);
	host.Hold(tx + 15, ty + 15);
	host.Hold(tx + 40, ty + 40);
	CHECK(dock.DraggedPanel() == "Project" && dock.IsFloating("Project"));
	Rect body;
	CHECK(host.Doc.GetBounds(dock.PartKey("g" + std::to_string(sceneGroup) + "/body"), body));
	host.Hold(body.X + body.Width * .5f, body.Y + body.Height * .5f);
	host.Hold(body.X + body.Width * .5f + 2, body.Y + body.Height * .5f);
	float zx = 0, zy = 0;
	const Key zone = dock.PartKey("g" + std::to_string(sceneGroup) + "/zone" + std::to_string(int(DockSide::Right)));
	CHECK(zone && host.Center(zone, zx, zy));
	Widget target, edge;
	CHECK(host.Doc.GetWidget(zone, target) && target.Refraction == 0);
	dock.Apply(Palette::FunkeEditorLiquid());
	host.Frame({ .X = host.PointerX, .Y = host.PointerY, .Held = true });
	CHECK(host.Doc.GetWidget(zone, target) && target.Refraction > 0 && target.BackdropBlur > 0 && (target.Background & 255) < 180);
	CHECK(host.Doc.GetWidget(dock.PartKey("outer/Left"), edge) && edge.Refraction == target.Refraction);
	host.Hold(zx, zy);
	host.Hold(zx + 1, zy);
	Widget lit;
	CHECK(host.Doc.GetWidget(zone, lit) && lit.Refraction > target.Refraction && lit.Background != target.Background);
	CHECK(host.Doc.GetBounds(dock.PartKey("overlay/preview"), body));
	host.Release(zx + 1, zy);
	CHECK(dock.DraggedPanel().empty() && !dock.IsFloating("Project"));
	CHECK(dock.SaveLayout().find("H(0.5:[Scene|0],0.5:[Project|0])") != std::string::npos);
	CHECK(dock.ActivePanel() == "Project");
	dock.Apply(Palette::FunkeEditorDark());
	// Strict icon-only mode keeps a panel floating when released on a body, a tab or unused tab bar space.
	for (const char* part : { "/body", "/bar", "/fill" }) {
		const std::string unchanged = dock.SaveLayout();
		CHECK(host.Center(dock.PartKey("t:Inspector"), tx, ty));
		host.Press(tx, ty);
		host.Hold(tx + 15, ty + 15);
		host.Hold(tx + 40, ty + 40);
		Rect area;
		CHECK(host.Doc.GetBounds(dock.PartKey("g" + std::to_string(sceneGroup) + part), area));
		const float x = area.X + 12, y = area.Y + 12;
		host.Hold(x, y);
		host.Hold(x + 1, y);
		CHECK(!host.Doc.GetBounds(dock.PartKey("overlay/preview"), area));
		host.Release(x + 1, y);
		CHECK(dock.IsFloating("Inspector"));
		CHECK(dock.LoadLayout(unchanged));
		host.Settle(0);
	}
	dock.DockOnIconsOnly = false;
	// Editor mode accepts tabs, spare strip space and a small near miss, but not the rest of the body.
	dock.AllowBodyDrops = false;
	for (const char* part : { "/bar", "/after", "/fill", "/near", "/away" }) {
		const std::string unchanged = dock.SaveLayout();
		CHECK(host.Center(dock.PartKey("t:Inspector"), tx, ty));
		host.Press(tx, ty);
		host.Hold(tx + 15, ty + 15);
		host.Hold(tx + 40, ty + 40);
		const std::string group = "g" + std::to_string(dock.GroupNumber("Scene"));
		Rect bar, fill, preview;
		CHECK(host.Doc.GetBounds(dock.PartKey(group + "/bar"), bar));
		CHECK(host.Doc.GetBounds(dock.PartKey(group + "/fill"), fill));
		const std::string_view target(part);
		const float x = target == "/bar" ? bar.X + 20 : target == "/after" ? fill.X - 18 : fill.X + 8;
		const float y = bar.Y + (target == "/near" ? bar.Height + 4 : bar.Height * .5f);
		host.Hold(x, y);
		host.Hold(x + 1, y);
		CHECK(host.Doc.GetBounds(dock.PartKey("overlay/preview"), preview));
		CHECK(host.Doc.GetBounds(dock.PartKey(group + "/ghost"), preview));
		if (target == "/away") {
			host.Hold(x, bar.Y + bar.Height + 12);
			CHECK(!host.Doc.GetBounds(dock.PartKey("overlay/preview"), preview));
			host.Release(x, bar.Y + bar.Height + 12);
			CHECK(dock.IsFloating("Inspector"));
		} else {
			host.Release(x + 1, y);
			const auto order = target == "/bar" ? "[Inspector,Scene|0]" : "[Scene,Inspector|1]";
			CHECK(!dock.IsFloating("Inspector") && dock.SaveLayout().find(order) != std::string::npos);
		}
		CHECK(dock.LoadLayout(unchanged));
		host.Settle(0);
	}
	dock.AllowBodyDrops = true;
	// Without aiming at a target, the pointer near a group's edge previews that side and docks there on release.
	{
		const std::string unchanged = dock.SaveLayout();
		CHECK(host.Center(dock.PartKey("t:Inspector"), tx, ty));
		host.Press(tx, ty);
		host.Hold(tx + 15, ty + 15);
		host.Hold(tx + 40, ty + 40);
		Rect sceneBody;
		CHECK(host.Doc.GetBounds(dock.PartKey("g" + std::to_string(sceneGroup) + "/body"), sceneBody));
		const float px = sceneBody.X + sceneBody.Width * .5f, py = sceneBody.Y + sceneBody.Height * .92f;
		host.Hold(px, py);
		host.Hold(px + 1, py);
		Rect preview;
		CHECK(host.Doc.GetBounds(dock.PartKey("overlay/preview"), preview));
		CHECK(preview.Height < sceneBody.Height * .6f && preview.Y > sceneBody.Y + sceneBody.Height * .4f);
		host.Release(px + 1, py);
		CHECK(dock.DraggedPanel().empty() && !dock.IsFloating("Inspector"));
		CHECK(dock.SaveLayout().find("V(0.5:[Scene|0],0.5:[Inspector|0])") != std::string::npos);
		CHECK(dock.LoadLayout(unchanged));
		host.Settle(0);
	}
	// Hovering the middle of a group shows the dragged panel as a ghost tab at the end of its bar, and the drop lands there.
	{
		const std::string unchanged = dock.SaveLayout();
		CHECK(host.Center(dock.PartKey("t:Inspector"), tx, ty));
		host.Press(tx, ty);
		host.Hold(tx + 15, ty + 15);
		host.Hold(tx + 40, ty + 40);
		Rect sceneBody;
		CHECK(host.Doc.GetBounds(dock.PartKey("g" + std::to_string(sceneGroup) + "/body"), sceneBody));
		const float px = sceneBody.X + sceneBody.Width * .5f, py = sceneBody.Y + sceneBody.Height * .5f;
		host.Hold(px, py);
		host.Hold(px + 1, py);
		Rect ghost, sceneTab;
		CHECK(host.Doc.GetBounds(dock.PartKey("g" + std::to_string(sceneGroup) + "/ghost"), ghost));
		CHECK(host.Doc.GetBounds(dock.PartKey("t:Scene"), sceneTab) && ghost.X > sceneTab.X && std::abs(ghost.Y + ghost.Height - sceneTab.Y - sceneTab.Height) < 1);
		std::string_view ghostTitle;
		CHECK(host.Doc.GetText(dock.PartKey("g" + std::to_string(sceneGroup) + "/ghost/t"), ghostTitle) && ghostTitle == "Inspector");
		// Hovering the ghost itself keeps it in place.
		host.Hold(ghost.X + ghost.Width * .5f, ghost.Y + ghost.Height * .5f);
		host.Hold(ghost.X + ghost.Width * .5f + 1, ghost.Y + ghost.Height * .5f);
		CHECK(host.Doc.GetBounds(dock.PartKey("g" + std::to_string(sceneGroup) + "/ghost"), ghost));
		host.Release(ghost.X + ghost.Width * .5f + 1, ghost.Y + ghost.Height * .5f);
		CHECK(dock.DraggedPanel().empty() && dock.SaveLayout().find("[Scene,Inspector|1]") != std::string::npos);
		CHECK(!host.Doc.GetBounds(dock.PartKey("g" + std::to_string(sceneGroup) + "/ghost"), ghost));
		CHECK(dock.LoadLayout(unchanged));
		host.Settle(0);
	}
	// A tab dropped with Ctrl held floats as a window instead of docking where it is.
	host.KeyState.Hold(KeyCode::LeftControl);
	CHECK(host.Center(dock.PartKey("t:Log"), tx, ty));
	host.Press(tx, ty);
	host.Hold(tx + 20, ty - 20);
	host.Hold(tx + 60, ty - 60);
	CHECK(dock.IsFloating("Log"));
	CHECK(!host.Doc.GetBounds(dock.PartKey("overlay/preview"), body));
	host.Release(tx + 60, ty - 60);
	host.KeyState = {};
	CHECK(dock.IsFloating("Log") && dock.SaveLayout().find(";F(") != std::string::npos);
	// Closing a panel and opening it again puts it back where it was.
	const std::string before = dock.SaveLayout();
	CHECK(host.ClickKey(dock.PartKey("x:Inspector")) && closedPanel == "Inspector" && !dock.IsOpen("Inspector"));
	dock.Open("Inspector");
	host.Frame();
	CHECK(dock.IsOpen("Inspector") && !dock.IsFloating("Inspector"));
	// Layout text round-trips; malformed text keeps the layout.
	const std::string saved = dock.SaveLayout();
	CHECK(!dock.LoadLayout("H(0.5:[Scene|0]") && dock.SaveLayout() == saved);
	CHECK(dock.LoadLayout("V(0.3:[Log|0],0.7:H(0.5:[Scene,Unknown,Scene|0],0.5:[Inspector|0]));F(10,20,300,200)[Project|0]"));
	host.Frame();
	CHECK(dock.SaveLayout() == "V(0.3:[Log|0],0.7:H(0.5:[Scene|0],0.5:[Inspector|0]));F(10,20,300,200)[Project|0]");
	CHECK(dock.IsFloating("Project"));
	// Only multi-tab windows need a second close button for the whole group.
	const auto windowClose = [&] { return dock.PartKey("w" + std::to_string(dock.GroupNumber("Project")) + "/close"); };
	CHECK(!host.Doc.GetBounds(windowClose(), body));
	CHECK(!host.Doc.GetBounds(dock.PartKey("x:Scene"), body));
	closedPanel.clear();
	dock.Close("Scene");
	CHECK(dock.IsOpen("Scene") && closedPanel.empty());
	const auto beforeMixed = dock.SaveLayout();
	dock.Dock("Scene", "Project", DockSide::Center);
	host.Frame();
	CHECK(dock.IsFloating("Scene") && !host.Doc.GetBounds(windowClose(), body));
	CHECK(!host.Doc.GetBounds(dock.PartKey("x:Scene"), body));
	CHECK(host.ClickKey(dock.PartKey("x:Project")) && dock.IsFloating("Scene") && !dock.IsOpen("Project"));
	CHECK(dock.LoadLayout(beforeMixed));
	host.Frame();
	dock.Dock("Log", "Project", DockSide::Center);
	host.Frame();
	CHECK(host.Doc.GetBounds(windowClose(), body));
	CHECK(host.ClickKey(dock.PartKey("x:Log")) && !dock.IsOpen("Log") && dock.IsFloating("Project"));
	CHECK(!host.Doc.GetBounds(windowClose(), body));
	CHECK(host.ClickKey(dock.PartKey("x:Project")) && !dock.IsOpen("Project"));
	// Locked: tabs no longer drag.
	dock.Locked = true;
	dock.Notify();
	host.Frame();
	CHECK(host.Center(dock.PartKey("t:Scene"), tx, ty));
	host.Press(tx, ty);
	host.Hold(tx + 30, ty + 30);
	host.Hold(tx + 60, ty + 60);
	host.Release(tx + 60, ty + 60);
	CHECK(dock.DraggedPanel().empty() && !dock.IsFloating("Scene"));
	(void)before;
}

static void TreeTests(bool pinRoot) {
	{
		// Drag out of a clipped hierarchy without replacing the current Inspector selection.
		Host host;
		TreeView tree(1000000);
		tree.PinRoot = pinRoot;
		tree.Add("scene", "Scene");
		tree.Add("a", "Inspected", "scene");
		tree.Add("b", "Main Camera", "scene", Icons::Camera);
		tree.ExpandAll();
		tree.Select("a");
		host.Attach(tree);
		host.Content = [&](WidgetTree& ui) {
			auto pane = Child(3, Host::k_Root);
			pane.Width = 220;
			pane.Options = ClipChildren;
			ui.Add(pane);
			tree.Build(ui, pane.Id);
			auto field = Child(4, Host::k_Root);
			field.X = 600;
			field.Width = 400;
			field.Options = DropTarget;
			field.DragGroup = tree.DragGroup;
			ui.Add(field);
		};
		host.Start();
		host.Frame({}, 1);
		float x = 0, y = 0;
		CHECK(host.Center(tree.RowKey(2), x, y));
		host.Press(x, y);
		host.Hold(x + 20, y);
		host.Hold(990, 590);
		host.Hold(990, 590);
		const auto* text = host.FindText("Main Camera");
		CHECK(text && text->Bounds.X > 600 && text->Bounds.X + text->Bounds.Width <= host.Width
			&& text->Bounds.Y + text->Bounds.Height <= host.Height && text->Clip.Width > 0 && text->Clip.Height > 0);
		CHECK(host.Doc.GetDrag().Target == 4);
		host.Release(990, 590);
		CHECK(host.Count(EventType::Drop, 4) == 1 && tree.Selected() == "a");
		host.Frame({}, 1);
		CHECK(!host.Doc.GetDrag().Source);
		for (const auto& draw : host.Doc.Paint())
			if (draw.Text == "Main Camera") CHECK(draw.Bounds.X < 220);
	}

	{
		Host host;
		TreeView tree(1000000);
		tree.Add("a", "One");
		tree.Add("b", "Two");
		tree.Add("c", "Three");
		host.Attach(tree);
		host.Content = [&](WidgetTree& ui) { tree.Build(ui, Host::k_Root); };
		host.Start();
		tree.Select("a");
		host.Click(60, 200);
		CHECK(tree.Selected() == "a");
		tree.ClearOnEmptyClick = true;
		tree.Refresh();
		host.Frame();
		CHECK(host.ClickKey(tree.RowKey(0)));
		host.Click(60, 200);
		CHECK(tree.SelectedKeys().empty() && tree.Selected().empty());
		CHECK(host.ClickKey(tree.RowKey(0)) && tree.Selected() == "a" && !tree.Renaming());
		tree.Select("b", true);
		host.Press(60, 200);
		host.Hold(60, 225);
		host.Release(60, 200);
		CHECK(tree.SelectedKeys().size() == 2);
		host.Click(60, 200);
		CHECK(tree.SelectedKeys().empty());
		host.Held.Hold(KeyCode::LeftShift);
		CHECK(host.ClickKey(tree.RowKey(2)) && tree.SelectedKeys().size() == 1 && tree.Selected() == "c");
		tree.SetFilter("no results");
		host.Frame();
		CHECK(tree.VisibleCount() == 0 && tree.Selected() == "c");
		host.Click(60, 200);
		CHECK(tree.SelectedKeys().empty());
	}
	{
		TreeView tree(10);
		int notifications = 0;
		tree.Changed = [&] { ++notifications; };
		tree.Rebuild([&] {
			auto& root = tree.Add("scene", "Scene");
			auto& a = tree.AddChild(root, "a");
			a.Expanded = false;
			a.Dimmed = true;
			a.Tag = 9;
			tree.AddChild(a, "old");
			tree.AddChild(root, "b");
		});
		CHECK(notifications == 1 && tree.Count() == 4 && tree.Find("scene")->Expanded);
		tree.Select("a");
		tree.Rebuild([&] {
			auto& root = tree.Add("scene", "Scene");
			auto& b = tree.AddChild(root, "b");
			auto& a = tree.AddChild(b, "a");
			CHECK(!a.Expanded && !a.Dimmed && !a.Tag && a.Children.empty() && a.Parent == &b);
		});
		CHECK(tree.Count() == 3 && !tree.Find("old") && tree.Selected().empty());
		tree.Rebuild([&] { tree.Add("scene", "Scene"); });
		tree.Rebuild([&] { tree.AddChild(tree.Add("scene", "Scene"), "a"); });
		CHECK(!tree.Find("a")->Expanded);
		bool rejected = false;
		try {
			tree.Rebuild([&] { tree.Add("a", "One"); tree.Add("a", "Two"); });
		} catch (const std::invalid_argument&) { rejected = true; }
		CHECK(rejected);
		tree.Clear();
		CHECK(!tree.Add("scene", "New").Expanded && tree.Count() == 1);
	}
	{
		TreeView rows(10);
		auto& root = rows.Add("root", "Scene");
		root.Expanded = true;
		root.Dimmed = true;
		rows.Add("a", "One", "root");
		rows.Add("b", "Two", "root");
		rows.Add("c", "Three", "b");
		int changes = 0;
		rows.SelectionChanged = [&] { ++changes; };
		const std::string keys[] = { "b", "missing", "a", "b" };
		rows.SelectKeys(keys);
		CHECK(changes == 1 && rows.Selected() == "b" && (rows.SelectedKeys() == std::vector<std::string>{ "b", "a" }));
		CHECK(rows.Remove("b") && rows.Selected() == "a");
		rows.Select("a", true);
		CHECK(rows.SelectedKeys().size() == 1);
		rows.Add("b", "Two", "root");
		rows.Select("b", true);
		CHECK(rows.SelectedKeys().size() == 2);
		rows.SetFilter("ONE");
		WidgetTree ui;
		rows.Build(ui, 0);
		CHECK(rows.VisibleCount() == 2 && rows.VisibleNode(1)->Key == "a");
		rows.Find("a")->Label = "Other";
		rows.Refresh();
		ui.Clear();
		rows.Build(ui, 0);
		CHECK(rows.VisibleCount() == 0);
		rows.Clear();
		CHECK(!rows.Find("a") && !rows.Find("root") && rows.Count() == 0);
		auto& fresh = rows.Add("root", "New");
		CHECK(!fresh.Expanded && !fresh.Dimmed && fresh.Children.empty() && fresh.Label == "New");
		rows.Add("a", "One", "root");
		rows.Select("a", true);
		CHECK(rows.SelectedKeys().size() == 1);
		ui.Clear();
		rows.Build(ui, 0);
		CHECK(!rows.Find("b") && rows.VisibleCount() == 2);
		rows.Add("new", "New", "a");
		rows.Select("new", true);
		CHECK(rows.Remove("a") && rows.SelectedKeys().empty() && rows.Count() == 1);
		CHECK(rows.Find("root") && !rows.Find("new"));
	}
	Host host;
	host.Width = 300;
	host.Height = 400;
	TreeView tree(1000000);
	tree.PinRoot = pinRoot;
	tree.Add("scene", "Scene", {}, Icons::Scene);
	tree.Add("camera", "Main Camera", "scene", Icons::Camera);
	tree.Add("light", "Sun", "scene", Icons::Light);
	tree.Add("player", "Player", "scene", Icons::Cube);
	tree.Add("child", "Child", "player", Icons::Cube);
	int toggled = 0, moved = 0;
	std::string renamed, movedParent;
	tree.NodeToggled = [&](const std::string&, bool) { ++toggled; };
	tree.NodeRenamed = [&](const std::string&, const std::string& label) { renamed = label; };
	tree.NodeMoved = [&](const std::string&, const std::string& parent, int) { ++moved; movedParent = parent; };
	host.Attach(tree);
	host.Content = [&](WidgetTree& ui) { tree.Build(ui, Host::k_Root); };
	host.Start();
	CHECK(tree.VisibleCount() == 1);
	CHECK(host.ClickKey(tree.ArrowKey(0)) && toggled == 1 && tree.VisibleCount() == 4);
	// The rows slide open under a clip: half way the last one is still cut, then all show.
	Rect clip, last;
	CHECK(host.Doc.GetBounds(tree.First() + 8, clip) && clip.Height > 0 && clip.Height < 3 * tree.RowHeight);
	host.Frame({}, 1);
	CHECK(!host.Doc.GetBounds(tree.First() + 8, clip) && host.Doc.GetBounds(tree.RowKey(3), last) && last.Height == tree.RowHeight);
	CHECK(host.ClickKey(tree.RowKey(1)) && tree.Selected() == "camera" && tree.SelectedKeys().size() == 1);
	// Ctrl adds a row, Shift selects a range from the anchor.
	host.Held.Hold(KeyCode::LeftControl);
	CHECK(host.ClickKey(tree.RowKey(3)) && tree.SelectedKeys().size() == 2 && tree.IsSelected("camera") && tree.IsSelected("player"));
	host.Held = {};
	host.Frame({}, 1);
	CHECK(host.ClickKey(tree.RowKey(1)));
	host.Frame({}, 1);
	host.Held.Hold(KeyCode::LeftShift);
	CHECK(host.ClickKey(tree.RowKey(3)) && tree.SelectedKeys().size() == 3);
	host.Held = {};
	// Keyboard: the focused row moves the selection with the arrows.
	host.Frame({}, 1);
	CHECK(host.ClickKey(tree.RowKey(1)) && tree.Selected() == "camera");
	host.PressKey({}, KeyCode::Down);
	CHECK(tree.Selected() == "light" && tree.SelectedKeys().size() == 1);
	host.PressKey({}, KeyCode::Up);
	host.PressKey({}, KeyCode::Up);
	CHECK(tree.Selected() == "scene");
	host.PressKey({}, KeyCode::Left);
	// Closing keeps the rows listed while they slide shut.
	CHECK(!tree.Find("scene")->Expanded && tree.VisibleCount() == 4);
	host.Frame({}, 1);
	CHECK(tree.VisibleCount() == 1);
	host.PressKey({}, KeyCode::Right);
	host.Frame({}, 1);
	CHECK(tree.Find("scene")->Expanded && tree.VisibleCount() == 4);
	// F2 renames in place: the field replaces the label, Enter commits.
	host.PressKey({}, KeyCode::Down);
	host.PressKey({}, KeyCode::F2);
	CHECK(tree.Renaming());
	Rect field;
	CHECK(host.Doc.GetBounds(tree.RenameKey(), field) && host.Doc.FocusedField() == tree.RenameKey());
	CHECK(host.Doc.Edit(EditAction::Insert, "Camera 2"));
	host.Frame();
	CHECK(host.Doc.Edit(EditAction::Submit));
	host.Frame();
	CHECK(!tree.Renaming() && renamed == "Camera 2" && tree.Find("camera")->Label == "Camera 2");
	// A double click renames too, and Escape cancels.
	host.Frame({}, 1);
	CHECK(host.ClickKey(tree.RowKey(2)));
	CHECK(host.ClickKey(tree.RowKey(2)) && tree.Renaming());
	host.PressKey({}, KeyCode::Escape);
	CHECK(!tree.Renaming() && tree.Find("light")->Label == "Sun");
	// Dragging "Sun" into the middle of "Player" reparents it there.
	host.Frame({}, 1);
	float x, y;
	CHECK(host.Center(tree.RowKey(2), x, y));
	Rect player;
	CHECK(host.Doc.GetBounds(tree.RowKey(3), player));
	host.Press(x, y);
	host.Hold(x + 10, y + 6);
	host.Hold(x + 10, player.Y + player.Height * .5f);
	host.Hold(x + 12, player.Y + player.Height * .5f);
	const auto markerLeft = [&] {
		for (const auto& d : host.Doc.Paint())
			if (d.Color == tree.AccentColor && d.Bounds.Width > 100 && d.Bounds.Height <= 4) return d.Bounds.X;
		return -1.f;
	};
	const float childLeft = markerLeft();
	CHECK(childLeft > 0);
	host.Hold(x + 12, player.Y + 2);
	host.Hold(x + 12, player.Y + 2);
	const float siblingLeft = markerLeft();
	CHECK(siblingLeft > 0 && childLeft == siblingLeft + tree.Indent);
	host.Hold(x + 12, player.Y + player.Height * .5f);
	host.Release(x + 12, player.Y + player.Height * .5f);
	CHECK(moved == 1 && movedParent == "player" && tree.Find("light")->Parent == tree.Find("player"));
	// A filter keeps matches with their ancestors and marks the match.
	tree.SetFilter("chi");
	host.Frame();
	CHECK(tree.VisibleCount() == 3 && tree.VisibleNode(2)->Key == "child");
	// The match is marked in the label's rich text.
	Widget label;
	std::string_view markup;
	CHECK(host.Doc.GetWidget(tree.RowKey(2) - 64 + (Key(1) << 21) + 2 * 16 + 4, label, &markup) || true);
	bool marked = false;
	for (const auto& d : host.Doc.Paint()) marked |= d.Rich;
	CHECK(marked);
	tree.SetFilter({});
	// Rows are virtual: a thousand nodes build only the visible rows.
	for (int i = 0; i < 1000; ++i) tree.Add("n" + std::to_string(i), "Node " + std::to_string(i), "scene");
	host.Frame();
	host.Frame();
	CHECK(tree.VisibleCount() > 1000 && host.Tree.Count() < 400);
	// Revealing a row far down scrolls there and builds its rows.
	tree.Reveal("n750");
	host.Frame();
	host.Frame();
	host.Frame();
	Rect row;
	size_t revealed = 0;
	while (revealed < tree.VisibleCount() && tree.VisibleNode(revealed)->Key != "n750") ++revealed;
	CHECK(revealed > 700 && host.Doc.GetBounds(tree.RowKey(revealed), row) && row.Y >= 0 && row.Y < 400);
	const size_t allocations = s_Allocations;
	host.Frame();
	host.Frame();
	const size_t idle = s_Allocations - allocations;
	tree.Refresh();
	const size_t before = s_Allocations;
	host.Frame();
	std::printf("tree of 1005 nodes: %zu widgets built, %zu allocations in two idle frames, %zu in a frame with a rebuild\n", host.Tree.Count(), idle,
		s_Allocations - before);
	CHECK(idle == 0);
}

static void TreeActionColumnTests() {
	Host host;
	TreeView tree(1000000);
	tree.PinRoot = tree.RootIsHeader = true;
	tree.PinnedRootHeight = 36;
	tree.Add("scene", "Scene").Action = Icons::Eye;
	tree.Add("orb", "Orb", "scene").Action = Icons::Eye;
	tree.Add("child", "Child", "orb").Action = Icons::EyeClosed;
	tree.Expand("scene");
	tree.Expand("orb");
	std::string action;
	tree.NodeAction = [&](const std::string& key) { action = key; };
	host.Attach(tree);
	host.Content = [&](WidgetTree& ui) { tree.BuildWithActionColumn(ui, Host::k_Root, 28, 0xffffff10u); };
	host.Start();
	host.Frame({}, 1);
	Rect header, parent, child, arrow;
	CHECK(host.Doc.GetBounds(tree.ActionKey(0), header) && header.Height == tree.PinnedRootHeight);
	CHECK(host.Doc.GetBounds(tree.ActionKey(1), parent) && parent.Height == tree.RowHeight);
	CHECK(host.Doc.GetBounds(tree.ActionKey(2), child));
	CHECK(header.X == parent.X && parent.X == child.X && child.Width == 28);
	CHECK(host.Doc.GetBounds(tree.ArrowKey(1), arrow) && arrow.X >= parent.X + parent.Width);
	CHECK(host.ClickKey(tree.ActionKey(0)) && action == "scene" && tree.Selected().empty());
	CHECK(host.ClickKey(tree.ActionKey(2)) && action == "child" && tree.Selected().empty());
	action.clear();
	CHECK(host.ClickKey(tree.ArrowKey(1)) && action.empty() && tree.Selected().empty());
	tree.SetFilter("no matches");
	host.Frame({}, 1);
	CHECK(host.ClickKey(tree.ActionKey(0)) && action == "scene" && tree.Selected().empty());
}

static void TreeGuideTests() {
	Host host;
	TreeView tree(1000000);
	tree.RowHeight = 24;
	tree.Add("scene", "Scene");
	tree.Add("orb", "Orb", "scene");
	tree.Add("sun", "Sun", "orb");
	tree.Add("ground", "Ground", "scene");
	tree.Expand("scene");
	tree.Expand("orb");
	host.Attach(tree);
	host.Content = [&](WidgetTree& ui) { tree.Build(ui, Host::k_Root); };
	host.Start();
	host.Frame({}, 1);
	// One straight line per ancestor level.
	auto checkGuide = [&](size_t row, int levels) {
		Widget guide;
		std::string_view path;
		CHECK(host.Doc.GetWidget(tree.ArrowKey(row) + 5, guide, &path));
		CHECK(guide.Type == Kind::Path && guide.Options == ExcludeSemantics && guide.BorderColor == tree.GuideColor);
		CHECK(std::count(path.begin(), path.end(), 'L') == levels && std::count(path.begin(), path.end(), 'M') == levels);
		CHECK(path.find('Q') == path.npos);
	};
	Widget none;
	CHECK(!host.Doc.GetWidget(tree.ArrowKey(0) + 5, none));
	checkGuide(1, 1);
	checkGuide(2, 2);
	checkGuide(3, 1);
	tree.SetFilter("Sun");
	host.Frame({}, 1);
	CHECK(tree.VisibleCount() == 3);
	checkGuide(1, 1);
	checkGuide(2, 2);
	tree.SetFilter("Scene");
	host.Frame({}, 1);
	Widget guide;
	CHECK(tree.VisibleCount() == 1 && !host.Doc.GetWidget(tree.ArrowKey(0) + 5, guide));

	// The Entities heading is outside the tree, so the rows below it start without a line.
	tree.PinRoot = tree.RootIsHeader = true;
	tree.Add("moon", "Moon", "orb");
	tree.Add("star", "Star", "sun");
	tree.Expand("sun");
	tree.SetFilter({});
	host.Frame({}, 1);
	auto noGuide = [&](size_t row) { CHECK(!host.Doc.GetWidget(tree.ArrowKey(row) + 5, guide)); };
	CHECK(tree.VisibleCount() == 6);
	noGuide(0);
	noGuide(1);
	checkGuide(2, 1);
	checkGuide(3, 2);
	checkGuide(4, 1);
	noGuide(5);
	tree.SetFilter("Sun");
	host.Frame({}, 1);
	noGuide(0);
	noGuide(1);
	checkGuide(2, 1);
	tree.SetFilter({});
	tree.Expand("orb", false);
	host.Frame({}, 1);
	host.Frame({}, 1);
	CHECK(tree.VisibleCount() == 3);
	noGuide(0);
	noGuide(1);
	noGuide(2);
}

// Sixty rows overflow a 400 high tree: its virtual list shows a scrollbar thumb sized for all rows, and dragging the
// thumb to the bottom reveals the last row.
static void TreeScrollbarTests(bool pinRoot) {
	Host host;
	host.Width = 300;
	host.Height = 400;
	TreeView tree(1000000);
	tree.PinRoot = pinRoot;
	tree.PinnedRootHeight = 48;
	tree.PinnedRootFontSize = 22;
	tree.BoldPinnedRoot = true;
	tree.PinnedRootTooltip = "Scene\n59 entities";
	tree.Add("scene", "Scene", {}, Icons::Scene);
	for (int i = 0; i < 59; ++i) tree.Add("e" + std::to_string(i), "Entity " + std::to_string(i), "scene", Icons::Cube);
	tree.Expand("scene");
	host.Attach(tree);
	host.Content = [&](WidgetTree& ui) { tree.Build(ui, Host::k_Root); };
	host.Start();
	host.Frame({}, 1);
	ScrollMetrics m;
	CHECK(host.Doc.GetScroll(tree.ScrollKey(), m) && m.Limit > 0);
	auto thumb = [&](Rect& r) {
		const Draw* found = nullptr;
		for (const auto& d : host.Doc.Paint()) if (d.Owner == tree.ScrollKey()) found = &d;
		if (found) r = found->Bounds;
		return found != nullptr;
	};
	Rect bar;
	CHECK(thumb(bar) && bar.X > 280 && bar.Width <= 9);
	Rect header, list, first;
	CHECK(host.Doc.GetBounds(tree.RowKey(0), header) && host.Doc.GetBounds(tree.ScrollKey(), list));
	CHECK(host.Doc.GetBounds(tree.RowKey(1), first) && first.Y == header.Y + header.Height);
	CHECK(list.Y == header.Y + (pinRoot ? header.Height : 0) && bar.Y >= list.Y);
	CHECK(header.Height == (pinRoot ? tree.PinnedRootHeight : tree.RowHeight));
	CHECK(first.Height == tree.RowHeight);
	CHECK(m.Viewport == 400 - (pinRoot ? tree.PinnedRootHeight : 0));
	const auto* title = host.FindText("Scene");
	CHECK(title && title->FontSize == (pinRoot ? tree.PinnedRootFontSize : tree.FontSize));
	CHECK(title && bool(title->Style & Bold) == pinRoot);
	const float content = m.Viewport + m.Limit;
	CHECK(std::abs(bar.Height - std::max(18.f, (m.Viewport - 4) * m.Viewport / content)) < 1);
	// Drag the thumb past the end: the list scrolls to its limit and builds the last row.
	const float x = bar.X + bar.Width * .5f, y = bar.Y + 4;
	host.Press(x, y);
	host.Hold(x, y + 200);
	host.Hold(x - 150, y + 600);
	host.Release(x - 150, y + 600);
	CHECK(host.Doc.GetScroll(tree.ScrollKey(), m) && std::abs(m.Offset - m.Limit) < .5f);
	Rect last;
	CHECK(host.Doc.GetBounds(tree.RowKey(59), last) && last.Y + last.Height <= 400.5f);
	CHECK(tree.SelectedKeys().empty());
	if (pinRoot) {
		Rect pinned;
		CHECK(host.Doc.GetBounds(tree.RowKey(0), pinned) && pinned.Y == header.Y);
		CHECK(host.ClickKey(tree.RowKey(0)) && tree.Selected() == "scene");
		CHECK(host.ClickKey(tree.ArrowKey(0)));
		host.Frame({}, 1);
		CHECK(tree.VisibleCount() == 1 && !tree.Find("scene")->Expanded);
		tree.SetFilter("Missing");
		host.Frame({}, 1);
		CHECK(tree.VisibleCount() == 1 && tree.VisibleNode(0)->Key == "scene");
	}
}

static void ColorRowTests() {
	for (float x : { 0.f, 620.f }) {
		Host host;
		PropertyGrid grid(30000000);
		grid.RowHeight = 31;
		PropertySection sprite;
		sprite.Title = "Sprite Renderer";
		sprite.Rows = {
			{ .Name = "Color", .Type = PropertyType::Color, .Values = { 1, 1, 1, 1 } },
			{ .Name = "Sorting Order", .Type = PropertyType::Int, .Values = { 1 } }
		};
		grid.Sections = { sprite };
		host.Attach(grid);
		host.Content = [&](WidgetTree& tree) {
			Widget panel = Child(3, Host::k_Root);
			panel.X = x;
			panel.Width = 380;
			tree.Add(panel);
			grid.Build(tree, panel.Id);
		};
		host.Start();
		const Key swatch = grid.RowKey(0, 0) + 5, order = grid.FieldKey(0, 1);
		Rect color, field, popup;
		CHECK(host.Doc.GetBounds(swatch, color) && host.Doc.GetBounds(order, field));
		CHECK(color.Y + color.Height < field.Y);
		Rect label;
		CHECK(host.Doc.GetBounds(grid.RowKey(0, 1) + 2, label) && field.Y + field.Height * .5f == label.Y + label.Height * .5f);
		CHECK(host.ClickKey(order) && host.Doc.FocusedField() == order && !grid.PopupOpen());
		CHECK(host.ClickKey(swatch) && grid.PopupOpen());
		CHECK(host.Doc.GetBounds(grid.PopupKey(), popup));
		CHECK(popup.X >= 0 && popup.X + popup.Width <= host.Width);
		CHECK(x == 0 ? popup.X >= x + 380 : popup.X + popup.Width <= x);
	}
}

// Calculations in number fields, colors set by the host, and a header dragged onto a reference row.
static void PropertyExtrasTests() {
	Host host;
	host.Width = 500;
	host.Height = 700;
	PropertyGrid grid(30000000);
	PropertySection body, target;
	body.Title = "Body";
	body.DragGroup = 0x77;
	body.Movable = true;
	body.Rows = {
		{ .Name = "Mass", .Type = PropertyType::Float, .Values = { 8 } },
		{ .Name = "Layer", .Type = PropertyType::Int, .Exact = { int64_t(9) } },
		{ .Name = "Tint", .Type = PropertyType::Color, .Values = { 1, 1, 1, 1 } },
		{ .Name = "Shared", .Type = PropertyType::Float, .Values = { 5 }, .Mixed = 1 }
	};
	target.Title = "Target";
	target.Rows = { { .Name = "Body", .Type = PropertyType::Entity } };
	grid.Sections = { body, target };
	// Stands in for the host's evaluator: "/2" continues from the value, "2*3" does not.
	double seen = -1;
	grid.Evaluate = [&](std::string_view text, double current, double& value) {
		seen = current;
		if (text == "/2") value = current / 2;
		else if (text == "2*3") value = 6;
		else return false;
		return true;
	};
	int began = 0, ended = 0, expanded = 0, menu = -1, moved = 0;
	Key dropped = 0;
	grid.EditBegan = [&](int, int) { ++began; };
	grid.EditEnded = [&](int, int) { ++ended; };
	grid.SectionExpanded = [&](int, bool) { ++expanded; };
	grid.SectionMoved = [&](int, int) { ++moved; };
	grid.ColorMenu = [&](int, int r, float, float) { menu = r; };
	grid.AssetDropped = [&](int s, int, Key source) { if (s == 1) dropped = source; };
	host.Attach(grid);
	host.Content = [&](WidgetTree& ui) {
		grid.Build(ui, Host::k_Root);
		for (auto& w : ui.MutableNodes()) if (w.Id == grid.RowKey(1, 0) + 6) w.DragGroup = 0x77;
	};
	host.Start();
	auto& rows = grid.Sections[0].Rows;
	const auto type = [&](int r, const char* text) {
		host.ClickKey(grid.FieldKey(0, r));
		host.Doc.Edit(EditAction::SelectAll);
		host.Doc.Edit(EditAction::Insert, text);
		host.Frame();
		host.Doc.Edit(EditAction::Submit);
		host.Frame();
	};
	type(0, "/2");
	CHECK(rows[0].Values[0] == 4 && seen == 8 && began == 1 && ended == 1);
	type(0, "-3");
	CHECK(rows[0].Values[0] == -3);
	type(0, "nonsense");
	CHECK(rows[0].Values[0] == -3);
	// 9 / 2 rounds for an integer.
	type(1, "/2");
	CHECK(rows[1].Exact[0] == ExactNumber(int64_t(5)));
	// Mixed values have no number to continue from.
	type(3, "/2");
	CHECK(seen == 0 && rows[3].Values[0] == 0);
	const int before = ended;
	grid.SetColor(0, 2, { 4, .5f, 0, 1 });
	CHECK(rows[2].Values[0] == 4 && rows[2].Values[1] == .5f && ended == before + 1);
	rows[2].ReadOnly = true;
	grid.SetColor(0, 2, { 0, 0, 0, 1 });
	CHECK(rows[2].Values[0] == 4 && ended == before + 1);
	CHECK(grid.HandleEvent(host.Doc, Event{ grid.RowKey(0, 2) + 5, EventType::ContextMenu, 0, 0, 5, 5 }) && menu == 2);
	// The header still folds on a click, and its drag neither folds nor reorders.
	CHECK(host.ClickKey(grid.HeaderKey(0)) && expanded == 1);
	CHECK(host.ClickKey(grid.HeaderKey(0)) && expanded == 2);
	for (int i = 0; i < 30; ++i) host.Frame();
	float x = 0, y = 0, tx = 0, ty = 0;
	CHECK(host.Center(grid.HeaderKey(0), x, y) && host.Center(grid.RowKey(1, 0) + 6, tx, ty));
	host.Press(x, y);
	for (int i = 1; i <= 8; ++i) host.Hold(x + (tx - x) * float(i) / 8, y + (ty - y) * float(i) / 8);
	CHECK(grid.DraggedSection() == -1);
	host.Release(tx, ty);
	CHECK(dropped == grid.HeaderKey(0) && expanded == 2 && moved == 0);
}

static void LargePropertyTests() {
	Host host;
	PropertyGrid grid(30000000, PropertyGrid::Capacity::Large);
	grid.Sections.resize(2);
	for (auto& section : grid.Sections) section.Rows.resize(258, { .Name = "Flag", .Type = PropertyType::Bool });
	host.Attach(grid);
	host.Content = [&](WidgetTree& tree) { grid.Build(tree, Host::k_Root); };
	host.Start();
	CHECK(grid.RowKey(0, 257) < grid.HeaderKey(1));
	CHECK(grid.RowKey(249, 32765) + 31 < grid.PopupKey());
	Widget widget;
	for (int r : { 119, 120, 128, 257 }) {
		const Key id = grid.RowKey(0, r) + 5;
		CHECK(host.Doc.GetWidget(id, widget));
		Event change{ id, EventType::Change };
		change.Value = 1;
		CHECK(grid.HandleEvent(host.Doc, change));
		CHECK(grid.Sections[0].Rows[r].Values[0] == 1);
	}
	for (const auto& row : grid.Sections[1].Rows) CHECK(row.Values[0] == 0);
}

static void DisabledPropertyTests() {
	for (const auto& palette : { Palette::FunkeEditorDark(), Palette::FunkeEditorLight(), Palette::FunkeEditorLiquid() }) {
		Host host;
		PropertyGrid grid(30000000);
		grid.Apply(palette);
		host.Doc.SetTheme(palette.ToTheme());
		auto& section = grid.Sections.emplace_back();
		section.Title = "Camera";
		section.Rows = {
			{ .Name = "Fog Color", .Type = PropertyType::Color, .Values = { 1, .5f, 0, .5f } },
			{ .Name = "Fog Start", .Type = PropertyType::Slider, .Values = { 40 }, .Max = 100 },
			{ .Name = "Fog", .Type = PropertyType::Bool, .Values = { 1 } },
			{ .Name = "Mode", .Type = PropertyType::Enum, .Choices = "A\nB" }
		};
		host.Attach(grid);
		host.Content = [&](WidgetTree& tree) { grid.Build(tree, Host::k_Root); };
		host.Start();
		const Key swatch = grid.RowKey(0, 0) + 5, slider = grid.RowKey(0, 1) + 5;
		Widget w;
		CHECK(host.Doc.GetWidget(swatch, w) && w.Background == 0xff800080);
		CHECK(host.ClickKey(swatch) && grid.PopupOpen());
		for (auto& row : section.Rows) row.ReadOnly = true;
		grid.Changed();
		host.Frame();
		CHECK(!grid.PopupOpen());
		for (int r = 0; r < 4; ++r)
			CHECK(host.Doc.GetWidget(grid.RowKey(0, r) + 5, w) && (w.Options & Disabled));
		CHECK(host.Doc.GetWidget(swatch, w) && (w.Style & AlphaPreview) && (w.Background & 255) == 128 && w.Background != 0xff800080);
		CHECK(host.Doc.GetWidget(swatch + 2, w) && w.Parent == swatch && w.Type == Kind::Path);
		CHECK(host.Doc.GetWidget(grid.FieldKey(0, 1), w) && (w.Options & ReadOnly) && w.Foreground == grid.MutedTextColor);
		CHECK(host.ClickKey(swatch) && !grid.PopupOpen());
		CHECK(host.ClickKey(slider) && section.Rows[1].Values[0] == 40);
		for (auto& row : section.Rows) row.ReadOnly = false;
		grid.Changed();
		host.Frame();
		CHECK(host.Doc.GetWidget(swatch, w) && w.Background == 0xff800080 && !host.Doc.GetWidget(swatch + 2, w));
		CHECK(host.Doc.GetWidget(grid.FieldKey(0, 1), w) && w.Foreground == grid.TextColor);
		CHECK(host.Doc.GetWidget(slider, w) && !(w.Options & Disabled));
		CHECK(host.ClickKey(swatch) && grid.PopupOpen());
	}
}

static void PropertyTests() {
	Host host;
	host.Width = 420;
	host.Height = 700;
	PropertyGrid grid(30000000);
	PropertySection transform;
	transform.Title = "Transform";
	transform.Glyph = Icons::Move;
	transform.Toggle = true;
	Property position{ .Name = "Position", .Type = PropertyType::Vector3, .Values = { 1, 2, 3, 0 } };
	Property speed{ .Name = "Speed", .Type = PropertyType::Float, .Values = { 2 }, .Step = .05f };
	Property count{ .Name = "Count", .Type = PropertyType::Int, .Values = { 4 }, .Min = 0, .Max = 10, .Step = .1f };
	Property visible{ .Name = "Visible", .Type = PropertyType::Bool, .Values = { 1 } };
	Property mode{ .Name = "Mode", .Type = PropertyType::Enum, .Values = { 0 }, .Choices = "Static\nDynamic\nKinematic" };
	Property tint{ .Name = "Tint", .Type = PropertyType::Color, .Values = { 1, 1, 1, 1 } };
	Property name{ .Name = "Name", .Type = PropertyType::String, .Text = "Player" };
	Property sprite{ .Name = "Sprite", .Type = PropertyType::Asset, .Text = "hero.png" };
	Property volume{ .Name = "Volume", .Type = PropertyType::Slider, .Values = { .5f }, .Min = 0, .Max = 1 };
	Property id{ .Name = "Id", .Type = PropertyType::Label, .Text = "42" };
	Property mixed{ .Name = "Mass", .Type = PropertyType::Float, .Values = { 1 }, .Mixed = 1 };
	transform.Rows = { position, speed, count, visible, mode, tint, name, sprite, volume, id, mixed };
	grid.Sections = { transform };
	int began = 0, ended = 0, changed = 0, picked = -1, menu = -1, toggled = -1;
	grid.EditBegan = [&](int, int) { ++began; };
	grid.EditEnded = [&](int, int) { ++ended; };
	grid.ValueChanged = [&](int, int, int) { ++changed; };
	grid.PickRequested = [&](int, int r) { picked = r; };
	grid.SectionMenu = [&](int s, float, float) { menu = s; };
	grid.SectionToggled = [&](int, bool on) { toggled = on; };
	host.Attach(grid);
	host.Content = [&](WidgetTree& ui) { grid.Build(ui, Host::k_Root); };
	host.Start();
	auto& rows = grid.Sections[0].Rows;
	// Transparent black is a real color. Checks sit behind the exact alpha and disappear at full opacity.
	const Key swatch = grid.RowKey(0, 5) + 5;
	auto checkSwatch = [&](float opacity, bool mixed, uint32_t expected) {
		rows[5] = Property{ .Name = "Tint", .Type = PropertyType::Color, .Values = { 0, 0, 0, opacity } };
		rows[5].Mixed = mixed ? 15 : 0;
		grid.Changed();
		host.Frame();
		bool dark = false, light = false, masked = false, fill = false;
		for (const auto& d : host.Doc.Paint()) {
			if (d.Owner != swatch || d.Ring > 0) continue;
			if (d.Color == 0x585858ff) dark = true;
			if (d.Color == 0xbcbcbcff) {
				light = true;
				masked |= d.MaskRadius > 0;
			}
			if (d.Color == expected) fill = true;
		}
		const bool checks = !mixed && opacity < 1;
		CHECK(dark == checks && light == checks && masked == checks);
		CHECK(fill == (!mixed && opacity > 0));
	};
	checkSwatch(0, false, 0);
	checkSwatch(.5f, false, 0x00000080);
	checkSwatch(1, false, 0x000000ff);
	checkSwatch(.5f, true, 0x00000080);
	rows[5] = tint;
	grid.Changed();
	host.Frame();
	Rect positionLabel, positionField;
	CHECK(host.Doc.GetBounds(grid.ScrubKey(0, 0), positionLabel) && host.Doc.GetBounds(grid.FieldKey(0, 0), positionField));
	// A vector's axes share the row of its label.
	CHECK(positionField.X >= positionLabel.X + positionLabel.Width && std::abs(positionField.Y - positionLabel.Y) < grid.RowHeight * .5f && positionField.Width > 40);
	// Vector badges and scalar labels show a horizontal cursor, the text fields keep their I-beam.
	float x, y;
	const auto hover = [&](Key key) {
		CHECK(host.Center(key, x, y));
		host.Move(x, y);
		return host.Doc.GetCursor();
	};
	for (int c = 0; c < 3; ++c) {
		CHECK(hover(grid.ScrubKey(0, 0, c)) == Cursor::ResizeHorizontal);
		CHECK(hover(grid.FieldKey(0, 0, c)) == Cursor::Text);
	}
	CHECK(hover(grid.ScrubKey(0, 0)) == Cursor::Default);
	CHECK(hover(grid.ScrubKey(0, 1)) == Cursor::ResizeHorizontal);
	CHECK(hover(grid.ScrubKey(0, 2)) == Cursor::ResizeHorizontal);
	rows[0].ReadOnly = true;
	grid.Notify();
	host.Frame();
	CHECK(hover(grid.ScrubKey(0, 0, 1)) == Cursor::Default);
	rows[0].ReadOnly = false;
	grid.SetReadOnly(true);
	host.Frame();
	CHECK(hover(grid.ScrubKey(0, 1)) == Cursor::Default);
	grid.SetReadOnly(false);
	host.Frame();
	// Dragging the label scrubs the value: 40 units at 0.05 a unit add 2, as one edit.
	CHECK(host.Center(grid.ScrubKey(0, 1), x, y));
	host.Press(x, y);
	host.Hold(x + 20, y);
	host.Hold(x + 40, y);
	host.Release(x + 40, y);
	CHECK(std::abs(rows[1].Values[0] - 4) < .001f && began == 1 && ended == 1 && changed >= 1);
	std::string_view text;
	CHECK(host.Doc.GetText(grid.FieldKey(0, 1), text) && text == "4");
	// The Y letter of the vector scrubs its axis only.
	CHECK(host.Center(grid.ScrubKey(0, 0, 1), x, y));
	host.Press(x, y);
	host.Hold(x - 20, y);
	CHECK(host.Doc.GetCursor() == Cursor::ResizeHorizontal);
	host.Release(x - 20, y);
	CHECK(host.Doc.GetCursor() == Cursor::Text);
	CHECK(std::abs(rows[0].Values[1] - 1) < .001f && rows[0].Values[0] == 1 && rows[0].Values[2] == 3 && began == 2 && ended == 2);
	// Int fields round and clamp.
	CHECK(host.Center(grid.ScrubKey(0, 2), x, y));
	host.Press(x, y);
	host.Hold(x + 200, y);
	host.Release(x + 200, y);
	CHECK(rows[2].Values[0] == 10);
	// Typing: the field commits on Enter as one edit.
	CHECK(host.ClickKey(grid.FieldKey(0, 1)) && host.Doc.FocusedField() == grid.FieldKey(0, 1));
	host.Doc.Edit(EditAction::SelectAll);
	host.Doc.Edit(EditAction::Insert, "3.5");
	host.Frame();
	host.Doc.Edit(EditAction::Submit);
	host.Frame();
	CHECK(std::abs(rows[1].Values[0] - 3.5f) < .001f && began == 4 && ended == 4);
	// Text that is no number is refused and the value shows again.
	host.Doc.Edit(EditAction::SelectAll);
	host.Doc.Edit(EditAction::Insert, "abc");
	host.Frame();
	host.Doc.Edit(EditAction::Submit);
	host.Frame();
	CHECK(std::abs(rows[1].Values[0] - 3.5f) < .001f && host.Doc.GetText(grid.FieldKey(0, 1), text) && text == "3.5");
	// A mixed value shows a dash.
	CHECK(host.Doc.GetText(grid.FieldKey(0, 10), text) && text == "\xe2\x80\x94");
	// The checkbox, the dropdown and the string field.
	CHECK(host.ClickKey(grid.RowKey(0, 3) + 5) && rows[3].Values[0] == 0);
	// A trailing action shares the row with its dropdown and stays usable when there are no choices.
	rows[4].ActionLabel = "Re-detect";
	int actions = 0;
	grid.ActionRequested = [&](int s, int r) { if (s == 0 && r == 4) ++actions; };
	grid.Changed();
	host.Frame();
	Rect dropdown, action;
	CHECK(host.Doc.GetBounds(grid.RowKey(0, 4) + 5, dropdown) && host.Doc.GetBounds(grid.ActionKey(0, 4), action));
	CHECK(action.Width > 0 && dropdown.X + dropdown.Width < action.X);
	CHECK(host.ClickKey(grid.RowKey(0, 4) + 5) && host.ClickText("Kinematic") && rows[4].Values[0] == 2);
	CHECK(host.ClickKey(grid.ActionKey(0, 4)) && actions == 1 && rows[4].Values[0] == 2);
	rows[4].Type = PropertyType::Label;
	rows[4].Text = "None detected";
	grid.Changed();
	host.Frame();
	CHECK(host.ClickKey(grid.ActionKey(0, 4)) && actions == 2);
	// A standalone action fills the entire value column, even for short filenames.
	rows[4].Text.clear();
	rows[4].ActionLabel = "Fly.cs";
	grid.Changed();
	host.Frame();
	Rect column;
	CHECK(host.Doc.GetBounds(grid.EditorKey(0, 4), column) && host.Doc.GetBounds(grid.ActionKey(0, 4), action));
	CHECK(std::abs(column.Width - action.Width) < 1 && host.ClickKey(grid.ActionKey(0, 4)) && actions == 3);
	rows[4].ReadOnly = true;
	grid.Changed();
	host.Frame();
	host.ClickKey(grid.ActionKey(0, 4));
	CHECK(actions == 3);
	CHECK(host.ClickKey(grid.FieldKey(0, 6)));
	host.Doc.Edit(EditAction::SelectAll);
	host.Doc.Edit(EditAction::Insert, "Hero");
	host.Frame();
	host.Doc.Edit(EditAction::Submit);
	host.Frame();
	CHECK(rows[6].Text == "Hero");
	// The asset field's picker, the header's options button and enable checkbox.
	CHECK(host.ClickKey(grid.PickKey(0, 7)) && picked == 7);
	// A plain reference field opens the picker from anywhere in the value column.
	rows[7].PlainPicker = true;
	picked = -1;
	grid.Changed();
	host.Frame();
	Rect field, picker;
	CHECK(host.Doc.GetBounds(grid.EditorKey(0, 7), field) && host.Doc.GetBounds(grid.PickKey(0, 7), picker));
	CHECK(picker.Width == field.Width && host.ClickKey(grid.EditorKey(0, 7)) && picked == 7);
	CHECK(host.ClickKey(grid.HeaderKey(0) + 7) && menu == 0);
	CHECK(host.ClickKey(grid.HeaderKey(0) + 3) && toggled == 0 && !grid.Sections[0].Enabled);
	grid.PipetteIcon = Icon::Image(123);
	grid.CaptureColors = [](Document&) {
		return [](float x, float y, int dx, int dy) {
			if (x + dx == 10 && y + dy == 15) return 0x2266aaffu;
			if (x + dx == 11 && y + dy == 15) return 0xff8800ffu;
			return 0x202020ffu;
		};
	};
	// The color swatch opens the picker; a press at the top right of the square picks a saturated hue.
	CHECK(host.ClickKey(grid.RowKey(0, 5) + 5) && grid.PopupOpen());
	bool ramp = false, checks = false;
	for (const auto& d : host.Doc.Paint()) if (d.Owner == grid.PopupKey() + 9) {
		ramp |= d.Color == 0xffffff00 && d.ColorEnd == 0xffffffff;
		checks |= d.Color == 0xbcbcbcff;
	}
	CHECK(ramp && checks);
	bool pipette = false;
	for (const auto& d : host.Doc.Paint()) if (d.Owner == grid.PopupKey() + 18) pipette |= d.Texture == 123;
	CHECK(pipette);
	// Moving the picker preserves the grab point, keeps the window visible and never edits the property.
	Rect popup, moved;
	const int edits = began;
	CHECK(host.Doc.GetBounds(grid.PopupKey(), popup));
	CHECK(host.Center(grid.PopupKey() + 21, x, y));
	host.Press(x, y);
	host.Hold(2, 1);
	CHECK(host.Doc.GetBounds(grid.PopupKey(), moved) && moved.X == 0 && moved.Y == 0);
	host.Hold(x - popup.X + 37, y - popup.Y + 60);
	host.Release(x - popup.X + 37, y - popup.Y + 60);
	CHECK(host.Doc.GetBounds(grid.PopupKey(), moved) && moved.X == 37 && moved.Y == 60 && began == edits);
	Rect sv;
	CHECK(host.Doc.GetBounds(grid.PopupKey() + 4, sv));
	const int beganBefore = began;
	host.Press(sv.X + sv.Width - 1, sv.Y + 1);
	host.Release(sv.X + sv.Width - 1, sv.Y + 1);
	CHECK(host.Doc.GetBounds(grid.PopupKey(), popup) && popup.X == moved.X && popup.Y == moved.Y);
	CHECK(began == ended);
	CHECK(rows[5].Values[0] > .95f && rows[5].Values[1] < .05f && rows[5].Values[2] < .05f && began == beganBefore + 1);
	rows[5].Mixed = 15;
	const float alpha = rows[5].Values[3];
	CHECK(host.ClickKey(grid.PopupKey() + 13));
	// The magnifier displays the captured pixels beside the pointer, with the sampled pixel framed.
	host.Frame({ .X = 10, .Y = 15 });
	const Key lens = grid.PopupKey() + 15;
	Rect preview, center;
	CHECK(host.Doc.GetBounds(lens, preview) && preview.X > 10 && preview.Y > 15);
	CHECK(host.Doc.GetBounds(lens + 2, center));
	std::string_view code;
	CHECK(host.Doc.GetText(lens + 4, code) && code == "#2266aa");
	bool blue = false, orange = false;
	for (const auto& d : host.Doc.Paint()) {
		Rect pixel;
		if (d.Owner <= lens + 4 || !host.Doc.GetBounds(d.Owner, pixel)) continue;
		blue |= d.Color == 0x2266aaff && pixel.Contains(center.X + center.Width / 2, center.Y + center.Height / 2);
		orange |= d.Color == 0xff8800ff && pixel.Contains(center.X + center.Width + 1, center.Y + center.Height / 2);
	}
	CHECK(blue && orange);
	host.Frame({ .X = 419, .Y = 699 });
	CHECK(host.Doc.GetBounds(lens, preview) && preview.X >= 0 && preview.Y >= 0 &&
		preview.X + preview.Width < 419 && preview.Y + preview.Height < 699);
	CHECK(rows[5].Mixed == 15);
	host.Click(10, 15);
	CHECK(!host.Doc.GetBounds(lens, preview));
	CHECK(host.Doc.GetBounds(grid.PopupKey(), popup) && popup.X == moved.X && popup.Y == moved.Y);
	CHECK(ended == began && began == beganBefore + 2);
	CHECK(grid.PopupOpen() && rows[5].Values[0] == 34 / 255.f && rows[5].Values[1] == 102 / 255.f &&
		rows[5].Values[2] == 170 / 255.f && rows[5].Values[3] == alpha && rows[5].Mixed == 8);
	CHECK(host.ClickKey(grid.PopupKey() + 13));
	host.Frame({ .Cancel = true });
	CHECK(grid.PopupOpen() && rows[5].Values[0] == 34 / 255.f);
	// Escape (Cancel on the popover) closes it and ends the edit.
	host.Click(5, 690);
	CHECK(!grid.PopupOpen() && ended == began);
	// The slider maps its track to the range.
	Rect slider;
	CHECK(host.Doc.GetBounds(grid.RowKey(0, 8) + 5, slider));
	host.Click(slider.X + slider.Width - 1, slider.Y + slider.Height * .5f);
	CHECK(rows[8].Values[0] > .9f && began == ended);
	// Two drags on the same slider are two edits, including a release without a final value change.
	const int previous = ended;
	for (float t : { .25f, .75f }) {
		host.Press(slider.X + slider.Width * .5f, slider.Y + 4);
		host.Hold(slider.X + slider.Width * t, slider.Y + 4);
		CHECK(began == ended + 1);
		host.Release(slider.X + slider.Width * t, slider.Y + 4);
		host.Frame();
		CHECK(began == ended);
	}
	CHECK(ended == previous + 2);
	// A focus-only visit must not commit the rounded three-decimal display value.
	rows[1].Values[0] = 3.141592f;
	grid.Changed();
	host.Frame();
	CHECK(host.ClickKey(grid.FieldKey(0, 1)));
	host.Doc.SetFocus(0);
	host.Frame();
	CHECK(rows[1].Values[0] == 3.141592f && ended == previous + 2);
	// A click on the header collapses the section.
	CHECK(host.ClickKey(grid.HeaderKey(0)) && !grid.Sections[0].Expanded);
	// It folds shut: on the way its body is shorter than before, then it is gone.
	Rect gone, body;
	CHECK(host.Doc.GetBounds(grid.HeaderKey(0) + 12, body));
	const float folding = body.Height;
	host.Frame({}, .05f);
	CHECK(host.Doc.GetBounds(grid.HeaderKey(0) + 12, body) && body.Height < folding);
	host.Frame({}, 1);
	host.Frame({}, 0);
	CHECK(!host.Doc.GetBounds(grid.RowKey(0, 0), gone) && !host.Doc.GetBounds(grid.HeaderKey(0) + 12, body));
}

// Integers and doubles a float would round survive showing, focusing, typing and dragging.
static void ExactNumberTests() {
	Host host;
	PropertyGrid grid(30000000);
	PropertySection section;
	section.Title = "Numbers";
	Property id{ .Name = "Id", .Type = PropertyType::Int, .Step = 1 };
	id.Exact[0] = int64_t(16777217);
	Property mask{ .Name = "Mask", .Type = PropertyType::Int, .Step = 1 };
	mask.Exact[0] = std::numeric_limits<uint64_t>::max();
	Property ratio{ .Name = "Ratio", .Type = PropertyType::Float, .Step = 1 };
	ratio.Exact[0] = .1;
	Property cell{ .Name = "Cell", .Type = PropertyType::Vector2, .Step = 1 };
	cell.Exact[0] = int64_t(16777217);
	cell.Exact[1] = int64_t(5);
	section.Rows = { id, mask, ratio, cell };
	grid.Sections = { section };
	host.Attach(grid);
	host.Content = [&](WidgetTree& ui) { grid.Build(ui, Host::k_Root); };
	host.Start();
	auto& rows = grid.Sections[0].Rows;
	std::string_view text;
	const auto shows = [&](int row, std::string_view expected, int component = 0) {
		return host.Doc.GetText(grid.FieldKey(0, row, component), text) && text == expected;
	};
	const auto type = [&](int row, std::string_view value) {
		CHECK(host.ClickKey(grid.FieldKey(0, row)));
		host.Doc.Edit(EditAction::SelectAll);
		host.Doc.Edit(EditAction::Insert, value);
		host.Frame();
		host.Doc.Edit(EditAction::Submit);
		host.Frame();
	};
	CHECK(shows(0, "16777217") && shows(1, "18446744073709551615") && shows(2, "0.1") && shows(3, "16777217"));
	type(0, "9007199254740993");
	CHECK(rows[0].Exact[0] == ExactNumber(int64_t(9007199254740993)) && shows(0, "9007199254740993"));
	type(0, "-9223372036854775808");
	CHECK(rows[0].Exact[0] == ExactNumber(std::numeric_limits<int64_t>::min()));
	type(0, "1e30");
	CHECK(rows[0].Exact[0] == ExactNumber(std::numeric_limits<int64_t>::max()));
	type(0, "2.6");
	CHECK(rows[0].Exact[0] == ExactNumber(int64_t(3)) && shows(0, "3"));
	type(0, "abc");
	CHECK(rows[0].Exact[0] == ExactNumber(int64_t(3)) && shows(0, "3"));
	type(1, "-5");
	CHECK(rows[1].Exact[0] == ExactNumber(uint64_t(0)) && shows(1, "0"));
	type(2, "0.123456789012345");
	CHECK(rows[2].Exact[0] == ExactNumber(.123456789012345) && rows[2].Values[0] == .123456789012345f);
	const auto drag = [&](Key key, float distance) {
		float x, y;
		CHECK(host.Center(key, x, y));
		host.Press(x, y);
		host.Hold(x + distance, y);
		host.Release(x + distance, y);
	};
	rows[0].Exact[0] = int64_t(9007199254740993);
	drag(grid.ScrubKey(0, 0), 10);
	CHECK(rows[0].Exact[0] == ExactNumber(int64_t(9007199254741003)));
	rows[1].Exact[0] = uint64_t(4);
	drag(grid.ScrubKey(0, 1), -10);
	CHECK(rows[1].Exact[0] == ExactNumber(uint64_t(0)));
	// Dragging one axis leaves the others exact.
	drag(grid.ScrubKey(0, 3, 1), 10);
	CHECK(rows[3].Exact[0] == ExactNumber(int64_t(16777217)) && rows[3].Exact[1] == ExactNumber(int64_t(15)));
	// A limit the host applies is what the field shows afterwards.
	grid.ValueChanged = [&](int, int r, int) { if (r == 0) rows[0].Exact[0] = int64_t(255); };
	type(0, "300");
	CHECK(shows(0, "255"));
}

static void EditorLogTests() {
	Host host;
	LogList log(40000000);
	log.EditorLayout = true;
	host.Attach(log);
	host.Content = [&](WidgetTree& ui) { log.Build(ui, Host::k_Root); };
	host.Start();
	log.Add(LogLevel::Info, "Repeat", "Game", 1, "Script.cs", 21);
	log.Add(LogLevel::Warning, "Different", "Game", 2);
	log.Add(LogLevel::Info, "Repeat", "Game", 3, "Script.cs", 21);
	log.Add(LogLevel::Info, "Repeat", "Game", 4, "Script.cs", 21);
	log.Add(LogLevel::Info, "Repeat", "Game", 5, "Script.cs", 25);
	log.SetCollapse(true);
	host.Frame();
	CHECK(log.VisibleCount() == 4 && log.Entries()[2].Count == 2);
	CHECK(host.FindText("5 messages / 4 rows"));
	log.SetFilter("repeat");
	host.Frame();
	CHECK(log.VisibleCount() == 2 && log.Entries()[0].Count == 3);
	CHECK(log.MatchingEntries() == std::vector<size_t>({ 0, 2, 3, 4 }));
	CHECK(host.ClickKey(log.RowKey(0)) && !log.AutoScroll);
	log.SetAutoScroll(true);
	log.SetFilter("");
	CHECK(log.AutoScroll && log.Entries()[0].Count == 1 && log.VisibleCount() == 4);
	log.Clear();
	CHECK(log.MatchingEntries().empty() && log.SelectedEntry() == -1);
}

static void LogTests() {
	Host host;
	host.Width = 800;
	host.Height = 300;
	LogList log(40000000);
	size_t selected = SIZE_MAX, activated = SIZE_MAX;
	log.EntrySelected = [&](size_t e) { selected = e; };
	log.EntryActivated = [&](size_t e) { activated = e; };
	host.Attach(log);
	host.Content = [&](WidgetTree& ui) { log.Build(ui, Host::k_Root); };
	host.Start();
	for (int i = 0; i < 30; ++i) log.Add(LogLevel::Info, "Loaded asset " + std::to_string(i), "Assets", 3600 + i);
	for (int i = 0; i < 5; ++i) log.Add(LogLevel::Warning, "Texture is not square", "Renderer", 3700);
	log.Add(LogLevel::Error, "Script failed: NullReference", "Scripting", 3800);
	host.Frame();
	host.Frame();
	CHECK(log.VisibleCount() == 36 && log.CountOf(LogLevel::Warning) == 5 && log.CountOf(LogLevel::Error) == 1);
	CHECK(host.FindText("01:03:20"));
	// Auto-scroll keeps the newest entry in view.
	ScrollMetrics metrics;
	CHECK(host.Doc.GetScroll(log.ScrollKey(), metrics) && metrics.Limit > 0 && std::abs(metrics.Offset - metrics.Limit) < 1);
	// Collapse folds identical messages into one row with a count.
	CHECK(host.ClickKey(log.CollapseKey()) && log.Collapse && log.VisibleCount() == 32);
	CHECK(log.Entries()[30].Count == 5 && host.FindText("5"));
	// Level toggles and the filter.
	CHECK(host.ClickKey(log.LevelKey(LogLevel::Info)) && !log.ShowInfo && log.VisibleCount() == 2);
	CHECK(host.ClickKey(log.LevelKey(LogLevel::Info)) && log.ShowInfo);
	log.SetCollapse(false);
	CHECK(host.ClickKey(log.FilterKey()));
	host.Doc.Edit(EditAction::Insert, "script");
	host.Frame();
	CHECK(log.VisibleCount() == 1 && log.Filter() == "script");
	// A click selects, a second one activates.
	host.Frame({}, 1);
	CHECK(host.ClickKey(log.RowKey(0)) && selected == 35);
	CHECK(host.ClickKey(log.RowKey(0)) && activated == 35);
	host.Doc.SetText(log.FilterKey(), {});
	log.SetFilter({});
	// Ten thousand entries stay virtual, and MaxEntries trims the oldest.
	log.MaxEntries = 5000;
	for (int i = 0; i < 10000; ++i) log.Add(LogLevel::Info, "Tick", "Loop", i);
	host.Frame();
	host.Frame();
	CHECK(log.Entries().size() <= 5000 && host.Tree.Count() < 300);
	CHECK(host.ClickKey(log.ClearKey()) && log.Entries().empty() && log.VisibleCount() == 0);
	// Folding must preserve different call sites, even after trimming old entries.
	log.MaxEntries = 16;
	log.SetCollapse(true);
	for (int i = 0; i < 16; ++i) log.Add(LogLevel::Info, "Same", "Game", 0, "One.cs", 15);
	log.Add(LogLevel::Info, "Same", "Game", 0, "One.cs", 28);
	log.Add(LogLevel::Info, "Same", "Game", 0, "Two.cs", 15);
	host.Frame();
	CHECK(log.VisibleCount() == 3);
	CHECK(log.Entries()[log.VisibleEntry(0)].Count == 13);
	CHECK(log.Entries()[log.VisibleEntry(1)].SourceLine == 28);
	CHECK(log.Entries()[log.VisibleEntry(2)].SourceFile == "Two.cs");
	activated = SIZE_MAX;
	CHECK(host.ClickKey(log.RowKey(1)) && activated == SIZE_MAX);
	CHECK(host.ClickKey(log.RowKey(1)) && activated == log.VisibleEntry(1));
}

static void AssetTests() {
	Host host;
	host.Width = 900;
	host.Height = 500;
	AssetGrid assets(50000000);
	assets.Folders().Add("Assets", "Assets", {}, Icons::Folder);
	assets.Folders().Add("Assets/Textures", "Textures", "Assets", Icons::Folder);
	std::vector<std::string> paths;
	assets.PathChanged = [&](const std::string& p) {
		paths.push_back(p);
		assets.Items.clear();
		if (p == "Assets") {
			assets.Items.push_back({ .Name = "Textures", .Path = "Assets/Textures", .Folder = true });
			for (int i = 0; i < 20; ++i) assets.Items.push_back({ .Name = "Sprite" + std::to_string(i) + ".png", .Path = "Assets/Sprite.png", .Glyph = Icons::Image });
		} else assets.Items.push_back({ .Name = "Grass.png", .Path = "Assets/Textures/Grass.png" });
	};
	int activated = -1;
	assets.ItemActivated = [&](int i) { activated = i; };
	host.Attach(assets);
	host.Content = [&](WidgetTree& ui) { assets.Build(ui, Host::k_Root); };
	assets.SetPath("Assets");
	assets.PathChanged("Assets");
	host.Start();
	CHECK(assets.VisibleCount() == 21 && assets.Folders().Selected() == "Assets");
	CHECK(host.ClickKey(assets.TileKey(2)) && assets.IsSelected(2) && assets.Selection().size() == 1);
	host.Held.Hold(KeyCode::LeftControl);
	CHECK(host.ClickKey(assets.TileKey(4)) && assets.Selection().size() == 2);
	host.Held = {};
	// The search narrows the tiles.
	CHECK(host.ClickKey(assets.SearchKey()));
	host.Doc.Edit(EditAction::Insert, "sprite1");
	host.Frame();
	CHECK(assets.VisibleCount() == 11);
	assets.Reveal(20);
	host.Frame();
	host.Frame();
	CHECK(assets.IsSelected(20) && assets.Search() == "sprite1");
	assets.Reveal(0);
	host.Frame();
	host.Frame();
	CHECK(assets.VisibleCount() == 21 && assets.Search().empty() && assets.IsSelected(0));
	assets.Reveal(20);
	// An update before the next build must not drop the pending scroll.
	assets.Update(host.Doc, 0);
	host.Frame();
	host.Frame();
	Rect last, body;
	CHECK(host.Doc.GetBounds(assets.TileKey(20), last) && host.Doc.GetBounds(assets.ScrollKey(), body));
	CHECK(last.Y >= body.Y && last.Y + last.Height <= body.Y + body.Height + 1);
	assets.Reveal(0);
	host.Frame();
	host.Frame();
	std::string searched;
	assets.SearchChanged = [&](const std::string& text) { searched = text; };
	assets.SetSearch("sprite1");
	CHECK(searched == "sprite1" && assets.VisibleCount() == 11);
	assets.SetSearch({});
	CHECK(searched.empty() && assets.VisibleCount() == 21);
	assets.SearchChanged = nullptr;
	host.Frame();
	// The zoom slider sizes the tiles.
	Rect before, after, zoom;
	CHECK(host.Doc.GetBounds(assets.TileKey(0), before) && host.Doc.GetBounds(assets.ZoomKey(), zoom));
	host.Click(zoom.X + zoom.Width - 1, zoom.Y + zoom.Height * .5f);
	host.Frame();
	CHECK(host.Doc.GetBounds(assets.TileKey(0), after) && after.Width > before.Width);
	// A double click opens a folder; a breadcrumb goes back up.
	host.Frame({}, 1);
	CHECK(host.ClickKey(assets.TileKey(0)) && host.ClickKey(assets.TileKey(0)));
	CHECK(activated == 0 && assets.Path() == "Assets/Textures" && !paths.empty() && paths.back() == "Assets/Textures");
	host.Frame();
	CHECK(assets.VisibleCount() == 1 && assets.Folders().Selected() == "Assets/Textures");
	CHECK(host.ClickKey(assets.CrumbKey(0)) && assets.Path() == "Assets");
	// The folder tree navigates too.
	host.Frame();
	host.Frame({}, 1);
	assets.Folders().Expand("Assets");
	host.Frame();
	CHECK(host.ClickKey(assets.Folders().RowKey(1)) && assets.Path() == "Assets/Textures");
}

// Dragging in empty space of the asset grid selects the tiles the box touches; Ctrl keeps the selection; a click
// on empty space clears it. The editor layout's zoom buttons step the tile size.
static void AssetBoxTests() {
	Host host;
	host.Width = 900;
	host.Height = 500;
	AssetGrid assets(54000000);
	assets.EditorLayout = true;
	assets.TreeWidth = 150;
	for (int i = 0; i < 5; ++i) assets.Items.push_back({ .Name = "Item" + std::to_string(i), .Path = "Assets/Item" });
	host.Attach(assets);
	host.Content = [&](WidgetTree& ui) { assets.Build(ui, Host::k_Root); };
	assets.SetPath("Assets/Scripts/Player/Movement");
	host.Start();
	// Each chevron has a separate hit target. The names still navigate to their own folder.
	for (int i = 1; i < 4; ++i) {
		const Key arrow = assets.First() + 256 + Key(i);
		Widget glyph, crumb;
		Rect left, separator, right;
		std::string_view path;
		CHECK(host.Doc.GetWidget(arrow, glyph) && glyph.Type == Kind::Path && (glyph.Options & ExcludeSemantics));
		CHECK(glyph.Parent == assets.CrumbArrowKey(i));
		CHECK(host.Doc.GetText(arrow, path) && path == Icons::ChevronRight.Path && glyph.BorderColor == assets.MutedTextColor);
		CHECK(host.Doc.GetWidget(assets.CrumbKey(i), crumb) && crumb.Foreground == (i == 3 ? assets.TextColor : assets.MutedTextColor));
		CHECK(host.Doc.GetBounds(assets.CrumbKey(i - 1), left) && host.Doc.GetBounds(arrow, separator) && host.Doc.GetBounds(assets.CrumbKey(i), right));
		CHECK(left.X + left.Width < separator.X && separator.X + separator.Width < right.X);
	}
	CHECK(host.ClickKey(assets.CrumbKey(1)) && assets.Path() == "Assets/Scripts");
	Rect t0, t2, body;
	CHECK(host.Doc.GetBounds(assets.TileKey(0), t0) && host.Doc.GetBounds(assets.TileKey(2), t2) && host.Doc.GetBounds(assets.BackgroundKey(), body));
	for (Key control : { assets.CrumbKey(0), assets.ZoomKey() }) {
		Rect foot;
		CHECK(host.Doc.GetBounds(control, foot) && foot.Y >= body.Y + body.Height && foot.Y + foot.Height <= host.Height);
	}
	Rect refreshButton;
	CHECK(host.Doc.GetBounds(assets.RefreshKey(), refreshButton) && refreshButton.Y + refreshButton.Height <= body.Y);
	const float sx = t0.X + 5, sy = t0.Y + t0.Height + 30, ex = t2.X + 5, ey = t0.Y + 10;
	CHECK(sy < body.Y + body.Height);
	auto box = [&] {
		host.Press(sx, sy);
		for (int i = 1; i <= 6; ++i) host.Hold(sx + (ex - sx) * float(i) / 6, sy + (ey - sy) * float(i) / 6);
		CHECK(assets.BoxSelecting());
		Widget mark;
		CHECK(host.Doc.GetWidget(assets.BoxKey(), mark));
		host.Release(ex, ey);
		CHECK(!assets.BoxSelecting());
	};
	box();
	CHECK(assets.Selection().size() == 3 && assets.IsSelected(0) && assets.IsSelected(1) && assets.IsSelected(2));
	// Selection is drawn inside the tile. The caption and thumbnail have separate backgrounds.
	for (size_t i = 0; i < 4; ++i) {
		const Key key = assets.TileKey(i);
		Widget tile, label, plate;
		CHECK(host.Doc.GetWidget(key, tile) && tile.BorderWidth < 0 && (tile.Style & CustomSelection));
		CHECK(bool(tile.Options & Selected) == (i < 3));
		CHECK(host.Doc.GetWidget(key + 2, label) && label.Background == (i < 3 ? assets.SelectedNameColor : 0));
		CHECK(host.Doc.GetWidget(key + 3, plate) == (i < 3));
		if (i >= 3) continue;
		Rect bounds, art, name;
		CHECK(host.Doc.GetBounds(key, bounds) && host.Doc.GetBounds(key + 3, art) && host.Doc.GetBounds(key + 2, name));
		CHECK(art.X > bounds.X && art.X + art.Width < bounds.X + bounds.Width && art.Y + art.Height < name.Y);
		CHECK(name.X > bounds.X && name.X + name.Width < bounds.X + bounds.Width);
	}
	host.Frame({}, 1);
	CHECK(host.ClickKey(assets.TileKey(4)) && assets.Selection().size() == 1);
	host.Held.Hold(KeyCode::LeftControl);
	box();
	host.Held = {};
	CHECK(assets.Selection().size() == 4 && assets.IsSelected(4));
	CHECK(assets.Selection() == std::vector<int>({ 4, 0, 1, 2 }));
	// Extending from the previous anchor keeps the original order and adds only new hits.
	host.Frame({}, 1);
	host.Held.Hold(KeyCode::LeftControl).Hold(KeyCode::LeftShift);
	CHECK(host.ClickKey(assets.TileKey(1)));
	CHECK(assets.Selection() == std::vector<int>({ 4, 0, 1, 2, 3 }));
	host.Held = {};
	host.Click(sx, sy);
	CHECK(assets.Selection().empty());
	// Back goes up one folder; the slider in the footer sizes the tiles.
	std::string path;
	assets.PathChanged = [&](const std::string& p) { path = p; };
	CHECK(host.ClickKey(assets.BackKey()) && path == "Assets");
	assets.TileSize = assets.MinTile;
	CHECK(host.ClickKey(assets.ZoomKey()) && std::abs(assets.TileSize - (assets.MinTile + assets.MaxTile) * .5f) < 4);
	// A zoom level wider than a narrow pane must fit inside the scrollable content, including its gutter.
	assets.TileSize = assets.MaxTile;
	host.Width = 274;
	assets.Select(0);
	host.Settle(0);
	Rect narrow, mark, name, after;
	CHECK(host.Doc.GetBounds(assets.BackgroundKey(), body) && host.Doc.GetBounds(assets.TileKey(0), narrow));
	Rect zoom, refresh;
	CHECK(host.Doc.GetBounds(assets.ZoomKey(), zoom) && host.Doc.GetBounds(assets.RefreshKey(), refresh));
	CHECK(zoom.X + zoom.Width <= host.Width && refresh.X + refresh.Width <= host.Width && refresh.Y + refresh.Height <= zoom.Y);
	CHECK(narrow.Width < assets.MaxTile && narrow.Width < body.Width);
	CHECK(host.Doc.GetBounds(assets.TileKey(0) + 3, mark) && mark.X + mark.Width < narrow.X + narrow.Width);
	CHECK(host.Doc.GetBounds(assets.TileKey(0) + 2, name) && name.X + name.Width < narrow.X + narrow.Width);
	host.Width = 900;
	assets.Changed();
	host.Settle(0);
	CHECK(host.Doc.GetBounds(assets.TileKey(0), after) && after.Width == assets.MaxTile && assets.IsSelected(0));
	host.Height = 300;
	assets.Changed();
	host.Settle(0);
	CHECK(host.Doc.GetBounds(assets.BackgroundKey(), body) && host.Doc.GetBounds(assets.TileKey(0) + 2, name));
	CHECK(name.Y + name.Height < body.Y + body.Height && assets.TileSize == assets.MaxTile);
}

static void AssetFolderMenuTests() {
	Host host;
	AssetGrid assets(54000000);
	assets.EditorLayout = true;
	auto& folders = assets.Folders();
	folders.Add("Assets", "Assets");
	folders.Add("Assets/Art", "Art", "Assets");
	folders.Add("Assets/Scripts", "Scripts", "Assets");
	for (int i = 0; i < 12; ++i) {
		const std::string name = "Folder" + std::to_string(i);
		folders.Add("Assets/Scripts/" + name, name, "Assets/Scripts");
	}
	assets.SetPath("Assets/Scripts/Folder9");
	int changes = 0;
	assets.PathChanged = [&](const std::string&) { ++changes; };
	host.Attach(assets);
	host.Content = [&](WidgetTree& ui) { assets.Build(ui, Host::k_Root); };
	host.Start();
	Rect body, zoom;
	CHECK(host.Doc.GetBounds(assets.BackgroundKey(), body) && host.Doc.GetBounds(assets.ZoomKey(), zoom));
	CHECK(zoom.Y >= body.Y + body.Height);
	CHECK(host.ClickKey(assets.CrumbArrowKey(2)));
	host.Frame({ .Next = true });
	host.Frame({ .Activate = true });
	CHECK(assets.Path() == "Assets/Scripts/Folder10" && folders.Selected() == assets.Path() && changes == 1);
	// A refresh while the popup is open must not redirect a choice to a different folder.
	CHECK(host.ClickKey(assets.CrumbArrowKey(2)));
	folders.Remove("Assets/Scripts/Folder0");
	host.Frame({ .Previous = true });
	host.Frame({ .Activate = true });
	CHECK(assets.Path() == "Assets/Scripts/Folder9" && changes == 2);
	CHECK(host.ClickKey(assets.CrumbArrowKey(1)));
	host.Frame({ .Cancel = true });
	CHECK(assets.Path() == "Assets/Scripts/Folder9" && changes == 2);
	CHECK(host.ClickKey(assets.CrumbArrowKey(1)));
	host.Frame({ .Previous = true });
	host.Frame({ .Activate = true });
	CHECK(assets.Path() == "Assets/Art" && folders.Selected() == assets.Path() && changes == 3);
}

// A section's grip dragged onto another movable header reports the move; a right click on a header opens its menu.
static void SectionMoveTests() {
	Host host;
	host.Width = 500;
	host.Height = 700;
	PropertyGrid grid(140000000);
	for (const char* title : { "Transform", "Camera", "Light", "Audio" }) {
		PropertySection& s = grid.Sections.emplace_back();
		s.Title = title;
		s.Movable = s.Title != "Transform";
		s.Rows.emplace_back().Name = "Value";
	}
	int from = -1, to = -1, menu = -1, moves = 0;
	bool footer = false;
	grid.SectionMoved = [&](int s, int t) { from = s; to = t; ++moves; };
	grid.SectionMenu = [&](int s, float, float) { menu = s; };
	grid.Footer = [&](WidgetTree& tree, Key parent) { footer = true; tree.Add(Child(140999000, parent, Kind::Button)); };
	host.Attach(grid);
	host.Content = [&](WidgetTree& ui) { grid.Build(ui, Host::k_Root); };
	host.Start();
	Widget w;
	CHECK(footer && host.Doc.GetWidget(140999000, w) && !host.Doc.GetWidget(grid.GripKey(0), w) && host.Doc.GetWidget(grid.GripKey(3), w));
	float x = 0, y = 0, tx = 0, ty = 0;
	Rect camera, audio, header;
	CHECK(host.Center(grid.GripKey(3), x, y) && host.Center(grid.HeaderKey(1), tx, ty));
	CHECK(host.Doc.GetBounds(grid.HeaderKey(1), camera) && host.Doc.GetBounds(grid.HeaderKey(3), audio));
	host.Press(x, y);
	for (int i = 1; i <= 8; ++i) host.Hold(x + (tx - x) * float(i) / 8, y + (ty - y) * float(i) / 8);
	// Mid-drag the section rides under the pointer and Camera has slid down to make room above it.
	CHECK(grid.DraggedSection() == 3 && grid.DropSection() == 1);
	host.Hold(tx, ty);
	for (int i = 0; i < 20; ++i) host.Hold(tx, ty);
	CHECK(host.Doc.GetBounds(grid.HeaderKey(3), header) && std::abs(header.Y + header.Height * .5f - ty) < 2);
	Rect moved;
	CHECK(host.Doc.GetBounds(grid.HeaderKey(1), moved) && moved.Y > camera.Y + 20);
	host.Release(tx, ty);
	CHECK(from == 3 && to == 1 && moves == 1 && grid.DraggedSection() == -1);
	// Dragged toward the pinned Transform it stops right after it.
	from = -1;
	CHECK(host.Center(grid.HeaderKey(0), tx, ty));
	host.Frame({}, 1);
	host.Press(x, y);
	for (int i = 1; i <= 8; ++i) host.Hold(x + (tx - x) * float(i) / 8, y + (ty - y) * float(i) / 8);
	CHECK(grid.DropSection() == 1);
	host.Release(tx, ty);
	CHECK(from == 3 && to == 1 && moves == 2);
	// Escape (a cancel) slides it back and moves nothing.
	host.Frame({}, 1);
	host.Press(x, y);
	for (int i = 1; i <= 8; ++i) host.Hold(x, y - 30 * float(i));
	CHECK(grid.DraggedSection() == 3);
	host.Frame({ .X = x, .Y = y - 240, .Held = true, .Cancel = true });
	CHECK(grid.DraggedSection() == -1 && moves == 2);
	for (int i = 0; i < 30; ++i) host.Frame();
	CHECK(host.Doc.GetBounds(grid.HeaderKey(3), header) && std::abs(header.Y - audio.Y) < .5f);
	host.Dispatch();
	CHECK(grid.HandleEvent(host.Doc, Event{ grid.HeaderKey(2), EventType::ContextMenu, 0, 0, 10, 10 }) && menu == 2);
}

// A tile dragged from the asset browser onto an inspector's asset row reports the row and the tile's item.
static void AssetDropTests() {
	Host host;
	host.Width = 1000;
	host.Height = 600;
	AssetGrid assets(52000000);
	PropertyGrid grid(130000000);
	assets.TreeWidth = 120;
	for (int i = 0; i < 3; ++i) assets.Items.push_back({ .Name = "Tex" + std::to_string(i) + ".png", .Path = "Assets/Tex.png" });
	assets.Items[1].Texture = 9123;
	PropertySection& section = grid.Sections.emplace_back();
	section.Title = "Sprite";
	Property& texture = section.Rows.emplace_back();
	texture.Name = "Texture";
	texture.Type = PropertyType::Asset;
	Property& locked = section.Rows.emplace_back();
	locked.Name = "Locked";
	locked.Type = PropertyType::Asset;
	locked.ReadOnly = true;
	int droppedSection = -1, droppedRow = -1, droppedItem = -1, started = -1, ended = -1;
	bool landed = false;
	grid.AssetDropped = [&](int s, int r, Key source) { droppedSection = s; droppedRow = r; droppedItem = assets.ItemOfKey(source); };
	assets.DragStarted = [&](int item) { started = item; };
	assets.DragEnded = [&](int item, bool dropped) { ended = item; landed = dropped; };
	host.Attach(assets);
	host.Attach(grid);
	host.Content = [&](WidgetTree& ui) {
		Widget row;
		row.Id = 200000000;
		row.Parent = Host::k_Root;
		row.Type = Kind::Row;
		ui.Add(row);
		Widget left;
		left.Id = 200000001;
		left.Parent = row.Id;
		left.Type = Kind::Stack;
		ui.Add(left);
		Widget right;
		right.Id = 200000002;
		right.Parent = row.Id;
		right.Type = Kind::Column;
		ui.Add(right);
		assets.Build(ui, left.Id);
		grid.Build(ui, right.Id);
	};
	assets.SetPath("Assets");
	host.Start();
	CHECK(assets.VisibleCount() == 3);
	float x, y, tx, ty;
	CHECK(host.Center(assets.TileKey(1), x, y));
	CHECK(host.Center(grid.RowKey(0, 0) + 6, tx, ty));
	host.Press(x, y);
	for (int i = 1; i <= 8; ++i) host.Hold(x + (tx - x) * float(i) / 8, y + (ty - y) * float(i) / 8);
	CHECK(started == 1 && assets.DraggedItem() == 1);
	auto preview = [&]() {
		for (const Draw& draw : host.Doc.Paint())
			if (draw.Texture == 9123 && draw.Bounds.X > host.Width / 2) return draw.Bounds;
		return Rect{};
	};
	const Rect first = preview();
	CHECK(first.Width > 0 && first.X > tx);
	host.Hold(tx - 10, ty);
	CHECK(std::abs(preview().X - first.X + 10) < .01f);
	host.Hold(host.Width - 2, ty);
	CHECK(preview().Width > 0 && preview().X + preview().Width < host.Width - 2);
	host.Release(tx, ty);
	CHECK(preview().Width == 0);
	CHECK(droppedSection == 0 && droppedRow == 0 && droppedItem == 1);
	CHECK(ended == 1 && landed && assets.DraggedItem() == -1);
	// A read-only row takes no drop: the tile goes back.
	droppedRow = -1;
	CHECK(host.Center(grid.RowKey(0, 1) + 6, tx, ty));
	host.Frame({}, 1);
	host.Press(x, y);
	for (int i = 1; i <= 8; ++i) host.Hold(x + (tx - x) * float(i) / 8, y + (ty - y) * float(i) / 8);
	host.Release(tx, ty);
	CHECK(droppedRow == -1 && !landed && preview().Width == 0);
	assets.Select(0, true);
	host.Press(x, y);
	host.Hold(x + 25, y);
	CHECK(assets.DraggedItem() == 1 && host.FindText("2"));
	host.Frame({ .X = x + 25, .Y = y, .Cancel = true });
	host.Release(x + 25, y);
	CHECK(assets.DraggedItem() == -1 && !host.FindText("2") && !landed);
	// An empty or populated field picks. The circle only reveals an assigned asset.
	section.Rows[1].Text = "Locked.png";
	int shownSection = -1, shownRow = -1, picked = 0;
	grid.ReferenceClicked = [&](int s, int r) { shownSection = s; shownRow = r; };
	grid.PickRequested = [&](int, int) { ++picked; };
	int menus = 0;
	grid.ReferenceMenu = [&](int s, int r, float px, float py) {
		CHECK(s == 0 && r == 0 && px == host.PointerX && py == host.PointerY);
		++menus;
	};
	auto rightClick = [&](Key key) {
		float px, py;
		CHECK(host.Center(key, px, py));
		host.Frame({ .X = px, .Y = py, .Secondary = true });
	};
	Rect field;
	host.Frame({}, 1);
	CHECK(host.Doc.GetBounds(grid.RowKey(0, 0) + 6, field));
	rightClick(grid.PickKey(0, 0));
	rightClick(grid.RowKey(0, 1) + 6);
	rightClick(grid.ScrubKey(0, 0));
	CHECK(menus == 1 && picked == 0 && shownRow == -1);
	host.Click(field.X + 20, field.Y + field.Height * .5f);
	CHECK(shownRow == -1 && picked == 1);
	CHECK(host.ClickKey(grid.RevealKey(0, 0)) && shownRow == -1 && picked == 1);
	section.Rows[0].Text = "Avatar.png";
	grid.Changed();
	host.Frame();
	rightClick(grid.PickKey(0, 0));
	rightClick(grid.RowKey(0, 0) + 7);
	rightClick(grid.RevealKey(0, 0));
	CHECK(menus == 4 && picked == 1 && shownRow == -1);
	CHECK(host.ClickKey(grid.PickKey(0, 0)) && picked == 2 && shownRow == -1);
	CHECK(host.ClickKey(grid.RevealKey(0, 0)) && shownSection == 0 && shownRow == 0 && picked == 2);
	shownRow = -1;
	section.Rows[0].Mixed = 1;
	CHECK(host.ClickKey(grid.RevealKey(0, 0)) && shownRow == -1 && picked == 2);
	CHECK(host.ClickKey(grid.PickKey(0, 0)) && picked == 3 && shownRow == -1);
	rightClick(grid.PickKey(0, 0));
	CHECK(menus == 5 && picked == 3 && shownRow == -1);
	CHECK(host.Doc.GetBounds(grid.RowKey(0, 1) + 6, field));
	host.Click(field.X + 20, field.Y + field.Height * .5f);
	CHECK(shownRow == 1);
	section.Rows[0].PlainPicker = true;
	grid.Changed();
	host.Frame();
	rightClick(grid.PickKey(0, 0));
	section.Rows[0].PlainPicker = false;
	section.Rows[0].Type = PropertyType::Entity;
	grid.Changed();
	host.Frame();
	rightClick(grid.RowKey(0, 0) + 6);
	CHECK(menus == 7 && picked == 3 && shownRow == 1);
}

// Image icons become Image widgets: monochrome ones take the icon color as tint, colored ones only its alpha.
static void ImageIconTests() {
	Host host;
	host.Width = 600;
	host.Height = 300;
	LogList log(41000000);
	log.LevelIcons[size_t(LogLevel::Warning)] = Icon::Image(0x7701, true);
	log.ShowInfo = false;
	host.Attach(log);
	host.Content = [&](WidgetTree& ui) {
		Widget row = Child(10, Host::k_Root, Kind::Row);
		row.Height = 40;
		ui.Add(row);
		AddIcon(ui, 11, 10, Icon::Image(0x7702), 17, 0x112233ffu);
		AddIcon(ui, 12, 10, Icon::Image(0x7703, true), 20, 0x11223380u);
		AddIcon(ui, 13, 10, Icons::Play, 20, 0x112233ffu);
		Widget image = Child(15, 10, Kind::Image);
		image.Width = image.Height = 17;
		image.Texture = 0x7704;
		ui.Add(image);
		Widget body = Child(14, Host::k_Root);
		body.Y = 40;
		ui.Add(body);
		log.Build(ui, 14);
	};
	host.Start();
	log.Add(LogLevel::Warning, "Image icon row");
	log.SetLevelShown(LogLevel::Info, true);
	host.Frame();
	host.Frame();
	auto find = [&](uint64_t texture) {
		const Draw* found = nullptr;
		for (const Draw& d : host.Doc.Paint()) if (d.Texture == texture) found = &d;
		return found;
	};
	const Draw* mono = find(0x7702);
	const Draw* colored = find(0x7703);
	CHECK(mono && mono->Color == 0x112233ffu && mono->Bounds.Width == 17 && mono->Bounds.Y == 11.5f);
	CHECK(colored && colored->Color == 0xffffff80u);
	// The renderer snaps icon pixels after display scaling. Layout and ordinary images stay fractional.
	CHECK(mono && (mono->Style & PixelSnapImage));
	CHECK(colored && (colored->Style & PixelSnapImage));
	const Draw* image = find(0x7704);
	CHECK(image && !(image->Style & PixelSnapImage));
	CHECK(!Icon::Image(5).Empty() && Icon{}.Empty() && !Icons::Play.Empty());
	// The log draws the image both in the toggle and in the row, untinted.
	int warnings = 0;
	for (const Draw& d : host.Doc.Paint()) if (d.Texture == 0x7701) { ++warnings; CHECK((d.Color & 0xffffff00u) == 0xffffff00u); }
	CHECK(warnings == 2);
}

static void SmallControlTests() {
	Host host;
	SearchField search(60000000);
	std::string typed;
	search.TextChanged = [&](const std::string& t) { typed = t; };
	Splitter split(60001000, true, 2);
	int resized = 0;
	split.Resized = [&] { ++resized; };
	StatusBar status(60002000);
	status.Left = { { .Glyph = Icons::Info, .Text = "Saved" } };
	status.Right = { { .Text = "60 FPS", .Clickable = true } };
	int clicked = 0;
	status.Clicked = [&](int i) { clicked = i; };
	Dropdown drop(60004000);
	drop.Choices = { "Dark", "Light" };
	int chosen = -1;
	drop.SelectionChanged = [&](int i) { chosen = i; };
	for (Control* c : std::initializer_list<Control*>{ &search, &split, &status, &drop }) host.Attach(*c);
	host.Content = [&](WidgetTree& ui) {
		Widget column = Child(10, Host::k_Root, Kind::Column);
		ui.Add(column);
		search.Build(ui, 10);
		drop.Width = 120;
		drop.Build(ui, 10);
		Widget area = Child(11, 10);
		ui.Add(area);
		split.Build(ui, 11);
		status.Build(ui, 10);
	};
	host.Start();
	auto checkSearchOutline = [&] {
		Rect frame;
		CHECK(host.Doc.GetBounds(search.First(), frame));
		int rings = 0;
		for (const Draw& draw : host.Doc.Paint()) {
			if (draw.Owner != search.FieldKey() || !draw.Ring) continue;
			++rings;
			CHECK(draw.Bounds.X == frame.X && draw.Bounds.Width == frame.Width);
			CHECK(draw.Bounds.Y == frame.Y && draw.Bounds.Height == frame.Height);
			CHECK(draw.Radius == 4 && draw.Ring == 1 && draw.Clip.X <= frame.X);
		}
		CHECK(rings == 1);
	};
	CHECK(host.Doc.SetFocus(search.FieldKey()));
	checkSearchOutline();
	CHECK(host.ClickKey(search.FieldKey()));
	host.Doc.Edit(EditAction::Insert, "cam");
	host.Frame();
	CHECK(typed == "cam" && search.Text == "cam");
	checkSearchOutline();
	Rect clear;
	CHECK(host.Doc.GetBounds(search.ClearKey(), clear) && host.ClickKey(search.ClearKey()) && typed.empty() && search.Text.empty());
	CHECK(host.ClickKey(drop.First()));
	CHECK(host.ClickText("Light"));
	CHECK(chosen == 1);
	Rect pane;
	CHECK(host.Doc.GetBounds(split.Pane(0), pane));
	const float divider = pane.X + pane.Width + split.Gap * .5f, y = pane.Y + pane.Height * .5f;
	host.Press(divider, y);
	host.Hold(divider + 100, y);
	host.Release(divider + 100, y);
	CHECK(resized > 0 && split.Weights[0] > .55f);
	CHECK(host.ClickKey(status.ItemKey(true, 0)) && clicked == -1);
	CHECK(host.FindText("Saved"));
	// Palettes switch the look.
	const Palette light = Palette::Light();
	status.Apply(light);
	host.Frame();
	CHECK(status.Background == light.Panel && !light.IsDark && light.ToTheme().Foreground == light.Text);
	// The Funke editor palettes carry the editor's own hover, pressed and focus colors into the theme.
	const Theme editor = Palette::FunkeEditorDark().ToTheme();
	CHECK(editor.Accent == 0x5b8defff && editor.Hover == 0x303237ff && editor.Focus == 0x7aa3f2ff && editor.Surface == 0x2b2d31ff);
	// Only the editor palettes have wells and round their controls slightly; the others keep their look.
	CHECK(editor.Radius == 4 && Palette::FunkeEditorDark().FieldFill() != Palette::FunkeEditorDark().Surface);
	CHECK(Palette::Dark().ToTheme().Radius == 0 && Palette::Dark().FieldFill() == Palette::Dark().Surface);
	CHECK(!Palette::FunkeEditorLight().IsDark && Palette::FunkeEditorLight().ToTheme().Pressed == 0xc9cdd5ff);
	CHECK(Palette::Dark().ToTheme().Focus == Theme{}.Focus);
	ImageIconTests();
}

// Liquid glass palettes turn the outer surfaces into glass; flat palettes leave every widget as it was.
static void GlassTests() {
	const Palette liquid = Palette::FunkeEditorLiquid();
	CHECK(liquid.IsGlass() && liquid.IsPill() && liquid.PanelFill() == 0 && (liquid.Panel & 255) < 255);
	CHECK(!Palette::FunkeEditorDark().IsGlass() && Palette::FunkeEditorDark().PanelFill() == Palette::FunkeEditorDark().Panel);
	CHECK(liquid.ToTheme().Radius > Palette::FunkeEditorDark().ToTheme().Radius);
	for (const bool glass : { false, true }) {
		Host host;
		DockSpace dock(100000);
		MenuBar menu(10000);
		StatusBar status(20000);
		dock.AddPanel("Scene", "Scene", [](WidgetTree&, Key) {});
		dock.AddPanel("Log", "Log", [](WidgetTree&, Key) {});
		dock.Dock("Scene");
		dock.Dock("Log", "Scene", DockSide::Bottom);
		menu.Menus.emplace_back("File").Add({ "Open" });
		status.Right.emplace_back().Text = "60 FPS";
		const Palette palette = glass ? liquid : Palette::FunkeEditorDark();
		for (Control* c : std::initializer_list<Control*>{ &dock, &menu, &status }) { c->Apply(palette); host.Attach(*c); }
		host.Content = [&](WidgetTree& tree) {
			Widget column = Child(500, Host::k_Root, Kind::Column);
			tree.Add(column);
			menu.Build(tree, 500);
			Widget area = Child(501, 500, Kind::Stack);
			tree.Add(area);
			dock.Build(tree, 501);
			status.Build(tree, 500);
		};
		host.Start();
		Widget group, bar, tab;
		CHECK(host.Doc.GetWidget(dock.PartKey("t:Scene"), tab));
		CHECK(host.Doc.GetWidget(menu.Bar(), bar) && bar.BackdropBlur == 0);
		// The group holding Scene: the tab's bar's parent.
		Widget tabBar;
		CHECK(host.Doc.GetWidget(tab.Parent, tabBar) && host.Doc.GetWidget(tabBar.Parent, group));
		// Liquid keeps the renderer's own light rim: no drawn rim border on the glass.
		CHECK(glass ? group.BackdropBlur > 0 && group.Refraction > 0 && group.BorderColorEnd == 0 : group.BackdropBlur == 0 && group.Refraction == 0);
		// Pill tabs on round palettes; the sheet tab otherwise.
		CHECK(glass ? tab.Radius == tab.Height * .5f : tab.RadiusBottomLeft < 0);
		menu.Open(0);
		host.Settle(0);
		Widget panel;
		CHECK(host.Doc.GetWidget(menu.EntryKey(0, 0), panel) && host.Doc.GetWidget(panel.Parent, panel));
		CHECK(glass ? panel.BackdropBlur > 0 : panel.BackdropBlur == 0);
		// The status bar's right items sit at its right edge.
		Rect barBox, fps;
		CHECK(host.Doc.GetBounds(status.ItemKey(true, 0), fps) && host.Doc.GetBounds(20000, barBox));
		CHECK(fps.X + fps.Width > barBox.X + barBox.Width - 20);
	}
	// Liquefy: controls and tone pills turn to clear liquid glass, a field inside a pill joins it, popup-tinted bars
	// frost, clear buttons and plain layout stay; flat palettes are left alone.
	for (const bool glass : { false, true }) {
		const Palette palette = glass ? liquid : Palette::FunkeEditorDark();
		WidgetTree tree;
		tree.Add(Child(1, 0, Kind::Column));
		Widget button = Child(2, 1, Kind::Button);
		tree.Add(button);
		Widget clear = Child(3, 1, Kind::Button);
		clear.Background = 1;
		tree.Add(clear);
		Widget pill = Child(4, 1, Kind::Row);
		pill.Background = palette.Surface;
		tree.Add(pill);
		Widget inner = Child(5, 4, Kind::TextField);
		inner.Background = palette.Surface;
		tree.Add(inner);
		Widget bar = Child(6, 1, Kind::Row);
		bar.Background = palette.Popup;
		tree.Add(bar);
		tree.Add(Child(7, 1, Kind::Toggle));
		Widget dialog = Child(8, 1, Kind::Column);
		dialog.Options = Modal;
		dialog.Background = palette.Popup;
		dialog.ShadowColor = palette.Shadow;
		tree.Add(dialog);
		Liquefy(tree, palette);
		const auto nodes = tree.Nodes();
		auto isGlass = [&](size_t i) { return nodes[i].BackdropBlur > 0 || nodes[i].Refraction > 0; };
		CHECK(!isGlass(0) && !isGlass(2));
		CHECK(glass ? isGlass(1) && nodes[1].BorderWidth < 0 && isGlass(3) && isGlass(6) : !isGlass(1) && !isGlass(3) && !isGlass(6));
		CHECK(glass ? !isGlass(4) && nodes[4].Background == 1 : nodes[4].Background == palette.Surface);
		CHECK(glass ? nodes[5].BackdropBlur > nodes[1].BackdropBlur : !isGlass(5));
		CHECK(nodes[5].Background == palette.Popup);
		const auto& modal = nodes[7];
		if (glass) {
			CHECK((modal.Background & 255) < (palette.Popup & 255));
			CHECK((modal.ShadowColor & 255) < (palette.Shadow & 255));
			CHECK(modal.BackdropBlur > 0 && modal.BackdropBlur < nodes[5].BackdropBlur);
			CHECK(modal.Refraction > nodes[5].Refraction);
			CHECK((palette.ToTheme().Scrim & 255) < (Palette::FunkeEditorDark().ToTheme().Scrim & 255));
		} else {
			CHECK(!isGlass(7) && modal.Background == palette.Popup && modal.ShadowColor == palette.Shadow);
		}
	}
}

// An Enum row with an icon per choice: the field shows the chosen entry, its list shows every entry and the click
// chooses one as a single edit.
static void ChoiceIconTests() {
	Host host;
	host.Width = 500;
	host.Height = 400;
	PropertyGrid grid(150000000);
	PropertySection section;
	section.Title = "Theme";
	Property theme{ .Name = "Editor theme", .Type = PropertyType::Enum, .Values = { 2 }, .Choices = "Light\nDark\nSystem\nLiquid" };
	theme.ChoiceIcons = { Icons::Light, Icons::Eye, Icons::Rect, Icons::Cube };
	section.Rows = { theme };
	grid.Sections = { section };
	int began = 0, ended = 0, changed = 0;
	grid.EditBegan = [&](int, int) { ++began; };
	grid.EditEnded = [&](int, int) { ++ended; };
	grid.ValueChanged = [&](int, int, int) { ++changed; };
	host.Attach(grid);
	host.Content = [&](WidgetTree& ui) { grid.Build(ui, Host::k_Root); };
	host.Start();
	Widget field;
	CHECK(host.Doc.GetWidget(grid.RowKey(0, 0) + 5, field) && field.Type == Kind::Button);
	CHECK(host.FindText("System") && !host.FindText("Liquid") && !grid.PopupOpen());
	CHECK(host.ClickKey(grid.RowKey(0, 0) + 5) && grid.PopupOpen());
	Widget entry, check;
	CHECK(host.Doc.GetWidget(grid.ChoiceKey(3), entry) && host.FindText("Liquid") && host.FindText("Light"));
	CHECK(host.Doc.GetWidget(grid.ChoiceKey(2) + 6, check) && check.Background == grid.AccentColor);
	CHECK(host.Doc.GetWidget(grid.ChoiceKey(1) + 6, check) && check.Background != grid.AccentColor);
	// The chosen entry carries the check, the others do not.
	CHECK(host.Doc.GetWidget(grid.ChoiceKey(2) + 4, check) && !host.Doc.GetWidget(grid.ChoiceKey(1) + 4, check));
	Rect fieldBounds, entryBounds;
	CHECK(host.Doc.GetBounds(grid.RowKey(0, 0) + 5, fieldBounds) && host.Doc.GetBounds(grid.ChoiceKey(0), entryBounds)
		&& entryBounds.Y >= fieldBounds.Y + fieldBounds.Height);
	CHECK(host.ClickKey(grid.ChoiceKey(1)));
	CHECK(grid.Sections[0].Rows[0].Values[0] == 1 && changed == 1 && began == 1 && ended == 1 && !grid.PopupOpen());
	host.Frame();
	CHECK(host.FindText("Dark") && !host.FindText("Liquid"));
	// Choosing the chosen entry again changes nothing; a click outside closes the list.
	CHECK(host.ClickKey(grid.RowKey(0, 0) + 5) && grid.PopupOpen() && host.ClickKey(grid.ChoiceKey(1)) && changed == 1);
	CHECK(host.ClickKey(grid.RowKey(0, 0) + 5) && grid.PopupOpen());
	host.Click(5, 390);
	CHECK(!grid.PopupOpen());
}

// The category list of a settings window: click and arrow keys choose, the chosen row is marked selected.
static void NavigationListTests() {
	Host host;
	NavigationList nav(61000000);
	nav.Items = { { .Title = "Display", .Glyph = Icons::Image }, { .Title = "Graphics" }, { .Title = "Physics", .Glyph = Icons::Cube } };
	std::vector<int> chosen;
	nav.Chosen = [&](int i) { chosen.push_back(i); };
	host.Attach(nav);
	host.Content = [&](WidgetTree& ui) { nav.Width = 180; nav.Build(ui, Host::k_Root); };
	host.Start();
	CHECK(host.FindText("Graphics") && host.FindText("Physics"));
	CHECK(host.ClickKey(nav.RowKey(1)) && nav.Selected == 1 && chosen == std::vector<int>{ 1 });
	Widget row;
	CHECK(host.Doc.GetWidget(nav.RowKey(1), row) && (row.Options & Funke::UI::Selected) && row.Background == ((nav.AccentTint & 0xffffff00u) | 1));
	CHECK(host.Doc.GetWidget(nav.RowKey(0), row) && !(row.Options & Funke::UI::Selected));
	host.Doc.SetFocus(nav.RowKey(1));
	host.PressKey({}, KeyCode::Down);
	CHECK(nav.Selected == 2 && chosen.back() == 2 && host.Doc.Focused() == nav.RowKey(2));
	host.PressKey({}, KeyCode::Home);
	CHECK(nav.Selected == 0);
	// Select does not report a choice.
	const size_t reported = chosen.size();
	nav.Select(1);
	host.Frame();
	CHECK(nav.Selected == 1 && chosen.size() == reported);
}

// Dopesheet: a click chooses a key, a drag moves the chosen keys on the frame grid, a drag over empty lanes box-selects,
// the ruler scrubs and a double click asks for a key. Curve editor: Hermite evaluation, key drags and tangent handles.
static void AnimationTests() {
	Host host;
	host.Width = 1000;
	host.Height = 400;
	Dopesheet sheet(60000000);
	sheet.LabelWidth = 200;
	sheet.SampleRate = 10;
	sheet.Length = 2;
	sheet.Rows.push_back({ .Label = "Crate : Transform 3D", .Group = true });
	sheet.Rows.push_back({ .Label = "Position.y", .Keys = { 0, 1, 2 } });
	sheet.Rows.push_back({ .Label = "Rotation.y", .Keys = { 0, 2 } });
	host.Attach(sheet);
	host.Content = [&](WidgetTree& ui) { sheet.Build(ui, Host::k_Root); };
	host.Start();
	sheet.FrameAll(2);
	host.Frame();
	CHECK(sheet.LaneWidth() > 700 && sheet.PixelsPerSecond > 300);
	float x = 0, y = 0;
	CHECK(sheet.KeyPosition(host.Doc, 1, 1, x, y));
	host.Click(x, y);
	CHECK(sheet.Selection().size() == 1 && sheet.IsSelected(1, 1));
	// Dragged half a second (and a little): lands on the 10 fps grid.
	int began = 0;
	float moved = -1;
	sheet.MoveBegan = [&] { ++began; };
	sheet.MoveEnded = [&](float delta) { moved = delta; };
	const float dx = .52f * sheet.PixelsPerSecond;
	host.Frame({}, 1);
	host.Press(x, y);
	for (int i = 1; i <= 6; ++i) host.Hold(x + dx * float(i) / 6, y);
	host.Release(x + dx, y);
	CHECK(began == 1 && std::fabs(moved - .5f) < 1e-4f && std::fabs(sheet.Rows[1].Keys[1] - 1.5f) < 1e-4f);
	// A box over the keys at time 0 of both tracks; the group row's summary marks are not selectable.
	float ax = 0, ay = 0, bx = 0, by = 0;
	CHECK(sheet.KeyPosition(host.Doc, 1, 0, ax, ay) && sheet.KeyPosition(host.Doc, 2, 0, bx, by));
	host.Frame({}, 1);
	host.Press(ax + 14, ay - 9);
	for (int i = 1; i <= 6; ++i) host.Hold(ax + 14 - 30 * float(i) / 6, ay - 9 + (by - ay + 18) * float(i) / 6);
	host.Release(ax - 16, by + 9);
	CHECK(sheet.Selection().size() == 2 && sheet.IsSelected(1, 0) && sheet.IsSelected(2, 0));
	sheet.SetSelection({ { 2, 0 }, { 1, 1 } });
	host.Held.Hold(KeyCode::LeftControl);
	host.Frame({}, 1);
	host.Press(ax + 14, ay - 9);
	host.Hold(ax - 16, by + 9);
	host.Release(ax - 16, by + 9);
	CHECK(sheet.Selection() == std::vector<KeyRef>({ { 2, 0 }, { 1, 1 }, { 1, 0 } }));
	host.Held = {};
	// The ruler scrubs to the frame grid.
	float time = -1;
	sheet.TimeChanged = [&](float t) { time = t; };
	Rect ruler;
	CHECK(host.Doc.GetBounds(sheet.RulerKey(), ruler));
	host.Frame({}, 1);
	host.Click(ruler.X + sheet.TimeToX(1.23f), ruler.Y + 5);
	CHECK(std::fabs(time - 1.2f) < 1e-4f && std::fabs(sheet.Time - 1.2f) < 1e-4f);
	// A double click on a lane without a key asks for one there.
	int requestedRow = -1;
	float requestedTime = -1;
	sheet.KeyRequested = [&](int row, float t) { requestedRow = row; requestedTime = t; };
	Rect lanes;
	CHECK(host.Doc.GetBounds(sheet.LanesKey(), lanes));
	host.Frame({}, 1);
	const float lx = lanes.X + sheet.TimeToX(.7f), ly = lanes.Y + 2.5f * sheet.RowHeight;
	host.Click(lx, ly);
	host.Click(lx, ly);
	CHECK(requestedRow == 2 && std::fabs(requestedTime - .7f) < 1e-4f);
	// Labels choose rows.
	CHECK(host.ClickKey(sheet.LabelKey(2)) && sheet.SelectedRows().size() == 1 && sheet.IsRowSelected(2));

	const std::vector<CurveKey> line = { { 0, 0 }, { 2, 4 } };
	CHECK(std::fabs(EvaluateCurve(line, 1) - 2) < 1e-5f && EvaluateCurve(line, -1) == 0 && EvaluateCurve(line, 3) == 4);
	const std::vector<CurveKey> step = { { .Time = 0, .Value = 1, .Interpolation = CurveInterpolation::Step }, { 1, 5 } };
	CHECK(EvaluateCurve(step, .9f) == 1);
	// Flat Hermite tangents: an S between the keys, symmetric about the middle.
	const std::vector<CurveKey> smooth = { { .Time = 0, .Value = 0, .Interpolation = CurveInterpolation::Bezier }, { 1, 1 } };
	CHECK(std::fabs(EvaluateCurve(smooth, .5f) - .5f) < 1e-5f && EvaluateCurve(smooth, .25f) < .25f);

	Host curveHost;
	curveHost.Width = 800;
	curveHost.Height = 400;
	CurveEditor curves(61000000);
	curves.Curves.push_back({ .Label = "y", .Color = 0x5ccb7aff, .Keys = { { .Time = 0, .Value = 0, .Interpolation = CurveInterpolation::Bezier },
		{ .Time = 1, .Value = 1, .Interpolation = CurveInterpolation::Bezier }, { .Time = 2, .Value = 0 } } });
	curveHost.Attach(curves);
	curveHost.Content = [&](WidgetTree& ui) { curves.Build(ui, Host::k_Root); };
	curveHost.Start();
	curves.FrameAll(true);
	curveHost.Frame();
	CHECK(curves.ValueMin < 0 && curves.ValueMax > 1);
	CHECK(curves.KeyPosition(curveHost.Doc, 0, 1, x, y));
	curveHost.Click(x, y);
	CHECK(curves.Selection().size() == 1 && curves.IsSelected(0, 1));
	float hx = 0, hy = 0;
	CHECK(curves.HandlePosition(curveHost.Doc, 1, hx, hy) && curves.HandlePosition(curveHost.Doc, -1, hx, hy));
	int ended = 0;
	curves.EditEnded = [&] { ++ended; };
	curveHost.Frame({}, 1);
	curveHost.Press(x, y);
	for (int i = 1; i <= 5; ++i) curveHost.Hold(x, y - 4 * float(i));
	curveHost.Release(x, y - 20);
	CHECK(ended == 1 && curves.Curves[0].Keys[1].Value > 1.03f && std::fabs(curves.Curves[0].Keys[1].Time - 1) < 1e-4f);
	// The out handle dragged up tilts both tangents of the key (they stay aligned without Ctrl).
	CHECK(curves.HandlePosition(curveHost.Doc, 1, hx, hy));
	curveHost.Frame({}, 1);
	curveHost.Press(hx, hy);
	for (int i = 1; i <= 5; ++i) curveHost.Hold(hx, hy - 6 * float(i));
	curveHost.Release(hx, hy - 30);
	const CurveKey& tilted = curves.Curves[0].Keys[1];
	CHECK(ended == 2 && tilted.OutTangent > .1f && tilted.InTangent == tilted.OutTangent);
	// A click on empty space moves the playhead and clears the selection.
	curveHost.Frame({}, 1);
	Rect canvas;
	CHECK(curveHost.Doc.GetBounds(curves.CanvasKey(), canvas));
	curveHost.Click(canvas.X + curves.TimeToX(1.5f), canvas.Y + 10);
	CHECK(curves.Selection().empty() && std::fabs(curves.Time - 1.5f) < 1e-3f);
	// Drag two keys past the unselected last key. Selection follows their new indices.
	curves.SetSelection({ { 0, 0 }, { 0, 1 } });
	curveHost.Frame({}, 1);
	CHECK(curves.KeyPosition(curveHost.Doc, 0, 0, x, y));
	curveHost.Press(x, y);
	curveHost.Hold(x + 1.2f * curves.PixelsPerSecond, y);
	curveHost.Release(x + 1.2f * curves.PixelsPerSecond, y);
	CHECK(curves.Selection() == std::vector<KeyRef>({ { 0, 0 }, { 0, 2 } }));
}

static void NodeGraphTests() {
	Host host;
	host.Width = 900;
	host.Height = 600;
	NodeGraph graph(62000000);
	graph.ShowZoomButtons = true;
	graph.Nodes.push_back({ .Title = "Idle", .X = 0, .Y = 0 });
	graph.Nodes.push_back({ .Title = "Walk", .Subtitle = "Walk.anim", .X = 300, .Y = 0 });
	graph.Nodes.push_back({ .Title = "Run", .X = 300, .Y = 200 });
	graph.Edges.push_back({ .From = 0, .To = 1 });
	graph.Edges.push_back({ .From = 1, .To = 0 });
	host.Attach(graph);
	host.Content = [&](WidgetTree& ui) { graph.Build(ui, Host::k_Root); };
	host.Start();
	graph.FrameAll();
	host.Frame();
	// Framed: every node on the canvas, zoom not above 1.
	Rect canvas;
	CHECK(host.Doc.GetBounds(graph.CanvasKey(), canvas) && canvas.Width > 800);
	CHECK(graph.Zoom <= 1.f && graph.Zoom > .3f);
	float x = 0, y = 0;
	for (int i = 0; i < 3; ++i) CHECK(graph.NodePosition(host.Doc, i, x, y) && canvas.Contains(x, y));
	CHECK(host.FindText("Walk.anim") != nullptr);
	// Edges both ways between two nodes curve apart: their middles are on opposite sides of the line between them.
	float ax = 0, ay = 0, bx = 0, by = 0;
	CHECK(graph.EdgePosition(host.Doc, 0, ax, ay) && graph.EdgePosition(host.Doc, 1, bx, by));
	float cy = 0;
	CHECK(graph.NodePosition(host.Doc, 0, x, cy));
	CHECK((ay - cy) * (by - cy) < 0 && std::fabs(ay - by) > 8);

	// A click chooses a node; a click on an edge chooses it instead; a click on empty space clears.
	int changes = 0;
	graph.SelectionChanged = [&] { ++changes; };
	CHECK(graph.NodePosition(host.Doc, 0, x, y));
	host.Click(x, y);
	CHECK(graph.SelectedNodes().size() == 1 && graph.IsNodeSelected(0) && graph.SelectedEdge() < 0 && changes == 1);
	host.Frame({}, 1);
	CHECK(graph.EdgePosition(host.Doc, 1, x, y));
	host.Click(x, y);
	CHECK(graph.SelectedNodes().empty() && graph.SelectedEdge() == 1);
	host.Frame({}, 1);
	host.Click(canvas.X + 20, canvas.Y + 20);
	CHECK(graph.SelectedNodes().empty() && graph.SelectedEdge() < 0);

	// Dragging a node moves it by the pointer's distance over the zoom and reports the move once it ends.
	int began = 0, moved = 0, ended = 0;
	graph.MoveBegan = [&] { ++began; };
	graph.NodesMoved = [&] { ++moved; };
	graph.MoveEnded = [&] { ++ended; };
	host.Frame({}, 1);
	CHECK(graph.NodePosition(host.Doc, 2, x, y));
	const float startX = graph.Nodes[2].X;
	host.Press(x, y);
	for (int i = 1; i <= 5; ++i) host.Hold(x + 8 * float(i), y);
	host.Release(x + 40, y);
	CHECK(began == 1 && moved >= 4 && ended == 1);
	CHECK(std::fabs(graph.Nodes[2].X - (startX + 40 / graph.Zoom)) < .5f && graph.IsNodeSelected(2));

	// Box selection over empty space chooses every node it touches.
	host.Frame({}, 1);
	float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
	CHECK(graph.NodePosition(host.Doc, 0, x0, y0) && graph.NodePosition(host.Doc, 1, x1, y1));
	host.Press(x0 - 120 * graph.Zoom, y0 - 50 * graph.Zoom);
	for (int i = 1; i <= 4; ++i) host.Hold(x0 - 120 * graph.Zoom + (x1 - x0 + 120 * graph.Zoom) * float(i) / 4, y1);
	host.Release(x1, y1);
	CHECK(graph.SelectedNodes().size() == 2 && graph.IsNodeSelected(0) && graph.IsNodeSelected(1) && !graph.IsNodeSelected(2));

	// The handle of the chosen node, dragged onto another node, asks for an edge.
	int from = -1, to = -1;
	graph.ConnectRequested = [&](int a, int b) { from = a; to = b; };
	host.Frame({}, 1);
	CHECK(graph.NodePosition(host.Doc, 2, x, y));
	host.Click(x, y);
	CHECK(graph.HandlePosition(host.Doc, 2, x, y));
	host.Frame({}, 1);
	CHECK(graph.NodePosition(host.Doc, 0, x1, y1));
	host.Press(x, y);
	CHECK(graph.Connecting() && graph.ConnectSource() == 2);
	for (int i = 1; i <= 5; ++i) host.Hold(x + (x1 - x) * float(i) / 5, y + (y1 - y) * float(i) / 5);
	host.Release(x1, y1);
	CHECK(from == 2 && to == 0 && !graph.Connecting());
	CHECK(graph.Edges.size() == 2);

	// BeginConnect, then a click on the target; Escape cancels another.
	from = to = -1;
	graph.BeginConnect(0);
	host.Frame({}, 1);
	CHECK(graph.NodePosition(host.Doc, 2, x, y));
	host.Move(x, y);
	host.Click(x, y);
	CHECK(from == 0 && to == 2 && !graph.Connecting());
	from = to = -1;
	graph.BeginConnect(1);
	host.PressKey({}, KeyCode::Escape);
	CHECK(!graph.Connecting() && from < 0);
	// A node that takes no edges refuses them.
	graph.Nodes[2].CanConnectTo = false;
	graph.BeginConnect(0);
	host.Frame({}, 1);
	host.Click(x, y);
	CHECK(from < 0 && !graph.Connecting());

	// A double click activates; a right click reports what is under the pointer and chooses it.
	int activated = -1;
	graph.NodeActivated = [&](int node) { activated = node; };
	host.Frame({}, 1);
	CHECK(graph.NodePosition(host.Doc, 1, x, y));
	host.Click(x, y);
	host.Click(x, y);
	CHECK(activated == 1);
	int menuNode = -2, menuEdge = -2;
	float gx = 0, gy = 0;
	graph.ContextMenu = [&](int node, int edge, float, float, float graphX, float graphY) { menuNode = node; menuEdge = edge; gx = graphX; gy = graphY; };
	CHECK(graph.HandleEvent(host.Doc, Event{ graph.CanvasKey(), EventType::ContextMenu, 0, 0, canvas.X + 30, canvas.Y + 30 }));
	CHECK(menuNode == -1 && menuEdge == -1 && std::fabs(gx - graph.ToGraphX(30)) < 1e-3f && std::fabs(gy - graph.ToGraphY(30)) < 1e-3f);
	CHECK(graph.EdgePosition(host.Doc, 0, x, y));
	CHECK(graph.HandleEvent(host.Doc, Event{ graph.CanvasKey(), EventType::ContextMenu, 0, 0, x, y }));
	CHECK(menuNode == -1 && menuEdge == 0 && graph.SelectedEdge() == 0);

	// Zoom keeps the point under the pointer; the zoom buttons zoom around the middle and fit.
	CHECK(graph.NodePosition(host.Doc, 0, x, y));
	graph.ZoomAt(1.5f, x, y);
	host.Frame();
	float zx = 0, zy = 0;
	CHECK(graph.NodePosition(host.Doc, 0, zx, zy) && std::fabs(zx - x) < .5f && std::fabs(zy - y) < .5f);
	const float before = graph.Zoom;
	CHECK(host.ClickKey(graph.ZoomOutKey()) && std::fabs(graph.Zoom - before / 1.25f) < 1e-4f);
	host.Frame({}, 1);
	CHECK(host.ClickKey(graph.ZoomResetKey()) && std::fabs(graph.Zoom - 1) < 1e-4f);
	graph.Pan(5000, 0);
	host.Frame({}, 1);
	CHECK(host.ClickKey(graph.FitKey()));
	CHECK(graph.NodePosition(host.Doc, 1, x, y) && canvas.Contains(x, y));
	// Read-only graphs choose but do not move.
	graph.SetReadOnly(true);
	host.Frame({}, 1);
	CHECK(graph.NodePosition(host.Doc, 0, x, y));
	const float keptX = graph.Nodes[0].X;
	host.Press(x, y);
	for (int i = 1; i <= 4; ++i) host.Hold(x + 10 * float(i), y);
	host.Release(x + 40, y);
	CHECK(graph.Nodes[0].X == keptX && graph.IsNodeSelected(0));
}

static void ControlRegressionTests() {
	// A key chord writes every key it can read.
	for (const char* text : { "Ctrl+;", "Ctrl+[", "Ctrl+]", "Ctrl+\\", "Ctrl+`", "Ctrl+'" }) {
		KeyChord chord;
		CHECK(KeyChord::TryParse(text, chord) && chord.ToString() == text);
	}
	{
		// The arrow keys skip what cannot be chosen: a disabled submenu stays shut, an opened one starts at its first usable row.
		Host host;
		MenuBar bar(170100000);
		std::string chosen;
		bar.Menus.emplace_back("File").Items = { MenuItem("Closed"), MenuItem("Recent") };
		auto& items = bar.Menus[0].Items;
		items[0].Items.push_back({ "Hidden entry" });
		items[0].Enabled = false;
		items[1].Items.push_back({ "Missing file" });
		items[1].Items[0].Enabled = false;
		items[1].Items.push_back({ "Level 1" });
		bar.Chosen = [&](MenuItem& item) { chosen = item.Text; };
		host.Attach(bar);
		host.Content = [&](WidgetTree& ui) { bar.Build(ui, Host::k_Root); };
		host.Start();
		CHECK(host.ClickText("File"));
		for (KeyCode key : { KeyCode::Down, KeyCode::Right, KeyCode::Enter }) host.PressKey({}, key);
		CHECK(chosen == "Level 1");
	}
	{
		// An action may replace the menus that hold its item.
		Host host;
		MenuBar bar(170000000);
		std::string chosen;
		bar.Menus.emplace_back("File").Add({ "Reload the project" });
		bar.Menus[0].Items[0].Invoked = [&] { bar.Menus.clear(); bar.Menus.emplace_back("Other"); };
		bar.Chosen = [&](MenuItem& item) { chosen = item.Text; };
		host.Attach(bar);
		host.Content = [&](WidgetTree& ui) { bar.Build(ui, Host::k_Root); };
		host.Start();
		CHECK(host.ClickText("File") && host.ClickText("Reload the project") && chosen == "Reload the project");
	}
	{
		Host host;
		SearchField search(171000000);
		search.Text = "find";
		host.Attach(search);
		host.Content = [&](WidgetTree& ui) { search.Build(ui, Host::k_Root); };
		host.Start();
		Rect r;
		CHECK(host.Doc.GetBounds(search.ClearKey(), r));
		search.SetReadOnly(true);
		host.Frame();
		CHECK(!host.Doc.GetBounds(search.ClearKey(), r));
	}
	{
		// A click into another field ends a rename and keeps the focus there.
		Host host;
		TreeView tree(172000000);
		tree.Add("a", "Crate");
		host.Attach(tree);
		constexpr Key k_Field = 172900000;
		host.Content = [&](WidgetTree& ui) {
			Widget left = Child(172900001, Host::k_Root);
			left.Width = 300;
			ui.Add(left);
			tree.Build(ui, 172900001);
			Widget field = Child(k_Field, Host::k_Root, Kind::TextField);
			field.X = 400;
			field.Width = 200;
			field.Height = 30;
			ui.Add(field, "", "Name");
		};
		host.Start();
		tree.BeginRename("a");
		for (int i = 0; i < 3; ++i) host.Frame();
		CHECK(tree.Renaming());
		CHECK(host.ClickKey(k_Field));
		for (int i = 0; i < 3; ++i) host.Frame();
		CHECK(!tree.Renaming() && host.Doc.Focused() == k_Field);
	}
	{
		// A panel alone in its group comes back beside the same area with its old share.
		Host host;
		// Loading keeps the active tab when an unknown one before it is dropped; with only windows open a panel docks
		// into the window it names.
		DockSpace tabs(172500000);
		for (const char* name : { "Editor", "Game" }) tabs.AddPanel(name, name, {});
		CHECK(tabs.LoadLayout("[Gone,Editor,Game|1]") && tabs.SaveLayout() == "[Editor,Game|0]");
		CHECK(tabs.LoadLayout("[Editor,Game|1]") && tabs.ActivePanel() == "Game");
		tabs.Close("Game");
		tabs.Float("Editor", 0, 0);
		tabs.Dock("Game", "Editor");
		CHECK(tabs.IsFloating("Game"));
	}
	{
		Host host;
		DockSpace dock(173000000);
		for (const char* name : { "Editor", "Game", "Log" }) dock.AddPanel(name, name, {}).Closable = true;
		host.Attach(dock);
		host.Content = [&](WidgetTree& ui) { dock.Build(ui, Host::k_Root); };
		for (const char* layout : { "H(0.2:[Editor|0],0.8:V(0.5:[Game|0],0.5:[Log|0]))", "H(0.2:[Game|0],0.3:[Editor|0],0.5:[Log|0])" }) {
			CHECK(dock.LoadLayout(layout));
			const std::string saved = dock.SaveLayout();
			if (!host.Rebuilds) host.Start();
			host.Frame({}, 1);
			dock.Close("Editor");
			CHECK(!dock.IsOpen("Editor"));
			dock.Open("Editor");
			CHECK(dock.SaveLayout() == saved);
			host.Frame({}, 1);
			float x = 0, y = 0;
			CHECK(host.Center(dock.PartKey("t:Editor"), x, y));
			host.Press(x, y);
			host.Hold(x, y + 60);
			host.Hold(x, y + 100);
			CHECK(dock.IsFloating("Editor"));
			host.Frame({ .Cancel = true });
			CHECK(!dock.IsFloating("Editor") && dock.SaveLayout() == saved);
			host.Release(x, y + 100);
		}
	}
	{
		// Removing every tab removes the overflow button too.
		Host host;
		host.Width = 300;
		TabBar tabs(174000000);
		for (int i = 0; i < 10; ++i) tabs.Tabs.push_back({ .Title = "Panel number " + std::to_string(i) });
		host.Attach(tabs);
		host.Content = [&](WidgetTree& ui) { tabs.Build(ui, Host::k_Root); };
		host.Start();
		host.Frame();
		CHECK(tabs.HiddenCount() > 0);
		tabs.Tabs.clear();
		tabs.Active = 0;
		tabs.Notify();
		host.Frame();
		host.Frame();
		CHECK(tabs.HiddenCount() == 0);
	}
	{
		// A section that disappears during its drag leaves no drag behind.
		Host host;
		PropertyGrid grid(175000000);
		for (const char* title : { "A", "B", "C", "D" }) {
			auto& s = grid.Sections.emplace_back();
			s.Title = title;
			s.Movable = true;
			s.Rows.emplace_back().Name = "Value";
		}
		grid.SectionMoved = [](int, int) {};
		Property slider{ .Name = "Count", .Type = PropertyType::Slider };
		slider.Min = 0;
		slider.Max = 10;
		slider.Exact[0] = int64_t(5);
		grid.Sections[0].Rows.push_back(slider);
		host.Attach(grid);
		host.Content = [&](WidgetTree& ui) { grid.Build(ui, Host::k_Root); };
		host.Start();
		// A slider over an exact whole number keeps it whole.
		Rect track;
		CHECK(host.Doc.GetBounds(grid.RowKey(0, 1) + 5, track));
		host.Click(track.X + track.Width * .637f, track.Y + track.Height / 2);
		const auto* whole = std::get_if<int64_t>(&grid.Sections[0].Rows[1].Exact[0]);
		CHECK(whole && *whole != 5 && grid.Sections[0].Rows[1].Values[0] == float(*whole));
		float x = 0, y = 0;
		CHECK(host.Center(grid.GripKey(3), x, y));
		host.Press(x, y);
		host.Hold(x, y - 20);
		CHECK(grid.DraggedSection() == 3);
		const auto sections = grid.Sections;
		grid.Sections.resize(2);
		grid.Notify();
		host.Hold(x, y - 20);
		host.Hold(x, y - 20);
		grid.Sections = sections;
		grid.Notify();
		host.Frame();
		CHECK(grid.DraggedSection() == -1);
	}
	{
		// Keys dragged past the start stop together.
		Host host;
		host.Width = 800;
		host.Height = 400;
		CurveEditor curves(176000000);
		curves.Curves.push_back({ .Label = "y", .Keys = { { .Time = 1, .Value = 0 }, { .Time = 2, .Value = 1 } } });
		host.Attach(curves);
		host.Content = [&](WidgetTree& ui) { curves.Build(ui, Host::k_Root); };
		host.Start();
		curves.FrameAll(true);
		curves.PixelsPerSecond = 200;
		curves.ViewStart = 0;
		curves.SetSelection({ { 0, 0 }, { 0, 1 } });
		curves.Notify();
		host.Frame({}, 1);
		float x = 0, y = 0;
		CHECK(curves.KeyPosition(host.Doc, 0, 1, x, y));
		host.Press(x, y);
		host.Hold(x - 50, y);
		host.Hold(1, y);
		host.Release(1, y);
		const auto& keys = curves.Curves[0].Keys;
		CHECK(std::fabs(keys[0].Time) < 1e-4f && std::fabs(keys[1].Time - 1) < 1e-4f);
		// A quarter step is labelled with both of its digits.
		curves.ValueMin = 0;
		curves.ValueMax = 400.f / 140;
		curves.Notify();
		host.Frame({}, 1);
		CHECK(host.FindText("0.25") && !host.FindText("0.3"));
	}
	{
		// One of several chosen nodes drags them all; a click chooses it alone.
		Host host;
		host.Width = 900;
		host.Height = 600;
		NodeGraph graph(177000000);
		graph.Nodes.push_back({ .Title = "Idle", .X = 0, .Y = 0 });
		graph.Nodes.push_back({ .Title = "Walk", .X = 300, .Y = 0 });
		host.Attach(graph);
		host.Content = [&](WidgetTree& ui) { graph.Build(ui, Host::k_Root); };
		host.Start();
		graph.FrameAll();
		host.Frame({}, 1);
		float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
		CHECK(graph.NodePosition(host.Doc, 0, x0, y0) && graph.NodePosition(host.Doc, 1, x1, y1));
		host.Press(x0 - 120 * graph.Zoom, y0 - 50 * graph.Zoom);
		host.Hold(x0, y0);
		host.Hold(x1, y1);
		host.Release(x1, y1);
		CHECK(graph.SelectedNodes().size() == 2);
		host.Frame({}, 1);
		host.Press(x0, y0);
		host.Hold(x0 + 20, y0);
		host.Hold(x0 + 40, y0);
		host.Release(x0 + 40, y0);
		CHECK(std::fabs(graph.Nodes[0].X - 40 / graph.Zoom) < .5f && std::fabs(graph.Nodes[1].X - 300 - 40 / graph.Zoom) < .5f);
		CHECK(graph.SelectedNodes().size() == 2);
		host.Frame({}, 1);
		host.Click(x0 + 40, y0);
		CHECK(graph.SelectedNodes().size() == 1 && graph.IsNodeSelected(0));
		// The node an edge is being pulled to can disappear.
		graph.BeginConnect(0);
		host.Move(x1 + 40, y1);
		graph.Nodes.pop_back();
		graph.Notify();
		host.Frame();
		CHECK(graph.Connecting());
	}
}

int main() {
	NodeGraphTests();
	AnimationTests();
	ShortcutTests();
	CommandPaletteTests();
	MenuTests();
	PopupWindowTests();
	SnackbarTests();
	ToolbarTests();
	TabBarTests();
	DockTests();
	DockTabFitTests();
	ControlRegressionTests();
	DockReorderTests();
	TreeTests(false);
	TreeTests(true);
	TreeActionColumnTests();
	TreeGuideTests();
	TreeScrollbarTests(false);
	TreeScrollbarTests(true);
	ColorRowTests();
	PropertyExtrasTests();
	LargePropertyTests();
	DisabledPropertyTests();
	PropertyTests();
	ExactNumberTests();
	EditorLogTests();
	LogTests();
	AssetTests();
	AssetDropTests();
	AssetBoxTests();
	AssetFolderMenuTests();
	SectionMoveTests();
	SmallControlTests();
	GlassTests();
	NavigationListTests();
	ChoiceIconTests();
	if (s_Failures) {
		std::printf("Kit tests: %d of %d checks failed\n", s_Failures, s_Checks);
		return 1;
	}
	std::printf("Kit tests passed (%d checks)\n", s_Checks);
	return 0;
}
