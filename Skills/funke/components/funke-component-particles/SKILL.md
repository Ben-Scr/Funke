---
name: funke-component-particles
description: "Use the built-in ParticleSystem2D and ParticleSystem3D components for fire, smoke, sparks, dust, trails, pickups, rain and snow: entity layout and prefabs, every setting with units and defaults, screenshot-tested recipes, the C# API and common mistakes. Use when adding or fixing any particle effect, when an effect is invisible, square, pops out or sorts wrongly, and before faking an effect with meshes, sprites or scripts."
---

# Particle systems

Funke has two particle components. Both simulate on the CPU and draw camera-facing quads.

| | `ParticleSystem2D` | `ParticleSystem3D` |
|---|---|---|
| Needs | `Transform2D` | `Transform3D` and the `Funke.3D` module |
| Shapes | Circle (with arc), Square, Edge (line) | Sphere, Hemisphere, Cone, Box |
| Per-particle randomness | none: every particle has the same speed, lifetime and size. Only the spawn point varies | `lifetimeVariation`, `speedVariation`, `sizeVariation`, `randomRotation` |
| Blending | alpha only | Alpha or Additive |
| No texture | **hard white squares** | soft round dots |
| Sorting | `sortLayer`/`sortOrder` together with sprites | drawn after all meshes, without writing depth |
| Extras | | `drag`, `lit`, `softFadeDistance`, stretched billboards, mesh particles |

Exact JSON keys: `funke schema scene` (the `ParticleSystem2D`/`ParticleSystem3D` entries), or `Skills/funke/game/funke-make-a-game/references/scene-json-components.md`.

## When to use which

- **ParticleSystem**: anything made of many short-lived bits, such as fire, smoke, sparks, dust, debris, magic, trails, rain, snow, confetti or bubbles.
- **Animator flip-book** (sprite frames on a `SpriteRenderer`): one hand-drawn effect that must look exactly as painted, such as a pixel-art explosion or a slash arc.
- **Tween** (`funke-package-tween`): one object that pulses, fades or pops, such as a coin scale bounce or a flash.
- **Light** (`PointLight`): the glow an effect casts on its surroundings. Add the light next to the particles; it does not replace them.

Never fake particles:
- Do not model sparkles, flames or smoke puffs into a decoration mesh. They cannot move, fade, scale with quality or be turned off, and a flat card coplanar with another surface z-fights.
- Do not bake an effect into a sprite or texture when it should move.
- Do not write a script that creates and moves an entity per "particle".

## Composition

One effect is one component on **its own child entity**. Keep the root for logic and physics; put each visual on its own child.

```
Torch                  Transform3D (+ logic script, collider)
├─ Mesh                MeshRenderer (the stick)
├─ Flame               ParticleSystem3D (fire)
├─ Smoke               ParticleSystem3D (smoke), placed above the flame
├─ Glow                PointLight (orange, range 5)
└─ Crackle             AudioSource (loop)
```

This lets you move, swap or disable the flame without touching the stick or the logic. Only one renderer fits on an entity: `ParticleSystem2D` conflicts with `SpriteRenderer`, `Image` and `ParticleSystem3D`; keep labels and other renderers on their own children too.

**Prefabs.** Every reusable effect is a prefab. Use `Prefabs/VFX/Spark.prefab` for bursts and `Prefabs/Torch.prefab` for props that carry their effect children. Place them as prefab instances (`"Origin": "Prefab"`), or spawn them from a script field `public Entity? BurstPrefab;` holding `"prefab:<GUID>"`. Tested: a placed `Torch.prefab` instance shows its flame and light; a spawned burst prefab plays on spawn (`playOnAwake` applies to runtime spawns).

**Tuning** belongs in the component's values in the scene or prefab, not in C# constants. When gameplay varies it (per weapon, per biome), keep the numbers in a Data Asset (`funke-script-assets-and-saves`) and copy them onto the component in `OnStart`.

**Looping vs one-shot:**
- Looping (torch, waterfall, rain): `playOnAwake` true, `emitOverTime` > 0.
- Timed bursts: `emitOverTime` 0 and `bursts [{count, interval}]`. The first burst fires on the first frame after Play, then every `interval` seconds.
- Scripted one-shots (hit, pickup, explosion): keep one placed or pooled emitter per effect kind with `emitOverTime` 0, move it to the event and call `Emit(n)`. Do not create one entity per particle. A spawned prefab with one burst plus `entity.Destroy(lifetime)` also works for rare events.
- Bursts at an entity that is being destroyed (a collected coin) must come from a shared emitter or a spawned prefab, never from a child of the dying entity, or the burst dies with it.

