# Falling Skyscrapers

An original one-crossing physics demo for Funke. Start the bus and time the release of a twelve-storey tower. The tower becomes a temporary road, then splits into four sections that tumble into the harbor.

## Play

Open `project.json` in Funke and press Play, or launch `Builds/Windows/FallingSkyscrapers.exe` after export. Keep the executable beside the rest of the Windows build.

- Press **Space** or **left click** to start driving. Press again when the sign says **DROP NOW!**
- Press **R** to reset at any time. Space or click on the result screen also resets the run.
- Press **H** to toggle the sign and result for the current run. Hide it before starting for clean footage.

## Edit

Open `Assets/Scenes/Harbor.scene`. The bus uses a powered rigid body and two spherical wheel contacts. The four visual wheels rotate with distance. The tower has a world hinge, with a timed limit at horizontal. Its four falling pieces are instances of the FloorSection prefab. The water is a visual surface with splash effects.

The bus speed and tower hold time are exposed on BusRun and TowerDrop. The scene and both prefabs are generated. Keep permanent layout changes in `Tools/build_all.py` or make a separate copy of the scene before regenerating.

The editable Blender sources are in `Art/`. In Harbor.blend enable the Tower, Floors or Chip collection to edit an individual piece. The Blender scripts rebuild both the source files and runtime meshes, overwriting any manual Blender edits. The audio generator uses the Python standard library.

## Verify from the engine repository

```powershell
$project = (Resolve-Path Examples/FallingSkyscrapers).Path
$cli = "bin/Release-windows-x86_64/Funke-CLI/funke.exe"
& $cli package refresh --project $project
& $cli validate --strict --project $project
.\scripts\dev\Run.ps1 -App Runtime -Project $project -InputScript "$project/Tests/Input/Cross.json"
.\scripts\dev\Run.ps1 -App Runtime -Project $project -InputScript "$project/Tests/Input/Retry.json"
& $cli build --project $project --platform Windows --release
```

Cross should reach the goal. Retry exercises a missed drop, early collapse and successful crossing across two scene resets. Look for the Bus outcomes Lost, Lost, Won in the run log. Automated runs are muted.
