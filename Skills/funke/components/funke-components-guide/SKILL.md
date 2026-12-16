---
name: funke-components-guide
description: "Index of Funke's built-in and package components: which skill explains each one (what it is for, its settings, tested recipes, C# API, common mistakes), which component to pick for a need, and the composition rules all of them share. Use before adding a component you have not used in this project, or when choosing between components."
---

# Funke components

Each component family has its own skill. They explain what the component is for, which settings matter, values that were checked in a running game, the C# API and the mistakes agents make. The exact JSON keys and types of every built-in component come from the engine itself:

```powershell
funke schema scene --output scene.schema.json
```

`funke validate` warns about component keys the engine never reads.

## Which skill

| Components | Skill |
|---|---|
| `ParticleSystem2D`, `ParticleSystem3D` | `funke-component-particles` |
| `SpriteRenderer`, `MeshRenderer`, `MeshRenderer2D`, `SkinnedMeshRenderer`, `TerrainRenderer2D`, world-space `TextRenderer` | `funke-component-renderers` |
| `Camera2D`, `Camera3D`, `CameraFollowRig` | `funke-component-cameras` |
| `DirectionalLight`, `PointLight`, `SpotLight`; `Light2D`, `AmbientLight2D`, `ShadowOccluder2D` (package Funke.Lighting2D) | `funke-component-lights` |
| `PostProcessing2D`, 3D post-processing and anti-aliasing | `funke-component-postprocessing` |
| `Rigidbody2D/3D`, all colliders, `CharacterController3D`, `PhysicsLayer` | `funke-component-physics` |
| `DistanceJoint2D`, `RevoluteJoint2D`, `PrismaticJoint2D`, `WeldJoint2D`, `WheelJoint2D`, `DistanceJoint3D`, `HingeJoint3D`, `FixedJoint3D` | `funke-component-joints` |
| `Image`, UI `TextRenderer`, `Button`, `Toggle`, `Slider`, `CircularSlider`, `Dropdown`, `InputField`, `ScrollRect`, `Scrollbar`, `Interactable`, `Mask` | `funke-component-ui-widgets` |
| `RectTransform2D`, `HorizontalLayoutGroup`, `VerticalLayoutGroup`, `GridLayoutGroup`, `ContentSizeFitter`, `WidthConstraint` | `funke-component-ui-layout` |
| `LocalizedText`, `LocalizedUI` | `funke-component-localization` |
| `AudioSource` | `funke-component-audio` |
| `Animator` (`SpriteAnimator2D` was removed: use an `Animator` flip-book clip) | `funke-component-animation` |
| `Transform2D`, `Transform3D` | `funke-script-entities` |
| `Tilemap2D` and other package components | `funke-packages-guide` and the `funke-package-*` skills |
| Your own C# components (`Component`, `IComponent`) | `funke-make-a-game` → `references/architecture.md` |

From C#, each area also has a scripting skill: `funke-script-visuals`, `funke-script-physics`, `funke-script-ui`, `funke-script-entities`.

## Pick by need

| Need | Component |
|---|---|
| Fire, smoke, sparks, dust, rain, magic, pickup sparkle | particle system on its own child entity |
| A lamp, torch, sun, neon glow | a light; bloom in post-processing for the glow |
| A character or prop that plays clips | `Animator`, or `SkinnedMeshRenderer` clips for rigged models |
| A door, rope, wheel, chain | a joint |
| A walking 3D player | `CharacterController3D`; a rolling or thrown object: `Rigidbody3D` |
| Menus, HUD, shops | UI widgets inside layout groups, rows as prefabs |
| Sounds of an object | an `AudioSource` on it, or on a child |

## Rules every component follows

These come from `funke-game-structure`:

- One entity per concern: logic, Rigidbody and colliders on the root, renderers on a `Visual` child, each particle system, light and sound on its own child named after its role.
- Use the component instead of faking it: never particles or glow in a mesh or texture, never a script that moves positions every frame where a joint or an animation does it.
- Anything repeated is a prefab. Tuning lives in Inspector values and Data Assets, not in code.
- Scripts reach components through serialized fields, not child order or names.
