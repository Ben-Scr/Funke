#pragma once
// The Funke editor's own PNG icons (FunkeAssets/Textures/Editor/<group>/<name>/<name>_<size>.png) as kit image icons.
// Each icon is resampled once to the pixels it covers (layout size x UI scale), so it draws 1:1 instead of being
// shrunk by the GPU. Monochrome PNGs are white masks the kit tints like the ImGui editor does; colored ones (file
// types, log levels, lights, colliders) keep their colors.
#include <FunkeUIKit.hpp>

#include <cstdint>
#include <filesystem>
#include <string_view>

namespace Funke { struct SpriteSlice; }
namespace Funke::UIEditor::EditorIcons {
	// Window pixels per layout unit; icons asked for after a change are made at the new size.
	void SetScale(float scale);
	// The icon `name` drawn `size` layout units square, or `fallback` when the PNG is missing.
	UI::Kit::Icon Get(std::string_view name, float size, UI::Kit::Icon fallback = {});
	// A picture file scaled to fit `size` layout units, cached by path, size and modification time; 0 when it does not
	// load. For the Project panel's image tiles.
	uint64_t Thumbnail(const std::filesystem::path& file, float size, int* sourceWidth = nullptr, int* sourceHeight = nullptr);
	uint64_t SliceThumbnail(const std::string& path, const SpriteSlice& slice, float size);
	// Frees every icon texture.
	void Shutdown();
}
