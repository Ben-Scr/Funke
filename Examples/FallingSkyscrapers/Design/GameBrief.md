# Falling Skyscrapers

One PC timing challenge, played side-on in 3D. A yellow bus needs a bridge across a harbor.
Release the hinged tower on the far pier so its glass wall becomes the road. It holds for just a few seconds.

| Action | Control |
|---|---|
| Start the bus, then drop the tower | Space or left click for each action |
| Toggle instructions and result for recording | H |
| Reset | R, or Space / click after a result |

The rear wheels must reach the far pier. Miss the crossing and the bus drops into the harbor.
The bridge falls apart into four three-storey sections. A horn, falling debris, splash and arrival chime make the outcome readable without narration.
The camera should show the entire fall, then move in for the crossing.

One scene and one bus. No persistent progress or level menus. Timing lives in the Inspector.
Tools/build_all.py regenerates the scene and prefab. Tools/bus.py and Tools/harbor.py rebuild
the Blender sources and runtime meshes, and Tools/sound.py regenerates the effects.
