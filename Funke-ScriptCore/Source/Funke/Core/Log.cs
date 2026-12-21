using System;
using System.Globalization;
using System.Runtime.CompilerServices;
using Funke.Interop;

namespace Funke;

/// <summary>
/// Logging interface that forwards messages to the native Funke logging system (spdlog).
/// </summary>
public static class Log
{
    public static event Action<string>? LogMessage;

    // The public LogMessage event runs user code, and Log.* is called from inside
    // the catch block of every native→managed entry point. A throwing subscriber
    // here would unwind back across the reverse-pinvoke boundary and crash the
    // process — defeating the very guards that call us. Swallow it and report
    // straight to native (which does NOT re-raise this event, so no recursion).
    internal static void RaiseLogMessage(string message)
    {
        Action<string>? handler = LogMessage;
        if (handler == null) return;
        try { handler(message); }
        catch (Exception ex) { InternalCalls.Log_Error($"Log.LogMessage subscriber threw: {ex}"); }
    }

    private static void Write(string message, string file, int line, Action<string, string, int> nativeWrite)
    {
        nativeWrite(message, file, line);
        RaiseLogMessage(message);
    }

    internal static void Print(object? obj, [CallerFilePath] string file = "", [CallerLineNumber] int line = 0) => Info(obj?.ToString() ?? "null", file, line);

    public static void Trace(string message, [CallerFilePath] string file = "", [CallerLineNumber] int line = 0) => Write(message, file, line, InternalCalls.Log_Trace);
    public static void Trace(object obj, [CallerFilePath] string file = "", [CallerLineNumber] int line = 0) => Trace(obj?.ToString() ?? "null", file, line);
    /// <summary>Interpolated messages are formatted with the invariant culture (<c>0.2</c>, never <c>0,2</c>).</summary>
    public static void Trace(ref LogInterpolatedStringHandler message, [CallerFilePath] string file = "", [CallerLineNumber] int line = 0) => Trace(message.ToStringAndClear(), file, line);

    public static void Info(string message, [CallerFilePath] string file = "", [CallerLineNumber] int line = 0) => Write(message, file, line, InternalCalls.Log_Info);
    public static void Info(object obj, [CallerFilePath] string file = "", [CallerLineNumber] int line = 0) => Info(obj?.ToString() ?? "null", file, line);
    /// <summary>Interpolated messages are formatted with the invariant culture (<c>0.2</c>, never <c>0,2</c>).</summary>
    public static void Info(ref LogInterpolatedStringHandler message, [CallerFilePath] string file = "", [CallerLineNumber] int line = 0) => Info(message.ToStringAndClear(), file, line);

    public static void Warn(string message, [CallerFilePath] string file = "", [CallerLineNumber] int line = 0) => Write(message, file, line, InternalCalls.Log_Warn);
    public static void Warn(object obj, [CallerFilePath] string file = "", [CallerLineNumber] int line = 0) => Warn(obj?.ToString() ?? "null", file, line);
    /// <summary>Interpolated messages are formatted with the invariant culture (<c>0.2</c>, never <c>0,2</c>).</summary>
    public static void Warn(ref LogInterpolatedStringHandler message, [CallerFilePath] string file = "", [CallerLineNumber] int line = 0) => Warn(message.ToStringAndClear(), file, line);

    public static void Error(string message, [CallerFilePath] string file = "", [CallerLineNumber] int line = 0) => Write(message, file, line, InternalCalls.Log_Error);
    public static void Error(object obj, [CallerFilePath] string file = "", [CallerLineNumber] int line = 0) => Error(obj?.ToString() ?? "null", file, line);
    /// <summary>Interpolated messages are formatted with the invariant culture (<c>0.2</c>, never <c>0,2</c>).</summary>
    public static void Error(ref LogInterpolatedStringHandler message, [CallerFilePath] string file = "", [CallerLineNumber] int line = 0) => Error(message.ToStringAndClear(), file, line);

}

/// <summary>
/// Formats <c>$"..."</c> messages passed to <see cref="Log"/> and <c>Print</c> with the invariant culture, so numbers
/// read <c>0.2</c> on every machine and test tools can parse the log. Player-facing text keeps the player's culture
/// (<see cref="Localization"/>, <c>ToString()</c>, <c>string.Format</c>).
/// </summary>
[InterpolatedStringHandler]
public ref struct LogInterpolatedStringHandler
{
    private DefaultInterpolatedStringHandler m_Inner;

    public LogInterpolatedStringHandler(int literalLength, int formattedCount)
        => m_Inner = new DefaultInterpolatedStringHandler(literalLength, formattedCount, CultureInfo.InvariantCulture);

    public void AppendLiteral(string value) => m_Inner.AppendLiteral(value);
    public void AppendFormatted<T>(T value) => m_Inner.AppendFormatted(value);
    public void AppendFormatted<T>(T value, string? format) => m_Inner.AppendFormatted(value, format);
    public void AppendFormatted<T>(T value, int alignment) => m_Inner.AppendFormatted(value, alignment);
    public void AppendFormatted<T>(T value, int alignment, string? format) => m_Inner.AppendFormatted(value, alignment, format);
    public void AppendFormatted(ReadOnlySpan<char> value) => m_Inner.AppendFormatted(value);
    public void AppendFormatted(ReadOnlySpan<char> value, int alignment = 0, string? format = null) => m_Inner.AppendFormatted(value, alignment, format);
    public void AppendFormatted(string? value) => m_Inner.AppendFormatted(value);
    public void AppendFormatted(string? value, int alignment = 0, string? format = null) => m_Inner.AppendFormatted(value, alignment, format);
    public void AppendFormatted(object? value, int alignment = 0, string? format = null) => m_Inner.AppendFormatted(value, alignment, format);

    public string ToStringAndClear() => m_Inner.ToStringAndClear();
}
