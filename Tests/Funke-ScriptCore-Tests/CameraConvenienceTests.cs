using System;
using System.Runtime.InteropServices;
using Funke;
using Funke.Interop;
using Xunit;
using SN = System.Numerics;

namespace FunkeScriptCoreTests;

// The fake bindings reproduce Camera3DComponent::WorldToScreenPoint / ScreenPointToRay and Camera2DComponent::ScreenToWorld
// independently (System.Numerics), so the C# layer is checked against the native conventions, not against itself.
[Collection(NativeCallbacksCollection.Name)]
public unsafe class CameraConvenienceTests : IDisposable
{
    private const ulong k_Camera = 94001;
    private readonly NativeBindingsStruct m_Previous;

    private static int s_ScreenW, s_ScreenH;
    private static SN.Vector3 s_Position;
    private static SN.Quaternion s_Rotation;
    private static bool s_Orthographic;
    private static float s_Fov, s_OrthoSize, s_Near;
    private static SN.Vector2 s_Position2D;
    private static float s_Rotation2D, s_OrthoSize2D, s_Zoom2D;

    public CameraConvenienceTests()
    {
        m_Previous = NativeCallbacks.Bindings;
        var b = m_Previous;
        b.Entity_HasComponent = &Has;
        b.Entity_HasComponentByTypeId = &HasId;
        b.Entity_IsValid = &Valid;
        b.Component_GetTypeId = &TypeId;
        b.Application_GetScreenWidth = &ScreenW;
        b.Application_GetScreenHeight = &ScreenH;
        b.Camera3D_GetProjection = &GetProjection;
        b.Camera3D_WorldToScreenPoint = &WorldToScreen;
        b.Camera3D_ScreenPointToRay = &ScreenToRay;
        b.Camera2D_GetViewportWidth = &ViewportW;
        b.Camera2D_GetViewportHeight = &ViewportH;
        b.Camera2D_GetOrthographicSize = &OrthoSize2D;
        b.Camera2D_GetZoom = &Zoom2D;
        b.Camera2D_ScreenToWorld = &ScreenToWorld2D;
        b.Transform2D_GetPosition = &Position2D;
        b.Transform2D_GetRotation = &Rotation2D;
        NativeCallbacks.Bindings = b;

        s_ScreenW = 800; s_ScreenH = 600;
        s_Position = new SN.Vector3(0, 2, 10);
        s_Rotation = SN.Quaternion.Identity;
        s_Orthographic = false;
        s_Fov = 60; s_OrthoSize = 5; s_Near = 0.1f;
        s_Position2D = new SN.Vector2(3, -1);
        s_Rotation2D = 0; s_OrthoSize2D = 5; s_Zoom2D = 1;
    }

    public void Dispose()
    {
        Entity.ClearManagedComponentStore();
        NativeCallbacks.Bindings = m_Previous;
    }

    [UnmanagedCallersOnly] private static int Has(ulong id, byte* name) => 1;
    [UnmanagedCallersOnly] private static int HasId(ulong id, uint type) => 1;
    [UnmanagedCallersOnly] private static int Valid(ulong id) => 1;
    [UnmanagedCallersOnly] private static uint TypeId(byte* name) => 81;
    [UnmanagedCallersOnly] private static int ScreenW() => s_ScreenW;
    [UnmanagedCallersOnly] private static int ScreenH() => s_ScreenH;
    [UnmanagedCallersOnly] private static int GetProjection(ulong id) => s_Orthographic ? 1 : 0;
    [UnmanagedCallersOnly] private static float ViewportW(ulong id) => s_ScreenW;
    [UnmanagedCallersOnly] private static float ViewportH(ulong id) => s_ScreenH;
    [UnmanagedCallersOnly] private static float OrthoSize2D(ulong id) => s_OrthoSize2D;
    [UnmanagedCallersOnly] private static float Zoom2D(ulong id) => s_Zoom2D;
    [UnmanagedCallersOnly] private static float Rotation2D(ulong id) => s_Rotation2D;
    [UnmanagedCallersOnly] private static int Position2D(ulong id, float* x, float* y) { *x = s_Position2D.X; *y = s_Position2D.Y; return 1; }

