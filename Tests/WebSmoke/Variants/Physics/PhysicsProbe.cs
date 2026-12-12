using System;
using System.Globalization;
using System.Reflection;
using Funke;
using Funke.Physics;

// PM-24 browser check: C# physics calls in a Web export with and without the physics modules. Logs what the
// public API returned and what the native bindings wrote into sentinel-filled out-parameters (NaN or 0xDEAD...
// survives only if a binding left an output untouched); the smoke lane compares the lines with the contract.
public unsafe class PhysicsProbe : EntityScript
{
    private const ulong k_Sentinel = 0xDEADBEEFDEADBEEF;
    private int m_Frames;
    private Entity? m_Ball;
    private float m_BallStartY;
    private string m_Added = "";

    public override void OnStart()
    {
        // Off screen (the camera shows x -8.9..8.9): the WebSmoke pixel probes stay valid.
        Entity ground = Entity.Create2D("PhysGround", new Vector2(40, -20));
        Rigidbody2D? groundBody = ground.AddComponent<Rigidbody2D>();
        if (groundBody != null) groundBody.BodyType = BodyType.Static;
        BoxCollider2D? groundBox = ground.AddComponent<BoxCollider2D>();

        m_Ball = Entity.Create2D("PhysBall", new Vector2(45, -10));
        Rigidbody2D? ballBody = m_Ball.AddComponent<Rigidbody2D>();
        if (ballBody != null) ballBody.BodyType = BodyType.Dynamic;
        m_Ball.AddComponent<BoxCollider2D>();
        m_BallStartY = m_Ball.GetComponent<Transform2D>()?.Position.Y ?? float.NaN;
        m_Added = $"rb={(groundBody != null ? "ok" : "null")},box={(groundBox != null ? "ok" : "null")}";

        if (Physics3DModuleWanted())
        {
            Entity ground3D = Entity.Create3D("PhysGround3D", new Vector3(40, -20, 0));
            Rigidbody3D? body3D = ground3D.AddComponent<Rigidbody3D>();
            if (body3D != null) body3D.BodyType = BodyType.Static;
            ground3D.AddComponent<BoxCollider3D>();
        }
    }

    public override void OnUpdate()
    {
        if (++m_Frames != 120) return;
        try
        {
            Log.Info(Probe2D());
            Log.Info(Probe3D());
            Log.Info(ProbeRawBindings());
            Log.Info(Diagnostics());
            Log.Info("WEBPHYS done");
        }
        catch (Exception exception)
        {
            Log.Error($"WEBPHYS exception {exception.GetType().Name}: {exception.Message}");
        }
    }

    // The probe project enables Funke.Physics3D (and with it Funke.3D) only in the physics-on export.
    private static bool Physics3DModuleWanted() => Entity.FindByName("Physics3DWanted") != null;

    private string Probe2D()
    {
        Vector2 gravity = Physics2D.Gravity;
        RaycastHit2D ray = Physics2D.Raycast(new Vector2(40, -10), new Vector2(0, -1), 100);
        Entity[] overlaps = Physics2D.OverlapCircleAll(new Vector2(40, -20), 0.25f);
        Entity? single = Physics2D.OverlapCircle(new Vector2(40, -20), 0.25f);
        float ballY = m_Ball?.GetComponent<Transform2D>()?.Position.Y ?? float.NaN;
        Rigidbody2D? ballBody = m_Ball?.GetComponent<Rigidbody2D>();
        string velocity = ballBody == null ? "none" : ballBody.LinearVelocity.Y < -0.5f ? "falling" : "still";
        string fell = ballY < m_BallStartY - 0.5f ? "yes" : "no";
        return $"WEBPHYS2D add={m_Added} gravity={F(gravity.X)},{F(gravity.Y)} ray={Hit(ray.Hit, ray.Entity)}:{F(ray.Distance)} " +
               $"overlapAll={overlaps.Length} overlap={single?.Name ?? "-"} fell={fell} velocity={velocity}";
    }

    private static string Probe3D()
    {
        Vector3 gravity = Physics3D.Gravity;
        bool hit = Physics3D.Raycast(new Vector3(40, -10, 0), new Vector3(0, -1, 0), out RaycastHit3D ray, 100);
        return $"WEBPHYS3D gravity={F(gravity.X)},{F(gravity.Y)},{F(gravity.Z)} ray={Hit(hit, hit ? ray.Entity : null)}:{F(hit ? ray.Distance : 0)} " +
               $"sphere={Physics3D.CheckSphere(new Vector3(40, -20, 0), 0.25f)}";
    }

