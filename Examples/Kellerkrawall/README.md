# Kellerkrawall

A 3D dungeon card game for one player and two bots, written entirely in native C++ scripts with procedural animation, generated meshes, textures and sounds. In-game text is German. Rules: `Design/GameBrief.md`.

| Path | What |
|---|---|
| `Assets/Scripts/GameDirector.cpp` | Turn flow as coroutines, rules, camera, dice, doors |
| `Assets/Scripts/Hero.*`, `Monster.*`, `Rig.hpp` | Jointed figures and their animation |
| `Assets/Scripts/Hud.*`, `Cards.hpp` | Interface, hand of cards, card table |
| `Tools/gen_*.py` | Generators for meshes, sounds, textures, materials, the scene, `AssetIds.hpp` and `project.json` (needs Pillow and NumPy) |
| `Tools/build_web.sh <work dir>` | Regenerates everything and exports the web build |

Controls: click or tap; keys 1 to 6 choose doors and cards, Space is the main button. The font Lilita One is under the SIL Open Font License (`Assets/Fonts/LilitaOne-OFL.txt`).
