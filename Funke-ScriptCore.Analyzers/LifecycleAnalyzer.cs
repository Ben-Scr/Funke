using System.Collections.Generic;
using System.Collections.Immutable;
using System.Linq;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;
using Microsoft.CodeAnalysis.CSharp.Syntax;
using Microsoft.CodeAnalysis.Diagnostics;

namespace Funke.Analyzers;

// FNK2001 lookups every frame, FNK2002 input edges in the fixed step, FNK2003 movement without delta
// time, FNK2004 static events without unsubscribe.
[DiagnosticAnalyzer(LanguageNames.CSharp)]
public sealed class LifecycleAnalyzer : DiagnosticAnalyzer
{
    static readonly HashSet<string> s_PerFrameCallbacks = new() { "OnUpdate", "OnFixedUpdate" };

    // Lookups on the script's own entity, which do not change between frames.
    static readonly HashSet<string> s_OwnLookups = new() { "GetComponent", "TryGetComponent", "GetScript", "HasComponent", "FindEntityByName" };
    static readonly Dictionary<string, HashSet<string>> s_StaticLookups = new()
    {
        ["Funke.Entity"] = new() { "FindByName" },
        ["Funke.AssetManager"] = new() { "Load", "LoadByGUID", "FindAll" },
    };

    static readonly HashSet<string> s_InputEdges = new()
    {
        "GetKeyDown", "GetKeyUp", "GetMouseButtonDown", "GetMouseButtonUp", "GetGamepadButtonDown", "GetGamepadButtonUp",
    };

    static readonly HashSet<string> s_InterestingCalls = new(s_OwnLookups.Concat(s_InputEdges)
        .Concat(s_StaticLookups.Values.SelectMany(v => v)));

    static readonly HashSet<string> s_MovedMembers = new()
    {
        "Position", "WorldPosition", "LocalPosition", "LocalTransform", "Rotation", "RotationDegrees", "LocalRotation",
    };

    public override ImmutableArray<DiagnosticDescriptor> SupportedDiagnostics { get; } = ImmutableArray.Create(
        Descriptors.LookupPerFrame, Descriptors.InputEdgeInFixedUpdate, Descriptors.MissingDeltaTime, Descriptors.StaticEventNotRemoved);

    public override void Initialize(AnalysisContext context)
    {
        context.ConfigureGeneratedCodeAnalysis(GeneratedCodeAnalysisFlags.None);
        context.EnableConcurrentExecution();
        context.RegisterCompilationStartAction(start =>
        {
            var funke = FunkeSymbols.Create(start.Compilation);
            if (funke == null) return;
            start.RegisterSyntaxNodeAction(c => AnalyzeInvocation(c, funke), SyntaxKind.InvocationExpression);
            start.RegisterSyntaxNodeAction(c => AnalyzeCompoundAssignment(c, funke),
                SyntaxKind.AddAssignmentExpression, SyntaxKind.SubtractAssignmentExpression);
            start.RegisterSyntaxNodeAction(c => AnalyzeType(c, funke), SyntaxKind.ClassDeclaration);
        });
    }

    static void AnalyzeInvocation(SyntaxNodeAnalysisContext context, FunkeSymbols funke)
    {
        var invocation = (InvocationExpressionSyntax)context.Node;
        string? calledName = invocation.Expression switch
        {
            MemberAccessExpressionSyntax m => m.Name.Identifier.ValueText,
            SimpleNameSyntax s => s.Identifier.ValueText,
            _ => null,
        };
        if (calledName == null || !s_InterestingCalls.Contains(calledName)) return;
        string? callback = funke.EnclosingCallback(invocation, context.SemanticModel, s_PerFrameCallbacks);
        if (callback == null || !s_PerFrameCallbacks.Contains(callback)) return;
        if (context.SemanticModel.GetSymbolInfo(invocation, context.CancellationToken).Symbol is not IMethodSymbol method) return;
        string? container = method.ContainingType?.OriginalDefinition.ToDisplayString();

        if (callback == "OnFixedUpdate" && container == "Funke.Input" && s_InputEdges.Contains(method.Name))
        {
            context.ReportDiagnostic(Diagnostic.Create(Descriptors.InputEdgeInFixedUpdate, invocation.GetLocation(), "Input." + method.Name));
        }

        bool lookup = container != null && s_StaticLookups.TryGetValue(container, out var names) && names.Contains(method.Name) && method.IsStatic;
        if (!lookup && s_OwnLookups.Contains(method.Name) && funke.IsFunkeType(method.ContainingType) && IsOwnEntity(invocation, context.SemanticModel, funke))
        {
            lookup = true;
        }
        if (lookup && !IsCached(invocation, context.SemanticModel))
        {
            context.ReportDiagnostic(Diagnostic.Create(Descriptors.LookupPerFrame, invocation.GetLocation(), method.Name, callback));
        }
    }

