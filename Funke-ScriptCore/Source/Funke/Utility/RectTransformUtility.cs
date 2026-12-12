using Funke.UI;

namespace Funke;

/// <summary>
/// Maps screen points (pixels, origin top-left, as <see cref="Input.MousePosition"/>) and world points into screen-space UI.
/// Results are in unscaled UI units, the units of <see cref="RectTransform.SizeDelta"/> and
/// <see cref="RectTransform.AnchoredPosition"/>, y-up: canvas scaling (project UI scale mode), parent scale and rotation are
/// removed. Parent rects come from the last UI layout pass. World-space canvases are not supported; the Try methods return false.
/// </summary>
public static class RectTransformUtility
{
    public static Vector2 GetMouseLocalPoint(RectTransform rect) => ScreenPointToLocalPointInRectangle(rect, Input.MousePosition);

    /// <summary>Throws <see cref="InvalidOperationException"/> where <see cref="TryScreenPointToLocalPointInRectangle"/> returns false.</summary>
    public static Vector2 ScreenPointToLocalPointInRectangle(RectTransform rect, Vector2 screenPoint)
        => TryScreenPointToLocalPointInRectangle(rect, screenPoint, out Vector2 localPoint)
            ? localPoint
            : throw new InvalidOperationException("The screen point cannot be mapped into this RectTransform (no screen, world-space canvas or zero scale).");

    /// <summary>
    /// The screen point in <paramref name="rect"/>'s local space: origin at its pivot, its own rotation and scale removed, so a
    /// rect sized by SizeDelta covers <c>-SizeDelta * Pivot</c> to <c>SizeDelta * (1 - Pivot)</c>.
    /// </summary>
    public static bool TryScreenPointToLocalPointInRectangle(RectTransform rect, Vector2 screenPoint, out Vector2 localPoint)
    {
        ArgumentNullException.ThrowIfNull(rect);
        localPoint = default;
        Vector2 screenSize = CameraUtility.ScreenSize;
        if (!IsFinite(screenPoint) || !CameraUtility.HasArea(screenSize) || !TryGetLayoutParent(rect, out _)) return false;
        return TryUIToLocal(ScreenToUISpace(screenPoint, screenSize), ReadFrame(rect, screenSize), out localPoint);
    }

    /// <summary>
    /// The <see cref="RectTransform.AnchoredPosition"/> that puts <paramref name="rect"/>'s pivot on the screen point with its
    /// current parent and anchors. Axes with Fill Width/Height and children of layout groups are positioned by the layout instead.
    /// </summary>
    public static bool TryScreenPointToAnchoredPosition(RectTransform rect, Vector2 screenPoint, out Vector2 anchoredPosition)
    {
        ArgumentNullException.ThrowIfNull(rect);
        anchoredPosition = default;
        Vector2 screenSize = CameraUtility.ScreenSize;
        if (!IsFinite(screenPoint) || !CameraUtility.HasArea(screenSize) || !TryGetLayoutParent(rect, out RectTransform? parent)) return false;

        UIRectFrame parentFrame;
        if (parent != null)
            parentFrame = ReadFrame(parent, screenSize);
        else if (!TryGetRootFrame(rect, screenSize, out parentFrame))
            return false;
        return TryUIToAnchoredPosition(ScreenToUISpace(screenPoint, screenSize), parentFrame, rect.AnchorMin, rect.AnchorMax, out anchoredPosition);
    }

    /// <summary>
    /// World point to the <see cref="RectTransform.AnchoredPosition"/> that puts <paramref name="rect"/>'s pivot over it, for
    /// markers and health bars. True when the point is in front of the camera; <paramref name="status"/> tells
    /// <see cref="ScreenPointStatus.Visible"/> from <see cref="ScreenPointStatus.OutsideViewport"/>. False (and a zero position)
    /// for <see cref="ScreenPointStatus.BehindCamera"/>, <see cref="ScreenPointStatus.Unavailable"/> or an unmappable rect.
    /// </summary>
    public static bool TryWorldToAnchoredPosition(Camera3D camera, Vector3 worldPoint, RectTransform rect,
        out Vector2 anchoredPosition, out ScreenPointStatus status)
    {
        ArgumentNullException.ThrowIfNull(camera);
        anchoredPosition = default;
        return camera.TryWorldToScreenPoint(worldPoint, out Vector3 screenPoint, out status)
            && TryScreenPointToAnchoredPosition(rect, new Vector2(screenPoint.X, screenPoint.Y), out anchoredPosition);
    }

    /// <inheritdoc cref="TryWorldToAnchoredPosition(Camera3D, Vector3, RectTransform, out Vector2, out ScreenPointStatus)"/>
    public static bool TryWorldToAnchoredPosition(Camera2D camera, Vector2 worldPoint, RectTransform rect,
        out Vector2 anchoredPosition, out ScreenPointStatus status)
    {
        ArgumentNullException.ThrowIfNull(camera);
        anchoredPosition = default;
        return camera.TryWorldToScreenPoint(worldPoint, out Vector2 screenPoint, out status)
            && TryScreenPointToAnchoredPosition(rect, screenPoint, out anchoredPosition);
    }

