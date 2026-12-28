---
title: Animation and sound
group: Building a game
order: 25
summary: Drive an Animator from a script, react to animation events, and play sounds in the right place.
---
## Animation

You make clips and an animator controller in the editor. The controller holds the states, such as standing, running and jumping, and the conditions for changing between them. The script only sets the parameters:

```csharp HeroAnimation.cs
using Funke;

public class HeroAnimation : EntityScript
{
    public Audio? Step;

    private Animator? animator;

    public override void OnStart() => animator = GetComponent<Animator>();

    public override void OnUpdate()
    {
        if (animator == null) return;
        animator.SetBool("IsRunning", Input.GetAxis().X != 0f);
        if (Input.GetKeyDown(KeyCode.Space)) animator.SetTrigger("Jump");
    }

    // Called by an animation event with this name.
    public void OnFootstep() => Step?.PlayOneShot(0.5f);
}
```

- `SetBool`, `SetFloat` and `SetInteger` keep their value. `SetTrigger` is used up by the first change it causes.
- `Play("Attack")` jumps to a state, `CrossFade("Attack", 0.1f)` blends into it.
- An event in a clip calls a public method with that name on the entity's script.
- What a clip animates belongs to the clip. A script that sets the same property loses.
- A parameter name that does not exist writes one warning to the log and does nothing.

A `SkinnedMeshRenderer` can also play clips of an imported model directly with `Play(clip, crossFade)`.

For small movements such as a button that pops, the [Funke.Tween package](/packages/index.html#funketween) needs less work than a clip.

## Sound

```csharp Sounds.cs
using Funke;

public class Sounds : EntityScript
{
    public Audio? Jump;
    public Audio? Explosion;

    public void PlayJump() => Jump?.PlayOneShot(0.8f);

    // Louder when the camera is close, silent beyond 40 units.
    public void PlayExplosion(Vector3 position)
        => Explosion?.PlayOneShotAt(position, volume: 1f, minDistance: 2f, maxDistance: 40f);
}
```

`PlayOneShot` is for short sounds. For music and loops, add an `AudioSource` component. It has `Loop`, `Volume`, `Pitch`, `Play()` and `Stop()`. Turn on `Spatial` to make it come from its place in the world.

`Audio.MasterVolume` changes everything at once. Separate volumes for music and effects need an `AudioBus`, or the [Funke.AudioMixer package](/packages/index.html#funkeaudiomixer), which also saves them and connects them to sliders.

The manual has more on [animation](../../../Github-Docs/Documentation/Engine-Core/Animation.md) and [spatial audio](../../../Github-Docs/Documentation/Engine-Core/Spatial-Audio.md).
