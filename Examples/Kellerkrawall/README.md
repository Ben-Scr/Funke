# Kellerkrawall

A 3D dungeon card game for one to three players (bots take the free seats), written entirely in native C++ scripts with procedural animation, generated meshes, textures and sounds. In-game text is German. Rules: `Design/GameBrief.md`.

| Path | What |
|---|---|
| `Assets/Scripts/GameDirector.cpp` | Turn flow as coroutines, rules, camera, dice, doors |
| `Assets/Scripts/Hero.*`, `Monster.*`, `Rig.hpp` | Jointed figures and their animation |
| `Assets/Scripts/Hud.*`, `Cards.hpp` | Interface, hand of cards, card table |
| `Assets/Scripts/Effects.*`, `Assets/Shaders/` | Pooled particle bursts, rings, light flashes and beams; WGSL shaders for the toy look |
| `Assets/Scripts/Net.*`, `Web/net.js`, `Web/lobby.js` | Rooms and the lobby menu; the bridge between the game and the page |
| `Tools/LanServer/` | Small C# server (.NET 10) for games in the local network |
| `Tools/test_net.js` | Browser test for rooms, dropouts and equal game state (needs Playwright) |
| `Tools/gen_*.py` | Generators for meshes, sounds, textures, materials, the scene, `AssetIds.hpp` and `project.json` (needs Pillow and NumPy) |
| `Tools/build_web.sh <work dir>` | Regenerates everything and exports the web build |

## Playing together

Every device computes the whole match itself. The players only exchange their decisions, in one shared order, and all dice come from the room's seed, so everybody sees the same match. A bot takes over the seat of a player who leaves or does not answer for 45 seconds.

The page finds its room service on its own:

- **Local network:** put the web build into `Tools/LanServer/game`, run `dotnet run` in `Tools/LanServer` and open the printed address on every device in the same network. WebGPU needs HTTPS, so the server creates its own certificate and each browser warns once. The server only accepts local addresses. Allow it in the firewall for private networks.
- **Claude artifact:** the rooms are visible to everybody who has the artifact open and may see it, wherever they are.

Controls: click or tap; keys 1 to 6 choose doors and cards, Space is the main button. The font Lilita One is under the SIL Open Font License (`Assets/Fonts/LilitaOne-OFL.txt`).
