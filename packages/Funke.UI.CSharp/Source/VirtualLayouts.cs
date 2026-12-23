using System;
using System.Collections.Generic;

namespace Funke.UI.Widgets;

/// <summary>
/// Grids and wrapping layouts that build only what is in view, for photo galleries, inventories, icon pickers and tag
/// clouds with thousands of entries. Like <see cref="WidgetTree.VirtualList"/>: the viewport is a Scroll widget with
/// its size set (measure it with TryGetBounds and rebuild when it changes), the content a Stack sized for all items,
/// and each visible item a Box at its place that the build callback fills. Pass the Scroll's Value from its Scroll
/// event as the offset and rebuild when the first visible row changes.
/// </summary>
public static class VirtualLayouts
{
    /// <summary>The visible part of a grid: items <see cref="First"/> to <see cref="End"/> (exclusive), the column
    /// count, the cell size after stretching and the content height.</summary>
    public readonly record struct GridRange(uint First, uint End, int Columns, float CellWidth, float CellHeight, float ContentHeight);

    /// <summary>How a grid of <paramref name="count"/> items lays out in a viewport: as many columns of at least
    /// <paramref name="itemWidth"/> as fit (cells stretch to fill the row when <paramref name="stretch"/>), rows of
    /// <paramref name="itemHeight"/>, and which items show at <paramref name="offset"/>.</summary>
    public static GridRange GetGridRange(float viewportWidth, float viewportHeight, float offset, uint count, float itemWidth,
        float itemHeight, float gap = 8, bool stretch = true, uint overscanRows = 2)
    {
        if (!(itemWidth > 0) || !(itemHeight > 0) || gap < 0 || !float.IsFinite(viewportWidth) || !float.IsFinite(viewportHeight))
            throw new ArgumentException("Invalid virtual grid geometry.");
        int columns = Math.Max(1, (int)((Math.Max(0, viewportWidth) + gap) / (itemWidth + gap)));
        float cell = stretch && viewportWidth > 0 ? Math.Max(1, (viewportWidth - gap * (columns - 1)) / columns) : itemWidth;
        uint rows = (uint)((count + columns - 1) / columns);
        float pitch = itemHeight + gap;
        float content = rows == 0 ? 0 : rows * pitch - gap;
        // As in VirtualList: a list that got shorter shows its end, not the empty space after it.
        offset = Math.Clamp(offset, 0, Math.Max(0, content - Math.Max(0, viewportHeight)));
        long firstRow = Math.Max(0, (long)Math.Floor(Math.Max(0, offset) / pitch) - overscanRows);
        long endRow = Math.Min(rows, (long)Math.Ceiling((Math.Max(0, offset) + Math.Max(0, viewportHeight)) / pitch) + overscanRows);
        uint first = (uint)Math.Min(count, firstRow * columns), end = (uint)Math.Min(count, Math.Max(firstRow, endRow) * columns);
        return new GridRange(first, end, columns, cell, itemHeight, content);
    }

    /// <summary>Adds a grid that builds only the visible items: <paramref name="viewport"/> (a Scroll with Width and
    /// Height set), the <paramref name="content"/> Stack and a Box per visible item with the key firstItem + index,
    /// which <paramref name="build"/> fills. Returns the range shown.</summary>
    public static GridRange VirtualGrid(this WidgetTree tree, Widget viewport, ulong content, ulong firstItem, uint count,
        float itemWidth, float itemHeight, float offset, Action<WidgetTree, uint, Widget> build, float gap = 8, bool stretch = true,
        uint overscanRows = 2)
    {
        ArgumentNullException.ThrowIfNull(tree);
        ArgumentNullException.ThrowIfNull(build);
        if (viewport.Type != Kind.Scroll || (viewport.Options & Options.Horizontal) != 0 || firstItem == 0 || count > ulong.MaxValue - firstItem)
            throw new ArgumentException("A virtual grid needs a vertical Scroll viewport and free keys for its items.");
        var range = GetGridRange(viewport.Width - 2 * viewport.Padding, viewport.Height - 2 * viewport.Padding, offset, count, itemWidth,
            itemHeight, gap, stretch, overscanRows);
        tree.Add(viewport);
        if (count == 0) return range;
        tree.Add(new(content, Kind.Stack, viewport.Id) { Height = range.ContentHeight });
        for (uint i = range.First; i < range.End; ++i)
        {
            int column = (int)(i % (uint)range.Columns);
            uint row = i / (uint)range.Columns;
            var cell = new Widget(firstItem + i, Kind.Box, content)
            {
                X = column * (range.CellWidth + gap), Y = row * (itemHeight + gap), Width = range.CellWidth, Height = itemHeight
            };
            build(tree, i, cell);
        }
        return range;
    }

