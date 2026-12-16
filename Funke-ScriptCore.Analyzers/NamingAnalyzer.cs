using System.Collections.Generic;
using System.Collections.Immutable;
using System.Linq;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;
using Microsoft.CodeAnalysis.CSharp.Syntax;
using Microsoft.CodeAnalysis.Diagnostics;

namespace Funke.Analyzers;

// FNK1001: methods named after another engine's callbacks, or callbacks that do not override.
// FNK1002: names that fail to bind and come from another engine or differ only in case from a Funke member.
[DiagnosticAnalyzer(LanguageNames.CSharp)]
public sealed class NamingAnalyzer : DiagnosticAnalyzer
{
    static readonly Dictionary<string, string> s_ForeignCallbacks = new()
    {
        ["Awake"] = "override OnAwake instead",
        ["Start"] = "override OnStart instead",
        ["Update"] = "override OnUpdate instead",
        ["FixedUpdate"] = "override OnFixedUpdate instead",
        ["LateUpdate"] = "there is no late update; let the object you follow raise an event after it moved and do the work in the handler",
        ["OnGUI"] = "there is no immediate-mode game UI; build it from UI components (Button, TextRenderer, Image)",
        ["OnCollisionEnter"] = "override OnCollisionEnter2D or OnCollisionEnter3D",
        ["OnCollisionStay"] = "override OnCollisionStay2D or OnCollisionStay3D",
        ["OnCollisionExit"] = "override OnCollisionExit2D or OnCollisionExit3D",
        ["OnTriggerEnter"] = "override OnTriggerEnter2D or OnTriggerEnter3D",
        ["OnTriggerStay"] = "override OnTriggerStay2D or OnTriggerStay3D",
        ["OnTriggerExit"] = "override OnTriggerExit2D or OnTriggerExit3D",
        ["OnMouseDown"] = "colliders have no mouse callbacks; pick with Physics2D.ContainsPoint or CameraUtility.TryPickMouse3D, or use a UI Interactable",
        ["OnBecameVisible"] = "there is no visibility callback",
        ["OnValidate"] = "only DataAsset has OnValidate",
    };

    static readonly Dictionary<string, string> s_ForeignNames = new()
    {
        ["transform"] = "Use Transform2D or Transform3D (null when the entity has none).",
        ["gameObject"] = "Use Entity.",
        ["MonoBehaviour"] = "Derive from EntityScript.",
        ["ScriptableObject"] = "Derive from DataAsset.",
        ["StartCoroutine"] = "Use RunCoroutine(async () => { await new WaitForSeconds(1f); }).",
        ["StopCoroutine"] = "Coroutines stop when the script is destroyed; pass your own CancellationToken to stop one early.",
        ["Invoke"] = "Use RunCoroutine with await new WaitForSeconds(delay).",
        ["InvokeRepeating"] = "Use RunCoroutine with a loop and WaitForSeconds.",
        ["Debug"] = "Use Log.Info, Log.Warn, Log.Error or Print.",
        ["DontDestroyOnLoad"] = "Keep app-lifetime state in a GlobalSystem.",
        ["Resources"] = "Use a typed field assigned in the Inspector, or AssetManager.Load<T>(path).",
        ["FindObjectOfType"] = "Use Scene.GetSingleton<T>(), Scene.Query<T>() or Entity.FindByName(name).",
        ["FindObjectsOfType"] = "Use Scene.Query<T>().",
        ["GetComponentInChildren"] = "Walk Entity.GetChildren() and call GetComponent on each child.",
        ["GetComponentsInChildren"] = "Walk Entity.GetChildren() and call GetComponent on each child.",
        ["GetComponentInParent"] = "Walk Entity.Parent and call GetComponent.",
        ["CompareTag"] = "There are no tags; use a marker component, a PhysicsLayer or the entity name.",
        ["SerializeField"] = "Use [ShowInEditor].",
        ["HideInInspector"] = "Use [HideFromEditor].",
        ["Range"] = "Use [ClampValue(min, max)].",
        ["Tooltip"] = "Use [ToolTip(\"text\")].",
        ["RequireComponent"] = "There is no automatic component requirement; check with HasComponent or add it with AddComponent.",
        ["UnityEngine"] = "This is the Funke engine: use the Funke namespace.",
        ["Rigidbody"] = "Use Rigidbody3D (or Rigidbody2D).",
        ["Collider"] = "Use Collider3D or one of BoxCollider3D, SphereCollider3D, CapsuleCollider3D, MeshCollider3D.",
        ["Collision"] = "Use Collision2D or Collision3D.",
        ["Camera"] = "Use Camera2D or Camera3D (Camera2D.Main, Camera3D.Main).",
        ["CharacterController"] = "Use CharacterController3D.",
        ["AudioClip"] = "Use Audio.",
        ["Sprite"] = "Use Texture with SpriteRenderer.SpriteName for a slice.",
        ["GUI"] = "Build game UI from UI components (Button, TextRenderer, Image).",
    };

