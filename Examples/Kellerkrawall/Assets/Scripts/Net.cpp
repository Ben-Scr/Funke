#include <Funke/Scripting.hpp>
#include "Net.hpp"

#ifdef FNK_PLATFORM_WEB
#include <emscripten/em_js.h>
#include <cstdlib>

EM_JS_DEPS(keller_net, "$stringToNewUTF8");
EM_JS(int, KellerNet_Available, (), { return window.KellerNet && window.KellerLobby ? 1 : 0; });
EM_JS(void, KellerNet_OpenLobby, (), { window.KellerLobby.open(); });
EM_JS(int, KellerNet_LobbyOpen, (), { return window.KellerLobby && window.KellerLobby.isOpen ? 1 : 0; });
EM_JS(char*, KellerNet_TakeMatch, (), { const m = window.KellerNet ? window.KellerNet.takeMatch() : ""; return m ? stringToNewUTF8(m) : 0; });
EM_JS(int, KellerNet_Count, (), { return window.KellerNet.count(); });
EM_JS(int, KellerNet_Value, (int index), { return window.KellerNet.value(index); });
EM_JS(void, KellerNet_Waiting, (int index, int seat), { window.KellerNet.waiting(index, seat); });
EM_JS(void, KellerNet_Propose, (int index, int code), { window.KellerNet.propose(index, code); });
EM_JS(void, KellerNet_Check, (int round, int hash), { window.KellerNet.check(round, hash); });
EM_JS(void, KellerNet_End, (int leave), { if (window.KellerNet) leave ? window.KellerNet.leaveRoom() : window.KellerNet.end(); });

namespace Keller::Net {
	bool Available() { return KellerNet_Available() != 0; }
	void OpenLobby() { KellerNet_OpenLobby(); }
	bool LobbyOpen() { return KellerNet_LobbyOpen() != 0; }
	bool TakeMatch(MatchStart& out) {
		char* raw = KellerNet_TakeMatch();
		if (!raw) return false;
		// "seed|my seat|hero,name|hero,name|hero,name"; the page has already taken separators out of names.
		std::array<std::string, 5> part; size_t at = 0;
		for (const char* c = raw; *c; ++c) { if (*c == '|') { if (++at == part.size()) break; } else part[at] += *c; }
		std::free(raw);
		out.Seed = static_cast<uint32_t>(std::strtoul(part[0].c_str(), nullptr, 10)); out.Mine = std::atoi(part[1].c_str());
		for (int i = 0; i < 3; ++i) { const std::string& s = part[2 + i]; const size_t comma = s.find(','); out.Seats[i] = { std::atoi(s.c_str()), comma == std::string::npos ? "" : s.substr(comma + 1), comma != std::string::npos && comma + 1 < s.size() }; }
		return out.Mine >= 0 && out.Mine < 3;
	}
	int Count() { return KellerNet_Count(); }
	int Value(int index) { return KellerNet_Value(index); }
	void Waiting(int index, int seat) { KellerNet_Waiting(index, seat); }
	void Propose(int index, int code) { KellerNet_Propose(index, code); }
	void Check(int round, int hash) { KellerNet_Check(round, hash); }
	void EndMatch() { KellerNet_End(0); }
	void LeaveRoom() { KellerNet_End(1); }
}
#else
// Rooms live in the web build; elsewhere the game is a solo match.
namespace Keller::Net {
	bool Available() { return false; }
	void OpenLobby() {}
	bool LobbyOpen() { return false; }
	bool TakeMatch(MatchStart&) { return false; }
	int Count() { return 0; }
	int Value(int) { return -1; }
	void Waiting(int, int) {}
	void Propose(int, int) {}
	void Check(int, int) {}
	void EndMatch() {}
	void LeaveRoom() {}
}
#endif
