using System;
using System.Reflection;
using Funke;
using Funke.Native;
using Xunit;

namespace FunkeScriptCoreTests;

/// <summary>
/// World and local writes through the zero-copy Transform 2D view under a parent. The row is set up and
/// re-propagated with the same composition as TransformHierarchySystem.cpp (ProcessSubtree).
/// </summary>
public class NativeTransform2DParentTests
{
    private readonly record struct Pose(Vector2 Position, float RotationRadians, Vector2 Scale);

    private static readonly FieldInfo[] s_Fields = typeof(NativeTransform2D).GetFields(BindingFlags.NonPublic | BindingFlags.Instance);

    private static object Field(string name) => Array.Find(s_Fields, f => f.Name == name)!;

    private static T Get<T>(in NativeTransform2D t, string name) => (T)((FieldInfo)Field(name)).GetValue(t)!;

    private static Vector2 Rotate(Vector2 v, float radians)
    {
        float c = MathF.Cos(radians), s = MathF.Sin(radians);
        return new Vector2(c * v.X - s * v.Y, s * v.X + c * v.Y);
    }

    private static Pose Compose(Pose parent, Pose local) => new(
        parent.Position + Rotate(new Vector2(local.Position.X * parent.Scale.X, local.Position.Y * parent.Scale.Y), parent.RotationRadians),
        parent.RotationRadians + local.RotationRadians,
        new Vector2(parent.Scale.X * local.Scale.X, parent.Scale.Y * local.Scale.Y));

    // A row as the hierarchy pass leaves it: world = parent * local, dirty cleared.
    private static NativeTransform2D Row(Pose parent, Pose local)
    {
        Pose world = Compose(parent, local);
        object boxed = new NativeTransform2D();
        void Set(string name, object value) => ((FieldInfo)Field(name)).SetValue(boxed, value);
        Set("m_Position", world.Position);
        Set("m_RotationRadians", world.RotationRadians);
        Set("m_Scale", world.Scale);
        Set("m_LocalPosition", local.Position);
        Set("m_LocalRotationRadians", local.RotationRadians);
        Set("m_LocalScale", local.Scale);
        Set("m_Dirty", false);
        return (NativeTransform2D)boxed;
    }

    // What the next hierarchy pass makes of the row: world recomputed from the stored local values.
    private static Pose Propagate(Pose parent, in NativeTransform2D t) => Compose(parent,
        new Pose(t.LocalPosition, Get<float>(t, "m_LocalRotationRadians"), t.LocalScale));

    private static void Near(Vector2 expected, Vector2 actual, float tolerance = 1e-4f)
    {
        Assert.True(MathF.Abs(expected.X - actual.X) <= tolerance && MathF.Abs(expected.Y - actual.Y) <= tolerance,
            $"expected {expected}, got {actual}");
    }

    private static readonly Pose s_Translated = new(new Vector2(10f, 0f), 0f, new Vector2(1f, 1f));
    private static readonly Pose s_Rotated = new(new Vector2(-4f, 7f), 0.6f, new Vector2(2f, 0.5f));

    [Fact]
    public void WorldPositionUnderATranslatedParentStaysAfterTheHierarchyPass()
    {
        // The example from the review: parent at x = 10, child moved to world x = 12.
        var row = Row(s_Translated, new Pose(new Vector2(1f, 0f), 0f, new Vector2(1f, 1f)));
        row.Position = new Vector2(12f, 0f);
        Assert.Equal(new Vector2(12f, 0f), row.Position);
        Near(new Vector2(2f, 0f), row.LocalPosition);
        Assert.True(row.Dirty);
        Near(new Vector2(12f, 0f), Propagate(s_Translated, row).Position);
    }

    [Fact]
    public void WorldWritesUnderARotatedScaledParentMatchTheHierarchyPass()
    {
        var row = Row(s_Rotated, new Pose(new Vector2(3f, -1f), 0.25f, new Vector2(1.5f, 2f)));

        row.Position = new Vector2(5f, 9f);
        Near(new Vector2(5f, 9f), Propagate(s_Rotated, row).Position);

        row.Rotation = 90f;
        Assert.Equal(90f, Propagate(s_Rotated, row).RotationRadians * Mathf.Rad2Deg, 3);
        Assert.Equal(90f - 0.6f * Mathf.Rad2Deg, row.LocalRotation, 3);

        row.Scale = new Vector2(3f, 3f);
        Near(new Vector2(3f, 3f), Propagate(s_Rotated, row).Scale);
        Near(new Vector2(1.5f, 6f), row.LocalScale);

        // Position stays where it was put through the rotation and scale writes.
        Near(new Vector2(5f, 9f), Propagate(s_Rotated, row).Position);
        Near(new Vector2(5f, 9f), row.Position);
    }

    [Fact]
    public void LocalWritesUpdateTheWorldValuesBeforeThePass()
    {
        var row = Row(s_Rotated, new Pose(new Vector2(3f, -1f), 0.25f, new Vector2(1.5f, 2f)));
        row.LocalPosition = new Vector2(-2f, 4f);
        row.LocalRotation = 10f;
        row.LocalScale = new Vector2(0.5f, 0.25f);
        Pose expected = Propagate(s_Rotated, row);
        Near(expected.Position, row.Position);
        Near(expected.Scale, row.Scale);
        Assert.Equal(expected.RotationRadians * Mathf.Rad2Deg, row.Rotation, 3);
    }

    [Fact]
    public void RootWritesStayPlainAssignments()
    {
        var root = new NativeTransform2D();
        root.Position = new Vector2(10000.1f, -3.3f);
        root.Rotation = 33.3f;
        root.Scale = new Vector2(0.3f, 7f);
        Assert.Equal(root.Position, root.LocalPosition);
        Assert.Equal(new Vector2(10000.1f, -3.3f), root.LocalPosition);
        Assert.Equal(Get<float>(root, "m_RotationRadians"), Get<float>(root, "m_LocalRotationRadians"));
        Assert.Equal(new Vector2(0.3f, 7f), root.LocalScale);
        root.LocalPosition = new Vector2(1f, 2f);
        Assert.Equal(new Vector2(1f, 2f), root.Position);

        var identityParent = Row(new Pose(Vector2.Zero, 0f, new Vector2(1f, 1f)), new Pose(new Vector2(4f, 5f), 0.1f, new Vector2(2f, 2f)));
        identityParent.Position = new Vector2(6f, 7f);
        Assert.Equal(new Vector2(6f, 7f), identityParent.LocalPosition);
    }

    [Fact]
    public void ZeroLocalScaleAxisCountsTheParentScaleAsOne()
    {
        var row = Row(new Pose(new Vector2(1f, 1f), 0f, new Vector2(2f, 2f)), new Pose(new Vector2(1f, 1f), 0f, new Vector2(0f, 1f)));
        row.Position = new Vector2(5f, 5f);
        // Y keeps the true parent scale of 2; X can no longer see it and stays finite.
        Assert.Equal(2f, row.LocalPosition.Y, 4);
        Assert.True(float.IsFinite(row.LocalPosition.X));
    }
}