    private static float HalfHeightAtUnitDepth => s_Orthographic ? s_OrthoSize : MathF.Tan(s_Fov * MathF.PI / 360f);
    private static float Aspect => (float)s_ScreenW / s_ScreenH;

    [UnmanagedCallersOnly]
    private static int WorldToScreen(ulong id, float x, float y, float z, float* values, int count)
    {
        if (s_ScreenW <= 0 || s_ScreenH <= 0) return 0;
        SN.Vector3 view = SN.Vector3.Transform(new SN.Vector3(x, y, z) - s_Position, SN.Quaternion.Conjugate(s_Rotation));
        float depth = -view.Z;
        float w = s_Orthographic ? 1f : depth;
        if (MathF.Abs(w) < 1e-6f) { values[0] = 0; values[1] = 0; values[2] = depth; return 0; }
        float ndcX = view.X / (w * HalfHeightAtUnitDepth * Aspect);
        float ndcY = view.Y / (w * HalfHeightAtUnitDepth);
        values[0] = (ndcX + 1f) * 0.5f * s_ScreenW;
        values[1] = (1f - ndcY) * 0.5f * s_ScreenH;
        values[2] = depth;
        return depth > 0 ? 1 : 0;
    }

    [UnmanagedCallersOnly]
    private static int ScreenToRay(ulong id, float sx, float sy, float* values, int count)
    {
        if (s_ScreenW <= 0 || s_ScreenH <= 0) return 0;
        float ndcX = sx / s_ScreenW * 2f - 1f;
        float ndcY = 1f - sy / s_ScreenH * 2f;
        SN.Vector3 nearView, direction;
        if (s_Orthographic)
        {
            nearView = new SN.Vector3(ndcX * s_OrthoSize * Aspect, ndcY * s_OrthoSize, -s_Near);
            direction = -SN.Vector3.UnitZ;
        }
        else
        {
            SN.Vector3 unit = new(ndcX * HalfHeightAtUnitDepth * Aspect, ndcY * HalfHeightAtUnitDepth, -1f);
            nearView = unit * s_Near;
            direction = SN.Vector3.Normalize(unit);
        }
        SN.Vector3 origin = s_Position + SN.Vector3.Transform(nearView, s_Rotation);
        SN.Vector3 dir = SN.Vector3.Transform(direction, s_Rotation);
        values[0] = origin.X; values[1] = origin.Y; values[2] = origin.Z;
        values[3] = dir.X; values[4] = dir.Y; values[5] = dir.Z;
        return 1;
    }

    [UnmanagedCallersOnly]
    private static void ScreenToWorld2D(ulong id, float sx, float sy, float* outX, float* outY)
    {
        float halfH = s_OrthoSize2D * s_Zoom2D;
        var local = new SN.Vector2((sx / s_ScreenW * 2f - 1f) * halfH * Aspect, (1f - sy / s_ScreenH * 2f) * halfH);
        var world = s_Position2D + SN.Vector2.Transform(local, SN.Matrix3x2.CreateRotation(s_Rotation2D));
        *outX = world.X; *outY = world.Y;
    }

    [UnmanagedCallersOnly]
    private static int ExchangeOutput(ulong id, int dimension, int write, float* values, int count)
    {
        if (count != 11 || id != k_Camera || (dimension != 2 && dimension != 3)) return 0;
        if (write != 0)
            return values[0] == 1 && values[1] == 1 && values[2] == -7 && values[3] == .5f
                && values[4] == 0 && values[5] == .5f && values[6] == 1 ? 1 : 0;
        values[0] = 1; values[1] = 1; values[2] = -7;
        values[3] = .5f; values[4] = 0; values[5] = .5f; values[6] = 1;
        values[7] = s_ScreenW; values[8] = 0; values[9] = s_ScreenW; values[10] = s_ScreenH;
        return 1;
    }

