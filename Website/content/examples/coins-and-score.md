---
title: Coins and score
group: World
order: 90
summary: Coins that the player picks up, a score label that updates, and a pickup sound.
---
Coins report themselves through an event, so they need no reference to the score label. You can place or spawn as many as you like.

## Set it up

1. If the project was created without 2D physics, run `funke package add Funke.Physics2D`.
2. Add `CoinCollector` to your player, which needs a Rigidbody 2D and a collider.
3. Make a coin: a sprite with a Circle Collider 2D, Sensor on, and the `Coin` script. Assign a sound to Pickup Sound. Save it as a prefab and place copies.
4. Create a text with UI, Text, anchored in a corner, and add `ScoreBoard` to it.

```csharp Coin.cs
using System;
using Funke;

public class CoinCollector : EntityScript { }

public class Coin : EntityScript
{
    public int Value = 1;
    public Audio? PickupSound;

    public static event Action<int>? Collected;

    private bool m_Taken;

    public override void OnTriggerEnter2D(Collision2D other)
    {
        if (m_Taken || !other.Other.HasComponent<CoinCollector>()) return;
        m_Taken = true;                          // a player with two colliders must score once

        PickupSound?.PlayOneShot();              // keeps playing after the coin is gone
        Collected?.Invoke(Value);
        Entity.Destroy();
    }
}

public class ScoreBoard : EntityScript
{
    public string Format = "Coins: {0}";

    private TextRenderer? m_Text;
    private int m_Score;

    public override void OnAwake() => m_Text = GetComponent<TextRenderer>();

    public override void OnEnable()
    {
        Coin.Collected += Add;
        Show();
    }

    public override void OnDisable() => Coin.Collected -= Add;

    private void Add(int value)
    {
        m_Score += value;
        Show();
    }

    private void Show()
    {
        if (m_Text != null) m_Text.Text = string.Format(Format, m_Score);
    }
}
```

## How it works

- A static event connects any number of coins to the label. Static events outlive scenes, so `OnDisable` must unsubscribe.
- The label is written only when the score changes, not every frame.
- `CoinCollector` is an empty script used as a tag. Enemies without it walk over coins.
- The score starts at zero whenever the scene loads. Store it in a save file to keep it, as shown on the save and load page.

## Make it yours

- Give a red coin prefab a `Value` of 5.
- Count the coins in `OnStart` with `Scene.Query` and show "3 / 20".
