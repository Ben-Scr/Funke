# Bell Run

Roll down the pier and ring all three bells to light the lighthouse. Each bell plays a note. Hit one at speed and watch how far the hinge swings.

![Bell Run in the Funke runtime](Design/Gameplay.png)

## Play

Open the folder containing [project.json](project.json) in Funke and press **Play** in the **Harbor** scene. The artwork, sounds and scene are included. The C# scripts target .NET 10.

| Control | Action |
| --- | --- |
| WASD or arrow keys | Steer and brake by pushing against your momentum |
| Space | Hop while grounded |
| Backspace | Return to the approach of a bell you missed |
| R | Restart the entire course |

Aim right for the second bell. Line up with the white arrows before the final ramp. With enough speed, the ramp launches the ball into the last bell. If you drop into the water, you keep your progress and return to the last bell you rang.

## Explore the scene

| Select | Try this |
| --- | --- |
| **Harbor ball** | Change **Braking** on [HarborBall](Assets/Data/HarborBall.dataasset). [RollingBall](Assets/Scripts/Player/RollingBall.cs) applies acceleration on fixed physics ticks. The cream stripe shows how much the ball rotates after you release a key. |
| **Continuous deck** | Compare the single collision surface with the plank meshes under **Pier**. The smooth surface keeps the sphere from bouncing at every seam. |
| **Dock bell** | Reduce **SwingLimit** in [Dock](Assets/Data/Bells/Dock.dataasset) and compare it with **Bend bell**. Both use the same [prefab](Assets/Prefabs/Bell.prefab). [HarborBell](Assets/Scripts/Gameplay/HarborBell.cs) separates repeat impacts from the first strike. |
| **Chase camera** | Adjust **Follow** on [PierCamera](Assets/Scripts/Player/PierCamera.cs) to change how tightly the camera follows the ball's position. |
| **Bell Run** | Follow [HarborRun](Assets/Scripts/Gameplay/HarborRun.cs) from a strike to a checkpoint, [HUD update](Assets/Scripts/UI/RunHud.cs) and the [lit beacon](Design/Finish.png). |

## Reproduce the playtest

From the engine repository root with a Release build of the CLI and Runtime, run the following in PowerShell.

```powershell
$sample = (Resolve-Path Examples/BellRun).Path
& ./bin/Release-windows-x86_64/Funke-CLI/funke.exe validate --project $sample
./scripts/dev/Run.ps1 -App Runtime -Project $sample -InputScript "$sample/Tests/Input/Win.json" -FixedStep 60 -ScreenshotAt "2.3s,16.75s,37s,40s" -QuitAt "41s"
```

The [input scripts](Tests/Input) supply real keys and mouse clicks. The console command `bell.state` reports position, bell count, the first hinge angle in radians and the beacon state. Timings assume the default tuning.

| Script | Quit at | Expected behavior |
| --- | --- | --- |
| Smoke.json | 5s | First bell swings, icon fills, ball hops |
| Recovery.json | 9s | Miss, return with Backspace, ring the bell, restart with R |
| Course.json | 17s | Roll into the sea and respawn with one bell lit |
| Win.json | 41s | Three strikes, beacon on, click **Roll again**, zero bells and beacon off |

## Rebuild the artwork or course

[Harbor.blend](Design/Harbor.blend) contains the editable source meshes. [harbor.py](Tools/harbor.py) recreates the Blender file and exports each mesh as a Y-up OBJ. The route and bell positions are in [course.py](Tools/course.py). The original [concept](Design/GameBrief.md) records the design targets.

Run these optional commands from the sample folder with Blender 5 on your path and Python with Pillow and NumPy installed.

```powershell
blender --background --factory-startup --python-exit-code 1 --python Tools/harbor.py
python Tools/build_all.py
```

Save any manual Blender or scene changes separately first. The commands replace the Blender source, exported meshes, scene, prefab, materials, sounds and HUD textures. They preserve existing tuning in `Assets/Data`. Use the generated scene directly for experiments in the editor.
