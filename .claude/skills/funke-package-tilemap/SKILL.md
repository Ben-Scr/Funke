---
name: funke-package-tilemap
description: "Use the Funke.Tilemap2D package from C#: the Tilemap2D component, the Tile struct, setting, reading and clearing tiles singly or in batches, cell and world conversion, tileset and tint, and how tilemaps render and save. Use when a 2D level is built from a grid of tiles in code or by a generator, when tiles do not show up, or when unsure whether the tilemap has collision, brushes or autotiling."
---

# Funke.Tilemap2D

## Install and state

- Published 0.2.1; source 0.2.2 adds faster chunk lookup in the renderer and counters. The C# API below is the same in both.
- Two layers: `native` (C++, linked against the engine) and `csharp`. The native layer is compiled from source against the installed engine, so the machine needs the C++ toolchain and the editor rebuilds it after an engine update. See `funke-packages-guide`.
- Namespace `Funke.Tilemap2D`. The component class has the same name as the namespace: write `GetComponent<Tilemap2D>()` after `using Funke.Tilemap2D;`.
- In the editor: Add Component, Rendering, Tilemap 2D, on an entity with `Transform2D`. Serialized component name in scenes and prefabs: `Tilemap2D`.

## Data model

A tilemap is sparse: only cells you set exist. Storage is split into 16 x 16 chunks and empty chunks are removed. A cell is addressed by `Vector2Int` and may be negative.

`Tile` is a 24-byte struct: a texture GUID plus a color.

| Member | Meaning |
|---|---|
| `Tile(ulong textureGuid, Color color)` | constructor |
| `ulong TextureGuid` | texture asset GUID; `0` means use the tilemap's `Tileset` |
| `float R, G, B, A` | per-tile color |
| `Color Color { get; set; }` | same four floats as a `Color` |
| `Texture? Texture { get; set; }` | resolves or stores the GUID |

`Tilemap2D : Component`:

| Member | Meaning |
|---|---|
| `Texture? Tileset` | fallback texture for tiles whose `TextureGuid` is 0 |
| `Color Color` | tint multiplied with every tile color |
| `Vector2 TileAnchor` | local offset of the grid |
| `Vector2 CellSize` | drawn size of one tile |
| `Vector2 CellSpace` | extra gap between cells |
| `void SetTile(Vector2Int cell, Tile tile)` | one cell |
| `void SetTiles(ReadOnlySpan<Vector2Int> cells, ReadOnlySpan<Tile> tiles)` | batch, spans of equal length |
| `void SetTiles(ReadOnlySpan<Vector2Int> cells, Tile tile)` | same tile into every cell |
| `Tile GetTile(Vector2Int cell)` | default tile when the cell is empty |
| `bool TryGetTile(Vector2Int cell, out Tile tile)` | true when the cell is occupied |
| `void ClearTile(Vector2Int cell)`, `void ClearTiles(ReadOnlySpan<Vector2Int> cells)` | remove; missing cells are skipped |
| `void Clear()` | remove every tile |
| `Vector2 CellToWorld(Vector2Int cell)` | centre of the cell in world space |
| `Vector2Int WorldToCell(Vector2 world)` | cell under a world point |

Cell pitch is `(CellSize + CellSpace) * Transform2D.Scale`. Cell `(0, 0)` has its centre at the entity position minus `TileAnchor`.

## Example

```csharp
using System;
using Funke;
using Funke.Tilemap2D;

public class RoomBuilder : EntityScript
{
    public Texture? FloorTexture;
    public Texture? WallTexture;
    public int Width = 16;
    public int Height = 9;

    private Tilemap2D? m_Map;

    public override void OnStart()
    {
        m_Map = GetComponent<Tilemap2D>();
        if (m_Map == null || FloorTexture == null || WallTexture == null) return;

        m_Map.Tileset = FloorTexture;
        Tile floor = new(0, Color.White);                       // GUID 0: drawn with Tileset
        Tile wall = new(WallTexture.UUID, Color.White);

        Span<Vector2Int> row = stackalloc Vector2Int[Width];
        for (int y = 0; y < Height; y++)
        {
            for (int x = 0; x < Width; x++) row[x] = new Vector2Int(x, y);
            bool border = y == 0 || y == Height - 1;
            m_Map.SetTiles(row, border ? wall : floor);          // one native call per row
        }
        for (int y = 1; y < Height - 1; y++)
        {
            m_Map.SetTile(new Vector2Int(0, y), wall);
            m_Map.SetTile(new Vector2Int(Width - 1, y), wall);
        }
    }

    public bool IsWall(Vector2 world)
    {
        if (m_Map == null || WallTexture == null) return false;
        Vector2Int cell = m_Map.WorldToCell(world);
        return m_Map.TryGetTile(cell, out Tile tile) && tile.TextureGuid == WallTexture.UUID;
    }
}
```

## Rules

- The entity needs `Transform2D`. `CellToWorld` and `WorldToCell` throw `InvalidOperationException` without it.
- Rendering is automatic once the package is loaded. No scene system has to be registered.
- A tile is invisible when `CellSize` is zero, or when its `TextureGuid` is 0 and `Tileset` is not set.
- Every tile read and write is a native call. Use the span overloads for more than a handful of cells, and fill large maps once, not every frame.
- A tile draws a whole texture asset. For a sheet with many tiles, each tile needs its own texture GUID; the `Tile` struct has no sub-rectangle or tile index.
- Use `CellToWorld` and `WorldToCell` only on tilemap entities that are not rotated. The renderer supports rotation, but these two helpers are only reliable at rotation 0.
- All tiles in a visible chunk are drawn, including the ones outside the view. Culling is per chunk.
- Layers are separate entities, each with its own `Tilemap2D`.
- Tile data is saved with the scene or prefab. Tiles set at runtime are not saved unless the game saves them itself.
- Read and write tilemaps on the main thread only.
- For pathfinding over a tilemap, sample walkability with `TryGetTile` into a cost array and build a `PathMap.Grid2D`, see `funke-package-navigation`.

## Limits

- No collision. The package creates no colliders and the tilemap is not seen by `Physics2D` queries. Test cells yourself as in `IsWall`, or place colliders for solid areas.
- No paint brush in the Inspector in 0.2.2. Tiles are placed from code, a generator or scene data. The viewport gizmo only shows occupied cells and the grid.
- No autotiling, rule tiles, animated tiles, tile flipping or rotation per tile, and no per-tile custom data beyond GUID and color.
- No isometric or hexagonal layout. The grid is rectangular.
- No sorting control in the C# API.
- `TilemapRenderSystem` and its `Get...LastFrame` counters exist in C++ only, for diagnostics.

## Troubleshooting

| Symptom | Check |
|---|---|
| Tilemap 2D missing from Add Component | package not enabled, or the package build failed |
| Native DLL skipped as incompatible | rebuild the package against the current engine; never copy or edit the `.funkeabi` file |
| `DllNotFoundException` from a C# call | native and managed package projects were not both built for this configuration |
| Tiles gone after reload | look at the `Tilemap2D` value in the saved scene and at the package load messages in the log |

Source: Funke-PackageRegistry repository, `packages/Funke.Tilemap2D/` (`README.md`, `csharp/Tilemap2D.cs`, `csharp/Tile.cs`, `include/Tilemap2DComponent.hpp`). Engine doc: `Github-Docs/Documentation/Packages/Tilemap-Traversal.md`.