    // Member names that differ in more than case from their Funke counterpart.
    static readonly Dictionary<string, string> s_ForeignMembers = new()
    {
        ["velocity"] = "Use LinearVelocity.",
        ["angularVelocity"] = "Use AngularVelocity.",
        ["AddForce"] = "Rigidbody2D uses ApplyForce and ApplyImpulse; Rigidbody3D uses AddForce(force, ForceMode3D).",
        ["eulerAngles"] = "Transform3D.Rotation holds Euler degrees; Transform2D.Rotation is degrees.",
        ["localEulerAngles"] = "Transform3D.Rotation holds local Euler degrees.",
        ["localPosition"] = "Use LocalPosition.",
        ["position"] = "Use WorldPosition or LocalPosition (Position is world space in 2D and local space in 3D).",
        ["parent"] = "Entity.Parent is read-only; change it with Entity.SetParent(parent).",
        ["SetActive"] = "Use Entity.IsEnabled = true or false.",
        ["activeSelf"] = "Use Entity.IsEnabled.",
        ["activeInHierarchy"] = "Use Entity.IsEnabledInHierarchy.",
        ["deltaTime"] = "Use Time.DeltaTime.",
        ["fixedDeltaTime"] = "Use Time.FixedDeltaTime.",
        ["mousePosition"] = "Use Input.MousePosition (pixels, origin top left).",
    };

    public override ImmutableArray<DiagnosticDescriptor> SupportedDiagnostics { get; } =
        ImmutableArray.Create(Descriptors.UnityCallback, Descriptors.UnknownName);

    public override void Initialize(AnalysisContext context)
    {
        context.ConfigureGeneratedCodeAnalysis(GeneratedCodeAnalysisFlags.None);
        context.EnableConcurrentExecution();
        context.RegisterCompilationStartAction(start =>
        {
            var funke = FunkeSymbols.Create(start.Compilation);
            if (funke == null) return;
            start.RegisterSymbolAction(c => AnalyzeMethod(c, funke), SymbolKind.Method);
            var names = new MemberNames(funke.Assembly);
            start.RegisterSyntaxNodeAction(c => AnalyzeIdentifier(c, funke, names), SyntaxKind.IdentifierName, SyntaxKind.GenericName);
        });
    }

    static void AnalyzeMethod(SymbolAnalysisContext context, FunkeSymbols funke)
    {
        var method = (IMethodSymbol)context.Symbol;
        if (method.MethodKind != MethodKind.Ordinary || method.IsOverride || method.IsStatic) return;
        if (!funke.IsScript(method.ContainingType)) return;
        var location = method.Locations.FirstOrDefault();
        if (location == null) return;

        // Only the other engine's signature: Start(bool coach) or Update(Profile p) are ordinary methods.
        int foreignParameters = method.Name.StartsWith("OnCollision", System.StringComparison.Ordinal)
            || method.Name.StartsWith("OnTrigger", System.StringComparison.Ordinal) ? 1 : 0;
        if (s_ForeignCallbacks.TryGetValue(method.Name, out string? hint) && method.Parameters.Length == foreignParameters)
        {
            context.ReportDiagnostic(Diagnostic.Create(Descriptors.UnityCallback, location, method.Name, hint));
            return;
        }

        // A method named like a Funke callback that does not override it (other parameters, or a missing
        // 'override' that the compiler only reports as hiding) is never called by the engine.
        for (var type = method.ContainingType.BaseType; type != null; type = type.BaseType)
        {
            if (!funke.IsFunkeType(type)) continue;
            var callback = type.GetMembers(method.Name).OfType<IMethodSymbol>().FirstOrDefault(m => m.IsVirtual || m.IsAbstract);
            if (callback == null) continue;
            string parameters = string.Join(", ", callback.Parameters.Select(p => p.Type.ToDisplayString(SymbolDisplayFormat.MinimallyQualifiedFormat) + " " + p.Name));
            context.ReportDiagnostic(Diagnostic.Create(Descriptors.UnityCallback, location, method.Name,
                $"write 'public override void {callback.Name}({parameters})'"));
            return;
        }
    }

