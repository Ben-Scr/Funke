using System.Collections.Generic;
using System.Collections.Immutable;
using System.Linq;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.Diagnostics;

namespace Funke.Analyzers;

// FNK5001 Inspector fields of types the engine cannot save (mirrors ScriptInstanceManager.MapFieldType),
// FNK5002 [DevCommand] methods the console skips.
[DiagnosticAnalyzer(LanguageNames.CSharp)]
public sealed class SerializationAnalyzer : DiagnosticAnalyzer
{
    static readonly HashSet<SpecialType> s_Primitives = new()
    {
        SpecialType.System_Boolean, SpecialType.System_SByte, SpecialType.System_Byte, SpecialType.System_Int16,
        SpecialType.System_UInt16, SpecialType.System_Int32, SpecialType.System_UInt32, SpecialType.System_Int64,
        SpecialType.System_UInt64, SpecialType.System_Single, SpecialType.System_Double, SpecialType.System_String,
    };

    static readonly HashSet<string> s_FunkeLeaves = new()
    {
        "Color", "Entity", "Scene", "Texture", "Audio", "TextureRef", "AudioRef", "Material", "Mesh", "AnimationClip",
        "AnimatorController", "Vector2", "Vector2Int", "Vector3", "Vector3Int", "Vector4", "Vector4Int", "Graph", "PhysicsLayer",
    };

    static readonly Dictionary<string, string> s_Hints = new()
    {
        ["Font"] = "Set the font on the TextRenderer, or load it with AssetManager.Load<Font>(path).",
        ["Mesh2D"] = "Create it at runtime in OnAwake.",
    };

    static readonly HashSet<string> s_CommandParameters = new()
    {
        "string", "bool", "int", "long", "float", "double", "Funke.Vector2", "Funke.Vector3", "string[]",
    };

    public override ImmutableArray<DiagnosticDescriptor> SupportedDiagnostics { get; } =
        ImmutableArray.Create(Descriptors.UnsupportedField, Descriptors.DevCommandSignature);

    public override void Initialize(AnalysisContext context)
    {
        context.ConfigureGeneratedCodeAnalysis(GeneratedCodeAnalysisFlags.None);
        context.EnableConcurrentExecution();
        context.RegisterCompilationStartAction(start =>
        {
            var funke = FunkeSymbols.Create(start.Compilation);
            if (funke == null) return;
            start.RegisterSymbolAction(c => AnalyzeMember(c, funke), SymbolKind.Field, SymbolKind.Property);
            start.RegisterSymbolAction(c => AnalyzeDevCommand(c, funke), SymbolKind.Method);
        });
    }

    static bool HasAttribute(ISymbol symbol, string name) =>
        symbol.GetAttributes().Any(a => a.AttributeClass?.Name == name + "Attribute" || a.AttributeClass?.Name == name);

    static void AnalyzeMember(SymbolAnalysisContext context, FunkeSymbols funke)
    {
        var member = context.Symbol;
        if (member.IsStatic || member.IsImplicitlyDeclared) return;
        var owner = member.ContainingType;
        bool serializedOwner = funke.IsScript(owner) || FunkeSymbols.InheritsFrom(owner, funke.DataAsset)
            || (FunkeSymbols.InheritsFrom(owner, funke.Component) && !funke.IsFunkeType(owner));
        if (!serializedOwner || owner.IsAbstract && funke.IsFunkeType(owner)) return;
        if (HasAttribute(member, "HideFromEditor") || HasAttribute(owner, "EditorIgnore")) return;

        bool shown = HasAttribute(member, "ShowInEditor");
        ITypeSymbol type;
        switch (member)
        {
            case IFieldSymbol field:
                if (field.IsConst || field.IsReadOnly || field.AssociatedSymbol != null) return;
                if (field.DeclaredAccessibility != Accessibility.Public && !shown) return;
                type = field.Type;
                break;
            case IPropertySymbol property:
                if (property.IsIndexer || property.GetMethod == null) return;
                // Public properties are usually runtime API between scripts; only explicitly shown ones are checked.
                if (!shown) return;
                if (property.SetMethod == null || property.SetMethod.IsInitOnly) return;
                type = property.Type;
                break;
            default:
                return;
        }
        if (HasAttribute(type, "EditorIgnore") || IsSupported(type, funke, 0)) return;

        var location = member.Locations.FirstOrDefault();
        if (location == null) return;
        string typeName = type.ToDisplayString(SymbolDisplayFormat.MinimallyQualifiedFormat);
        s_Hints.TryGetValue(type.Name, out string? hint);
        context.ReportDiagnostic(Diagnostic.Create(Descriptors.UnsupportedField, location, member.Name, typeName, hint ?? ""));
    }

