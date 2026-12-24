using System;
using System.Runtime.InteropServices;
using System.Threading;
using Funke.Components;
using Funke.Coroutines;

namespace Funke.Interop;
/// <summary>
/// Layout must match the C++ ManagedCallbacks struct exactly.
/// </summary>
[StructLayout(LayoutKind.Sequential)]
internal unsafe struct ManagedCallbacksStruct
{
    public delegate* unmanaged<byte*, ulong, int> CreateScriptInstance;
    public delegate* unmanaged<int, void> DestroyScriptInstance;
    public delegate* unmanaged<int, void> InvokeStart;
    public delegate* unmanaged<int, void> InvokeUpdate;
    public delegate* unmanaged<int, void> InvokeOnDestroy;
    public delegate* unmanaged<int, void> InvokeOnEnable;
    public delegate* unmanaged<int, void> InvokeOnDisable;
    public delegate* unmanaged<int, ulong, ulong, ulong, ulong, float, float, ulong, ulong, void> InvokeCollisionEnter2D;
    public delegate* unmanaged<int, ulong, ulong, ulong, ulong, float, float, ulong, ulong, void> InvokeCollisionStay2D;
    public delegate* unmanaged<int, ulong, ulong, ulong, ulong, float, float, ulong, ulong, void> InvokeCollisionExit2D;
    public delegate* unmanaged<byte*, int> ClassExists;
    public delegate* unmanaged<byte*, int> LoadUserAssembly; // 1 loaded, -1 previous retained, 0 unavailable.
    public delegate* unmanaged<void> UnloadUserAssembly;
    public delegate* unmanaged<int, byte*> GetScriptFields;
    public delegate* unmanaged<int, byte*, byte*, void> SetScriptField;
    public delegate* unmanaged<byte*, byte*> GetClassFieldDefs;
    public delegate* unmanaged<void> RaiseApplicationStart;
    public delegate* unmanaged<void> RaiseApplicationPaused;
    public delegate* unmanaged<void> RaiseApplicationQuit;
    public delegate* unmanaged<int, void> RaiseFocusChanged;
    public delegate* unmanaged<int, void> RaiseKeyDown;
    public delegate* unmanaged<int, void> RaiseKeyUp;
    public delegate* unmanaged<int, void> RaiseMouseDown;
    public delegate* unmanaged<int, void> RaiseMouseUp;
    public delegate* unmanaged<float, void> RaiseMouseScroll;
    public delegate* unmanaged<float, float, void> RaiseMouseMove;
    public delegate* unmanaged<byte*, void> RaiseBeforeSceneLoaded;
    public delegate* unmanaged<byte*, void> RaiseSceneLoaded;
    public delegate* unmanaged<byte*, void> RaiseBeforeSceneUnloaded;
    public delegate* unmanaged<byte*, void> RaiseSceneUnloaded;
    public delegate* unmanaged<byte*, byte*, int> CreateSceneSystemInstance;
    public delegate* unmanaged<int, void> DestroySceneSystemInstance;
    public delegate* unmanaged<int, void> InvokeSceneSystemStart;
    public delegate* unmanaged<int, void> InvokeSceneSystemUpdate;
    public delegate* unmanaged<int, void> InvokeSceneSystemEnable;
    public delegate* unmanaged<int, void> InvokeSceneSystemDisable;
    public delegate* unmanaged<int, void> InvokeSceneSystemDestroy;
    public delegate* unmanaged<byte*, int> SceneSystemClassExists;
    public delegate* unmanaged<byte*, int> CreateGlobalSystemInstance;
    public delegate* unmanaged<int, void> DestroyGlobalSystemInstance;
    public delegate* unmanaged<int, void> InvokeGlobalSystemInitialize;
    public delegate* unmanaged<int, void> InvokeGlobalSystemUpdate;
    public delegate* unmanaged<int, void> InvokeGlobalSystemEnable;
    public delegate* unmanaged<int, void> InvokeGlobalSystemDisable;
    public delegate* unmanaged<byte*, int> GlobalSystemClassExists;

    // ── New lifecycle slots (appended for binary compat) ──
    public delegate* unmanaged<int, void> InvokeAwake;
    public delegate* unmanaged<int, void> InvokeFixedUpdate;
    public delegate* unmanaged<int, void> InvokeSceneSystemAwake;
    public delegate* unmanaged<int, void> InvokeSceneSystemFixedUpdate;
    public delegate* unmanaged<int, void> InvokeGlobalSystemFixedUpdate;