**Simulation space** (`simulationSpace` 3D / `emissionSpace` 2D; Local=0, World=1, default World):
- **World**: particles stay where they were born. Use it for trails, exhaust, footstep dust and smoke from moving things.
- **Local**: particles move with the emitter. Use it for auras, shields and a jet flame that must stay attached.
- Tested on an orbiting sphere: World leaves an arc trail; Local stays glued to the sphere.

**Orientation:** Cone and Hemisphere open along the entity's local **+Y**, and Box emits along +Y. Rotate the child entity to aim them (`rotX` 90 points a cone along +Z). In 2D, Circle emits radially outward and ignores `moveDirection`; Square and Edge emit along `moveDirectionX/Y` (zero means up), rotated by the emitter.

## Settings: ParticleSystem3D (key, default)

| Group | Keys |
|---|---|
| Playback | `playOnAwake` true, `maxParticles` 1000 (1–1,000,000; emission stops at the cap) |
| Emission | `emitOverTime` 10 (particles/s, float), `bursts` [] `[{count, interval}]` (s), `simulationSpace` 1 |
| Shape | `shape` 2 (Sphere=0, Hemisphere=1, Cone=2, Box=3), `radius` 0.25 (sphere/hemisphere radius or cone base), `coneAngle` 25 (half angle in degrees, max 89.9), `boxSizeX/Y/Z` 1, `emitFromSurface` false (sphere shell, or cone base rim) |
| Lifetime | `lifetime` 2 s, `lifetimeVariation` 0 (fraction 0–1, value × (1 ± v)) |
| Motion | `speed` 2 (units/s), `speedVariation` 0, `useGravity` false, `gravityX/Y/Z` 0/−9.81/0 (world space), `drag` 0 (fraction of velocity lost per second), `angularVelocity` 0 (°/s), `randomRotation` false |
| Size | `size` 0.25 (billboard edge in world units), `sizeVariation` 0, `scaleOverLifetimeEnabled` + `scaleOverLifetimeKeys` (multiplier curve over normalized age) |
| Color | `color {r,g,b,a}` white, `useRandomColors` false, `colorOverLifetimeEnabled` + `colorOverLifetimeColorKeys [{t,r,g,b}]` + `colorOverLifetimeAlphaKeys [{t,a}]` (multiplies `color`; a white gradient changes nothing) |
| Rendering | `blendMode` 0 (Alpha=0, Additive=1), `texture` "<GUID>" (omitted = soft dots), `lit` false (scene lights, no shadows), `softFadeDistance` 0 (world units; fades where particles meet opaque geometry) |
| Render mode | `renderMode` 0 (Billboard=0, StretchedBillboard=1, Mesh=2), `stretchSeconds` 0.1 (streak length = velocity × seconds), `particleMesh` "<mesh GUID>". The loader reads these three only together with `"renderVersion": 1`; without it they are ignored |
| Collision | `collision` 0 (Off=0, Plane=1, Physics=2; the others are read only by these modes), `planeX/Y/Z` 0, `planeNormalX/Y/Z` 0/1/0 (world space), `bounce` 0.4, `friction` 0.1 (0–1 per hit), `collisionRadius` 0.5 (× size), `dieOnCollision` false, `maxCollisionQueries` 256 (rays per update, max 2048; needs `Funke.Physics3D`) |
| Sub-emitters | `onBirth` / `onCollision` / `onDeath` "<entity uuid>" with a `ParticleSystem3D` (`playOnAwake` false, `emitOverTime` 0), `onBirthCount` / `onCollisionCount` / `onDeathCount` 1 per event. Chains end after three levels |
| GPU simulation | `simulation` 0 (Cpu=0, Gpu=1): same settings and look, for tens of thousands of particles and more; falls back to the CPU when the device can't |

## Settings: ParticleSystem2D (key, default as the loader reads it)