    [Fact]
    public void CameraOutputUsesGameCoordinatesAndRejectsMouseInputInOtherViews()
    {
        NativeCallbacks.Bindings.Camera_ExchangeOutput = &ExchangeOutput;
        Camera2D two = Camera2D;
        Camera3D three = Camera;
        CameraOutput right = new(CameraTarget.Screen, .5f, 0, .5f, 1, -7, CameraClear.Transparent);
        two.Output = right;
        three.Output = right;
        Assert.Equal(right, two.Output);
        Assert.Equal(right, three.Output);
        Assert.Throws<ArgumentOutOfRangeException>(() => two.Output = right with { Width = 2 });
        Vector2 center = new(1200, 300);
        Near(new Vector2(.5f, .5f), two.ScreenToViewportPoint(center));
        Near(center, three.ViewportToScreenPoint(new(.5f, .5f)));
        Near(center, two.WorldToScreen(new Vector2(3, -1)));
        Assert.True(two.PixelRect.Contains(new Vector2(800, 0)));
        Assert.False(two.PixelRect.Contains(new Vector2(1600, 0)));
        Assert.False(two.TryScreenToWorldPoint(new Vector2(799, 200), out _));
        Assert.False(three.TryScreenPointToRay(new Vector2(100, 300), out _));
        s_ScreenW = 400;
        Near(new Vector2(600, 300), two.WorldToScreen(new Vector2(3, -1)));
    }

    private static Camera3D Camera => new Entity(k_Camera).GetComponent<Camera3D>()!;
    private static Camera2D Camera2D => new Entity(k_Camera).GetComponent<Camera2D>()!;
    private static void Near(Vector3 expected, Vector3 actual, float tolerance = 1e-3f)
        => Assert.True(Vector3.Distance(expected, actual) <= tolerance, $"expected {expected}, got {actual}");
    private static void Near(Vector2 expected, Vector2 actual, float tolerance = 1e-3f)
        => Assert.True(Vector2.Distance(expected, actual) <= tolerance, $"expected {expected}, got {actual}");

    [Fact]
    public void ViewportPointsAreScreenFractionsFromTheTopLeft()
    {
        Near(new Vector2(0.25f, 0.75f), CameraUtility.ScreenToViewportPoint(new Vector2(200, 450)));
        Near(new Vector2(200, 450), CameraUtility.ViewportToScreenPoint(new Vector2(0.25f, 0.75f)));
        Near(new Vector2(0.5f, 0.5f), Camera.ScreenToViewportPoint(new Vector2(400, 300)));
        Near(new Vector2(800, 0), Camera2D.ViewportToScreenPoint(new Vector2(1, 0)));
        Assert.Equal(Vector2.Zero, CameraUtility.ScreenToViewportPoint(new Vector2(5, 5), new Vector2(0, 600)));
        Assert.Equal(Vector2.Zero, CameraUtility.ViewportToScreenPoint(new Vector2(0.5f, 0.5f), new Vector2(float.NaN, 600)));
    }

    [Fact]
    public void PerspectiveTellsVisibleFromOutsideFromBehind()
    {
        Assert.True(Camera.TryWorldToScreenPoint(new Vector3(0, 2, 0), out Vector3 center, out ScreenPointStatus status));
        Assert.Equal(ScreenPointStatus.Visible, status);
        Near(new Vector3(400, 300, 10), center);

        // Far to the right but in front: a valid screen point beyond the right edge.
        Assert.True(Camera.TryWorldToScreenPoint(new Vector3(40, 2, 0), out Vector3 right, out status));
        Assert.Equal(ScreenPointStatus.OutsideViewport, status);
        Assert.True(right.X > 800 && right.Z > 0);

        // Behind the camera: false, mirrored raw projection with negative depth.
        Assert.False(Camera.TryWorldToScreenPoint(new Vector3(1, 2, 20), out Vector3 behind, out status));
        Assert.Equal(ScreenPointStatus.BehindCamera, status);
        Assert.True(behind.Z < 0 && behind.X < 400);

        // On the camera plane counts as behind, not as unavailable.
        Assert.False(Camera.TryWorldToScreenPoint(new Vector3(3, 2, 10), out _, out status));
        Assert.Equal(ScreenPointStatus.BehindCamera, status);

        // Edges are inside.
        var size = new Vector2(800, 600);
        Assert.Equal(ScreenPointStatus.Visible, CameraUtility.Classify(new Vector2(800, 0), 1, size));
        Assert.Equal(ScreenPointStatus.OutsideViewport, CameraUtility.Classify(new Vector2(800.01f, 0), 1, size));
    }