    // Calls the native binding slots directly with sentinel-filled outputs: the public wrappers zero their locals,
    // so only this shows whether an (inactive) binding initialises every out-parameter.
    private string ProbeRawBindings()
    {
        object bindings = Bindings();
        float gx = float.NaN, gy = float.NaN;
        ((delegate* unmanaged<float*, float*, void>)Slot(bindings, "Physics2D_GetGravity"))(&gx, &gy);

        ulong id2 = k_Sentinel;
        float hx = float.NaN, hy = float.NaN, nx = float.NaN, ny = float.NaN, distance = float.NaN;
        int hit2 = ((delegate* unmanaged<float, float, float, float, float, ulong*, float*, float*, float*, float*, float*, int>)
            Slot(bindings, "Physics2D_Raycast"))(40, -10, 0, -1, 100, &id2, &hx, &hy, &nx, &ny, &distance);

        ulong ballId = m_Ball?.ID ?? 0;
        float vx = float.NaN, vy = float.NaN;
        ((delegate* unmanaged<ulong, float*, float*, void>)Slot(bindings, "Rigidbody2D_GetLinearVelocity"))(ballId, &vx, &vy);

        float g3x = float.NaN, g3y = float.NaN, g3z = float.NaN;
        ((delegate* unmanaged<float*, float*, float*, void>)Slot(bindings, "Physics3D_GetGravity"))(&g3x, &g3y, &g3z);

        ulong id3 = k_Sentinel;
        float* values = stackalloc float[7];
        for (int i = 0; i < 7; i++) values[i] = float.NaN;
        int hit3 = ((delegate* unmanaged<float, float, float, float, float, float, float, ulong*, float*, int, int>)
            Slot(bindings, "Physics3D_Raycast"))(40, -10, 0, 0, -1, 0, 100, &id3, values, 7);

        return $"WEBPHYSRAW gravity2d={F(gx)},{F(gy)} ray2d={hit2}:{Id(id2)}:{F(hx)},{F(hy)},{F(nx)},{F(ny)},{F(distance)} " +
               $"velocity2d={F(vx)},{F(vy)} gravity3d={F(g3x)},{F(g3y)},{F(g3z)} " +
               $"ray3d={hit3}:{Id(id3)}:{F(values[0])},{F(values[1])},{F(values[2])},{F(values[3])},{F(values[4])},{F(values[5])},{F(values[6])}";
    }

    // Not compared by the lane: how ScriptCore resolved Rigidbody2D (native type id and name) and what the scene holds.
    private string Diagnostics()
    {
        const BindingFlags any = BindingFlags.Static | BindingFlags.NonPublic | BindingFlags.Public;
        object? typeId = typeof(Entity).GetMethod("GetNativeComponentTypeId", any, null, new[] { typeof(Type) }, null)
            ?.Invoke(null, new object[] { typeof(Rigidbody2D) });
        object? name = typeof(Entity).GetMethod("GetComponentName", any, null, new[] { typeof(Type) }, null)
            ?.Invoke(null, new object[] { typeof(Rigidbody2D) });
        return $"WEBPHYSDIAG rigidbody2dTypeId={typeId ?? "?"} name={name ?? "?"} " +
               $"has={m_Ball?.HasComponent<Rigidbody2D>()} hasBox={m_Ball?.HasComponent<BoxCollider2D>()}";
    }

    private static object Bindings()
    {
        Type? callbacks = typeof(Entity).Assembly.GetType("Funke.Interop.NativeCallbacks");
        FieldInfo? field = callbacks?.GetField("Bindings", BindingFlags.Static | BindingFlags.NonPublic | BindingFlags.Public);
        return field?.GetValue(null) ?? throw new InvalidOperationException("NativeCallbacks.Bindings not found");
    }

    private static IntPtr Slot(object bindings, string name)
    {
        FieldInfo field = bindings.GetType().GetField(name, BindingFlags.Instance | BindingFlags.Public | BindingFlags.NonPublic)
            ?? throw new MissingFieldException("NativeBindingsStruct", name);
        object? value = field.GetValue(bindings);
        IntPtr pointer = value switch
        {
            IntPtr p => p,
            UIntPtr u => (IntPtr)(void*)u,
            Pointer p => (IntPtr)Pointer.Unbox(p),
            _ => throw new InvalidOperationException($"{name}: unexpected slot value {value?.GetType().Name ?? "null"}"),
        };
        if (pointer == IntPtr.Zero) throw new InvalidOperationException($"{name} is not bound");
        return pointer;
    }

    private static string Hit(bool hit, Entity? entity) => hit ? "hit:" + (entity?.Name ?? "?") : "miss:-";
    private static string Id(ulong id) => id == k_Sentinel ? "sentinel" : id == 0 ? "0" : "entity";
    private static string F(float value) => float.IsNaN(value) ? "NaN" : value.ToString("F2", CultureInfo.InvariantCulture);
}
