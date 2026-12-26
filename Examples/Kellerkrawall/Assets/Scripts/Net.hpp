#pragma once
// The game's side of rooms on a shared network. Web/net.js finds the other pages and agrees on one list of decisions;
// every page then computes the same match from the same seed.
#include <array>
#include <cstdint>
#include <string>

namespace Keller::Net {
	struct Seat { int Hero = 0; std::string Name; bool Human = false; };
	struct MatchStart { uint32_t Seed = 0; int Mine = 0; std::array<Seat, 3> Seats; };

	bool Available();
	void OpenLobby();
	/// While the menu is up, the title behind it must not react to keys or clicks.
	bool LobbyOpen();
	/// True once for every match that starts in the player's room.
	bool TakeMatch(MatchStart& out);
	/// Decisions known so far, and one of them: a code from 'A' to 'Z', '!' when the seat is empty, or -1.
	int Count();
	int Value(int index);
	void Waiting(int index, int seat);
	void Propose(int index, int code);
	/// Lets the pages compare notes, so a match that drifts apart shows up in the log.
	void Check(int round, int hash);
	void EndMatch();
	void LeaveRoom();
}