    // m_X ??= GetComponent<T>() and m_X = GetComponent<T>() store the result in a member: lazy caching, not a repeated lookup.
    static bool IsCached(InvocationExpressionSyntax invocation, SemanticModel model)
    {
        SyntaxNode node = invocation;
        while (node.Parent is ParenthesizedExpressionSyntax or CastExpressionSyntax or PostfixUnaryExpressionSyntax) node = node.Parent;
        // if (m_Mesh == null) { ... GetComponent<T>() ... } runs once.
        foreach (var guard in invocation.Ancestors().TakeWhile(a => a is not MethodDeclarationSyntax).OfType<IfStatementSyntax>())
        {
            foreach (var test in guard.Condition.DescendantNodesAndSelf())
            {
                ExpressionSyntax? checkedValue = test switch
                {
                    BinaryExpressionSyntax { RawKind: (int)SyntaxKind.EqualsExpression } eq when eq.Right.IsKind(SyntaxKind.NullLiteralExpression) => eq.Left,
                    IsPatternExpressionSyntax { Pattern: ConstantPatternSyntax { Expression: LiteralExpressionSyntax lit } } isNull
                        when lit.IsKind(SyntaxKind.NullLiteralExpression) => isNull.Expression,
                    _ => null,
                };
                if (checkedValue != null && model.GetSymbolInfo(checkedValue).Symbol is IFieldSymbol or IPropertySymbol) return true;
            }
        }
        if (node.Parent is not AssignmentExpressionSyntax assignment || assignment.Right != node) return false;
        if (assignment.IsKind(SyntaxKind.CoalesceAssignmentExpression)) return true;
        return model.GetSymbolInfo(assignment.Left).Symbol is IFieldSymbol or IPropertySymbol;
    }

    // GetComponent() on the script itself or on its own Entity property; lookups on other entities can be legitimate.
    static bool IsOwnEntity(InvocationExpressionSyntax invocation, SemanticModel model, FunkeSymbols funke)
    {
        var target = invocation.Expression;
        if (target is IdentifierNameSyntax or GenericNameSyntax) return true;
        if (target is not MemberAccessExpressionSyntax access) return false;
        if (access.Expression is ThisExpressionSyntax) return true;
        return access.Expression is IdentifierNameSyntax { Identifier.ValueText: "Entity" } receiver
            && model.GetSymbolInfo(receiver).Symbol is IPropertySymbol property
            && funke.IsFunkeType(property.ContainingType);
    }

    static void AnalyzeCompoundAssignment(SyntaxNodeAnalysisContext context, FunkeSymbols funke)
    {
        var assignment = (AssignmentExpressionSyntax)context.Node;
        string? leftName = assignment.Left switch
        {
            MemberAccessExpressionSyntax m => m.Name.Identifier.ValueText,
            SimpleNameSyntax s => s.Identifier.ValueText,
            _ => null,
        };
        if (leftName == null || !s_MovedMembers.Contains(leftName)) return;
        string? callback = funke.EnclosingCallback(assignment, context.SemanticModel, s_PerFrameCallbacks);
        if (callback == null || !s_PerFrameCallbacks.Contains(callback)) return;
        if (context.SemanticModel.GetSymbolInfo(assignment.Left, context.CancellationToken).Symbol is not ISymbol target) return;
        if (target is not (IPropertySymbol or IFieldSymbol) || !s_MovedMembers.Contains(target.Name)) return;
        if (!funke.IsFunkeType(target.ContainingType)) return;
        if (ScaledByTime(assignment.Right, context.SemanticModel, new HashSet<ISymbol>(SymbolEqualityComparer.Default), 0)) return;

        string expected = callback == "OnFixedUpdate" ? "Time.FixedDeltaTime" : "Time.DeltaTime";
        context.ReportDiagnostic(Diagnostic.Create(Descriptors.MissingDeltaTime, assignment.GetLocation(),
            target.ContainingType.Name + "." + target.Name, callback == "OnFixedUpdate" ? "fixed step" : "frame", expected));
    }