    [Fact]
    public void OrthographicClassifiesWithoutMirroring()
    {
        s_Orthographic = true;
        Assert.True(Camera.TryWorldToScreenPoint(new Vector3(5, 2, 0), out Vector3 inside, out ScreenPointStatus status));
        Assert.Equal(ScreenPointStatus.Visible, status);
        // Half width at 4:3 is 6.67 world units: x = 5 sits at 0.75 of the half width.
        Near(new Vector3(400 + 0.75f * 400, 300, 10), inside);

        Assert.True(Camera.TryWorldToScreenPoint(new Vector3(0, 8, 0), out Vector3 above, out status));
        Assert.Equal(ScreenPointStatus.OutsideViewport, status);
        Assert.True(above.Y < 0);

        Assert.False(Camera.TryWorldToScreenPoint(new Vector3(5, 2, 12), out Vector3 behind, out status));
        Assert.Equal(ScreenPointStatus.BehindCamera, status);
        Near(new Vector3(700, 300, -2), behind);
    }

    [Fact]
    public void ResizeChangesTheProjectionWithoutCaching()
    {
        // 5 units right at depth 10 (tan 30° * 10 = 5.77 half height): outside at 3:4, inside at 16:9.
        var point = new Vector3(5, 2, 0);
        s_ScreenW = 600; s_ScreenH = 800;
        Assert.True(Camera.TryWorldToScreenPoint(point, out Vector3 narrow, out ScreenPointStatus status));
        Assert.Equal(ScreenPointStatus.OutsideViewport, status);

        s_ScreenW = 1600; s_ScreenH = 900;
        Assert.True(Camera.TryWorldToScreenPoint(point, out Vector3 wide, out status));
        Assert.Equal(ScreenPointStatus.Visible, status);
        Assert.NotEqual(narrow.X, wide.X);
        Near(new Vector2(1600, 900), CameraUtility.ScreenSize);
        Near(new Vector2(0.5f, 0.5f), Camera.ScreenToViewportPoint(new Vector2(800, 450)));

        // The round trip stays exact at the new size.
        Near(point, Camera.ScreenToWorldPoint(wide));
    }

    [Fact]
    public void ScreenToWorldPointUsesViewAxisDepthAndRoundTrips()
    {
        s_Position = new SN.Vector3(4, 3, -2);
        s_Rotation = SN.Quaternion.CreateFromYawPitchRoll(0.7f, -0.3f, 0.2f);
        var samples = new[] { new Vector3(4.5f, 2, -9), new Vector3(1, 3.5f, -6), new Vector3(9, 0, -12) };
        foreach (bool orthographic in new[] { false, true })
        {
            s_Orthographic = orthographic;
            foreach (Vector3 world in samples)
            {
                Assert.True(Camera.TryWorldToScreenPoint(world, out Vector3 screen, out _));
                Near(world, Camera.ScreenToWorldPoint(screen));
                Assert.True(Camera.TryScreenToWorldPoint(new Vector2(screen.X, screen.Y), screen.Z, out Vector3 back));
                Near(world, back);
            }
        }

        // Depth is along the view axis, not the ray: a corner point at depth 5 projects back with Z = 5.
        s_Orthographic = false;
        Vector3 corner = Camera.ScreenToWorldPoint(new Vector2(0, 0), 5);
        Assert.True(Camera.TryWorldToScreenPoint(corner, out Vector3 cornerScreen));
        Near(new Vector3(0, 0, 5), cornerScreen);
    }