    /// <summary>World point in <paramref name="rect"/>'s local space; status and result as in <c>TryWorldToAnchoredPosition</c>.</summary>
    public static bool TryWorldToLocalPointInRectangle(Camera3D camera, Vector3 worldPoint, RectTransform rect,
        out Vector2 localPoint, out ScreenPointStatus status)
    {
        ArgumentNullException.ThrowIfNull(camera);
        localPoint = default;
        return camera.TryWorldToScreenPoint(worldPoint, out Vector3 screenPoint, out status)
            && TryScreenPointToLocalPointInRectangle(rect, new Vector2(screenPoint.X, screenPoint.Y), out localPoint);
    }

    /// <inheritdoc cref="TryWorldToLocalPointInRectangle(Camera3D, Vector3, RectTransform, out Vector2, out ScreenPointStatus)"/>
    public static bool TryWorldToLocalPointInRectangle(Camera2D camera, Vector2 worldPoint, RectTransform rect,
        out Vector2 localPoint, out ScreenPointStatus status)
    {
        ArgumentNullException.ThrowIfNull(camera);
        localPoint = default;
        return camera.TryWorldToScreenPoint(worldPoint, out Vector2 screenPoint, out status)
            && TryScreenPointToLocalPointInRectangle(rect, screenPoint, out localPoint);
    }

    // A resolved rect in UI space: screen pixels, origin at the screen center, y-up. Rotation in radians.
    internal readonly record struct UIRectFrame(Vector2 Min, Vector2 Size, Vector2 Pivot, float Rotation, Vector2 Scale);

    internal static Vector2 ScreenToUISpace(Vector2 screenPoint, Vector2 screenSize)
        => new(screenPoint.X - screenSize.X * 0.5f, screenSize.Y * 0.5f - screenPoint.Y);

    internal static bool TryUIToLocal(Vector2 uiPoint, in UIRectFrame rect, out Vector2 localPoint)
    {
        localPoint = default;
        if (rect.Scale.X == 0 || rect.Scale.Y == 0) return false;
        Vector2 candidate = Rotate(uiPoint - rect.Pivot, -rect.Rotation) / rect.Scale;
        if (!IsFinite(candidate)) return false;
        localPoint = candidate;
        return true;
    }

    // Inverse of UILayoutSystem's ResolveRect: pivot = parentPivot + R(parentRotation) * (anchorCenter + ap * parentScale - parentPivot).
    internal static bool TryUIToAnchoredPosition(Vector2 uiPoint, in UIRectFrame parent, Vector2 anchorMin, Vector2 anchorMax,
        out Vector2 anchoredPosition)
    {
        anchoredPosition = default;
        if (parent.Scale.X == 0 || parent.Scale.Y == 0) return false;
        Vector2 anchorCenter = parent.Min + parent.Size * ((anchorMin + anchorMax) * 0.5f);
        Vector2 unrotated = parent.Pivot + Rotate(uiPoint - parent.Pivot, -parent.Rotation);
        Vector2 candidate = (unrotated - anchorCenter) / parent.Scale;
        if (!IsFinite(candidate)) return false;
        anchoredPosition = candidate;
        return true;
    }

    private static UIRectFrame ReadFrame(RectTransform rect, Vector2 screenSize)
    {
        Vector2 center = ScreenToUISpace(rect.Position, screenSize);
        Vector2 size = rect.Size;
        Vector2 min = center - size * 0.5f;
        return new UIRectFrame(min, size, min + size * rect.Pivot, rect.Rotation * Mathf.Deg2Rad, rect.Scale);
    }

    // UI roots are laid out in the safe area with the canvas scale; read that scale back from the root's resolved scale.
    private static bool TryGetRootFrame(RectTransform rect, Vector2 screenSize, out UIRectFrame frame)
    {
        frame = default;
        Vector2 localScale = rect.LocalScale;
        if (localScale.X == 0 || localScale.Y == 0) return false;
        Vector2 uiScale = rect.Scale / localScale;
        SafeAreaInsets insets = Application.SafeArea;
        Vector2 min = new(-screenSize.X * 0.5f + insets.Left, -screenSize.Y * 0.5f + insets.Bottom);
        Vector2 max = new(screenSize.X * 0.5f - insets.Right, screenSize.Y * 0.5f - insets.Top);
        frame = new UIRectFrame(min, max - min, Vector2.Zero, 0.0f, uiScale);
        return IsFinite(uiScale);
    }

    // The layout parent is the nearest ancestor with a RectTransform (plain entities in between are skipped, as in
    // UILayoutSystem); false inside a world-space canvas, whose rects are not in screen pixels.
    private static bool TryGetLayoutParent(RectTransform rect, out RectTransform? parent)
    {
        parent = null;
        Entity? current = rect.Entity;
        for (int depth = 0; current != null && depth < 1024; ++depth, current = current.Parent)
        {
            if (!current.HasComponent<RectTransform>()) continue;
            if (current.HasComponent<Transform2D>() || current.HasComponent<Transform3D>()) return false;
            if (depth > 0) parent ??= current.GetComponent<RectTransform>();
        }
        return true;
    }

    private static Vector2 Rotate(Vector2 v, float radians)
    {
        if (radians == 0) return v;
        float c = MathF.Cos(radians);
        float s = MathF.Sin(radians);
        return new Vector2(c * v.X - s * v.Y, s * v.X + c * v.Y);
    }

    private static bool IsFinite(Vector2 v) => float.IsFinite(v.X) && float.IsFinite(v.Y);
}
