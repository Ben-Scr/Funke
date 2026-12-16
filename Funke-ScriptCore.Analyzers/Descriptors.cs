using Microsoft.CodeAnalysis;

namespace Funke.Analyzers;

// Every FNK diagnostic of the analyzer. IDs are stable: docs, skills and .editorconfig files refer to them.
// Messages say what goes wrong at runtime and what to write instead, because that is what a reader
// (often a coding agent) acts on.
internal static class Descriptors
{
    const string Naming = "Funke.Naming";
    const string Lifecycle = "Funke.Lifecycle";
    const string Ecs = "Funke.ECS";
    const string Threading = "Funke.Threading";
    const string Serialization = "Funke.Serialization";

    static DiagnosticDescriptor Rule(string id, string title, string message, string category,
        DiagnosticSeverity severity = DiagnosticSeverity.Warning) =>
        new(id, title, message, category, severity, isEnabledByDefault: true,
            helpLinkUri: "https://github.com/Ben-Scr/Funke/blob/master/Github-Docs/Documentation/Scripting/Script-Analyzer.md#" + id.ToLowerInvariant());

    public static readonly DiagnosticDescriptor UnityCallback = Rule("FNK1001",
        "Method is not a Funke callback",
        "Funke never calls '{0}': {1}",
        Naming);

    public static readonly DiagnosticDescriptor UnknownName = Rule("FNK1002",
        "Name from another engine",
        "'{0}' does not exist in Funke. {1}",
        Naming);

    public static readonly DiagnosticDescriptor LookupPerFrame = Rule("FNK2001",
        "Lookup repeated every frame",
        "'{0}' runs every frame in {1}; look it up once in OnAwake or OnStart and keep it in a field",
        Lifecycle);

    public static readonly DiagnosticDescriptor InputEdgeInFixedUpdate = Rule("FNK2002",
        "Input edge read in OnFixedUpdate",
        "'{0}' in OnFixedUpdate misses or repeats presses, because fixed steps do not line up with frames; read it in OnUpdate, store it in a field and use it in the next fixed step",
        Lifecycle);

    public static readonly DiagnosticDescriptor MissingDeltaTime = Rule("FNK2003",
        "Per-frame change without delta time",
        "'{0}' changes by a fixed amount every {1}, so the speed depends on the frame rate; multiply the change by {2}",
        Lifecycle);

    public static readonly DiagnosticDescriptor StaticEventNotRemoved = Rule("FNK2004",
        "Static event is never unsubscribed",
        "'{0}' is subscribed but never unsubscribed in '{1}'; the handler keeps running after the script is gone and piles up across scene loads and Play sessions. Remove it with -= in OnDestroy or OnDisable.",
        Lifecycle);

    public static readonly DiagnosticDescriptor StructuralChangeInQuery = Rule("FNK3001",
        "Structural change while iterating a query",
        "'{0}' changes which entities or components exist while the query loop is running; collect the entities and change them after the loop, or record the change in an EntityCommandBuffer and play it back afterwards",
        Ecs);

    public static readonly DiagnosticDescriptor AsyncVoid = Rule("FNK4001",
        "async void in a script",
        "'{0}' is async void: the engine does not track it, an exception in it is not attributed to the script and it keeps running after the script is destroyed; return Task and start it with RunCoroutine",
        Threading);

    public static readonly DiagnosticDescriptor BlockingWait = Rule("FNK4002",
        "Blocking wait on the main thread",
        "'{0}' blocks the game thread: the game freezes, and waiting on an engine task this way deadlocks; await it inside RunCoroutine instead",
        Threading);

    public static readonly DiagnosticDescriptor EngineOffMainThread = Rule("FNK4003",
        "Engine API used off the main thread",
        "'{0}' is used inside work that runs on another thread ({1}); entities, components, scenes, assets, Input and Time belong to the main thread. Compute on your own data there and apply the result after awaiting it.",
        Threading);

    public static readonly DiagnosticDescriptor UnsupportedField = Rule("FNK5001",
        "Inspector field type is not saved",
        "'{0}' has type '{1}', which the Inspector cannot show or save: it keeps its default at runtime even if a scene sets it. {2} Mark it [HideFromEditor] if it is runtime-only.",
        Serialization);

    public static readonly DiagnosticDescriptor DevCommandSignature = Rule("FNK5002",
        "Dev command cannot be called",
        "[DevCommand] '{0}' is skipped by the console: {1}",
        Serialization);
}
