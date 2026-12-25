#pragma once
#include "AssetIds.hpp"

namespace Keller {
	enum CardId { Senf, Brause, Topf, Socke, Kaese, Rauch, Knoblauch, Wecker, k_TrickCount, k_FirstGear = k_TrickCount, k_CardCount = k_FirstGear + 9 };

	struct CardInfo { uint64_t Texture; const char* Name; int Power; };
	inline constexpr CardInfo k_Cards[k_CardCount] = {
		{ CardTex::Senf, "Scharfer Senf", 2 }, { CardTex::Brause, "Brausebombe", 3 }, { CardTex::Topf, "Topfgetrommel", 4 }, { CardTex::Socke, "Glückssocke", 0 },
		{ CardTex::Kaese, "Stinkekäse", 3 }, { CardTex::Rauch, "Rauchbohne", 0 }, { CardTex::Knoblauch, "Wutknoblauch", 3 }, { CardTex::Wecker, "Weckerterror", 2 },
		{ CardTex::Sieb, "Nudelsieb", 1 }, { CardTex::Blumentopf, "Blumentopfhelm", 2 }, { CardTex::Kerzen, "Kerzenkrone", 3 },
		{ CardTex::Buerste, "Klobürste", 1 }, { CardTex::Holz, "Nudelholz", 2 }, { CardTex::Gabel, "Riesengabel", 3 },
		{ CardTex::Kissen, "Kissenpanzer", 1 }, { CardTex::Deckel, "Deckelschild", 2 }, { CardTex::Rakete, "Rohrraketen", 3 },
	};
	inline bool IsGear(int card) { return card >= k_FirstGear; }
	inline int GearSlot(int card) { return (card - k_FirstGear) / 3; }
	inline int GearTier(int card) { return (card - k_FirstGear) % 3 + 1; }
	inline bool IsSabotage(int card) { return card == Knoblauch || card == Wecker; }
	inline bool IsBoost(int card) { return card == Senf || card == Brause || card == Topf || card == Kaese; }
}
