using System;
using System.Collections.Immutable;
using System.IO;
using System.Linq;
using Funke.Analyzers;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;
using Microsoft.CodeAnalysis.Diagnostics;
using Xunit;

namespace Funke.Analyzers.Tests;

public class AnalyzerTests
{
    static readonly ImmutableArray<DiagnosticAnalyzer> s_Analyzers = ImmutableArray.Create<DiagnosticAnalyzer>(
        new NamingAnalyzer(), new LifecycleAnalyzer(), new EcsAndThreadingAnalyzer(), new SerializationAnalyzer());

    static readonly MetadataReference[] s_References = BuildReferences();

    static MetadataReference[] BuildReferences()
    {
        var platform = ((string)AppContext.GetData("TRUSTED_PLATFORM_ASSEMBLIES")!).Split(Path.PathSeparator);
        return platform.Select(p => (MetadataReference)MetadataReference.CreateFromFile(p))
            .Append(MetadataReference.CreateFromFile(typeof(Funke.EntityScript).Assembly.Location))
            .ToArray();
    }

    // FNK diagnostics of the source, as "ID@line" with 1-based lines.
    static string[] Analyze(string source)
    {
        var tree = CSharpSyntaxTree.ParseText(source, new CSharpParseOptions(LanguageVersion.Latest));
        var compilation = CSharpCompilation.Create("Game", new[] { tree }, s_References,
            new CSharpCompilationOptions(OutputKind.DynamicallyLinkedLibrary, nullableContextOptions: NullableContextOptions.Enable));
        var diagnostics = compilation.WithAnalyzers(s_Analyzers).GetAnalyzerDiagnosticsAsync().GetAwaiter().GetResult();
        return diagnostics.Where(d => d.Id.StartsWith("FNK", StringComparison.Ordinal))
            .OrderBy(d => d.Id, StringComparer.Ordinal).ThenBy(d => d.Location.SourceSpan.Start)
            .Select(d => $"{d.Id}@{d.Location.GetLineSpan().StartLinePosition.Line + 1}").ToArray();
    }

    static string Message(string source, string id)
    {
        var tree = CSharpSyntaxTree.ParseText(source);
        var compilation = CSharpCompilation.Create("Game", new[] { tree }, s_References,
            new CSharpCompilationOptions(OutputKind.DynamicallyLinkedLibrary));
        return compilation.WithAnalyzers(s_Analyzers).GetAnalyzerDiagnosticsAsync().GetAwaiter().GetResult()
            .First(d => d.Id == id).GetMessage();
    }

