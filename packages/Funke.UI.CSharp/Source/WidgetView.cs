using System;
using System.Collections.Generic;

namespace Funke.UI.Widgets;

public abstract class WidgetView : IDisposable
{
    private readonly WidgetTree tree = new();
    private bool dirty = true, followUp;
    private bool disposed;

    protected WidgetView(WidgetCanvas canvas) => Canvas = canvas;
    public WidgetCanvas Canvas { get; }

    /// <summary>The sheet every ready-made control in this view restyles its parts with, unless it has its own
    /// (<see cref="WidgetTree.Styles"/>). Setting it rebuilds the view.</summary>
    public StyleSheet? Styles
    {
        get => tree.Styles;
        set { if (tree.Styles == value) return; tree.Styles = value; dirty = true; }
    }

    protected abstract void Build(WidgetTree widgets);
    protected virtual void OnEvent(WidgetEvent input) { }

    protected void Invalidate() => dirty = true;

    protected State<T> CreateState<T>(T initial) => new(initial, Invalidate);

    public void Update()
    {
        ObjectDisposedException.ThrowIf(disposed, this);
        Span<WidgetEvent> events = stackalloc WidgetEvent[32];
        int count;
        do
        {
            count = Canvas.Poll(events);
            for (int i = 0; i < count; ++i)
            {
                OnEvent(events[i]);
                if (disposed) return;
            }
        } while (count == events.Length);

        if (!dirty) return;
        tree.Clear();
        dirty = false;
        try
        {
            Build(tree);
            Canvas.Submit(tree);
        }
        catch
        {
            dirty = true;
            throw;
        }
        // A change made while building shows with one more build; a Build that always changes something stops there.
        if (dirty && followUp) dirty = false;
        followUp = dirty;
    }

    public void Dispose()
    {
        if (disposed) return;
        disposed = true;
        Canvas.Dispose();
    }
}

public sealed class State<T>
{
    private readonly Action invalidate;
    private T value;

    internal State(T initial, Action invalidate)
    {
        value = initial;
        this.invalidate = invalidate;
    }

    public T Value
    {
        get => value;
        set
        {
            if (EqualityComparer<T>.Default.Equals(this.value, value)) return;
            this.value = value;
            invalidate();
        }
    }
}
