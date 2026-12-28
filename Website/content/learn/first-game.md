---
title: Your first game
group: Start here
order: 2
summary: From an empty 2D project to a moving player, a coin to collect and a build you can send to a friend.
---
You will make a player that moves, a coin that disappears when touched, and a desktop build. It takes two short scripts.

## Create a project

1. Open the Launcher and choose **New Project**.
2. Pick **2D**, enter a name and a folder, and confirm.
3. The project appears under **Projects**. Open it.

The 2D template has a scene with a camera and has physics switched on. The rest is empty.

## Build the scene

New entities come from the **+** button at the top of the **Entities** panel.

1. Choose **2D Entity › Physics › Dynamic Body** and rename the entity to `Player`. In the Inspector, set the **Rigidbody 2D**'s **Gravity Scale** to `0` and turn on **Freeze Rotation**, so it neither falls nor spins.
2. Choose **2D Entity › Sprite › Circle** and rename it to `Coin`. Move it to the right of the player.
3. With the coin selected, click **Add Component**, add a **Circle Collider 2D** and turn on **Sensor**. A sensor lets things pass through and reports the touch.

## Move the player

In the **Project** panel, open `Assets/Scripts`, right-click and choose **Create › C# Scripting › EntityScript**. Name it `PlayerController` and open it in your code editor.

```csharp PlayerController.cs
using Funke;

public class PlayerController : EntityScript
{
    public float Speed = 5.0f;

    private Rigidbody2D? body;

    public override void OnStart() => body = GetComponent<Rigidbody2D>();

    public override void OnFixedUpdate()
    {
        if (body != null)
            body.LinearVelocity = Input.GetAxis() * Speed;
    }
}
```

Save the file. The editor recompiles it without restarting. Select the player, click **Add Component** and pick `PlayerController`.

Press **Play** and steer with WASD, the arrow keys or a gamepad. `Speed` is a public field, so it shows up in the Inspector. Change it and try again.

> [!TIP]
> Press **Stop** and the scene is back the way you left it. Nothing you change while the game plays is saved, so experiment freely.

## Collect the coin

Create a second script called `Coin`:

```csharp Coin.cs
using Funke;

public class Coin : EntityScript
{
    public override void OnTriggerEnter2D(Collision2D other)
    {
        if (other.Other.Name != "Player")
            return;

        // PlayerPrefs survives restarts.
        int collected = PlayerPrefs.GetInt("CoinsCollected") + 1;
        PlayerPrefs.SetInt("CoinsCollected", collected);
        Log.Info($"Coin collected! Total so far: {collected}");

        Entity.Destroy();
    }
}
```

Add it to the coin and press Play. Touch the coin: it disappears, and the **Log** panel prints the total. The total keeps growing over several runs, because `PlayerPrefs` is stored on disk.

## Make it yours

- Select the coin and press **Ctrl+D** to duplicate it. Drag the copies around.
- Drag the coin from the Entities panel into the Project panel. It becomes a prefab, and a change to the prefab reaches every copy.
- Drop a `.png` into `Assets` and drag it onto the player's **Sprite Renderer › Texture** field.
- Give an entity a **Box Collider 2D** without a rigidbody. That is a wall.
- Show the score on screen: [coins and score](../examples/coins-and-score.md) has the script.

## Build it

1. Save the scene and choose **Project › Build**.
2. Under **Scenes in build**, make sure your scene is listed. The first enabled scene is the one the game starts with.
3. Pick a profile for your desktop system, set **Configuration** to **Release**, choose an empty output directory outside the project and click **Build**.

The output folder is your game. .NET is included by default. On Windows, players also need the [Visual C++ Redistributable](https://aka.ms/vs/17/release/vc_redist.x64.exe). [Building and shipping](../../../Github-Docs/Documentation/Editor/Building-and-Shipping.md) covers icons, versions, phones and the web.

## Next

Read [how scripts work](scripts-and-lifecycle.md), or copy something from the [examples](/examples/index.html).