    // ── SceneSystem field reflection (appended for binary compat) ──
    public delegate* unmanaged<int, byte*> GetSceneSystemFields;
    public delegate* unmanaged<int, byte*, byte*, void> SetSceneSystemField;

    public delegate* unmanaged<void> RaiseUiEventDispatch;

    // ── Coroutine pump (appended for binary compat) ──
    public delegate* unmanaged<float, void> PumpCoroutinesUpdate;
    public delegate* unmanaged<void> PumpCoroutinesFixedUpdate;

    // ── Inspector event bindings (appended for binary compat) ──
    // Order must match ScriptGlue.hpp's ManagedCallbacks struct exactly.
    public delegate* unmanaged<byte*, byte*, int, int> GetInvokableMethodsBuffer;
    // Typed-argument variant: argKind is the byte value of
    // InspectorEventArgKind, argValue is the encoded string per the kind
    // (or null when argKind == 0 / Void).
    public delegate* unmanaged<int, byte*, byte, byte*, int> InvokeScriptMethodByName;

    // ── Window events (appended for binary compat) ──
    // Routed from Application::DispatchEvent on WindowResizeEvent.
    public delegate* unmanaged<void> RaiseWindowResize;
    public delegate* unmanaged<uint, void> RaiseEnterChar;

    // ── Play-mode lifecycle (appended for binary compat) ──
    // Called on stop BEFORE scene snapshot restore; sweeps play-mode static event subscribers to prevent edit-mode ghost firings.
    public delegate* unmanaged<void> OnPlayModeExited;

    // ── DataAsset (appended for binary compat) ──
    // Order must match ScriptGlue.hpp's ManagedCallbacks struct exactly.
    public delegate* unmanaged<byte*, ulong, int> CreateDataAssetInstance;
    public delegate* unmanaged<ulong, void> DestroyDataAssetInstance;
    public delegate* unmanaged<ulong, byte*> GetDataAssetFields;
    public delegate* unmanaged<ulong, byte*, byte*, void> SetDataAssetField;
    public delegate* unmanaged<byte*, int> DataAssetClassExists;
    public delegate* unmanaged<byte*, int, int> GetDataAssetTypes;

    // ── Native→managed entity invalidation (appended for binary compat) ──
    public delegate* unmanaged<ulong, void> NotifyEntityDestroyed;

    // ── Sensor overlaps (appended for binary compat) ──
    public delegate* unmanaged<int, int, ulong, ulong, ulong, ulong, ulong, ulong, void> InvokeTrigger2D;

    // ── 3D contacts (appended for binary compat) ──
    public delegate* unmanaged<int, int, int, ulong, ulong, float, float, float, float, float, float, float, float, float, void> InvokeCollision3D;

    // ── Editor windows from C# (appended for binary compat) ──
    public delegate* unmanaged<byte*, int, int> GetEditorWindowTypes;
    public delegate* unmanaged<byte*, int> DrawEditorWindow;
    public delegate* unmanaged<byte*, void> CloseEditorWindow;

    // ── Dev console (appended for binary compat) ──
    public delegate* unmanaged<byte*, int, int> GetDevCommands;
    public delegate* unmanaged<byte*, byte*, int, int> ExecuteDevCommand;

    // ── Script callback mask (appended for binary compat) ──
    public delegate* unmanaged<int, int> GetScriptCallbackMask;

    // ── Game localization (appended for binary compat) ──
    public delegate* unmanaged<byte*, int, int> GetSavedLanguage;
    public delegate* unmanaged<void> RaiseLanguageChanged;

    // ── Package scripts (appended for binary compat) ──
    public delegate* unmanaged<byte*, int, int> GetPackageScriptTypes;
    public delegate* unmanaged<ulong, int, byte*, ulong, void> SceneLoadCompleted;
    public delegate* unmanaged<void> PumpSceneLoadRequests;
    public delegate* unmanaged<ulong, uint, void> NotifyComponentRemoved;
    public delegate* unmanaged<ulong*, int, void> NotifyEntitiesDestroyed;
    public delegate* unmanaged<ulong*, int, uint, void> NotifyComponentsRemoved;
    public delegate* unmanaged<ulong*, ulong*, int*, int, void> AssetLoadsCompleted;
    public delegate* unmanaged<int, byte*, int, byte*, int, void> PlatformEvent;
    public delegate* unmanaged<int, uint, int, void> RaiseGamepadConnection;
    public delegate* unmanaged<double, double, double, double, double, double, void> RaiseWorldOriginShifted;
    public delegate* unmanaged<ulong*, ulong*, void> QueryManagedMemory;
}

