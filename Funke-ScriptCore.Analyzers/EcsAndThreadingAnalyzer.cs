using System.Collections.Generic;
using System.Collections.Immutable;
using System.Linq;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;
using Microsoft.CodeAnalysis.CSharp.Syntax;
using Microsoft.CodeAnalysis.Diagnostics;

namespace Funke.Analyzers;

// FNK3001 structural changes inside a query loop, FNK4001 async void, FNK4002 blocking waits,
// FNK4003 engine API inside work that runs on another thread.
[DiagnosticAnalyzer(LanguageNames.CSharp)]
public sealed class EcsAndThreadingAnalyzer : DiagnosticAnalyzer
{
    static readonly HashSet<string> s_StructuralMethods = new()
    {
        "Destroy", "AddComponent", "RemoveComponent", "AddNativeComponent", "RemoveNativeComponent",
        "Create", "Create2D", "Create3D", "CreateWith", "CreateWithNative", "Instantiate", "Instantiate2D", "Instantiate3D",
    };

    static readonly string[] s_QueryTypePrefixes = { "QueryRefBuilder", "QueryRefEntityBuilder", "QueryBuilder", "EntityQueryResult" };

    // Calls whose delegate argument runs on a worker thread.
    static readonly Dictionary<string, HashSet<string>> s_WorkerEntryPoints = new()
    {
        ["System.Threading.Tasks.Task"] = new() { "Run" },
        ["System.Threading.Tasks.TaskFactory"] = new() { "StartNew" },
        ["System.Threading.ThreadPool"] = new() { "QueueUserWorkItem", "UnsafeQueueUserWorkItem" },
        ["System.Threading.Tasks.Parallel"] = new() { "For", "ForEach", "Invoke" },
        ["Funke.Jobs.Job"] = new() { "Schedule", "ScheduleParallelFor", "ScheduleParallelForRange", "ParallelFor", "ParallelForRange" },
        ["Funke.Jobs.ParallelFor"] = new() { "Schedule", "Run" },
    };

    static readonly HashSet<string> s_WorkerMethodNames = new(s_WorkerEntryPoints.Values.SelectMany(v => v));

    // Main-thread-only static classes; Log, Mathf and the math value types are safe anywhere.
    static readonly HashSet<string> s_MainThreadStatics = new()
    {
        "Funke.Input", "Funke.Time", "Funke.SceneManager", "Funke.AssetManager", "Funke.Application", "Funke.Window",
        "Funke.Physics.Physics2D", "Funke.Physics.Physics3D", "Funke.RenderSettings", "Funke.Cursor", "Funke.PlayerPrefs",
        "Funke.SaveData", "Funke.CameraUtility",
    };

    public override ImmutableArray<DiagnosticDescriptor> SupportedDiagnostics { get; } = ImmutableArray.Create(
        Descriptors.StructuralChangeInQuery, Descriptors.AsyncVoid, Descriptors.BlockingWait, Descriptors.EngineOffMainThread);

    public override void Initialize(AnalysisContext context)
    {
        context.ConfigureGeneratedCodeAnalysis(GeneratedCodeAnalysisFlags.None);
        context.EnableConcurrentExecution();
        context.RegisterCompilationStartAction(start =>
        {
            var funke = FunkeSymbols.Create(start.Compilation);
            if (funke == null) return;
            start.RegisterSyntaxNodeAction(c => AnalyzeForEach(c, funke), SyntaxKind.ForEachStatement, SyntaxKind.ForEachVariableStatement);
            start.RegisterSymbolAction(c => AnalyzeAsyncVoid(c, funke), SymbolKind.Method);
            start.RegisterSyntaxNodeAction(c => AnalyzeBlocking(c, funke), SyntaxKind.SimpleMemberAccessExpression);
            start.RegisterSyntaxNodeAction(c => AnalyzeWorkerCall(c, funke), SyntaxKind.InvocationExpression);
        });
    }

