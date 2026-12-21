#pragma once
#include "Core/Export.hpp"

#include <cstdint>
#include <string>
#include <vector>

// Files dragged onto the game window from the OS (Explorer, Finder, the browser page). Positions are game-surface
// pixels, the space of Input::GetMousePosition. Window feeds it from SDL's drop events; readers poll it on the main
// thread. On Web the browser's files are copied into the virtual file system first (/tmp/filedrop/...).
namespace Funke::FileDrop {

	struct Drop {
		uint64_t Serial = 0;
		float X = -1, Y = -1;
		std::vector<std::string> Paths;
		// The drop landed on the game surface (in the editor: the Game View), not elsewhere in the window.
		bool InsideGame = false;
	};

	// ── Window feed (main thread) ───────────────────────────────────────
	FUNKE_API void OnHover(float x, float y, bool insideGame);
	FUNKE_API void OnLeave();
	FUNKE_API void OnDrop(float x, float y, bool insideGame, std::vector<std::string> paths);

	// ── Readers (main thread) ───────────────────────────────────────────
	// True while files are dragged over the window; x and y are the latest position. Not every platform reports
	// hovering (Linux X11 without XDND positions, Android): there drops arrive without it.
	FUNKE_API bool GetHover(float& x, float& y);
	// Serial of the newest drop, 0 before the first. Serials start at 1 and only grow.
	FUNKE_API uint64_t GetLatestSerial();
	// The last few drops are kept; null for older or unknown serials.
	FUNKE_API const Drop* Find(uint64_t serial);
	// The first caller (a UI widget that takes the files) wins; false when someone already took it.
	FUNKE_API bool Claim(uint64_t serial);
	FUNKE_API bool IsClaimed(uint64_t serial);
	// Tests.
	FUNKE_API void Reset();
}
