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
| `Tools/test_direct.js` | Browser test for rooms without a server, through real QR codes (needs Playwright and a private IPv4 address) |
| `Tools/test_net.js` | Browser test for rooms, dropouts and equal game state (needs Playwright) |
| `Tools/gen_*.py` | Generators for meshes, sounds, textures, materials, the scene, `AssetIds.hpp` and `project.json` (needs Pillow and NumPy) |
| `Tools/build_web.sh <work dir>` | Regenerates everything and exports the web build |

## Playing together

Every device computes the whole match itself. The players only exchange their decisions, in one shared order, and all dice come from the room's seed, so everybody sees the same match. A bot takes over the seat of a player who leaves or does not answer for 45 seconds.

The page finds out on its own how it can reach others:

- **Without a server (`Web/direct.js`):** the devices connect to each other directly over WebRTC. One player creates a room and chooses "Mitspieler einladen", the other scans the QR code with the camera app and shows the answer code to the first device. That is two scans per player, because a browser cannot search the network. There is no STUN or TURN server, and every address outside the local network is thrown away, so a match never leaves the Wi-Fi. The files only have to come from somewhere over HTTPS (WebGPU, camera and WebRTC need it): any static web space will do, for example GitHub Pages. Guest networks and VPNs often block connections between devices. The creator's device passes the messages on; if it leaves, everybody else finishes the match against the computer.
- **Local network with a server:** put the web build into `Tools/LanServer/game`, run `dotnet run` in `Tools/LanServer` and open the printed address on every device in the same network. All rooms are listed without scanning anything. The server creates its own certificate and each browser warns once. It only accepts local addresses. Allow it in the firewall for private networks.
- **Claude artifact:** artifacts may not use WebRTC or reach the local network. Signed-in viewers get rooms through claude.ai, visible to everybody who has the artifact open, wherever they are. Everybody else plays alone.

When a browser refuses a graphics command, the page shows a button that copies the message (`Web/gpu.js`).

Controls: click or tap; keys 1 to 6 choose doors and cards, Space is the main button. The font Lilita One is under the SIL Open Font License (`Assets/Fonts/LilitaOne-OFL.txt`). QR codes: `Web/vendor/jsQR.js` (Cosmo Wolfe, Apache License 2.0) and `Web/vendor/qrcode.js` (Kazuhiko Arase, MIT License).
