---
name: funke-package-navigation
description: "Pathfinding in Funke with the packages Funke.Pathfinding (native A* on 2D and 3D grids and waypoint graphs), Funke.Pathfinding3D (ground height maps and flight volumes in world space) and Funke.Navigation3D (Recast navmeshes, unpublished). Use when agents must find a route around obstacles, to pick the right package for a level, to spread searches over frames, and when a search throws, returns no path or an agent walks through walls."
---

# Navigation packages

The engine core has no pathfinding. These packages only compute routes: none moves an entity, avoids other agents or reads colliders. The game moves the agent along the returned points.

| Level | Package | State |
|---|---|---|
| 2D grid, tilemap, voxel grid, waypoint graph | `Funke.Pathfinding` | published 0.1.0 |
| 3D terrain with one walkable height per XZ cell, or flying agents | `Funke.Pathfinding3D`; needs `Funke.Pathfinding` and the modules `Funke.3D`, `Funke.Physics3D` | published 0.1.0 |
| 3D levels with bridges, stacked floors, ramps, caves | `Funke.Navigation3D` | 0.1.0, not published and not in the registry repository; ask the user for the local folder and install from disk |

`Funke.Pathfinding` and `Funke.Navigation3D` compile a C++ layer on install. Install and check as in `funke-packages-guide`.

## Funke.Pathfinding

Namespace `Funke.Pathfinding`.

| Member | Meaning |
|---|---|
| `PathMap.Grid2D(width, height, ReadOnlySpan<float> costs, bool diagonals = true)` | node id `x + width * y` |
| `PathMap.Grid(width, height, depth, costs, diagonals = true)` | node id `x + width * (y + height * z)` |
| `PathMap.Graph(ReadOnlySpan<Vector3> positions, ReadOnlySpan<PathEdge> edges)` | directed, `new PathEdge(from, to, cost)` |
| `map.CreateSearch()`, `map.Dispose()` | |
| `search.Begin(int start, int goal, int expansionLimit = 0)` | restarts; 0 is no limit |
| `search.Step(int expansionBudget = 256)` | returns the `SearchStatus` |
| `search.CopyPath(Span<int> destination)` | returns the needed length; writes nothing if too small |
| `search.Status`, `Statistics` (`PathLength`, `Cost`, ...), `Cancel()`, `Dispose()` | |
| `SearchStatus` | `Idle`, `Searching`, `Found`, `NoPath`, `LimitReached`, `Cancelled` |

Cost 0 blocks a cell; any other cost must be finite and at least 1. Diagonal moves never cut a blocked corner.

```csharp
using System;
using Funke;
using Funke.Pathfinding;

public class GridWalker : EntityScript
{
    public float Speed = 3f;
    private const int Size = 32;   // 32 x 32 cells, one world unit each

    private PathMap? m_Map;
    private PathSearch? m_Search;
    private int[] m_Path = new int[256];
    private int m_Count, m_Next;

    public override void OnStart()
    {
        var costs = new float[Size * Size];
        Array.Fill(costs, 1f);
        for (int y = 4; y < 28; y++) costs[16 + Size * y] = 0f;      // a wall
        m_Map = PathMap.Grid2D(Size, Size, costs, diagonals: false);
        m_Search = m_Map.CreateSearch();
        m_Search.Begin(2 + Size * 16, 29 + Size * 16, expansionLimit: 20000);
    }

    public override void OnUpdate()
    {
        if (m_Search == null || Transform2D == null) return;
        if (m_Search.Status == SearchStatus.Searching && m_Search.Step(128) == SearchStatus.Found)
        {
            int needed = m_Search.Statistics.PathLength;
            if (needed > m_Path.Length) m_Path = new int[needed];
            m_Count = m_Search.CopyPath(m_Path);
            m_Next = 0;
        }
        if (m_Next >= m_Count) return;

        var target = new Vector2(m_Path[m_Next] % Size + 0.5f, m_Path[m_Next] / Size + 0.5f);
        Vector2 delta = target - Transform2D.WorldPosition;
        float step = Speed * Time.DeltaTime;
        if (delta.Length() <= step) { Transform2D.WorldPosition = target; m_Next++; }
        else Transform2D.WorldPosition += delta * (step / delta.Length());
    }

    public override void OnDestroy()
    {
        m_Search?.Dispose();
        m_Map?.Dispose();
    }
}
```

## Funke.Pathfinding3D

Namespace `Funke.Pathfinding3D`. Builds a `NavigationMap3D` and searches in world coordinates.