    /// <summary>Lines of a wrapping layout: where each line starts (item index) and its top. Lay it out once for a
    /// width with <see cref="LayoutWrap"/> and reuse it while the items and width stay the same.</summary>
    public sealed class WrapLayout
    {
        internal readonly List<uint> LineStart = [];
        internal readonly List<float> ItemX = [];
        public float Width { get; internal set; }
        public float LineHeight { get; internal set; }
        public float Gap { get; internal set; }
        public uint Count { get; internal set; }
        public int Lines => LineStart.Count;
        public float ContentHeight => Lines == 0 ? 0 : Lines * (LineHeight + Gap) - Gap;
        /// <summary>The line item <paramref name="index"/> is on.</summary>
        public int LineOf(uint index)
        {
            int line = LineStart.BinarySearch(index);
            return line >= 0 ? line : ~line - 1;
        }
    }

    /// <summary>Breaks <paramref name="count"/> items of the given widths into lines of <paramref name="width"/>.</summary>
    public static WrapLayout LayoutWrap(float width, uint count, Func<uint, float> itemWidth, float lineHeight, float gap = 8)
    {
        ArgumentNullException.ThrowIfNull(itemWidth);
        if (!(lineHeight > 0) || gap < 0) throw new ArgumentException("Invalid wrap geometry.");
        var layout = new WrapLayout { Width = width, LineHeight = lineHeight, Gap = gap, Count = count };
        float x = 0;
        for (uint i = 0; i < count; ++i)
        {
            float w = Math.Max(0, itemWidth(i));
            if (i == 0 || (x > 0 && x + w > width)) { layout.LineStart.Add(i); x = 0; }
            layout.ItemX.Add(x);
            x += w + gap;
        }
        return layout;
    }

    /// <summary>Adds a wrapping layout (items left to right, a new line when one does not fit) that builds only the lines
    /// in view, from a <see cref="WrapLayout"/>. Each visible item is a Box with the key firstItem + index and the
    /// width <paramref name="itemWidth"/> gives.</summary>
    public static void VirtualWrap(this WidgetTree tree, Widget viewport, ulong content, ulong firstItem, WrapLayout layout,
        Func<uint, float> itemWidth, float offset, Action<WidgetTree, uint, Widget> build, int overscanLines = 2)
    {
        ArgumentNullException.ThrowIfNull(tree);
        ArgumentNullException.ThrowIfNull(layout);
        ArgumentNullException.ThrowIfNull(build);
        if (viewport.Type != Kind.Scroll || firstItem == 0 || layout.Count > ulong.MaxValue - firstItem)
            throw new ArgumentException("A virtual wrap layout needs a Scroll viewport and free keys for its items.");
        tree.Add(viewport);
        if (layout.Count == 0) return;
        tree.Add(new(content, Kind.Stack, viewport.Id) { Height = layout.ContentHeight });
        float pitch = layout.LineHeight + layout.Gap;
        offset = Math.Clamp(offset, 0, Math.Max(0, layout.ContentHeight - Math.Max(0, viewport.Height - 2 * viewport.Padding)));
        int firstLine = Math.Max(0, (int)(Math.Max(0, offset) / pitch) - overscanLines);
        int endLine = Math.Min(layout.Lines, (int)Math.Ceiling((Math.Max(0, offset) + viewport.Height) / pitch) + overscanLines);
        for (int line = firstLine; line < endLine; ++line)
        {
            uint start = layout.LineStart[line], end = line + 1 < layout.Lines ? layout.LineStart[line + 1] : layout.Count;
            for (uint i = start; i < end; ++i)
                build(tree, i, new Widget(firstItem + i, Kind.Box, content)
                {
                    X = layout.ItemX[(int)i], Y = line * pitch, Width = itemWidth(i), Height = layout.LineHeight
                });
        }
    }
}
