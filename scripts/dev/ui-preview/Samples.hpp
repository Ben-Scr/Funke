#pragma once

namespace Preview {
	template<Kind T>
	void WidgetSample(Canvas& c) {
		Widget w{ .Id = k_Control, .Parent = k_Content, .Type = T };
		std::string_view text;
		switch (T) {
			case Kind::Button: text = "Continue"; break;
			case Kind::Text: text = "Hello, Funke"; break;
			case Kind::RichText: text = "A <b>bold</b> and <i>italic</i> label"; break;
			case Kind::Link: text = "View details"; break;
			case Kind::TextField: text = "Player name"; break;
			case Kind::Checkbox: text = "Show grid"; w.Value = 1; break;
			case Kind::Radio: text = "Automatic"; w.Value = 1; break;
			case Kind::Toggle: w.Value = 1; break;
			case Kind::Slider: case Kind::Progress: w.Value = .65f; break;
			case Kind::Dropdown: text = "Low\nMedium\nHigh"; w.Value = 1; break;
			case Kind::Tabs: case Kind::Segmented: text = "Scene\nGame\nAssets"; w.Value = 1; break;
			case Kind::Box: w.Background = c.Palette.Surface; break;
			case Kind::Line: w.BorderWidth = 3; w.BorderColor = c.Palette.Accent; break;
			case Kind::Path:
				text = "M2 12L9 19L22 5";
				w.BorderWidth = 5;
				w.BorderColor = c.Palette.Accent;
				w.Fit = ImageFit::Contain;
				break;
			default: break;
		}
		c.Tree.Add(w, text);
	}

	// Layout widgets need visible children. A spacer takes the room between the two boxes.
	template<Kind T>
	void LayoutSample(Canvas& c) {
		constexpr bool spacer = T == Kind::Spacer;
		constexpr int count = T == Kind::Grid || T == Kind::Wrap || T == Kind::Scroll ? 6 : 3;
		c.Tree.Add({ .Id = k_Control, .Parent = k_Content, .Type = spacer ? Kind::Row : T,
			.Options = T == Kind::Split ? uint32_t(Horizontal) : 0u, .Gap = 8, .Columns = 3, .RowHeight = 48 });
		for (int i = 0; i < count; ++i) {
			Widget item{ .Id = Key(200 + i), .Parent = k_Control, .Type = Kind::Box };
			item.Background = i % 2 ? c.Palette.Surface : c.Palette.Highlight;
			item.Radius = 6;
			if (T == Kind::Stack) {
				item.Width = 140; item.Height = 64;
				item.AlignX = item.AlignY = i * .5f;
			}
			if (T == Kind::Wrap) { item.Width = 88; item.Height = 48; }
			if (T == Kind::Scroll) item.Height = 46;
			if (spacer && i == 1) { c.Tree.Add({ .Id = item.Id, .Parent = k_Control, .Type = Kind::Spacer }); continue; }
			if (spacer) item.Width = 64;
			c.Tree.Add(item);
			c.Tree.Add({ .Id = Key(300 + i), .Parent = item.Id, .Type = Kind::Text, .Align = TextAlign::Center }, std::to_string(i + 1));
		}
	}

	void Properties(Canvas& c, bool popup) {
		Kit::PropertyGrid grid(k_Control);
		Kit::PropertySection section;
		section.Title = "Appearance";
		section.Rows = {
			{ .Name = "Tint", .Type = Kit::PropertyType::Color, .Values = { 69.f / 255, 200.f / 255, 174.f / 255, .8f } },
			{ .Name = "Visible", .Type = Kit::PropertyType::Bool, .Values = { 1 } },
			{ .Name = "Opacity", .Type = Kit::PropertyType::Slider, .Values = { .8f }, .Max = 1 },
			{ .Name = "Quality", .Type = Kit::PropertyType::Enum, .Values = { 1 }, .Choices = "Low\nMedium\nHigh" }
		};
		grid.Sections.push_back(section);
		c.Show(grid);
		if (!popup) return;
		// Open the actual swatch, then frame just its popup.
		grid.HandleEvent(c.Doc, { grid.RowKey(0, 0) + 5, EventType::Click, 0 });
		if (!grid.PopupOpen()) throw std::runtime_error("Could not open color picker");
		c.Reset();
		grid.BuildPopup(c.Tree, k_Root);
		for (auto& w : c.Tree.MutableNodes())
			if (w.Id == grid.PopupKey()) w.X = w.Y = k_Margin;
	}

	std::vector<Kit::MenuItem> Commands() {
		return { { "New", {}, "Ctrl+N" }, { "Open...", {}, "Ctrl+O" }, Kit::MenuItem::Sep(), { "Save", {}, "Ctrl+S" } };
	}