| Group | Keys |
|---|---|
| Playback | `playOnAwake` true, `maxParticles` 1000 |
| Emission | `emitOverTime` 10 (**integer** particles/s), `bursts` [], `emissionSpace` 1 |
| Shape | `shapeType` 0: Circle (`radius` 1, `isOnCircle` false = whole disc, `arc` 360°) / Square=1 (`halfExtendsX/Y` 1) / Edge=2 (`edgeLength` 1) |
| Motion | `speed` 5, `lifetime` 1, `moveDirectionX/Y` 0/0, `useGravity` false, `gravityX/Y` **0/0 when omitted**: set `gravityY` yourself |
| Size | `scaleX/scaleY` **1 when omitted** (1 unit = a full world tile, huge for most effects), `scaleOverLifetime*` as in 3D |
| Color | `colorR/G/B/A` 1, `useRandomColors`, `colorOverLifetime*` as in 3D |
| Rendering | `textureAsset` "<GUID>" (Point filtered), `sortLayer` 0 (0–255), `sortOrder` 0 (int16) |

`rateOverDistance` (2D) emits that many particles per world unit the emitter moves while playing, spread along the path it moved that frame (World space), on top of `emitOverTime`. Use it for trails behind moving things; set `emitOverTime 0` so a standing emitter stays quiet. Engines before 2026-12-16 ignored it.

Curve keys are `{x, y, inX, inY, outX, outY}`, with tangents as offsets from the key. Use at least 2 keys, or the loader resets the curve. A straight line from `a` to `b`: `[{x:0,y:a,inX:-0.3,inY:-d,outX:0.3,outY:d},{x:1,y:b,inX:-0.3,inY:-d,outX:0.3,outY:d}]` with `d = (b-a)*0.3`.

## Tested recipes

All values were screenshot-checked in the Runtime. Values not listed stay at their defaults. "fade" means `colorOverLifetimeEnabled` true and alpha keys as given.

**3D** (sizes in world units)

| Effect | Values |
|---|---|
| Torch fire | cone, `radius .2`, `coneAngle 10`, `speed 1.6`, `speedVariation .3`, `lifetime .9`, `lifetimeVariation .3`, `size .45`, `emitOverTime 120`, color (1,.55,.15), `blendMode 1`, scale 1→0.1, color keys (1,1,.8)→(1,.2,.05), fade 1 → .5 at .7 → 0 |
| Smoke above it | entity about 1 unit above the flame; hemisphere, `radius .2`, `speed .8`, `lifetime 3`, `lifetimeVariation .2`, `size .6`, `emitOverTime 20`, color (.3,.3,.3,.7), Alpha, `randomRotation`, `angularVelocity 30`, `lit`, `softFadeDistance .5`, scale .5→2, fade 0 → 1 at .2 → 0 |
| Spark burst | sphere, `emitFromSurface`, `radius .1`, `speed 5`, `speedVariation .4`, `lifetime .8`, `lifetimeVariation .3`, `size .08`, `emitOverTime 0`, `useGravity`, `drag 1`, color (1,.8,.35), Additive, `renderVersion 1` + `renderMode 1` + `stretchSeconds .05`, fade 1→0, `bursts [{count 80, interval 1}]` |
| Scripted impact | the spark burst with `playOnAwake false`, `bursts []`; the script moves it and calls `Emit(60)` |
| Coin-collect burst prefab | the spark burst with `useGravity false`, `drag 3`, `speed 4`, `size .12`, `renderMode 0`, gold, `bursts [{count 40, interval 10}]`; spawn, then `Destroy(1.5f)` |
| Ground dust | box `1.2 × .1 × 1.2`, `speed .3`, `speedVariation .5`, `lifetime 2.5`, `size .35`, `sizeVariation .3`, `emitOverTime 25`, color (.72,.6,.45,.5), Alpha, `randomRotation`, `lit`, `softFadeDistance .3`, scale .6→1.6, fade 0 → 1 at .25 → 0 |
| Pickup sparkle | child of the coin, `simulationSpace 0`, sphere, `radius .5`, `speed .3`, `speedVariation .5`, `lifetime 1`, `lifetimeVariation .4`, `size .12`, `sizeVariation .4`, `emitOverTime 25`, gold, Additive, scale 1→0, fade 0 → 1 at .2 → 0 |
| Trail of a moving object | child of the mover, World space, sphere, `radius .1`, `speed .1`, `lifetime 1.2`, `size .25`, `emitOverTime 60`, Additive, scale 1→0, fade 1→0 |