    [Fact]
    public void ForeignCallbackNamesAreReported()
    {
        var result = Analyze(@"
using Funke;
public class Player : EntityScript
{
    void Update() { }
    void LateUpdate() { }
    public override void OnUpdate() { }
    void Helper() { }
    void Start(bool coach) { }
    public void Update(int profile) { }
}");
        Assert.Equal(new[] { "FNK1001@5", "FNK1001@6" }, result);
    }

    [Fact]
    public void CallbackWithWrongSignatureIsReported()
    {
        var result = Analyze(@"
using Funke;
public class Player : EntityScript
{
    public void OnCollisionEnter2D() { }
}");
        Assert.Equal(new[] { "FNK1001@5" }, result);
        Assert.Contains("public override void OnCollisionEnter2D(Collision2D collision)", Message(@"
using Funke;
public class Player : EntityScript { public void OnCollisionEnter2D() { } }", "FNK1001"));
    }

    [Fact]
    public void ForeignNamesGetAHint()
    {
        var source = @"
using Funke;
public class Player : EntityScript
{
    public override void OnUpdate()
    {
        transform.Translate(1, 0, 0);
        float dt = Time.deltaTime;
        Debug.Log(dt);
    }
}";
        Assert.Equal(new[] { "FNK1002@7", "FNK1002@8", "FNK1002@9" }, Analyze(source));
        Assert.Contains("Did you mean 'DeltaTime'", Message(source.Replace("transform.Translate(1, 0, 0);", "").Replace("Debug.Log(dt);", ""), "FNK1002"));
    }

    [Fact]
    public void ValidNamesAreNotReported()
    {
        Assert.Empty(Analyze(@"
using Funke;
public class Player : EntityScript
{
    public float Speed = 2f;
    public override void OnUpdate()
    {
        if (Transform2D != null) Transform2D.WorldPosition += Vector2.Right * Speed * Time.DeltaTime;
    }
}"));
    }

    [Fact]
    public void LookupsInUpdateAreReported()
    {
        var result = Analyze(@"
using Funke;
public class Player : EntityScript
{
    public Entity? Other;
    SpriteRenderer? m_Cached;
    public override void OnStart() { m_Cached = GetComponent<SpriteRenderer>(); }
    public override void OnUpdate()
    {
        var sprite = GetComponent<SpriteRenderer>();
        var named = Entity.FindByName(""Boss"");
        var other = Other?.GetComponent<SpriteRenderer>();
        m_Cached ??= GetComponent<SpriteRenderer>();
        m_Cached = GetComponent<SpriteRenderer>();
        if (m_Cached == null) GetComponent<SpriteRenderer>()!.FlipX = true;
    }
}");
        Assert.Equal(new[] { "FNK2001@10", "FNK2001@11" }, result);
    }

    [Fact]
    public void InputEdgesInFixedUpdateAreReported()
    {
        var result = Analyze(@"
using Funke;
public class Player : EntityScript
{
    bool m_Jump;
    public override void OnUpdate() { if (Input.GetKeyDown(KeyCode.Space)) m_Jump = true; }
    public override void OnFixedUpdate()
    {
        if (Input.GetKeyDown(KeyCode.Space)) m_Jump = true;
        if (Input.GetKey(KeyCode.Space)) m_Jump = true;
    }
}");
        Assert.Equal(new[] { "FNK2002@9" }, result);
    }

    [Fact]
    public void MovementWithoutDeltaTimeIsReported()
    {
        var result = Analyze(@"
using Funke;
public class Mover : EntityScript
{
    public Vector2 Velocity;
    public override void OnUpdate()
    {
        if (Transform2D == null) return;
        Transform2D.WorldPosition += Velocity;
        Transform2D.WorldPosition += Velocity * Time.DeltaTime;
        var step = Velocity * Time.DeltaTime;
        Transform2D.LocalPosition += step;
        var move = Velocity * 2f;
        Transform2D.LocalPosition += move;
        Transform2D.Rotation += 90f;
    }
}");
        Assert.Equal(new[] { "FNK2003@9", "FNK2003@14", "FNK2003@15" }, result);
    }

    [Fact]
    public void StaticEventsWithoutUnsubscribeAreReported()
    {
        var result = Analyze(@"
using Funke;
public class Hud : EntityScript
{
    public override void OnEnable()
    {
        Input.KeyDown += OnKey;
        SceneManager.SceneLoaded += OnLoaded;
    }
    public override void OnDisable() { Input.KeyDown -= OnKey; }
    void OnKey(KeyCode key) { }
    void OnLoaded(Scene scene) { }
}
public class Music : GlobalSystem
{
    public override void OnInitialize() { SceneManager.SceneLoaded += s => { }; }
}");
        Assert.Equal(new[] { "FNK2004@8" }, result);
    }

    [Fact]
    public void StructuralChangesInQueriesAreReported()
    {
        var result = Analyze(@"
using Funke;
using Funke.Components;
using Funke.Native;
public struct Life : IComponent { public float Seconds; }
public class LifeSystem : SceneSystem
{
    readonly EntityCommandBuffer m_Ecb = new();
    public override void OnUpdate()
    {
        foreach (var (entity, life) in Scene.QueryRef<Life>().WithEntity())
        {
            if (life.Value.Seconds < 0f) m_Ecb.Destroy(entity);
            if (life.Value.Seconds < -1f) entity.Entity.Destroy();
        }
        foreach (var sprite in Scene.Query<SpriteRenderer>())
        {
            sprite.Entity.AddComponent<AudioSource>();
        }
        m_Ecb.Playback();
    }
}");
        Assert.Equal(new[] { "FNK3001@14", "FNK3001@18" }, result);
    }

    [Fact]
    public void ThreadingMistakesAreReported()
    {
        var result = Analyze(@"
using System.Threading;
using System.Threading.Tasks;
using Funke;
public class Loader : EntityScript
{
    async void Load() { await Task.Delay(1); }
    public override void OnStart()
    {
        var value = Task.Run(() => 5).Result;
        Thread.Sleep(10);
        Task.Run(() =>
        {
            var sprite = GetComponent<SpriteRenderer>();
            float dt = Time.DeltaTime;
            float pure = Mathf.Sqrt(4f) + new Vector2(1f, 2f).X;
            Thread.Sleep(1);
        });
    }
    Task<int>? m_Polled;
    public override void OnUpdate()
    {
        if (m_Polled is { IsCompletedSuccessfully: true }) { int a = m_Polled.Result; }
        var local = Task.FromResult(1);
        if (local.IsCompleted) { int b = local.Result; }
        if (m_Polled?.IsCompleted == true) { int c = m_Polled.Result; }
        if (m_Polled is { IsCompleted: true } done) { int d = done.Result; }
    }
    static async Task<int> Sum(Task<int> a, Task<int> b)
    {
        await Task.WhenAll(a, b);
        return a.Result + b.Result;
    }
}");
        Assert.Equal(new[] { "FNK4001@7", "FNK4002@10", "FNK4002@11", "FNK4003@14", "FNK4003@15" }, result);
    }

    [Fact]
    public void UnsupportedFieldsAreReported()
    {
        var result = Analyze(@"
using System;
using System.Collections.Generic;
using Funke;
public class Card : EntityScript
{
    public Font? Title;
    public Vector3? Maybe;
    public Action? Callback;
    public Dictionary<int, float> ByIndex = new();
    [HideFromEditor] public Font? RuntimeFont;
    private Font? m_Private;
    [ShowInEditor] private HashSet<int> m_Shown = new();
    public Texture? Icon;
    public List<Entity> Targets = new();
    public Dictionary<string, float> Weights = new();
    public List<List<int>> Grid = new();
    public List<Slot> Slots = new();
    public Color Tint;
    public PhysicsLayer Ground;
    public Graph Curve = new();
    public Quaternion Facing;
    public Slot Group = new();
    public HashSet<string>? Runtime { get; set; }
    [ShowInEditor] public HashSet<string>? Shown { get; set; }
}
public class Slot { public int Rank; public string Label = """"; }");
        Assert.Equal(new[] { "FNK5001@7", "FNK5001@8", "FNK5001@9", "FNK5001@10", "FNK5001@13", "FNK5001@25" }, result);
    }

    [Fact]
    public void DevCommandSignaturesAreChecked()
    {
        var result = Analyze(@"
using Funke;
public class Commands
{
    [DevCommand(""ok"")] public static string Ok(int amount, Vector2 at, string rest) => """";
    [DevCommand(""free"")] public static void Free(string[] args) { }
    [DevCommand(""instance"")] public void Instance() { }
    [DevCommand(""generic"")] public static void Generic<T>() { }
    [DevCommand(""entity"")] public static void WithEntity(Entity target) { }
    [DevCommand(""kind"")] public static void Kind(KeyCode key, float distance = 2f) { }
}");
        Assert.Equal(new[] { "FNK5002@7", "FNK5002@8", "FNK5002@9" }, result);
    }

    [Fact]
    public void NonFunkeProjectsAreIgnored()
    {
        var tree = CSharpSyntaxTree.ParseText("public class Thing { void Update() { } public System.Action? A; }");
        var platform = ((string)AppContext.GetData("TRUSTED_PLATFORM_ASSEMBLIES")!).Split(Path.PathSeparator)
            .Select(p => (MetadataReference)MetadataReference.CreateFromFile(p));
        var compilation = CSharpCompilation.Create("Other", new[] { tree }, platform,
            new CSharpCompilationOptions(OutputKind.DynamicallyLinkedLibrary));
        Assert.Empty(compilation.WithAnalyzers(s_Analyzers).GetAnalyzerDiagnosticsAsync().GetAwaiter().GetResult());
    }
}