	constexpr Sample k_Samples[] = {
		{ "Button", 180, 44, WidgetSample<Kind::Button> },
		{ "RoundedOutlines", 342, 146, [](Canvas& c) {
			// Each row should keep the same corners as the layout moves between pixels.
			for (int row = 0; row < 3; ++row) {
				const float offset = row * .375f;
				for (int col = 0; col < 3; ++col) {
					c.Tree.Add({ .Id = k_Control + Key(row * 3 + col), .Parent = k_Content, .Type = Kind::Box,
						.Width = 100, .Height = 36, .X = col * 120.f + offset, .Y = row * 54.f + offset,
						.Background = c.Palette.Surface, .Radius = col == 0 ? 4.f : col == 1 ? 9.f : 18.f,
						.BorderWidth = col == 2 ? 2.f : 1.f, .BorderColor = c.Palette.Accent });
				}
			}
		} },
		{ "Dropdown", 260, 44, WidgetSample<Kind::Dropdown> },
		{ "DropdownOpen", 260, 160, [](Canvas& c) {
			c.Tree.Add({ .Id = k_Control, .Parent = k_Content, .Type = Kind::Dropdown, .Height = 44, .Value = 1 }, "Low\nMedium\nHigh");
			c.OpenDropdown = k_Control;
		} },
		{ "Toggle", 76, 40, WidgetSample<Kind::Toggle> },
		{ "Checkbox", 180, 44, WidgetSample<Kind::Checkbox> },
		{ "Radio", 180, 44, WidgetSample<Kind::Radio> },
		{ "Slider", 260, 40, WidgetSample<Kind::Slider> },
		{ "Progress", 260, 24, WidgetSample<Kind::Progress> },
		{ "Spinner", 48, 48, WidgetSample<Kind::Spinner> },
		{ "Segmented", 320, 44, WidgetSample<Kind::Segmented> },
		{ "Tabs", 320, 48, WidgetSample<Kind::Tabs> },
		{ "TextField", 260, 44, WidgetSample<Kind::TextField> },
		{ "Text", 180, 40, WidgetSample<Kind::Text> },
		{ "RichText", 240, 40, WidgetSample<Kind::RichText> },
		{ "Link", 140, 40, WidgetSample<Kind::Link> },
		{ "Box", 160, 88, WidgetSample<Kind::Box> },
		{ "Image", 128, 128, [](Canvas& c) { c.Image(); } },
		{ "Line", 180, 64, WidgetSample<Kind::Line> },
		{ "Path", 100, 100, WidgetSample<Kind::Path> },
		{ "Stack", 260, 140, LayoutSample<Kind::Stack> },
		{ "Row", 280, 56, LayoutSample<Kind::Row> },
		{ "Column", 200, 160, LayoutSample<Kind::Column> },
		{ "Grid", 280, 104, LayoutSample<Kind::Grid> },
		{ "Wrap", 280, 104, LayoutSample<Kind::Wrap> },
		{ "Scroll", 220, 180, LayoutSample<Kind::Scroll> },
		{ "Spacer", 280, 56, LayoutSample<Kind::Spacer> },
		{ "Split", 300, 100, LayoutSample<Kind::Split> },
		{ "ColorPicker", 300, 324, [](Canvas& c) { Properties(c, true); } },
		{ "PropertyGrid", 560, 256, [](Canvas& c) { Properties(c, false); } },
		{ "KitDropdown", 260, 44, [](Canvas& c) {
			Kit::Dropdown drop(k_Control);
			drop.Choices = { "Low", "Medium", "High" };
			drop.Selected = 1;
			c.Show(drop);
		} },
		{ "SearchField", 300, 44, [](Canvas& c) {
			Kit::SearchField search(k_Control);
			c.Show(search);
		} },
		{ "MenuBar", 380, 44, [](Canvas& c) {
			Kit::MenuBar bar(k_Control);
			bar.Menus = { { "File" }, { "Edit" }, { "View" }, { "Help" } };
			bar.Menus[0].Items = Commands();
			c.Show(bar);
		} },
		{ "ContextMenu", 260, 148, [](Canvas& c) {
			Kit::ContextMenu menu(k_Control);
			menu.Items = Commands();
			menu.Open(k_Margin, k_Margin);
			c.Show(menu);
		} },
		{ "Toolbar", 420, 52, [](Canvas& c) {
			Kit::Toolbar bar(k_Control);
			bar.Items = { { .Glyph = Kit::Icons::Play }, { .Glyph = Kit::Icons::Pause }, { .Glyph = Kit::Icons::Step },
				{ .Type = Kit::ToolKind::Separator }, { .Type = Kit::ToolKind::Dropdown, .Choices = "Free Aspect\n16:9" },
				{ .Type = Kit::ToolKind::Spacer }, { .Type = Kit::ToolKind::Switch, .Text = "VSync" } };
			c.Show(bar);
		} },
		{ "TabBar", 420, 42, [](Canvas& c) {
			Kit::TabBar bar(k_Control);
			bar.Tabs = { { .Title = "Scene" }, { .Title = "Game" }, { .Title = "Inspector", .Closable = true } };
			c.Show(bar);
		} },
		{ "StatusBar", 400, 34, [](Canvas& c) {
			Kit::StatusBar bar(k_Control);
			bar.Left = { { .Glyph = Kit::Icons::Info, .Text = "Saved" } };
			bar.Right = { { .Text = "60 FPS" } };
			c.Show(bar);
		} },
		{ "TreeView", 300, 160, [](Canvas& c) {
			Kit::TreeView tree(k_Control);
			tree.Add("scene", "Scene", {}, Kit::Icons::Scene).Expanded = true;
			tree.Add("camera", "Main Camera", "scene", Kit::Icons::Camera);
			tree.Add("light", "Sun", "scene", Kit::Icons::Light);
			tree.Add("player", "Player", "scene", Kit::Icons::Cube);
			c.Show(tree);
		} },
		{ "NavigationList", 220, 108, [](Canvas& c) {
			Kit::NavigationList nav(k_Control);
			nav.Items = { { .Title = "Display", .Glyph = Kit::Icons::Image }, { .Title = "Graphics", .Glyph = Kit::Icons::Light },
				{ .Title = "Physics", .Glyph = Kit::Icons::Cube } };
			c.Show(nav);
		} },
		{ "LogList", 640, 230, [](Canvas& c) {
			Kit::LogList log(k_Control);
			log.Add(Kit::LogLevel::Info, "Scene loaded", "Scene", 3600);
			log.Add(Kit::LogLevel::Warning, "Texture size changed", "Assets", 3601);
			log.Add(Kit::LogLevel::Error, "File missing", "Audio", 3602);
			c.Show(log);
		} },
		{ "AssetGrid", 640, 240, [](Canvas& c) {
			Kit::AssetGrid grid(k_Control);
			grid.Folders().Add("Assets", "Assets", {}, Kit::Icons::Folder).Expanded = true;
			grid.Folders().Add("Assets/Scenes", "Scenes", "Assets", Kit::Icons::Folder);
			grid.SetPath("Assets");
			grid.Items = { { .Name = "Scenes", .Path = "Assets/Scenes", .Folder = true },
				{ .Name = "Sky.png", .Path = "Assets/Sky.png", .Glyph = Kit::Icons::Image } };
			c.Show(grid);
		} },
		{ "DockSpace", 560, 280, [](Canvas& c) {
			Kit::DockSpace dock(k_Control);
			auto empty = [](WidgetTree&, Key) {};
			dock.AddPanel("Scene", "Scene", empty);
			dock.AddPanel("Inspector", "Inspector", empty);
			dock.AddPanel("Log", "Log", empty);
			dock.Dock("Scene");
			dock.Dock("Inspector", "Scene", Kit::DockSide::Right);
			dock.Dock("Log", "Scene", Kit::DockSide::Bottom);
			c.Show(dock);
		} },
		{ "Splitter", 360, 140, [](Canvas& c) {
			Kit::Splitter split(k_Control, true, 2);
			c.Show(split);
			for (int i = 0; i < 2; ++i)
				c.Tree.Add({ .Id = Key(300 + i), .Parent = split.Pane(i), .Type = Kind::Box, .Background = c.Palette.Panel });
		} },
		{ "Dopesheet", 620, 150, [](Canvas& c) {
			Kit::Dopesheet sheet(k_Control);
			sheet.Length = 2;
			sheet.Rows = { { .Label = "Transform", .Group = true }, { .Label = "Position", .Keys = { 0, 1, 2 } },
				{ .Label = "Rotation", .Keys = { 0, .5f, 2 } } };
			sheet.FrameAll(2);
			c.Show(sheet);
		} },
		{ "CurveEditor", 520, 260, [](Canvas& c) {
			Kit::CurveEditor curves(k_Control);
			curves.Curves.push_back({ .Label = "Height", .Color = c.Palette.Accent, .Keys = {
				{ .Time = 0, .Value = 0, .Interpolation = Kit::CurveInterpolation::Bezier },
				{ .Time = 1, .Value = 1, .Interpolation = Kit::CurveInterpolation::Bezier }, { .Time = 2, .Value = 0 } } });
			curves.FrameAll();
			c.Show(curves);
		} },
		{ "NodeGraph", 540, 230, [](Canvas& c) {
			Kit::NodeGraph graph(k_Control);
			graph.Nodes = { { .Title = "Idle", .X = 0, .Y = 0 }, { .Title = "Walk", .X = 260, .Y = 80 } };
			graph.Edges.push_back({ .From = 0, .To = 1 });
			graph.FrameAll();
			c.Show(graph);
		} }
	};
}
