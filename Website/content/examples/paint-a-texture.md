---
title: Paint on a texture
group: Made in code
order: 150
summary: A canvas sprite you can draw on with the mouse.
---
The script creates a texture while the game runs and writes pixels into it. Use it for drawing games, scratch cards, fog of war or minimaps.

## Set it up

1. Create a 2D sprite named Canvas and set its scale to (8, 6).
2. Add the script below to it.
3. The scene needs a Camera 2D.
4. Press Play. The left button draws, the right button erases, C clears.

```csharp PaintCanvas.cs
using Funke;

public class PaintCanvas : EntityScript
{
    public int Width = 256;
    public int Height = 192;                    // same aspect ratio as the sprite's scale
    public int BrushRadius = 3;
    public Color Ink = new Color(0.1f, 0.1f, 0.15f);
    public Color Paper = Color.White;

    private Texture? m_Texture;
    private Vector2 m_Last;
    private bool m_Drawing;
    private bool m_Changed;

    public override void OnStart()
    {
        SpriteRenderer? sprite = GetComponent<SpriteRenderer>();
        if (sprite == null)
        {
            Log.Warn("PaintCanvas needs a Sprite Renderer.");
            return;
        }

        m_Texture = Texture.Create(Width, Height, TextureFilter.Point);
        if (m_Texture == null) return;
        Clear();
        m_Texture.Apply();
        sprite.Texture = m_Texture;
        sprite.FilterMode = TextureFilter.Point;
        sprite.Color = Color.White;             // a tint would change the painted colors
    }

    public override void OnUpdate()
    {
        if (m_Texture == null) return;
        if (Input.GetKeyDown(KeyCode.C)) Clear();

        bool erase = Input.GetMouseButton(MouseButton.Right);
        if ((erase || Input.GetMouseButton(MouseButton.Left)) && TryGetPixel(out Vector2 pixel))
        {
            Stroke(m_Drawing ? m_Last : pixel, pixel, erase ? Paper : Ink);
            m_Last = pixel;
            m_Drawing = true;
        }
        else m_Drawing = false;

        if (m_Changed)
        {
            m_Texture.Apply();                  // one upload per frame, only after a change
            m_Changed = false;
        }
    }

    public override void OnDestroy() => m_Texture?.Dispose();

    private bool TryGetPixel(out Vector2 pixel)
    {
        pixel = default;
        if (m_Texture == null || Transform2D == null || Camera2D.Main is not { } camera) return false;

        Vector2 offset = camera.ScreenToWorld(Input.MousePosition) - Transform2D.WorldPosition;
        offset = TransformUtility.RotatePoint2D(offset, Vector2.Zero, -Transform2D.Rotation);
        Vector2 scale = Transform2D.Scale;
        if (scale.X == 0f || scale.Y == 0f) return false;

        // A sprite covers one unit times its scale. Texture row 0 is at the top.
        float u = offset.X / scale.X + 0.5f;
        float v = 0.5f - offset.Y / scale.Y;
        pixel = new Vector2(u * m_Texture.Width, v * m_Texture.Height);
        return u >= 0f && u < 1f && v >= 0f && v < 1f;
    }

    private void Stroke(Vector2 from, Vector2 to, Color color)
    {
        // Stamp along the line, or a fast mouse leaves dots.
        int steps = (int)Mathf.Ceil(Vector2.Distance(from, to) / Mathf.Max(1, BrushRadius / 2)) + 1;
        for (int i = 0; i <= steps; i++)
            Dot(Vector2.Lerp(from, to, (float)i / steps), color);
    }

    private void Dot(Vector2 center, Color color)
    {
        if (m_Texture == null) return;
        int cx = (int)center.X, cy = (int)center.Y;
        int r = Mathf.Max(0, BrushRadius);

        for (int y = -r; y <= r; y++)
        {
            for (int x = -r; x <= r; x++)
            {
                int px = cx + x, py = cy + y;
                if (x * x + y * y > r * r || px < 0 || py < 0 || px >= m_Texture.Width || py >= m_Texture.Height)
                    continue;
                m_Texture.SetPixel(new Vector2Int(px, py), color);
                m_Changed = true;
            }
        }
    }

    private void Clear()
    {
        if (m_Texture == null) return;
        for (int y = 0; y < m_Texture.Height; y++)
            for (int x = 0; x < m_Texture.Width; x++)
                m_Texture.SetPixel(new Vector2Int(x, y), Paper);
        m_Changed = true;
    }
}
```

## How it works

- `Texture.SetPixel` changes a copy in memory. `Texture.Apply` sends it to the graphics card.
- The mouse position goes from screen pixels to world units with `Camera2D.ScreenToWorld`, then to a texture pixel using the sprite's position, rotation and scale.
- A runtime texture is yours to release, which `OnDestroy` does with `Dispose`.

## Make it yours

- Save the drawing with `Texture.SaveToPng` and a path under `Application.PersistentDataPath`.
- For large canvases, write bytes through `Texture.GetPixelData` instead of calling `SetPixel`.
