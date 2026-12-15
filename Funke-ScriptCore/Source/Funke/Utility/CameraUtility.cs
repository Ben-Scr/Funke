using Funke.Physics;

namespace Funke;

/// <summary>Where a projected world point lies relative to the screen.</summary>
public enum ScreenPointStatus
{
    /// <summary>Nothing to project: no screen yet (zero size), a non-finite point, or a camera that cannot project.</summary>
    Unavailable = 0,
    /// <summary>In front of the camera and inside the screen rectangle, edges included.</summary>
    Visible = 1,
    /// <summary>In front of the camera but outside the screen rectangle; the screen point is still valid.</summary>
    OutsideViewport = 2,
    /// <summary>On or behind the camera plane (depth ≤ 0). A perspective screen point is mirrored through the screen center.</summary>
    BehindCamera = 3,
}

public static class CameraUtility
{
    /// <summary>
    /// Pixel size of the screen that screen points refer to (<see cref="Input.MousePosition"/>, touches, screen-space UI):
    /// the Game View in the editor, the window otherwise. Zero while there is no surface; read it again after a resize.
    /// </summary>
    public static Vector2 ScreenSize => new(Application.ScreenWidth, Application.ScreenHeight);

    /// <summary>Screen pixels (origin top-left) to 0..1 of the screen, also top-left; (0, 0) for a zero-sized screen.</summary>
    public static Vector2 ScreenToViewportPoint(Vector2 screenPoint) => ScreenToViewportPoint(screenPoint, ScreenSize);

    public static Vector2 ScreenToViewportPoint(Vector2 screenPoint, Vector2 screenSize)
        => HasArea(screenSize) ? screenPoint / screenSize : Vector2.Zero;

    /// <summary>0..1 of the screen (origin top-left) to screen pixels; (0, 0) for a zero-sized screen.</summary>
    public static Vector2 ViewportToScreenPoint(Vector2 viewportPoint) => ViewportToScreenPoint(viewportPoint, ScreenSize);

    public static Vector2 ViewportToScreenPoint(Vector2 viewportPoint, Vector2 screenSize)
        => HasArea(screenSize) ? viewportPoint * screenSize : Vector2.Zero;

    internal static bool HasArea(Vector2 size) => size.X > 0 && size.Y > 0 && float.IsFinite(size.X) && float.IsFinite(size.Y);

    internal static ScreenPointStatus Classify(Vector2 screenPoint, float depth, Vector2 screenSize)
    {
        if (!HasArea(screenSize) || !float.IsFinite(screenPoint.X) || !float.IsFinite(screenPoint.Y) || !float.IsFinite(depth))
            return ScreenPointStatus.Unavailable;
        if (depth <= 0) return ScreenPointStatus.BehindCamera;
        bool inside = screenPoint.X >= 0 && screenPoint.Y >= 0 && screenPoint.X <= screenSize.X && screenPoint.Y <= screenSize.Y;
        return inside ? ScreenPointStatus.Visible : ScreenPointStatus.OutsideViewport;
    }

    public static Vector2 GetWorldMousePosition2D()
    {
        Camera2D? mainCamera = Camera2D.AtScreenPoint(Input.MousePosition);

        if (mainCamera == null) throw new NullReferenceException("No 2D camera at the pointer");

        return mainCamera.ScreenToWorld(Input.MousePosition);
    }
    public static Vector2 GetWorldMousePosition2D(Camera2D camera)
    {
        if (camera == null) throw new NullReferenceException("Camera 2D doesn't exist");

        return camera.ScreenToWorld(Input.MousePosition);
    }

    /// <summary>Closest non-trigger collider within 1000 units from the near plane; throws without a main camera or hit.</summary>
    public static Vector3 GetWorldMousePosition3D()
    {
        if (!TryPickMouse3D(out RaycastHit3D hit)) throw new InvalidOperationException("No 3D collider under the mouse or no main 3D camera.");
        return hit.Point;
    }

    /// <summary>Closest non-trigger collider, within 1000 units from the near plane; throws when nothing is hit.</summary>
    public static Vector3 GetWorldMousePosition3D(Camera3D camera)
    {
        ArgumentNullException.ThrowIfNull(camera);
        if (!TryPickMouse3D(camera, out RaycastHit3D hit)) throw new InvalidOperationException("No 3D collider under the mouse.");
        return hit.Point;
    }

    public static Ray GetMouseRay3D() => GetMouseRay3D(Camera3D.AtScreenPoint(Input.MousePosition) ?? throw new InvalidOperationException("No 3D camera at the pointer."));

    /// <summary>Starts on the near plane; throws if the camera cannot project the mouse position.</summary>
    public static Ray GetMouseRay3D(Camera3D camera)
    {
        ArgumentNullException.ThrowIfNull(camera);
        if (!camera.TryScreenPointToRay(Input.MousePosition, out Ray ray)) throw new InvalidOperationException("Camera cannot project the mouse position.");
        return ray;
    }

    public static bool TryGetMouseWorldPosition3D(Plane plane, out Vector3 point)
        => TryGetMouseWorldPosition3D(Camera3D.AtScreenPoint(Input.MousePosition), plane, out point);

    /// <summary>False without a camera or a forward plane intersection; a hit at the world origin is valid.</summary>
    public static bool TryGetMouseWorldPosition3D(Camera3D? camera, Plane plane, out Vector3 point)
    {
        point = default;
        return camera != null && TryScreenPointToWorld3D(camera, Input.MousePosition, plane, out point);
    }

    public static bool TryScreenPointToWorld3D(Camera3D? camera, Vector2 screenPoint, Plane plane, out Vector3 point)
    {
        point = default;
        if (camera == null || !camera.TryScreenPointToRay(screenPoint, out Ray ray) || !plane.TryRaycast(ray, out float distance)) return false;
        Vector3 candidate = ray.GetPoint(distance);
        if (!Vector3.IsFinite(candidate)) return false;
        point = candidate;
        return true;
    }

    public static bool TryPickMouse3D(out RaycastHit3D hit, float maxDistance = 1000, PhysicsLayer? layers = null, bool includeTriggers = false)
        => TryPickMouse3D(Camera3D.AtScreenPoint(Input.MousePosition), out hit, maxDistance, layers, includeTriggers);

    /// <summary>Play-mode query; distance starts at the near plane, and the mask filters collider body owners.</summary>
    public static bool TryPickMouse3D(Camera3D? camera, out RaycastHit3D hit, float maxDistance = 1000,
        PhysicsLayer? layers = null, bool includeTriggers = false)
    {
        hit = default;
        return camera != null && camera.TryScreenPointToRay(Input.MousePosition, out Ray ray)
            && Physics3D.Raycast(ray, out hit, layers ?? PhysicsLayer.All, maxDistance, includeTriggers);
    }
}