    static void AnalyzeForEach(SyntaxNodeAnalysisContext context, FunkeSymbols funke)
    {
        var loop = (CommonForEachStatementSyntax)context.Node;
        var collectionType = context.SemanticModel.GetTypeInfo(loop.Expression, context.CancellationToken).Type;
        if (!funke.IsFunkeType(collectionType) || !s_QueryTypePrefixes.Any(p => collectionType!.Name.StartsWith(p, System.StringComparison.Ordinal))) return;

        foreach (var invocation in loop.Statement.DescendantNodesAndSelf().OfType<InvocationExpressionSyntax>())
        {
            if (context.SemanticModel.GetSymbolInfo(invocation, context.CancellationToken).Symbol is not IMethodSymbol method) continue;
            if (!s_StructuralMethods.Contains(method.Name)) continue;
            // Recording into a command buffer is the intended way; only live changes are reported.
            var owner = method.ContainingType;
            if (owner.Name == "EntityCommandBuffer" || owner.Name == "ParallelWriter") continue;
            bool engineCall = funke.IsFunkeType(owner) || funke.IsScript(owner);
            if (!engineCall) continue;
            context.ReportDiagnostic(Diagnostic.Create(Descriptors.StructuralChangeInQuery, invocation.GetLocation(), method.Name));
        }
    }

    static void AnalyzeAsyncVoid(SymbolAnalysisContext context, FunkeSymbols funke)
    {
        var method = (IMethodSymbol)context.Symbol;
        if (!method.IsAsync || !method.ReturnsVoid || method.MethodKind != MethodKind.Ordinary) return;
        if (!funke.IsScript(method.ContainingType)) return;
        var location = method.Locations.FirstOrDefault();
        if (location != null) context.ReportDiagnostic(Diagnostic.Create(Descriptors.AsyncVoid, location, method.Name));
    }

    static void AnalyzeBlocking(SyntaxNodeAnalysisContext context, FunkeSymbols funke)
    {
        var access = (MemberAccessExpressionSyntax)context.Node;
        string name = access.Name.Identifier.ValueText;
        if (name is not ("Result" or "Wait" or "GetResult" or "Sleep")) return;
        if (!funke.IsScript(funke.EnclosingType(access, context.SemanticModel))) return;
        if (IsInsideWorker(access, context.SemanticModel)) return;

        var symbol = context.SemanticModel.GetSymbolInfo(access, context.CancellationToken).Symbol;
        string? container = symbol?.ContainingType?.OriginalDefinition.ToDisplayString();
        bool blocking = (name == "Result" && container is "System.Threading.Tasks.Task<TResult>")
            || (name == "Wait" && container is "System.Threading.Tasks.Task" or "System.Threading.Tasks.Task<TResult>")
            || (name == "GetResult" && container is "System.Runtime.CompilerServices.TaskAwaiter" or "System.Runtime.CompilerServices.TaskAwaiter<TResult>")
            || (name == "Sleep" && container == "System.Threading.Thread");
        if (blocking && name != "Sleep" && IsPolled(access, context.SemanticModel)) return;
        if (blocking) context.ReportDiagnostic(Diagnostic.Create(Descriptors.BlockingWait, access.GetLocation(), access.ToString()));
    }

    // task.Result after the same task's IsCompleted, IsCompletedSuccessfully, IsFaulted, IsCanceled or Status is
    // checked somewhere in the class: the polling pattern, which never blocks.
    static bool IsPolled(MemberAccessExpressionSyntax access, SemanticModel model)
    {
        var receiver = access.Expression;
        if (receiver is MemberAccessExpressionSyntax { Name.Identifier.ValueText: "GetAwaiter" } awaiter) receiver = awaiter.Expression;
        if (receiver is InvocationExpressionSyntax { Expression: MemberAccessExpressionSyntax { Name.Identifier.ValueText: "GetAwaiter" } call }) receiver = call.Expression;
        var task = model.GetSymbolInfo(receiver).Symbol;
        if (task is not (ILocalSymbol or IFieldSymbol or IParameterSymbol or IPropertySymbol)) return false;
        var type = access.FirstAncestorOrSelf<TypeDeclarationSyntax>();
        if (type == null) return false;
        bool Same(ExpressionSyntax expression) => SymbolEqualityComparer.Default.Equals(model.GetSymbolInfo(expression).Symbol, task);
        // await Task.WhenAll(before, after) or await task earlier in the same method: the task is complete afterwards.
        var method = access.FirstAncestorOrSelf<BaseMethodDeclarationSyntax>();
        if (method != null)
        {
            foreach (var awaited in method.DescendantNodes().OfType<AwaitExpressionSyntax>())
            {
                if (awaited.SpanStart >= access.SpanStart) continue;
                if (awaited.Expression.DescendantNodesAndSelf().OfType<IdentifierNameSyntax>().Any(id => Same(id))) return true;
            }
        }
        foreach (var check in type.DescendantNodes())
        {
            switch (check)
            {
                case MemberAccessExpressionSyntax m when IsCompletionMember(m.Name.Identifier.ValueText):
                    if (Same(m.Expression)) return true;
                    break;
                // task?.IsCompleted
                case MemberBindingExpressionSyntax b when IsCompletionMember(b.Name.Identifier.ValueText):
                    if (b.FirstAncestorOrSelf<ConditionalAccessExpressionSyntax>() is { } conditional && Same(conditional.Expression)) return true;
                    break;
                // task is { IsCompleted: true } or m_Task is { IsCompleted: true } done (then done.Result)
                case SubpatternSyntax s when s.NameColon != null && IsCompletionMember(s.NameColon.Name.Identifier.ValueText)
                                          || s.ExpressionColon != null && IsCompletionMember(s.ExpressionColon.Expression.ToString()):
                    if (s.Parent?.Parent is RecursivePatternSyntax recursive)
                    {
                        if (recursive.Parent is IsPatternExpressionSyntax isPattern && Same(isPattern.Expression)) return true;
                        if (recursive.Designation is SingleVariableDesignationSyntax designation
                            && SymbolEqualityComparer.Default.Equals(model.GetDeclaredSymbol(designation), task)) return true;
                    }
                    break;
            }
        }
        return false;
    }