    [Fact]
    public void ScreenToWorldPointRejectsUnsolvableDepthsAndScreens()
    {
        Assert.False(Camera.TryScreenToWorldPoint(new Vector2(10, 10), 0, out _));
        Assert.False(Camera.TryScreenToWorldPoint(new Vector2(10, 10), -3, out _));
        Assert.False(Camera.TryScreenToWorldPoint(new Vector2(10, 10), float.NaN, out _));
        Assert.False(Camera.TryScreenToWorldPoint(new Vector2(float.PositiveInfinity, 10), 3, out _));
        Assert.Throws<ArgumentOutOfRangeException>(() => Camera.ScreenToWorldPoint(new Vector2(10, 10), 0));

        // Orthographic cameras take any finite depth, also behind the camera.
        s_Orthographic = true;
        Assert.True(Camera.TryScreenToWorldPoint(new Vector2(400, 300), -3, out Vector3 behind));
        Near(new Vector3(0, 2, 13), behind);

        s_ScreenW = 0;
        Assert.False(Camera.TryScreenToWorldPoint(new Vector2(10, 10), 3, out _));
        Assert.Throws<InvalidOperationException>(() => Camera.ScreenToWorldPoint(new Vector2(10, 10), 3));
        Assert.False(Camera.TryWorldToScreenPoint(Vector3.Zero, out Vector3 none, out ScreenPointStatus status));
        Assert.Equal(ScreenPointStatus.Unavailable, status);
        Assert.Equal(default, none);
        s_ScreenW = 800;
        Assert.False(Camera.TryWorldToScreenPoint(new Vector3(float.NaN, 0, 0), out _, out status));
        Assert.Equal(ScreenPointStatus.Unavailable, status);
    }

    [Fact]
    public void Camera2DClassifiesAndInvertsThroughTheNativeScreenToWorld()
    {
        s_Rotation2D = 0.4f;
        s_Zoom2D = 1.5f;
        var world = new Vector2(5, 1);
        Assert.True(Camera2D.TryWorldToScreenPoint(world, out Vector2 screen, out ScreenPointStatus status));
        Assert.Equal(ScreenPointStatus.Visible, status);
        Assert.True(Camera2D.TryScreenToWorldPoint(screen, out Vector2 back));
        Near(world, back);
        Near(screen, Camera2D.WorldToScreen(world));

        Assert.True(Camera2D.TryWorldToScreenPoint(new Vector2(60, 0), out _, out status));
        Assert.Equal(ScreenPointStatus.OutsideViewport, status);

        // Resize: same world point, new pixels, still the native inverse.
        s_ScreenW = 1920; s_ScreenH = 1080;
        Assert.True(Camera2D.TryWorldToScreenPoint(world, out Vector2 resized));
        Assert.NotEqual(screen, resized);
        Assert.True(Camera2D.TryScreenToWorldPoint(resized, out back));
        Near(world, back);

        s_ScreenH = 0;
        Assert.False(Camera2D.TryWorldToScreenPoint(world, out Vector2 none, out status));
        Assert.Equal(ScreenPointStatus.Unavailable, status);
        Assert.Equal(Vector2.Zero, none);
        Assert.False(Camera2D.TryScreenToWorldPoint(new Vector2(1, 1), out _));
    }
}

public class RectTransformMappingTests
{
    // C# port of UILayoutSystem's ResolveRect (no Fill axes) to check the inverse against the forward layout.
    private static (RectTransformUtility.UIRectFrame Frame, Vector2 Pivot) Resolve(RectTransformUtility.UIRectFrame parent,
        Vector2 anchorMin, Vector2 anchorMax, Vector2 pivot, Vector2 anchoredPosition, Vector2 sizeDelta, Vector2 localScale, float localRotation)
    {
        float rotation = parent.Rotation + localRotation;
        Vector2 scale = parent.Scale * localScale;
        Vector2 anchorCenter = parent.Min + parent.Size * ((anchorMin + anchorMax) * 0.5f);
        Vector2 pivotWorld = anchorCenter + anchoredPosition * parent.Scale;
        float c = MathF.Cos(parent.Rotation), s = MathF.Sin(parent.Rotation);
        Vector2 d = pivotWorld - parent.Pivot;
        pivotWorld = parent.Pivot + new Vector2(c * d.X - s * d.Y, s * d.X + c * d.Y);
        Vector2 size = sizeDelta * scale;
        Vector2 min = pivotWorld - size * pivot;
        return (new RectTransformUtility.UIRectFrame(min, size, pivotWorld, rotation, scale), pivotWorld);
    }

    private static void Near(Vector2 expected, Vector2 actual)
        => Assert.True(Vector2.Distance(expected, actual) <= 1e-3f, $"expected {expected}, got {actual}");

