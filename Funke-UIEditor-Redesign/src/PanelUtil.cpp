#include "Panels.hpp"
#include "Video/VideoFile.hpp"
#include "EditorIcons.hpp"

#include "Components/General/NameComponent.hpp"
#include "Gui/EntityIcons.hpp"
#include "Serialization/Path.hpp"

#include <algorithm>
#include <charconv>
#include <string_view>

namespace Funke::UIEditor {
	std::string EntityKey(const Scene& scene, EntityHandle entity) {
		return std::to_string(scene.GetEntityPersistentID(entity));
	}

	EntityHandle EntityFromKey(Scene& scene, const std::string& key) {
		uint64_t id = 0;
		const auto [end, error] = std::from_chars(key.data(), key.data() + key.size(), id);
		if (error != std::errc() || end != key.data() + key.size() || !id) return entt::null;
		EntityHandle entity = entt::null;
		return scene.TryResolveEntityRef(id, entity) && scene.IsValid(entity) ? entity : entt::null;
	}

	std::string EntityName(const Scene& scene, EntityHandle entity) {
		if (entity == entt::null || !scene.IsValid(entity)) return {};
		const auto* name = scene.GetRegistry().try_get<NameComponent>(entity);
		return name && !name->Name.empty() ? name->Name : std::string("Entity");
	}

	std::string_view ComponentGlyph(std::string_view icon) {
		return ComponentIcons::Glyph(icon);
	}

	std::string_view ComponentIconName(const ComponentInfo& info) {
		return ComponentIcons::Resolve(info.icon, info.displayName);
	}

	uint32_t ComponentIconTint(std::string_view glyph, const Kit::Palette& palette) {
		return ComponentIcons::Tint(glyph, palette.IsDark, palette.MutedText);
	}

	Kit::Icon EntityIcon(const Scene& scene, EntityHandle entity, const Kit::Palette& palette, uint32_t& color, float size) {
		const auto icon = ComponentIcons::ForInspector(scene, entity);
		color = icon.MissingPrefab ? palette.Error : ComponentIconTint(icon.Glyph, palette);
		return EditorIcons::Get(icon.Glyph, size, Kit::Icons::Cube);
	}

	std::string_view FileIconName(const std::filesystem::path& path, bool folder) {
		if (folder) return "open_folder";
		std::string extension = Path::ToUtf8(path.extension());
		std::transform(extension.begin(), extension.end(), extension.begin(), [](unsigned char c) { return char(std::tolower(c)); });
		const auto is = [&](std::initializer_list<std::string_view> list) {
			return std::find(list.begin(), list.end(), std::string_view(extension)) != list.end();
		};
		// The editor's GetFileTypeIconName, plus the engine's own shader, mesh and animation extensions.
		if (is({ ".bolt" })) return "file_bolt";
		if (is({ ".cs" })) return "file_cs";
		if (is({ ".cpp", ".cc", ".cxx", ".c" })) return "file_cpp";
		if (is({ ".h", ".hh", ".hpp", ".hxx", ".inl", ".ipp" })) return "file_header";
		if (is({ ".scene", ".funke" })) return "file_scene";
		if (is({ ".prefab" })) return "file_prefab";
		if (is({ ".obj", ".gltf", ".glb", ".fbx", ".mesh" })) return "file_model";
		if (is({ ".dataasset" })) return "file_dataasset";
		if (is({ ".anim", ".animctrl" })) return "file_anim";
		if (is({ ".shader", ".wgsl" })) return "file_shader";
		if (is({ ".material", ".mat" })) return "file_material";
		if (is({ ".json" })) return "file_json";
		if (is({ ".xml" })) return "file_xml";
		if (is({ ".bin" })) return "file_bin";
		if (is({ ".zip" })) return "folder_zip";
		if (is({ ".md", ".markdown" })) return "file_markdown";
		if (is({ ".txt", ".cfg", ".ini", ".yaml", ".toml", ".lua" })) return "file_txt";
		if (is({ ".wav", ".mp3", ".ogg", ".flac" })) return "file_audio";
		if (IsVideoFileExtension(extension)) return "file_video";
		if (is({ ".ttf", ".otf" })) return "file_font";
		// Fall back to the image glyph when a thumbnail is unavailable.
		if (is({ ".png", ".jpg", ".jpeg", ".bmp", ".tga", ".gif", ".webp", ".hdr", ".psd" })) return "image";
		return "file_fallback";
	}