    static bool IsCompletionMember(string name) => name is "IsCompleted" or "IsCompletedSuccessfully" or "IsFaulted" or "IsCanceled" or "Status";

    static void AnalyzeWorkerCall(SyntaxNodeAnalysisContext context, FunkeSymbols funke)
    {
        var invocation = (InvocationExpressionSyntax)context.Node;
        if (invocation.Expression is not MemberAccessExpressionSyntax called || !s_WorkerMethodNames.Contains(called.Name.Identifier.ValueText)) return;
        if (!invocation.ArgumentList.Arguments.Any(a => a.Expression is AnonymousFunctionExpressionSyntax)) return;
        if (!TryGetWorkerEntry(invocation, context.SemanticModel, out string? entry)) return;
        var reported = new HashSet<string>();
        foreach (var argument in invocation.ArgumentList.Arguments)
        {
            if (argument.Expression is not AnonymousFunctionExpressionSyntax lambda) continue;
            foreach (var node in lambda.Body.DescendantNodesAndSelf())
            {
                if (node is not (IdentifierNameSyntax or GenericNameSyntax)) continue;
                var symbol = context.SemanticModel.GetSymbolInfo(node, context.CancellationToken).Symbol;
                string? use = MainThreadUse(symbol, funke);
                if (use == null || !reported.Add(use)) continue;
                context.ReportDiagnostic(Diagnostic.Create(Descriptors.EngineOffMainThread, node.GetLocation(), use, entry));
            }
        }
    }

    static bool TryGetWorkerEntry(InvocationExpressionSyntax invocation, SemanticModel model, out string? entry)
    {
        entry = null;
        if (model.GetSymbolInfo(invocation).Symbol is not IMethodSymbol method) return false;
        string? container = method.ContainingType?.OriginalDefinition.ToDisplayString();
        if (container == null || !s_WorkerEntryPoints.TryGetValue(container, out var names) || !names.Contains(method.Name)) return false;
        entry = method.ContainingType!.Name + "." + method.Name;
        return true;
    }

    static bool IsInsideWorker(SyntaxNode node, SemanticModel model)
    {
        foreach (var lambda in node.Ancestors().OfType<AnonymousFunctionExpressionSyntax>())
        {
            if (lambda.Parent is ArgumentSyntax { Parent: ArgumentListSyntax { Parent: InvocationExpressionSyntax call } }
                && TryGetWorkerEntry(call, model, out _)) return true;
        }
        return false;
    }

    // The member or type a worker must not touch, or null when it is safe.
    static string? MainThreadUse(ISymbol? symbol, FunkeSymbols funke)
    {
        if (symbol == null || !funke.IsFunkeType(symbol.ContainingType) && !funke.IsScript(symbol.ContainingType)) return null;
        var owner = symbol.ContainingType!;
        if (s_MainThreadStatics.Contains(owner.ToDisplayString())) return owner.Name + "." + symbol.Name;
        if (symbol is IMethodSymbol { IsStatic: true } || symbol is IFieldSymbol { IsConst: true }) return null;
        bool engineObject = FunkeSymbols.InheritsFrom(owner, funke.Component) || FunkeSymbols.InheritsFrom(owner, funke.Entity)
            || FunkeSymbols.InheritsFrom(owner, funke.Scene) || funke.IsScript(owner);
        // Members of the script class itself (fields the user declared) are the user's data, not engine state.
        if (!engineObject || !funke.IsFunkeType(owner)) return null;
        return owner.Name + "." + symbol.Name;
    }
}
