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

MODS at the top right opens the mod menu, as F5 does on a keyboard; it is also in the pause menu. For fingers `UI/ModView.cs` lays it out larger, with the pages at the left and a CLOSE button, and the stick and the buttons are away while it is open.

## Weather

`World/Weather.cs` moves between clear, cloudy, rain, storm and fog. It takes the weather from the time of day in slots of three minutes, so everybody in a room has the same. The WEATHER page of the mod menu holds one of them, for this player only. Rain makes the road darker, leaves puddles, takes up to a quarter of the grip of the player's tyres, and switches the street lights on. `PixelLook.wgsl` draws rain, fog, lightning and the shadows of clouds over the finished small picture, so their cost does not depend on how much of the town is in view. Automated runs always have clear weather unless the console command `weather <name>` sets another.

## Things that hide the player

A building, tree or large car between the camera and the player fades as a whole until one sees through it, and comes back afterwards (`World/Veils.cs`). The script follows a few lines from the player to the camera through the triangles of what stands near. Up to four things have a fade of their own; more share one. Buildings and trees use the material `Cover` for that.

A fading thing draws every other texel, and `PixelLook.wgsl` mixes those with the texels between them, which show what is behind. So nothing has to be sorted, and the shadow stays. It needs the post-processing of the camera.

## Playing together

- `Web/rooms.js` uses the `room` capability of claude.ai artifacts, declared with the page. Elsewhere `claude.use` does not exist, and the menu says that rooms are not available.
- Everybody with the page open sees the open rooms. That is everybody the page is shared with, not a local network: a browser cannot search one.
- A room has no host. It is open while somebody is in it, and holds up to eight players.
- C# and the page leave texts for each other as global properties (`Core/WebPage.cs`, `Party/PartyLink.cs`). `Party/PartyState.cs` holds the format of a player's state, sent about 15 times a second.

Everybody computes their own town. Shared are the players, their clothes, weapons, shots and hits, and the cars they drive or left last. Traffic, pedestrians and the police differ from player to player. In a room the menus do not pause the game.