    private static readonly Vector2 k_Screen = new(1280, 720);

    // Root parent as the layout gives it: the safe area with a 0.5 canvas scale (1920x1080 reference on 1280x720 is 0.667;
    // any scale works for the inverse).
    private static readonly RectTransformUtility.UIRectFrame k_Root = new(new Vector2(-640, -360), new Vector2(1280, 720), Vector2.Zero, 0, new Vector2(0.5f, 0.5f));

    [Fact]
    public void ScreenToUISpaceIsCenteredAndYUp()
    {
        Near(new Vector2(-640, 360), RectTransformUtility.ScreenToUISpace(Vector2.Zero, k_Screen));
        Near(new Vector2(0, 0), RectTransformUtility.ScreenToUISpace(new Vector2(640, 360), k_Screen));
        Near(new Vector2(640, -360), RectTransformUtility.ScreenToUISpace(k_Screen, k_Screen));
    }

    [Fact]
    public void AnchoredPositionPutsThePivotOnTheScreenPointUnderScaledRotatedParents()
    {
        // Canvas root (scaled) > rotated, scaled panel anchored top-right > marker anchored bottom-left.
        var (panel, _) = Resolve(k_Root, new Vector2(1, 1), new Vector2(1, 1), new Vector2(1, 1), new Vector2(-40, -30),
            new Vector2(600, 400), new Vector2(1.5f, 0.8f), 0.5f);
        Vector2 target = RectTransformUtility.ScreenToUISpace(new Vector2(900, 200), k_Screen);
        var anchorMin = new Vector2(0, 0);
        var anchorMax = new Vector2(0.2f, 0.4f);

        Assert.True(RectTransformUtility.TryUIToAnchoredPosition(target, panel, anchorMin, anchorMax, out Vector2 ap));
        var (_, markerPivot) = Resolve(panel, anchorMin, anchorMax, new Vector2(0.3f, 0.7f), ap, new Vector2(50, 50), Vector2.One, 0.2f);
        Near(target, markerPivot);

        // Roots map against the safe area and canvas scale.
        Assert.True(RectTransformUtility.TryUIToAnchoredPosition(target, k_Root, new Vector2(0.5f, 0.5f), new Vector2(0.5f, 0.5f), out ap));
        Near(target / 0.5f, ap);
    }

    [Fact]
    public void LocalPointRemovesTheRectsOwnRotationAndScale()
    {
        var pivot = new Vector2(0.25f, 0.75f);
        var sizeDelta = new Vector2(200, 100);
        var (rect, pivotWorld) = Resolve(k_Root, new Vector2(0.5f, 0.5f), new Vector2(0.5f, 0.5f), pivot, new Vector2(120, -80),
            sizeDelta, new Vector2(2, 3), 0.6f);

        Assert.True(RectTransformUtility.TryUIToLocal(pivotWorld, rect, out Vector2 atPivot));
        Near(Vector2.Zero, atPivot);

        // The rect's top-right corner, rotated with the rect, is SizeDelta * (1 - Pivot) in local space.
        Vector2 cornerLocal = sizeDelta * (Vector2.One - pivot);
        Vector2 scaled = cornerLocal * rect.Scale;
        float c = MathF.Cos(rect.Rotation), s = MathF.Sin(rect.Rotation);
        Vector2 cornerUI = pivotWorld + new Vector2(c * scaled.X - s * scaled.Y, s * scaled.X + c * scaled.Y);
        Assert.True(RectTransformUtility.TryUIToLocal(cornerUI, rect, out Vector2 corner));
        Near(cornerLocal, corner);
    }

    [Fact]
    public void ZeroScaleIsUnsolvable()
    {
        var flat = k_Root with { Scale = new Vector2(0, 1) };
        Assert.False(RectTransformUtility.TryUIToAnchoredPosition(Vector2.Zero, flat, Vector2.Zero, Vector2.One, out Vector2 ap));
        Assert.Equal(Vector2.Zero, ap);
        Assert.False(RectTransformUtility.TryUIToLocal(Vector2.Zero, flat, out _));
    }
}