| Member | Meaning |
|---|---|
| `FlightVolume.FromCosts(origin, cellSize, width, height, depth, costs, agentRadius = 0, diagonals = true)` | voxel costs |
| `FlightVolume.Bake(origin, cellSize, width, height, depth, sampleCost, ...)` | `Func<Vector3, float, float>` gets cell centre and half extent |
| `GroundSurface.FromHeights(origin, cellSize, width, depth, heights, costs, maxStep = .4f, maxSlopeDegrees = 45, agentRadius = 0, canTraverse = null)` | one world Y and cost per cell, index `x + width * z` |
| `PhysicsGroundBaker.Bake(minimum, cellSize, width, depth, probeTop, probeBottom, agentHeight, clearance, ...)` | samples with `Physics3D.Raycast`; `clearance` is a required `Func<Vector3, Vector3, bool>` |
| `ObstacleBoxes3D(boxes)`: `CellCost`, `CanTraverse(fromFeet, toFeet, radius, height)` | obstacle snapshot of `NavigationBox(min, max)` |
| `map.TryGetNode(world, out node, groundHeightTolerance = 1)`, `Position(node)`, `IsWalkable(node)`, `CreateSearch()` | never snaps to the nearest cell |
| `NavigationSearch3D.Begin(Vector3 start, Vector3 goal, expansionLimit = 0, groundHeightTolerance = 1)` | throws `ArgumentException` for a blocked or outside end point |
| `Step`, `Cancel`, `Status`, `Statistics`, `CopyPath(Span<int> nodeScratch, Span<Vector3> positions)` | both buffers must fit |
| `PathFollower3D`: `SetPath`, `NextPosition(current, speed, deltaTime)`, `IsFinished`, `Clear` | returns a position; apply it yourself |

Ground maps have one surface per XZ column. `PhysicsGroundBaker.Bake` blocks and must run on the main thread in Play mode. Complete script: `Examples/NavigationExample.cs` in the package.

## Funke.Navigation3D (unpublished)

Namespace `Funke.Navigation3D`. One navmesh per agent size.

| Member | Meaning |
|---|---|
| `NavMeshBuildSettings.Default` | `CellSize`, `AgentRadius`, `AgentHeight`, `AgentMaxClimb`, `AgentMaxSlopeDegrees`, ... |
| `NavMesh3D.Bake(ReadOnlySpan<Vector3> vertices, ReadOnlySpan<int> indices, in settings)` | `byte[]`; blocks; world triangles, Y up, walls included |
| `NavMesh3D.Load(data)`, `LoadForScene(data)` | the second is disposed when the scene unloads |
| `mesh.CreateQuery()`, `query.Begin(start, goal, iterationLimit = 0)`, `Step(iterations = 64)`, `Cancel()`, `Status` | |
| `query.CopyPath(Span<Vector3>)`, `query.TryProject(point, out nearest)` | corner points; nearest navmesh point |
| `NavPathStatus` | `Idle`, `Searching`, `Found`, `Partial`, `NoPath`, `LimitReached`, `Cancelled`, `MeshUnloaded` |
| `NavMeshSurface` script: `Data`, `NavMeshSurface.Active`, `Mesh`, `IsStale`, `Rebake()` | loads a `NavMeshData` asset baked under Tools, Navigation, NavMesh Bake |

`Partial` ends at the closest reachable point. The editor bake reads Mesh Renderers only; imported meshes bake as their bounding box.

## Rules

- Maps are immutable. When obstacles change, build a new map and discard searches on the old one.
- Call `Step` once per frame while `Status` is `Searching`. Cap the total budget over all agents; it counts expansions, not milliseconds.
- Reuse a small pool of searches. Each holds about 36 bytes per map node.
- Dispose searches and maps in `OnDestroy`; they hold native memory.
- `Begin` with an invalid node throws. Check bounds or `TryGetNode` first.
- In the A* packages only `Found` has a path. There is never a partial route.
- Build maps while loading. A grid has at most 8,388,608 nodes.
- For a tilemap, sample `TryGetTile` into the cost array (`funke-package-tilemap`).

## Limits

- No crowd or local avoidance, steering, agent component, moving platforms, off-mesh links or navmesh area costs.
- No dynamic obstacles and no automatic reading of scene colliders. The game supplies costs, boxes or triangles.
- No 2D navmesh, no tiled or streamed navmesh (at most 4096 cells per axis).
- Tested on Windows. Android and iOS are not verified.

Source: Funke-PackageRegistry repository, `packages/Funke.Pathfinding/`, `packages/Funke.Pathfinding3D/`, `docs/Pathfinding-Validation.md`. Engine doc: `Github-Docs/Documentation/Engine-Core/Navigation-and-Worlds.md`.