/// <summary>Guards the native/managed function-pointer tables against layout drift before either is touched.</summary>
internal static class InteropHandshake
{
    // Bump together with k_ScriptInteropLayoutVersion (ScriptGlue.hpp) on any add/remove/reorder in either table.
    internal const int LayoutVersion = 90;

    // Codes are mirrored in ScriptEngine::LoadCoreAssembly.
    internal const int Ok = 0;
    internal const int VersionMismatch = -2;
    internal const int NativeBindingsSizeMismatch = -3;
    internal const int ManagedCallbacksSizeMismatch = -4;

    internal static unsafe int Validate(int nativeBindingsSize, int managedCallbacksSize, int layoutVersion, out string? error)
        => Validate(nativeBindingsSize, managedCallbacksSize, layoutVersion,
            sizeof(NativeBindingsStruct), sizeof(ManagedCallbacksStruct), LayoutVersion, out error);

    internal static int Validate(
        int nativeBindingsSize, int managedCallbacksSize, int layoutVersion,
        int expectedNativeBindingsSize, int expectedManagedCallbacksSize, int expectedLayoutVersion,
        out string? error)
    {
        if (layoutVersion != expectedLayoutVersion)
        {
            error = $"interop layout version mismatch: native {layoutVersion}, managed {expectedLayoutVersion}";
            return VersionMismatch;
        }
        if (nativeBindingsSize != expectedNativeBindingsSize)
        {
            error = $"NativeBindings size mismatch: native {nativeBindingsSize} bytes, managed {expectedNativeBindingsSize} bytes";
            return NativeBindingsSizeMismatch;
        }
        if (managedCallbacksSize != expectedManagedCallbacksSize)
        {
            error = $"ManagedCallbacks size mismatch: native {managedCallbacksSize} bytes, managed {expectedManagedCallbacksSize} bytes";
            return ManagedCallbacksSizeMismatch;
        }
        error = null;
        return Ok;
    }
}

/// <summary>Entry point called from C++ via hostfxr; exchanges native/managed function pointers.</summary>
internal static class ScriptHostBridge
{
    [UnmanagedCallersOnly]
    public static unsafe int ConfigureResourceLifecycle(delegate* unmanaged<int> isPlaying)
    {
        Funke.Jobs.ScriptResourceScope.IsPlaying = isPlaying;
        return 0;
    }

    [UnmanagedCallersOnly]
    public static int ResourceLifecycle(int operation)
    {
        try
        {
            bool playOnly = operation == 1 || operation == 3;
            if (operation == 3 || operation == 4) { Funke.Jobs.ScriptResourceScope.Resume(playOnly); return 1; }
            if (Funke.Jobs.ScriptResourceScope.Drain(playOnly, operation == 5 ? -1 : 5000)) return 1;
            Log.Error($"Script resource teardown refused: {Funke.Jobs.ScriptResourceScope.ActiveCount} jobs still running after 5 seconds.");
            return 0;
        }
        catch (Exception ex) { Log.Error($"Script resource teardown failed: {ex}"); return 0; }
    }

    [UnmanagedCallersOnly]
    internal static unsafe int ConfigureComponentLayouts(delegate* unmanaged<byte*, byte*, int, int> query)
    {
        try
        {
            ComponentTypes.NativeLayoutQuery = query;
            ComponentTypes.RunAllStaticInitializers();
            return 0;
        }
        catch (Exception ex)
        {
            Log.Error($"Native component layout validation failed: {ex.Message}");
            return -1;
        }
    }

    [UnmanagedCallersOnly]
    internal static int CaptureReloadState()
    {
        try { ScriptInstanceManager.CaptureReloadState(); return 1; }
        catch (Exception ex) { Log.Error($"Hot reload capture failed; active instances retained: {ex.Message}"); return 0; }
    }

    [UnmanagedCallersOnly]
    internal static void ClearReloadState() => ScriptInstanceManager.ClearReloadState();

    [UnmanagedCallersOnly]
    internal static void DiscardPreparedAssembly() => ScriptInstanceManager.DiscardPreparedAssembly();