**2D** (orthoSize 5 camera; give every 2D system a soft white texture, such as a 32×32 radial alpha dot)

| Effect | Values |
|---|---|
| Landing dust puff | edge `edgeLength .8`, `moveDirectionY 1`, `speed .8`, `lifetime .8`, `scale .45`, `emitOverTime 0`, beige `colorA .8`, scale .6→1.6, fade 1→0; one `bursts [{12, 1}]`, or `Emit(12)` on landing |
| Hit sparks | circle `radius .05`, `isOnCircle`, `speed 7`, `lifetime .35`, `scale .18`, `emitOverTime 0`, yellow, scale 1→.2, fade 1→0, `Emit(20)` per hit. Reads as an even ring because 2D has no speed variation |
| Trail | child of the mover, `emissionSpace 1`, circle `radius .08`, `speed .2`, `lifetime .5`, `scale .2`, `emitOverTime 60`, `sortOrder -1` (behind the body), scale 1→0, fade 1→0 |
| Rain | emitter above the view (y = orthoSize + 1), edge `edgeLength 18`, `moveDirection (-.15,-1)`, `speed 14`, `lifetime .65` (ends at the ground), `scaleX .03`, `scaleY .35`, `emitOverTime 200`, blue-white `colorA .6`, `sortOrder 5`. No texture needed for thin streaks |
| Snow | same edge emitter, `moveDirection (.1,-1)`, `speed 1.2`, `lifetime 8`, `scale .15`, `emitOverTime 40`, white `colorA .9`, fade 1 → 1 at .85 → 0, `sortOrder 5` |

There is no prewarm: looping weather starts empty at scene load and fills the screen after one lifetime (snow: about 8 s). Start the scene with the camera elsewhere, or accept the fill-in.

## C# API

```csharp
public class Gun : EntityScript
{
    public Entity? ImpactFx;            // shared emitter in the scene, emitOverTime 0, playOnAwake false
    private ParticleSystem3D? m_Impact;
    private Transform3D? m_ImpactTransform;

    public override void OnStart()
    {
        m_Impact = ImpactFx?.GetComponent<ParticleSystem3D>();
        m_ImpactTransform = ImpactFx?.GetComponent<Transform3D>();
    }

    void OnHit(Vector3 point)
    {
        if (m_Impact == null || m_ImpactTransform == null) return;
        m_ImpactTransform.Position = point;   // Emit uses the pose of this frame
        m_Impact.Emit(60);
    }
}
```

- **`ParticleSystem3D`**: `Play()`, `Pause()` (freezes; live particles stay visible), `Stop()` (stops emitting; live particles finish), `Restart()`, `Clear()` (stops and removes all), `Emit(int)` (works while stopped), `IsPlaying`, `IsEmitting`, `ParticleCount`. Properties: `LifeTime`, `Speed`, `Size`, `EmitOverTime`, `Color`, `UseGravity`, `Gravity`, `MaxParticles`, `PlayOnAwake`, `BlendMode`, `SimulationSpace`, `Shape`, `Radius`, `ConeAngle`, `Drag`, `AngularVelocity`, `Lit`, `SoftFadeDistance`, `RenderMode`, `StretchSeconds`, `ParticleMesh`, `Texture` (null = soft dots). Variations, box size, bursts and the over-lifetime curves have no C# accessors; set them in the scene or prefab.
- Collisions and sub-emitters (3D only): `Collision`, `PlanePoint`, `PlaneNormal`, `Bounce`, `Friction`, `CollisionRadius`, `DieOnCollision`, `MaxCollisionQueries`, `SetBirthEmitter(entity, count)`, `SetCollisionEmitter(...)`, `SetDeathEmitter(...)`. Prefer `Plane` for a flat floor; both turn GPU simulation off.
- **`ParticleSystem2D`**: `Play()`, `Pause()`, `Stop()`, `Emit(int)`, `IsPlaying`, `PlayOnAwake`, `Texture`, `Color` (a `Vector4`), `LifeTime`, `Speed`, `Scale` (`Vector2`), `EmitOverTime` (int). No `Clear`, sorting, shape or gravity from C#.
- `Emit` works in both systems while emission is stopped (`playOnAwake false`, after `Stop()`), so a one-shot emitter can stay stopped and only burst on demand. Engines before 2026-12-16 ignored `Emit` on a stopped 2D system.
- Continuous effects driven by state: set `EmitOverTime` (for example 0 while airborne) instead of starting and stopping systems every frame.
- Quality: `RenderSettings.SetParticleQuality(ParticleQualityLevel.Low)`, or `"graphics": {"particleQuality": "High"}` in `project.json`. Low/Medium scale emission, bursts, `Emit` counts and `maxParticles` to 25%/50%; Off draws none. Author effects at High and check that they still read at Low.

