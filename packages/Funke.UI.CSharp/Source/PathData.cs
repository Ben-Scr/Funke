using System;
using System.Collections.Generic;
using System.Globalization;
using System.Text;

namespace Funke.UI.Widgets;

/// <summary>
/// Builds SVG path data for <see cref="Kind.Path"/> widgets: lines, curves and arcs in canvas units from the widget's
/// top left, plus ready shapes (rounded rectangles, circles, rings and pie slices, smooth curves through points).
/// Pass <c>ToString()</c> as the widget's text.
/// </summary>
public sealed class PathData
{
    private readonly StringBuilder text = new();

    public override string ToString() => text.ToString();
    public bool IsEmpty => text.Length == 0;
    public PathData Clear() { text.Clear(); return this; }

    private PathData Add(char command, params ReadOnlySpan<float> values)
    {
        if (text.Length > 0) text.Append(' ');
        text.Append(command);
        for (int i = 0; i < values.Length; ++i)
        {
            if (i > 0) text.Append(' ');
            float v = float.IsFinite(values[i]) ? values[i] : 0;
            text.Append(MathF.Round(v, 2).ToString("0.##", CultureInfo.InvariantCulture));
        }
        return this;
    }

    public PathData MoveTo(float x, float y) => Add('M', x, y);
    public PathData LineTo(float x, float y) => Add('L', x, y);
    public PathData QuadTo(float cx, float cy, float x, float y) => Add('Q', cx, cy, x, y);
    public PathData CubicTo(float c1x, float c1y, float c2x, float c2y, float x, float y) => Add('C', c1x, c1y, c2x, c2y, x, y);
    /// <summary>An elliptical arc to (x, y), as in SVG: the larger or smaller of the two possible arcs, clockwise or not.</summary>
    public PathData ArcTo(float rx, float ry, float rotation, bool large, bool clockwise, float x, float y) =>
        Add('A', rx, ry, rotation, large ? 1 : 0, clockwise ? 1 : 0, x, y);
    public PathData Close()
    {
        if (text.Length > 0) text.Append(" Z");
        return this;
    }

    /// <summary>Straight lines through the points; Close joins the last back to the first.</summary>
    public PathData Polyline(IEnumerable<(float X, float Y)> points, bool close = false)
    {
        ArgumentNullException.ThrowIfNull(points);
        bool started = false;
        foreach (var (x, y) in points)
        {
            if (!started) MoveTo(x, y);
            else LineTo(x, y);
            started = true;
        }
        return close && started ? Close() : this;
    }

    /// <summary>A smooth curve through every point (Catmull-Rom as cubic curves). Tension 0 is straight lines,
    /// 1 the full curve. Vertical overshoot between points is limited, so a chart line stays within its values.</summary>
    public PathData Smooth(IReadOnlyList<(float X, float Y)> points, float tension = 1)
    {
        ArgumentNullException.ThrowIfNull(points);
        if (points.Count == 0) return this;
        MoveTo(points[0].X, points[0].Y);
        float t = Math.Clamp(tension, 0, 1) / 6;
        for (int i = 0; i + 1 < points.Count; ++i)
        {
            var p0 = points[Math.Max(0, i - 1)];
            var p1 = points[i];
            var p2 = points[i + 1];
            var p3 = points[Math.Min(points.Count - 1, i + 2)];
            float lo = Math.Min(p1.Y, p2.Y), hi = Math.Max(p1.Y, p2.Y);
            float c1y = p1.Y + (p2.Y - p0.Y) * t, c2y = p2.Y - (p3.Y - p1.Y) * t;
            // Flat at local peaks and valleys, so the curve does not swing past them.
            if ((p1.Y - p0.Y) * (p2.Y - p1.Y) <= 0) c1y = p1.Y;
            if ((p2.Y - p1.Y) * (p3.Y - p2.Y) <= 0) c2y = p2.Y;
            CubicTo(p1.X + (p2.X - p0.X) * t, Math.Clamp(c1y, lo, hi), p2.X - (p3.X - p1.X) * t, Math.Clamp(c2y, lo, hi), p2.X, p2.Y);
        }
        return this;
    }