    [UnmanagedCallersOnly]
    internal static int ResetRegisteredPlayState()
    {
        try { ScriptInstanceManager.ResetRegisteredPlayState(); return 1; }
        catch (Exception ex) { Log.Error(ex.ToString()); return 0; }
    }

    [UnmanagedCallersOnly]
    internal static unsafe int PrepareUserAssembly(byte* path, byte* error, int capacity)
    {
        try
        {
            ScriptInstanceManager.PrepareUserAssemblyPath(Marshal.PtrToStringUTF8((nint)path)!);
            if (error != null && capacity > 0) error[0] = 0;
            return 1;
        }
        catch (Exception ex)
        {
            byte[] message = System.Text.Encoding.UTF8.GetBytes(ex.Message);
            if (error != null && capacity > 0)
            {
                int count = Math.Min(message.Length, capacity - 1);
                message.AsSpan(0, count).CopyTo(new Span<byte>(error, count));
                error[count] = 0;
            }
            return 0;
        }
    }

    [UnmanagedCallersOnly]
    internal static unsafe int Initialize(
        NativeBindingsStruct* nativeBindings,
        ManagedCallbacksStruct* managedCallbacks,
        int nativeBindingsSize,
        int managedCallbacksSize,
        int layoutVersion)
    {
        try
        {
            // Native logging is unusable until the table is trusted, so mismatches go to stderr; native logs the details too.
            int handshake = InteropHandshake.Validate(nativeBindingsSize, managedCallbacksSize, layoutVersion, out string? handshakeError);
            if (handshake != InteropHandshake.Ok)
            {
                Console.Error.WriteLine($"ScriptHostBridge.Initialize refused: {handshakeError}. Rebuild Funke-Engine and Funke-ScriptCore together.");
                return handshake;
            }

            NativeCallbacks.SetFrom(nativeBindings);

            managedCallbacks->CreateScriptInstance = &ScriptInstanceManager.CreateScriptInstance;
            managedCallbacks->DestroyScriptInstance = &ScriptInstanceManager.DestroyScriptInstance;
            managedCallbacks->InvokeStart = &ScriptInstanceManager.InvokeStart;
            managedCallbacks->InvokeUpdate = &ScriptInstanceManager.InvokeUpdate;
            managedCallbacks->InvokeOnDestroy = &ScriptInstanceManager.InvokeOnDestroy;
            managedCallbacks->InvokeOnEnable = &ScriptInstanceManager.InvokeOnEnable;
            managedCallbacks->InvokeOnDisable = &ScriptInstanceManager.InvokeOnDisable;
            managedCallbacks->InvokeCollisionEnter2D = &ScriptInstanceManager.InvokeCollisionEnter2D;
            managedCallbacks->InvokeCollisionStay2D = &ScriptInstanceManager.InvokeCollisionStay2D;
            managedCallbacks->InvokeCollisionExit2D = &ScriptInstanceManager.InvokeCollisionExit2D;
            managedCallbacks->ClassExists = &ScriptInstanceManager.ClassExists;
            managedCallbacks->LoadUserAssembly = &ScriptInstanceManager.LoadUserAssembly;
            managedCallbacks->UnloadUserAssembly = &ScriptInstanceManager.UnloadUserAssembly;
            managedCallbacks->GetScriptFields = &ScriptInstanceManager.GetScriptFields;
            managedCallbacks->SetScriptField = &ScriptInstanceManager.SetScriptField;
            managedCallbacks->GetClassFieldDefs = &ScriptInstanceManager.GetClassFieldDefs;
            managedCallbacks->RaiseApplicationStart = &ScriptInstanceManager.RaiseApplicationStart;
            managedCallbacks->RaiseApplicationPaused = &ScriptInstanceManager.RaiseApplicationPaused;
            managedCallbacks->RaiseApplicationQuit = &ScriptInstanceManager.RaiseApplicationQuit;
            managedCallbacks->RaiseFocusChanged = &ScriptInstanceManager.RaiseFocusChanged;
            managedCallbacks->RaiseKeyDown = &ScriptInstanceManager.RaiseKeyDown;
            managedCallbacks->RaiseKeyUp = &ScriptInstanceManager.RaiseKeyUp;
            managedCallbacks->RaiseMouseDown = &ScriptInstanceManager.RaiseMouseDown;
            managedCallbacks->RaiseMouseUp = &ScriptInstanceManager.RaiseMouseUp;
            managedCallbacks->RaiseMouseScroll = &ScriptInstanceManager.RaiseMouseScroll;
            managedCallbacks->RaiseMouseMove = &ScriptInstanceManager.RaiseMouseMove;
            managedCallbacks->RaiseBeforeSceneLoaded = &ScriptInstanceManager.RaiseBeforeSceneLoaded;
            managedCallbacks->RaiseSceneLoaded = &ScriptInstanceManager.RaiseSceneLoaded;
            managedCallbacks->RaiseBeforeSceneUnloaded = &ScriptInstanceManager.RaiseBeforeSceneUnloaded;
            managedCallbacks->RaiseSceneUnloaded = &ScriptInstanceManager.RaiseSceneUnloaded;
            managedCallbacks->CreateSceneSystemInstance = &ScriptInstanceManager.CreateSceneSystemInstance;
            managedCallbacks->DestroySceneSystemInstance = &ScriptInstanceManager.DestroySceneSystemInstance;
            managedCallbacks->InvokeSceneSystemStart = &ScriptInstanceManager.InvokeSceneSystemStart;
            managedCallbacks->InvokeSceneSystemUpdate = &ScriptInstanceManager.InvokeSceneSystemUpdate;
            managedCallbacks->InvokeSceneSystemEnable = &ScriptInstanceManager.InvokeSceneSystemEnable;
            managedCallbacks->InvokeSceneSystemDisable = &ScriptInstanceManager.InvokeSceneSystemDisable;
            managedCallbacks->InvokeSceneSystemDestroy = &ScriptInstanceManager.InvokeSceneSystemDestroy;
            managedCallbacks->SceneSystemClassExists = &ScriptInstanceManager.SceneSystemClassExists;
            managedCallbacks->CreateGlobalSystemInstance = &ScriptInstanceManager.CreateGlobalSystemInstance;
            managedCallbacks->DestroyGlobalSystemInstance = &ScriptInstanceManager.DestroyGlobalSystemInstance;
            managedCallbacks->InvokeGlobalSystemInitialize = &ScriptInstanceManager.InvokeGlobalSystemInitialize;
            managedCallbacks->InvokeGlobalSystemUpdate = &ScriptInstanceManager.InvokeGlobalSystemUpdate;
            managedCallbacks->InvokeGlobalSystemEnable = &ScriptInstanceManager.InvokeGlobalSystemEnable;
            managedCallbacks->InvokeGlobalSystemDisable = &ScriptInstanceManager.InvokeGlobalSystemDisable;
            managedCallbacks->GlobalSystemClassExists = &ScriptInstanceManager.GlobalSystemClassExists;

            // ── New lifecycle slots (appended for binary compat) ──
            managedCallbacks->InvokeAwake = &ScriptInstanceManager.InvokeAwake;
            managedCallbacks->InvokeFixedUpdate = &ScriptInstanceManager.InvokeFixedUpdate;
            managedCallbacks->InvokeSceneSystemAwake = &ScriptInstanceManager.InvokeSceneSystemAwake;
            managedCallbacks->InvokeSceneSystemFixedUpdate = &ScriptInstanceManager.InvokeSceneSystemFixedUpdate;
            managedCallbacks->InvokeGlobalSystemFixedUpdate = &ScriptInstanceManager.InvokeGlobalSystemFixedUpdate;

            // ── SceneSystem field reflection (appended for binary compat) ──
            managedCallbacks->GetSceneSystemFields = &ScriptInstanceManager.GetSceneSystemFields;
            managedCallbacks->SetSceneSystemField = &ScriptInstanceManager.SetSceneSystemField;

            // ── UI event dispatch (appended for binary compat) ──
            managedCallbacks->RaiseUiEventDispatch = &ScriptInstanceManager.RaiseUiEventDispatch;

            // ── Coroutine pump (appended for binary compat) ──
            managedCallbacks->PumpCoroutinesUpdate = &ScriptInstanceManager.PumpCoroutinesUpdate;
            managedCallbacks->PumpCoroutinesFixedUpdate = &ScriptInstanceManager.PumpCoroutinesFixedUpdate;

            // ── Inspector event bindings (appended for binary compat) ──
            managedCallbacks->GetInvokableMethodsBuffer = &ScriptInstanceManager.GetInvokableMethodsBuffer;
            managedCallbacks->InvokeScriptMethodByName = &ScriptInstanceManager.InvokeScriptMethodByName;

            // ── Window events (appended for binary compat) ──
            managedCallbacks->RaiseWindowResize = &ScriptInstanceManager.RaiseWindowResize;
            managedCallbacks->RaiseEnterChar = &ScriptInstanceManager.RaiseEnterChar;

            // ── Play-mode lifecycle (appended for binary compat) ──
            managedCallbacks->OnPlayModeExited = &ScriptInstanceManager.OnPlayModeExited;

            // ── DataAsset (appended for binary compat) ──
            managedCallbacks->CreateDataAssetInstance = &ScriptInstanceManager.CreateDataAssetInstance;
            managedCallbacks->DestroyDataAssetInstance = &ScriptInstanceManager.DestroyDataAssetInstance;
            managedCallbacks->GetDataAssetFields = &ScriptInstanceManager.GetDataAssetFields;
            managedCallbacks->SetDataAssetField = &ScriptInstanceManager.SetDataAssetField;
            managedCallbacks->DataAssetClassExists = &ScriptInstanceManager.DataAssetClassExists;
            managedCallbacks->GetDataAssetTypes = &ScriptInstanceManager.GetDataAssetTypesBuffer;

            // ── Native→managed entity invalidation (appended for binary compat) ──
            managedCallbacks->NotifyEntityDestroyed = &ScriptInstanceManager.NotifyEntityDestroyed;
            managedCallbacks->InvokeTrigger2D = &ScriptInstanceManager.InvokeTrigger2D;
            managedCallbacks->InvokeCollision3D = &ScriptInstanceManager.InvokeCollision3D;
            managedCallbacks->GetEditorWindowTypes = &EditorWindowRegistry.GetEditorWindowTypes;
            managedCallbacks->DrawEditorWindow = &EditorWindowRegistry.DrawEditorWindow;
            managedCallbacks->CloseEditorWindow = &EditorWindowRegistry.CloseEditorWindow;
            managedCallbacks->GetDevCommands = &DevCommandRegistry.GetDevCommands;
            managedCallbacks->ExecuteDevCommand = &DevCommandRegistry.ExecuteDevCommand;
            managedCallbacks->GetScriptCallbackMask = &ScriptInstanceManager.GetScriptCallbackMask;
            managedCallbacks->GetSavedLanguage = &Localization.GetSavedLanguage;
            managedCallbacks->RaiseLanguageChanged = &Localization.RaiseLanguageChangedFromNative;
            managedCallbacks->GetPackageScriptTypes = &PackageScriptRegistry.GetPackageScriptTypes;
            managedCallbacks->SceneLoadCompleted = &ScriptInstanceManager.SceneLoadCompleted;
            managedCallbacks->PumpSceneLoadRequests = &ScriptInstanceManager.PumpSceneLoadRequests;
            managedCallbacks->NotifyComponentRemoved = &ScriptInstanceManager.NotifyComponentRemoved;
            managedCallbacks->NotifyEntitiesDestroyed = &ScriptInstanceManager.NotifyEntitiesDestroyed;
            managedCallbacks->NotifyComponentsRemoved = &ScriptInstanceManager.NotifyComponentsRemoved;
            managedCallbacks->PlatformEvent = &ScriptInstanceManager.PlatformEvent;
            managedCallbacks->AssetLoadsCompleted = &ScriptInstanceManager.AssetLoadsCompleted;
            managedCallbacks->RaiseGamepadConnection = &ScriptInstanceManager.RaiseGamepadConnection;
            managedCallbacks->RaiseWorldOriginShifted = &WorldOrigin.RaiseShiftedFromNative;
            managedCallbacks->QueryManagedMemory = &ScriptInstanceManager.QueryManagedMemory;

            ScriptInstanceManager.SetCoreAssembly(typeof(ScriptHostBridge).Assembly);

            SynchronizationContext.SetSynchronizationContext(FunkeSynchronizationContext.Instance);
            return 0;
        }
        catch (Exception ex)
        {
            // Native logging is bound first thing above, so it usually works here; the console is the fallback.
            try { Log.Error($"ScriptHostBridge.Initialize failed: {ex}"); }
            catch { Console.Error.WriteLine($"ScriptHostBridge.Initialize failed: {ex}"); }
            return -1;
        }
    }
}