## Performance

- `maxParticles` is a hard cap. Size it to `emitOverTime × lifetime` plus bursts. The default 1000 is generous for a torch (about 110 alive) and too small for screen-wide rain at high rates.
- One system's simulation is split across worker threads only from about 8k particles (3D without over-lifetime curves: 32k), so many small systems each run single-threaded. Weather belongs in one wide emitter, not a grid of emitters.
- From tens of thousands of particles in one 3D system use `"simulation": 1` / `Simulation = ParticleSimulation3D.Gpu`: the main thread cost stays near zero (100k particles 3.7 ms → 0.04 ms on a desktop GPU). `ParticleCount` is then an estimate when `lifetimeVariation` > 0. Leave small effects on the CPU.
- Large, overlapping Alpha particles (smoke, fog) cost fill rate, especially on phones. Prefer fewer, bigger particles with low alpha.
- `lit` and `softFadeDistance` cost extra per pixel. Use them on smoke and dust, not on sparks.

## Common mistakes

| Symptom | Cause and fix |
|---|---|
| Sparkles or flames are part of a prop mesh and never animate | An effect was modeled into geometry. Remove it from the mesh and add a `ParticleSystem3D` child |
| 2D particles are hard white squares | No `textureAsset`. Assign a soft white PNG and tint it with the color |
| 2D particles are giant tiles | `scaleX/scaleY` omitted (the loader uses 1). Write them: 0.1–0.5 |
| 2D `useGravity` does nothing | `gravityX/Y` omitted (the loader uses 0/0). Write `gravityY`, for example −9.8 |
| Script `Emit` shows nothing | the emitter is disabled, `maxParticles` is full, particle quality is Off, or (engines before 2026-12-16) the 2D system was stopped |
| Particles pop out of existence | No alpha fade. Add alpha keys ending at `a 0` |
| Fire turns pink at the top against the sky | Additive red over blue. End the color gradient darker and fade alpha earlier (fade 1 → .5 at .7 → 0) |
| Smoke glows or brightens the scene | Additive smoke. Smoke and dust use Alpha (`blendMode 0`); glow effects use Additive |
| Smoke cuts a hard line into the floor or a wall | Billboards intersect geometry. Set `softFadeDistance` 0.2–1, or move the emitter away from the surface |
| Two overlapping smoke columns flicker in front of each other | Alpha particles sort only within their own system. Keep big alpha systems apart, or make one of them additive |
| 2D particles hide behind or show over the wrong sprites | They sort by `sortLayer`/`sortOrder` like sprites. On equal values, particles draw over sprites. Set `sortOrder` explicitly (trail −1 behind its body, weather +5 over the level) |
| A trail is a short blob glued to the ship | Local space on a moving emitter. Use World (1) |
| An aura lags behind its moving owner | World space. Use Local (0) |
| A burst for a destroyed object never shows | It was a child of the destroyed entity. Use a shared emitter or a spawned prefab |
| `renderMode`/`stretchSeconds` ignored | `"renderVersion": 1` is missing from the same object |
| The cone sprays sideways | The entity is rotated, or you assumed the cone opens along +Z. It opens along local +Y |
| The effect is invisible in the Editor View | Particles simulate only in play mode, or while a selected system is previewed. Check with `scripts\dev\Run.ps1 -App Runtime -Project <dir> -ScreenshotAt 1s,2s` |
| A burst is never on the screenshot | Bursts every 1 s coincide with 1 s/2 s shots. Shoot at 1.1 s / 2.2 s |

## Related

- `funke-script-visuals`: the rest of the visual API (sprites, lights, materials).
- `Skills/funke/game/funke-make-a-game/references/3d-games.md` §6b: 3D effects inside a game.
- `game-vfx`: engine-neutral effect design (timing, readability, layering).