    /// <summary>A rectangle, with rounded corners when radius is positive.</summary>
    public PathData Rectangle(float x, float y, float width, float height, float radius = 0)
    {
        float r = Math.Clamp(radius, 0, Math.Min(width, height) / 2);
        if (r <= 0) return MoveTo(x, y).LineTo(x + width, y).LineTo(x + width, y + height).LineTo(x, y + height).Close();
        return MoveTo(x + r, y).LineTo(x + width - r, y).ArcTo(r, r, 0, false, true, x + width, y + r)
            .LineTo(x + width, y + height - r).ArcTo(r, r, 0, false, true, x + width - r, y + height)
            .LineTo(x + r, y + height).ArcTo(r, r, 0, false, true, x, y + height - r)
            .LineTo(x, y + r).ArcTo(r, r, 0, false, true, x + r, y).Close();
    }

    public PathData Circle(float cx, float cy, float radius) => Ellipse(cx, cy, radius, radius);

    public PathData Ellipse(float cx, float cy, float rx, float ry) =>
        // Quarters: rounded numbers would shift the center of half circles by up to a pixel.
        MoveTo(cx + rx, cy).ArcTo(rx, ry, 0, false, true, cx, cy + ry).ArcTo(rx, ry, 0, false, true, cx - rx, cy)
            .ArcTo(rx, ry, 0, false, true, cx, cy - ry).ArcTo(rx, ry, 0, false, true, cx + rx, cy).Close();

    /// <summary>An arc of a circle as an open line, from startDegrees clockwise by sweepDegrees (0 points right,
    /// 90 down). Stroke it for gauges and progress rings.</summary>
    public PathData Arc(float cx, float cy, float radius, float startDegrees, float sweepDegrees)
    {
        var (x, y) = Polar(cx, cy, radius, startDegrees);
        MoveTo(x, y);
        return ArcPieces(cx, cy, radius, startDegrees, sweepDegrees);
    }

    /// <summary>A band between two radii from startDegrees clockwise by sweepDegrees: a donut slice, or a whole ring.
    /// An inner radius of zero makes a pie slice.</summary>
    public PathData Ring(float cx, float cy, float outer, float inner, float startDegrees, float sweepDegrees)
    {
        float sweep = Math.Clamp(sweepDegrees, -360, 360);
        if (MathF.Abs(sweep) >= 359.99f)
        {
            // A full ring: two circles, the inner one wound the other way so it stays a hole.
            Circle(cx, cy, outer);
            if (inner > 0) MoveTo(cx + inner, cy).ArcTo(inner, inner, 0, false, false, cx - inner, cy).ArcTo(inner, inner, 0, false, false, cx + inner, cy).Close();
            return this;
        }
        var (ox, oy) = Polar(cx, cy, outer, startDegrees);
        MoveTo(ox, oy);
        ArcPieces(cx, cy, outer, startDegrees, sweep);
        if (inner > 0)
        {
            var (ix, iy) = Polar(cx, cy, inner, startDegrees + sweep);
            LineTo(ix, iy);
            ArcPieces(cx, cy, inner, startDegrees + sweep, -sweep);
        }
        else LineTo(cx, cy);
        return Close();
    }

    // Arcs of at most 90 degrees each: the large-arc flag is never ambiguous, and the rounded numbers of a piece near
    // 180 degrees would move its center, so a dial would wobble around the half.
    private PathData ArcPieces(float cx, float cy, float radius, float start, float sweep)
    {
        int pieces = Math.Max(1, (int)MathF.Ceiling(MathF.Abs(sweep) / 90));
        for (int i = 1; i <= pieces; ++i)
        {
            var (x, y) = Polar(cx, cy, radius, start + sweep * i / pieces);
            ArcTo(radius, radius, 0, false, sweep > 0, x, y);
        }
        return this;
    }

    private static (float X, float Y) Polar(float cx, float cy, float radius, float degrees)
    {
        float a = degrees * MathF.PI / 180;
        return (cx + radius * MathF.Cos(a), cy + radius * MathF.Sin(a));
    }
}

/// <summary>
/// Extra colors for a gradient between a widget's Background (at 0) and BackgroundEnd (at 1). Pass the result as the
/// widget's hint: <c>tree.Add(widget, "", "", Gradient.Stops((.5f, 0xff8800ff)))</c>. Works for boxes and paths,
/// linear, radial or conic.
/// </summary>
public static class Gradient
{
    public static string Stops(params ReadOnlySpan<(float At, uint Color)> stops)
    {
        var text = new System.Text.StringBuilder();
        foreach (var (at, color) in stops)
        {
            if (text.Length > 0) text.Append(", ");
            text.Append(Math.Clamp(at, 0, 1).ToString("0.###", System.Globalization.CultureInfo.InvariantCulture)).Append(" #").Append(color.ToString("x8"));
        }
        return text.ToString();
    }
}
