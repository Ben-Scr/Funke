using System;
using System.IO;
using System.Linq;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Text.Json.Nodes;
using Funke;
using Funke.Components;
using Funke.Native;
using Xunit;

namespace FunkeScriptCoreTests;

/// <summary>
/// Checks every Funke.Native mirror against the native field contract that the engine suite pins in
/// Tests/Fixtures/ComponentLayouts (regenerate there with FUNKE_UPDATE_COMPONENT_LAYOUT_FIXTURES=1).
/// </summary>
public class NativeComponentMirrorTests
{
    private static string FixtureDirectory([CallerFilePath] string source = "")
        => Path.Combine(Path.GetDirectoryName(source)!, "..", "Fixtures", "ComponentLayouts");

    private static string Contract(string nativeName)
    {
        // Fixtures omit the total native size (it varies per standard library); the prefix bound is all validation needs.
        var node = JsonNode.Parse(File.ReadAllText(Path.Combine(FixtureDirectory(), nativeName + ".json")))!.AsObject();
        node["size"] = node["managedSize"]!.GetValue<int>();
        return node.ToJsonString();
    }

    [Fact]
    public void Every_mirror_matches_its_native_field_contract()
    {
        foreach ((Type type, string nativeName) in ComponentTypes.BuiltInMirrors)
        {
            var error = Record.Exception(() => ComponentTypes.ValidateLayoutContract(type, nativeName, Contract(nativeName)));
            Assert.True(error == null, $"{type.Name}: {error?.Message}");
        }
    }

    [Fact]
    public void Every_layout_fixture_has_a_registered_mirror()
    {
        var fixtures = Directory.GetFiles(FixtureDirectory(), "*.json").Select(Path.GetFileNameWithoutExtension).OrderBy(n => n);
        Assert.Equal(fixtures, ComponentTypes.BuiltInMirrors.Values.OrderBy(n => n));
    }

    [Fact]
    public void Mirror_defaults_match_the_native_component_defaults()
    {
        var transform = new NativeTransform3D();
        Assert.Equal(new Vector3(1f, 1f, 1f), transform.Scale);
        Assert.Equal(new Vector3(1f, 0f, 0f), transform.Right);
        Assert.Equal(new Vector3(0f, 0f, -1f), transform.Forward);
        Assert.Equal(60f, new NativeCamera3D().FieldOfView);
        var camera = new NativeCamera3D();
        Assert.Equal(new CameraOutput(), camera.Output);
        var output = new CameraOutput(CameraTarget.Screen, .5f, 0, .5f, 1, 2, CameraClear.Transparent);
        camera.Output = output;
        Assert.Equal(output, camera.Output);
        Assert.Equal(10f, new NativePointLight().Range);
        Assert.Equal(1UL, new NativePhysicsLayer().Mask);
        Assert.Equal(1f, new NativeAnimator().Speed);
        Assert.Equal(new Vector2(100f, 100f), new NativeRectTransform().SizeDelta);
        Assert.Equal(TextureFilter.Bilinear, new NativeImage().FilterMode);
        Assert.Equal(PrimitiveMesh.Cube, new NativeMeshRenderer().Mesh);
    }

    [Fact]
    public void Transform3D_world_helpers_read_the_engine_matrix()
    {
        var transform = new NativeTransform3D();
        // Column-major world matrix: scale 2 on X, translation (1, 2, 3).
        float[] world = { 2, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 1, 2, 3, 1 };
        // The world matrix follows Position, Rotation and Scale (3 x 12 bytes), as in the native contract.
        ref byte start = ref Unsafe.As<NativeTransform3D, byte>(ref transform);
        MemoryMarshal.Cast<float, byte>(world).CopyTo(MemoryMarshal.CreateSpan(ref Unsafe.Add(ref start, 36), 64));
        Assert.Equal(new Vector3(1f, 2f, 3f), transform.WorldPosition);
        Assert.Equal(new Vector3(2f, 1f, 1f), transform.LossyScale);
        Assert.Equal(new Vector3(3f, 3f, 4f), transform.TransformPoint(new Vector3(1f, 1f, 1f)));
        Assert.Equal(new Vector3(2f, 0f, 0f), transform.TransformDirection(new Vector3(1f, 0f, 0f)));
        Span<float> copy = stackalloc float[16];
        transform.GetWorldMatrix(copy);
        Assert.Equal(world, copy.ToArray());
    }
}
