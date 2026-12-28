---
title: Pick objects with the mouse
group: Camera and aiming
order: 50
summary: Highlight the 3D object under the cursor and select it with a click.
---
A ray goes from the camera through the cursor and finds the first collider. Use it for strategy games, inventories in the world, level editors and point-and-click games.

## Set it up

1. If the project was created without 3D physics, run `funke package add Funke.Physics3D`.
2. Make sure the scene has a Camera 3D and a light.
3. For each object you want to pick: create a Cube (it has a Mesh Renderer), add a Box Collider 3D, and add the `Selectable` script.
4. Create an empty entity and add the `MousePicker` script to it.

```csharp MousePicker.cs
using Funke;
using Funke.Physics;
using Funke.UI;

public class Selectable : EntityScript
{
    public Color HoverTint = new Color(1f, 0.9f, 0.4f);
    public Color SelectedTint = new Color(1f, 0.45f, 0.1f);

    private MeshRenderer? m_Renderer;
    private Color m_BaseColor;
    private bool m_Hovered;
    private bool m_Selected;

    public override void OnAwake()
    {
        m_Renderer = GetComponent<MeshRenderer>();
        if (m_Renderer != null) m_BaseColor = m_Renderer.Color;
    }

    public void SetHovered(bool hovered)
    {
        m_Hovered = hovered;
        Refresh();
    }

    public void SetSelected(bool selected)
    {
        m_Selected = selected;
        Refresh();
    }

    private void Refresh()
    {
        if (m_Renderer == null) return;
        m_Renderer.Color = m_Selected ? SelectedTint : m_Hovered ? HoverTint : m_BaseColor;
    }
}

public class MousePicker : EntityScript
{
    public float Range = 200f;

    private Selectable? m_Hovered;
    private Selectable? m_Selected;

    public override void OnUpdate()
    {
        Selectable? under = FindUnderMouse();

        if (under != m_Hovered)
        {
            if (IsAlive(m_Hovered)) m_Hovered!.SetHovered(false);
            m_Hovered = under;
            under?.SetHovered(true);
        }

        if (!Input.GetMouseButtonDown(MouseButton.Left) || UIPointer.HoveredEntity != null) return;

        if (IsAlive(m_Selected)) m_Selected!.SetSelected(false);
        m_Selected = under;
        if (under == null) return;
        under.SetSelected(true);
        Print($"Selected {under.Entity.Name}");
    }

    private static bool IsAlive(Selectable? item) => item != null && item.Entity;

    private Selectable? FindUnderMouse()
    {
        if (UIPointer.HoveredEntity != null) return null;
        if (!CameraUtility.TryPickMouse3D(out RaycastHit3D hit, Range)) return null;

        // The collider may sit on a child of the object you care about.
        for (Entity? entity = hit.Entity; entity != null; entity = entity.Parent)
        {
            Selectable? selectable = entity.GetComponent<Selectable>();
            if (selectable != null) return selectable;
        }
        return null;
    }
}
```

## How it works

- `CameraUtility.TryPickMouse3D` builds the ray for the camera under the pointer and returns false when nothing is hit. It only sees colliders, not meshes.
- `UIPointer.HoveredEntity` is not null while the cursor is over a button or other widget. Clicks there should not reach the world.
- `Selectable` remembers the original color in `OnAwake`, so removing the highlight restores it.
- A selected object can be destroyed by other code. The `Entity` check prevents calls on an object that no longer exists.

## Make it yours

- Keep a `HashSet<Selectable>` and toggle entries while Left Shift is held to select several.
- To click on the ground, use `CameraUtility.TryGetMouseWorldPosition3D` with a `Plane`.