    static bool IsSupported(ITypeSymbol type, FunkeSymbols funke, int depth)
    {
        if (s_Primitives.Contains(type.SpecialType) || type.TypeKind == TypeKind.Enum) return true;
        if (funke.IsFunkeType(type) && s_FunkeLeaves.Contains(type.Name)) return true;
        if (FunkeSymbols.InheritsFrom(type, funke.DataAsset)) return true;
        if (FunkeSymbols.InheritsFrom(type, funke.Component))
            return !type.IsAbstract || funke.IsFunkeType(type);
        if (type.IsValueType && type.AllInterfaces.Any(i => SymbolEqualityComparer.Default.Equals(i, funke.IComponent)))
            return funke.IsFunkeType(type); // engine structs are registered; user structs are not field types
        if (IsNestedGroup(type, funke)) return true;
        if (depth > 0) return false;

        // T[], List<T>, List<List<T>>, T[][] and Dictionary<string, T>.
        ITypeSymbol? element = type is IArrayTypeSymbol { Rank: 1 } array ? array.ElementType
            : type is INamedTypeSymbol { IsGenericType: true } list && list.OriginalDefinition.ToDisplayString() == "System.Collections.Generic.List<T>"
                ? list.TypeArguments[0] : null;
        if (element != null)
        {
            ITypeSymbol? inner = element is IArrayTypeSymbol { Rank: 1 } innerArray ? innerArray.ElementType
                : element is INamedTypeSymbol { IsGenericType: true } innerList && innerList.OriginalDefinition.ToDisplayString() == "System.Collections.Generic.List<T>"
                    ? innerList.TypeArguments[0] : null;
            if (inner != null) return IsScalar(inner);
            return IsSupported(element, funke, depth + 1) || IsInlineObject(element, funke);
        }
        if (type is INamedTypeSymbol { IsGenericType: true } dictionary
            && dictionary.OriginalDefinition.ToDisplayString() == "System.Collections.Generic.Dictionary<TKey, TValue>")
        {
            return dictionary.TypeArguments[0].SpecialType == SpecialType.System_String && IsScalar(dictionary.TypeArguments[1]);
        }
        return false;
    }

    // Mirrors IsInspectableNestedType: a plain class or struct is shown as a group of its own fields.
    static bool IsNestedGroup(ITypeSymbol type, FunkeSymbols funke)
    {
        if (type is not INamedTypeSymbol named || named.IsGenericType || named.IsAbstract) return false;
        if (named.TypeKind is not (TypeKind.Class or TypeKind.Struct) || named.SpecialType != SpecialType.None) return false;
        if (FunkeSymbols.InheritsFrom(named, funke.Component) || named.AllInterfaces.Any(i => SymbolEqualityComparer.Default.Equals(i, funke.IComponent))) return false;
        if (named.ContainingNamespace?.ToDisplayString().StartsWith("System", System.StringComparison.Ordinal) == true) return false;
        if (named.TypeKind == TypeKind.Class && !named.InstanceConstructors.Any(c => c.Parameters.Length == 0 && c.DeclaredAccessibility == Accessibility.Public)) return false;
        return true;
    }

    static bool IsScalar(ITypeSymbol type) => s_Primitives.Contains(type.SpecialType) || type.TypeKind == TypeKind.Enum;

    // A plain user class or struct in a list is edited inline, field by field.
    static bool IsInlineObject(ITypeSymbol type, FunkeSymbols funke)
    {
        if (type is not INamedTypeSymbol named || named.IsGenericType || named.IsAbstract) return false;
        if (named.TypeKind is not (TypeKind.Class or TypeKind.Struct) || funke.IsFunkeType(named)) return false;
        if (named.ContainingNamespace?.ToDisplayString().StartsWith("System", System.StringComparison.Ordinal) == true) return false;
        if (named.TypeKind == TypeKind.Class && !named.InstanceConstructors.Any(c => c.Parameters.Length == 0 && c.DeclaredAccessibility == Accessibility.Public)) return false;
        return named.GetMembers().Any(m => m is IFieldSymbol { IsStatic: false, DeclaredAccessibility: Accessibility.Public } f && IsSupported(f.Type, funke, 1));
    }

    static void AnalyzeDevCommand(SymbolAnalysisContext context, FunkeSymbols funke)
    {
        var method = (IMethodSymbol)context.Symbol;
        var attribute = method.GetAttributes().FirstOrDefault(a =>
            a.AttributeClass?.Name == "DevCommandAttribute" && funke.IsFunkeType(a.AttributeClass));
        if (attribute == null) return;
        var location = method.Locations.FirstOrDefault();
        if (location == null) return;

        string? problem = null;
        if (!method.IsStatic) problem = "it must be static";
        else if (method.IsGenericMethod) problem = "it must not be generic";
        else
        {
            var parameters = method.Parameters;
            bool freeArguments = parameters.Length == 1 && parameters[0].Type.ToDisplayString() == "string[]";
            if (!freeArguments)
            {
                var bad = parameters.FirstOrDefault(p => p.Type.TypeKind != TypeKind.Enum
                    && (!s_CommandParameters.Contains(p.Type.ToDisplayString()) || p.Type.ToDisplayString() == "string[]"));
                if (bad != null)
                    problem = $"parameter '{bad.Name}' has type '{bad.Type.ToDisplayString(SymbolDisplayFormat.MinimallyQualifiedFormat)}'; use string, bool, int, long, float, double, an enum, Vector2, Vector3, or one string[] for free arguments";
            }
        }
        if (problem != null) context.ReportDiagnostic(Diagnostic.Create(Descriptors.DevCommandSignature, location, method.Name, problem));
    }
}
