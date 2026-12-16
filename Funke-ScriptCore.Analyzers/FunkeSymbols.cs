using System.Linq;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp.Syntax;

namespace Funke.Analyzers;

// Funke types resolved once per compilation. Null when the compilation does not reference
// Funke-ScriptCore, which turns every rule off (the analyzer is inert in other projects).
internal sealed class FunkeSymbols
{
    public readonly INamedTypeSymbol EntityScript;
    public readonly INamedTypeSymbol? SceneSystem;
    public readonly INamedTypeSymbol? GlobalSystem;
    public readonly INamedTypeSymbol? Component;
    public readonly INamedTypeSymbol? DataAsset;
    public readonly INamedTypeSymbol? Entity;
    public readonly INamedTypeSymbol? Scene;
    public readonly INamedTypeSymbol? IComponent;
    public readonly IAssemblySymbol Assembly;

    FunkeSymbols(Compilation compilation, INamedTypeSymbol entityScript)
    {
        EntityScript = entityScript;
        Assembly = entityScript.ContainingAssembly;
        SceneSystem = compilation.GetTypeByMetadataName("Funke.SceneSystem");
        GlobalSystem = compilation.GetTypeByMetadataName("Funke.GlobalSystem");
        Component = compilation.GetTypeByMetadataName("Funke.Component");
        DataAsset = compilation.GetTypeByMetadataName("Funke.DataAsset");
        Entity = compilation.GetTypeByMetadataName("Funke.Entity");
        Scene = compilation.GetTypeByMetadataName("Funke.Scene");
        IComponent = compilation.GetTypeByMetadataName("Funke.Components.IComponent");
    }

    public static FunkeSymbols? Create(Compilation compilation)
    {
        var entityScript = compilation.GetTypeByMetadataName("Funke.EntityScript");
        return entityScript == null ? null : new FunkeSymbols(compilation, entityScript);
    }

    public static bool InheritsFrom(ITypeSymbol? type, INamedTypeSymbol? baseType)
    {
        if (baseType == null) return false;
        for (var current = type; current != null; current = current.BaseType)
        {
            if (SymbolEqualityComparer.Default.Equals(current, baseType)) return true;
        }
        return false;
    }

    // Classes whose instances the engine runs: entity scripts and scene or global systems.
    public bool IsScript(ITypeSymbol? type) =>
        InheritsFrom(type, EntityScript) || InheritsFrom(type, SceneSystem) || InheritsFrom(type, GlobalSystem);

    public bool IsFunkeType(ITypeSymbol? type) =>
        type != null && SymbolEqualityComparer.Default.Equals(type.ContainingAssembly, Assembly);

    // The engine callback a node sits in ("OnUpdate", "OnFixedUpdate", ...), counting lambdas and
    // local functions inside it. Null outside a script's callback override.
    public string? EnclosingCallback(SyntaxNode node, SemanticModel model, System.Collections.Generic.ISet<string>? names = null)
    {
        var method = node.FirstAncestorOrSelf<MethodDeclarationSyntax>();
        if (method == null || !method.Modifiers.Any(m => m.Text == "override")) return null;
        if (names != null && !names.Contains(method.Identifier.ValueText)) return null;
        if (model.GetDeclaredSymbol(method) is not IMethodSymbol symbol) return null;
        return IsScript(symbol.ContainingType) ? symbol.Name : null;
    }

    public INamedTypeSymbol? EnclosingType(SyntaxNode node, SemanticModel model)
    {
        var declaration = node.FirstAncestorOrSelf<TypeDeclarationSyntax>();
        return declaration == null ? null : model.GetDeclaredSymbol(declaration) as INamedTypeSymbol;
    }
}