	Kit::Icon FileIcon(const std::filesystem::path& path, bool folder, const Kit::Palette& palette, uint32_t& color, float size) {
		// Line icons in the weight of the rest of the editor. Color only sorts files into families.
		struct Look { std::string_view Name, Glyph; uint32_t Dark, Light; };
		static constexpr Look k_Looks[] = {
			{ "file_scene", "ui_scene_file", 0x7ea6eaff, 0x2f6bdbff }, { "file_prefab", "ui_prefab", 0x7ea6eaff, 0x2f6bdbff },
			{ "file_cs", "ui_script", 0x8dbb86ff, 0x3f8a37ff }, { "file_cpp", "ui_script", 0x8dbb86ff, 0x3f8a37ff },
			{ "file_header", "ui_script", 0x8dbb86ff, 0x3f8a37ff }, { "file_bolt", "ui_script", 0x8dbb86ff, 0x3f8a37ff },
			{ "file_shader", "ui_script", 0xb09be0ff, 0x7a5cc8ff }, { "file_material", "ui_material", 0xb09be0ff, 0x7a5cc8ff },
			{ "file_model", "ui_mesh_3d", 0xd6a878ff, 0x9c6424ff }, { "file_anim", "ui_animation", 0xd6a878ff, 0x9c6424ff },
			{ "file_dataasset", "ui_data", 0x79b8b8ff, 0x23807fff }, { "file_json", "ui_json", 0x79b8b8ff, 0x23807fff },
			{ "file_xml", "ui_json", 0x79b8b8ff, 0x23807fff }, { "file_audio", "ui_audio", 0xd6a878ff, 0x9c6424ff },
			{ "file_font", "ui_text", 0, 0 }, { "file_bin", "ui_binary", 0, 0 },
		};
		if (folder) {
			color = palette.IsDark ? 0x8d94a3ff : 0x7d8595ff;
			return Kit::Icons::FolderSolid;
		}
		const std::string_view name = FileIconName(path, folder);
		if (name == "image") {
			color = ComponentIconTint(name, palette);
			return EditorIcons::Get(name, size, Kit::Icons::File);
		}
		for (const auto& look : k_Looks) {
			if (look.Name != name) continue;
			color = look.Dark ? palette.IsDark ? look.Dark : look.Light : palette.MutedText;
			return EditorIcons::Get(look.Glyph, size, Kit::Icons::File);
		}
		color = palette.MutedText;
		return EditorIcons::Get("ui_file", size, Kit::Icons::File);
	}

	UI::Widget MakeWidget(Key id, Key parent, UI::Kind kind) {
		UI::Widget widget;
		widget.Id = id;
		widget.Parent = parent;
		widget.Type = kind;
		return widget;
	}

	UI::Widget MakeLabel(Key id, Key parent, uint32_t color, float fontSize) {
		UI::Widget widget = MakeWidget(id, parent, UI::Kind::Text);
		widget.Width = -1;
		widget.Height = -1;
		widget.AlignY = .5f;
		widget.Foreground = color;
		widget.FontSize = fontSize;
		widget.Overflow = UI::TextOverflow::Ellipsis;
		widget.Align = UI::TextAlign::Left;
		return widget;
	}

	void BuildEmptyState(UI::WidgetTree& tree, Key column, Key parent, const Kit::Palette& palette, Kit::Icon icon,
		std::string_view title, std::string_view text) {
		// The stack takes the space below any toolbar. Center the measured group, including its action.
		UI::Widget area = MakeWidget(column + 7, parent, UI::Kind::Stack);
		area.Options = UI::ClipChildren;
		tree.Add(area);
		UI::Widget group = MakeWidget(column, area.Id, UI::Kind::Column);
		group.Height = -1;
		group.AlignY = .5f;
		group.Padding = 8;
		group.Gap = 8;
		tree.Add(group);
		Kit::AddIcon(tree, column + 1, column, icon, 28, palette.MutedText, 1.6f);
		UI::Widget heading = MakeLabel(column + 2, column, palette.Text, 14.5f);
		heading.AlignX = .5f;
		tree.Add(heading, title);
		if (text.empty()) return;
		UI::Widget body = MakeLabel(column + 3, column, palette.MutedText, 14);
		body.Width = 0;
		body.MaxWidth = 460;
		body.AlignX = .5f;
		body.Overflow = UI::TextOverflow::Wrap;
		body.Align = UI::TextAlign::Center;
		tree.Add(body, text);
	}
}