    // Public member names of the Funke assembly: a name that matches one exactly needs no symbol lookup,
    // which keeps the analyzer cheap enough for every hot-reload compile.
    sealed class MemberNames
    {
        public readonly HashSet<string> Exact = new(System.StringComparer.Ordinal);
        public readonly HashSet<string> IgnoringCase = new(System.StringComparer.OrdinalIgnoreCase);

        public MemberNames(IAssemblySymbol assembly) => Collect(assembly.GlobalNamespace);

        void Collect(INamespaceOrTypeSymbol container)
        {
            foreach (var member in container.GetMembers())
            {
                if (member is INamespaceSymbol ns) { Collect(ns); continue; }
                if (member.DeclaredAccessibility is not (Accessibility.Public or Accessibility.Protected)) continue;
                Exact.Add(member.Name);
                IgnoringCase.Add(member.Name);
                if (member is INamedTypeSymbol type) Collect(type);
            }
        }
    }

    static void AnalyzeIdentifier(SyntaxNodeAnalysisContext context, FunkeSymbols funke, MemberNames names)
    {
        var name = (SimpleNameSyntax)context.Node;
        string text = name.Identifier.ValueText;
        bool foreignName = s_ForeignNames.TryGetValue(text, out string? nameHint);
        bool foreignMember = s_ForeignMembers.TryGetValue(text, out string? memberHint);
        bool isMemberName = name.Parent is MemberAccessExpressionSyntax access && access.Name == name;
        if (isMemberName && !foreignMember && (names.Exact.Contains(text) || !names.IgnoringCase.Contains(text))) return;
        if (!isMemberName && !foreignName && !LooksLikeAttribute(name, text, out nameHint)) return;

        var info = context.SemanticModel.GetSymbolInfo(name, context.CancellationToken);
        if (info.Symbol != null || info.CandidateSymbols.Length > 0) return;
        if (!isMemberName && context.SemanticModel.GetTypeInfo(name, context.CancellationToken).Type is { TypeKind: not TypeKind.Error }) return;

        if (isMemberName)
        {
            var receiver = ((MemberAccessExpressionSyntax)name.Parent!).Expression;
            var receiverType = context.SemanticModel.GetTypeInfo(receiver, context.CancellationToken).Type;
            if (receiverType == null || receiverType.TypeKind == TypeKind.Error)
                receiverType = context.SemanticModel.GetSymbolInfo(receiver, context.CancellationToken).Symbol as ITypeSymbol;
            if (!funke.IsFunkeType(receiverType) && !funke.IsScript(receiverType)) return;

            string? caseMatch = FindCaseInsensitiveMember(receiverType!, text);
            if (caseMatch != null)
            {
                string note = caseMatch == "Forward" ? " Vector3.Forward is (0, 0, -1)." : "";
                context.ReportDiagnostic(Diagnostic.Create(Descriptors.UnknownName, name.GetLocation(), text, $"Did you mean '{caseMatch}'?{note}"));
            }
            else if (foreignMember)
            {
                context.ReportDiagnostic(Diagnostic.Create(Descriptors.UnknownName, name.GetLocation(), text, memberHint));
            }
            return;
        }

        context.ReportDiagnostic(Diagnostic.Create(Descriptors.UnknownName, name.GetLocation(), text, nameHint));
    }

    static bool LooksLikeAttribute(SimpleNameSyntax name, string text, out string? hint)
    {
        hint = null;
        if (name.Parent is not AttributeSyntax || !text.EndsWith("Attribute", System.StringComparison.Ordinal)) return false;
        return s_ForeignNames.TryGetValue(text.Substring(0, text.Length - "Attribute".Length), out hint);
    }

    static string? FindCaseInsensitiveMember(ITypeSymbol type, string name)
    {
        for (var current = type; current != null; current = current.BaseType)
        {
            foreach (var member in current.GetMembers())
            {
                if (member.DeclaredAccessibility is not (Accessibility.Public or Accessibility.Protected)) continue;
                if (member.CanBeReferencedByName && string.Equals(member.Name, name, System.StringComparison.OrdinalIgnoreCase))
                    return member.Name;
            }
        }
        return null;
    }
}
