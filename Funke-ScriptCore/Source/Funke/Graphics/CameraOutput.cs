namespace Funke;

/// <summary>Automatic keeps the main-camera path until any enabled camera requests an explicit output.</summary>
public enum CameraTarget { Automatic, Screen, Texture }

/// <summary>Background starts with the camera color or sky. Transparent lets earlier views show through.</summary>
public enum CameraClear { Background, Transparent }

/// <summary>Normalized top-left rectangle. Lower orders draw first. Texture outputs are accessible from native GameViews.</summary>
public readonly record struct CameraOutput(CameraTarget Target, float X = 0, float Y = 0, float Width = 1, float Height = 1,
    int Order = 0, CameraClear Clear = CameraClear.Background)
{
    public CameraOutput() : this(CameraTarget.Automatic) { }
}

/// <summary>Game-surface pixels for a screen camera, local pixels for an offscreen camera.</summary>
public readonly record struct CameraPixelRect(Vector2 Origin, Vector2 Size)
{
    public bool Contains(Vector2 point) => point.X >= Origin.X && point.Y >= Origin.Y
        && point.X < Origin.X + Size.X && point.Y < Origin.Y + Size.Y;

    internal Vector2 ToViewport(Vector2 point) => CameraUtility.ScreenToViewportPoint(point - Origin, Size);
    internal Vector2 ToScreen(Vector2 point) => CameraUtility.HasArea(Size) ? Origin + point * Size : Vector2.Zero;
}