    // True when the expression, or a local it reads, mentions Time or a name that suggests an elapsed time.
    static bool ScaledByTime(SyntaxNode expression, SemanticModel model, HashSet<ISymbol> visited, int depth)
    {
        foreach (var identifier in expression.DescendantNodesAndSelf().OfType<IdentifierNameSyntax>())
        {
            string text = identifier.Identifier.ValueText;
            if (text == "Time" || text == "dt" || text.IndexOf("delta", System.StringComparison.OrdinalIgnoreCase) >= 0
                || text.IndexOf("step", System.StringComparison.OrdinalIgnoreCase) >= 0
                || text.IndexOf("elapsed", System.StringComparison.OrdinalIgnoreCase) >= 0)
            {
                return true;
            }
            if (depth > 3 || model.GetSymbolInfo(identifier).Symbol is not ILocalSymbol local || !visited.Add(local)) continue;
            foreach (var reference in local.DeclaringSyntaxReferences)
            {
                var declarator = reference.GetSyntax() as VariableDeclaratorSyntax;
                if (declarator?.Initializer != null && ScaledByTime(declarator.Initializer.Value, model, visited, depth + 1)) return true;
                var body = declarator?.FirstAncestorOrSelf<BlockSyntax>();
                if (body == null) continue;
                foreach (var write in body.DescendantNodes().OfType<AssignmentExpressionSyntax>())
                {
                    if (write.Left is IdentifierNameSyntax left && left.Identifier.ValueText == local.Name
                        && ScaledByTime(write.Right, model, visited, depth + 1)) return true;
                }
            }
        }
        return false;
    }

    static bool LooksLikeStaticEvent(ExpressionSyntax left) => left switch
    {
        IdentifierNameSyntax name => StartsUpper(name.Identifier.ValueText),
        MemberAccessExpressionSyntax { Expression: IdentifierNameSyntax type } access => StartsUpper(type.Identifier.ValueText) && StartsUpper(access.Name.Identifier.ValueText),
        MemberAccessExpressionSyntax { Expression: MemberAccessExpressionSyntax or AliasQualifiedNameSyntax } access => StartsUpper(access.Name.Identifier.ValueText),
        _ => false,
    };

    static bool StartsUpper(string text) => text.Length > 0 && char.IsUpper(text[0]);

    static void AnalyzeType(SyntaxNodeAnalysisContext context, FunkeSymbols funke)
    {
        var declaration = (ClassDeclarationSyntax)context.Node;
        if (context.SemanticModel.GetDeclaredSymbol(declaration, context.CancellationToken) is not INamedTypeSymbol type) return;
        // Global systems live as long as the app: their subscriptions cannot outlive them.
        if (!funke.IsScript(type) || FunkeSymbols.InheritsFrom(type, funke.GlobalSystem)) return;

        var added = new Dictionary<IEventSymbol, Location>(SymbolEqualityComparer.Default);
        var removed = new HashSet<IEventSymbol>(SymbolEqualityComparer.Default);
        foreach (var assignment in declaration.DescendantNodes().OfType<AssignmentExpressionSyntax>())
        {
            bool add = assignment.IsKind(SyntaxKind.AddAssignmentExpression);
            if (!add && !assignment.IsKind(SyntaxKind.SubtractAssignmentExpression)) continue;
            // Static events read Type.Event or Event; skip m_count += 1 and position.X -= 2 without binding the method.
            if (!LooksLikeStaticEvent(assignment.Left)) continue;
            if (context.SemanticModel.GetSymbolInfo(assignment.Left, context.CancellationToken).Symbol is not IEventSymbol @event || !@event.IsStatic) continue;
            if (add) { if (!added.ContainsKey(@event)) added[@event] = assignment.GetLocation(); }
            else removed.Add(@event);
        }
        foreach (var pair in added)
        {
            if (removed.Contains(pair.Key)) continue;
            context.ReportDiagnostic(Diagnostic.Create(Descriptors.StaticEventNotRemoved, pair.Value,
                pair.Key.ContainingType.Name + "." + pair.Key.Name, type.Name));
        }
    }
}
