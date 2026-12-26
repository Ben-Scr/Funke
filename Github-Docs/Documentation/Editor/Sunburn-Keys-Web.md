# Sunburn Keys on the web

The example `Examples/SunburnKeys` runs in a browser, has touch controls, and can be played together when it is published as a claude.ai artifact.

## Build the page

```
funke build --project Examples/SunburnKeys --profile Web --output <export>
python3 Examples/SunburnKeys/Web/Pack.py <export>/Sunburn_Keys <page>
```

It needs what every [Web export with C#](Platform-Packages.md#web) needs. The profile turns on `precompileScripts`, because the town moves many people and cars. `Pack.py` puts the engine and the game files into a few gzip files below 32 MB, for hosts with a limit per file, and adds `index.html`, `main.js` and `rooms.js`.

## Touch controls

`Player/Pad.cs` turns fingers into a stick, held buttons and pressed buttons; `UI/PadView.cs` draws them. They appear with the first touch and go away with the first key or mouse click. The other scripts ask `Pad` next to the keyboard and the gamepad.

## Playing together

- `Web/rooms.js` uses the `room` capability of claude.ai artifacts, declared with the page. Elsewhere `claude.use` does not exist, and the menu says that rooms are not available.
- Everybody with the page open sees the open rooms. That is everybody the page is shared with, not a local network: a browser cannot search one.
- A room has no host. It is open while somebody is in it, and holds up to eight players.
- C# and the page leave texts for each other as global properties (`Core/WebPage.cs`, `Party/PartyLink.cs`). `Party/PartyState.cs` holds the format of a player's state, sent about 15 times a second.

Everybody computes their own town. Shared are the players, their clothes, weapons, shots and hits, and the cars they drive or left last. Traffic, pedestrians and the police differ from player to player. In a room the menus do not pause the game.
