using System;
using System.Collections.Concurrent;
using System.Collections.Generic;
using System.Diagnostics.CodeAnalysis;
using System.Globalization;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Runtime.Loader;
using System.Text.Json;
using System.Threading;
using Funke.Components;
using Funke.Interop;

namespace Funke;

public enum EntityOrigin
{
    Scene = 0,
    Prefab = 1,
    Runtime = 2
}

public class Entity : IEquatable<Entity>
{
    public static readonly Entity Invalid = new(0);

    // Entity wrappers share component instances so UI subscriptions survive fresh Entity handles.
    private static readonly Dictionary<ulong, Dictionary<Type, Component>> s_ManagedComponentStore = new();
    private static ulong s_ManagedComponentStoreVersion;
    private static int s_ComponentTypeVersion;

    private sealed record NativeTypeCache(int Version, uint Id);

    private static class ComponentType<T> where T : Component, new()
    {
        internal static readonly bool IsScript = typeof(EntityScript).IsAssignableFrom(typeof(T));
        internal static NativeTypeCache? Cache;
    }

    private static uint GetNativeComponentTypeId<T>() where T : Component, new()
    {
        int version = Volatile.Read(ref s_ComponentTypeVersion);
        NativeTypeCache? cached = Volatile.Read(ref ComponentType<T>.Cache);
        if (cached != null && cached.Version == version)
            return cached.Id;
        uint id = GetNativeComponentTypeId(typeof(T));
        // Missing IDs can become available without a managed registration callback.
        if (id != 0)
            Volatile.Write(ref ComponentType<T>.Cache, new NativeTypeCache(version, id));
        return id;
    }

    private Dictionary<Type, Component>? m_ComponentCache;
    private ulong m_ComponentCacheVersion;
    private readonly ulong m_PrefabAssetGUID;

    protected Entity()
    {
        ID = 0;
        m_PrefabAssetGUID = 0;
    }

    internal Entity(ulong id)
    {
        ID = id;
        m_PrefabAssetGUID = 0;
    }

    private Entity(ulong id, ulong prefabAssetGuid)
    {
        ID = id;
        m_PrefabAssetGUID = prefabAssetGuid;
    }

    public readonly ulong ID;

    /// <summary>Checked value access for keeping a component reference beyond an immediate expression.
    /// Reacquire after a structural scene change; raw GetRef/QueryRef references cannot perform this validation.</summary>
    public bool TryGetHandle<T>(out ComponentHandle<T> handle) where T : unmanaged, IComponent
    {
        handle = default;
        return !IsPrefabAsset && ComponentHandle<T>.TryCreate(ID, out handle);
    }

    public ComponentHandle<T> GetHandle<T>() where T : unmanaged, IComponent
        => TryGetHandle<T>(out var handle) ? handle : throw new InvalidOperationException("Component is unavailable for checked access.");


    /// <summary>The entity with this <see cref="ID"/>, e.g. a hit returned by a package's native query; Invalid for 0.</summary>
    public static Entity FromID(ulong id) => id != 0 ? new Entity(id) : Invalid;

    internal bool IsPrefabAsset => m_PrefabAssetGUID != 0;
    public ulong RuntimeID => IsPrefabAsset ? 0 : InternalCalls.Entity_GetRuntimeID(ID);
    public ulong SceneGUID => IsPrefabAsset ? 0 : InternalCalls.Entity_GetSceneGUID(ID);
    public ulong PrefabGUID => IsPrefabAsset ? m_PrefabAssetGUID : InternalCalls.Entity_GetPrefabGUID(ID);
    public EntityOrigin Origin => IsPrefabAsset ? EntityOrigin.Prefab : (EntityOrigin)InternalCalls.Entity_GetOrigin(ID);
    public bool IsSceneEntity => !IsPrefabAsset && Origin == EntityOrigin.Scene;
    public bool IsPrefabInstance => IsPrefabAsset || (!IsPrefabAsset && Origin == EntityOrigin.Prefab);
    public bool IsRuntime => !IsPrefabAsset && Origin == EntityOrigin.Runtime;
    public bool IsStatic
    {
        get => !IsPrefabAsset && InternalCalls.Entity_GetIsStatic(ID);
        set
        {
            if (!IsPrefabAsset)
                InternalCalls.Entity_SetIsStatic(ID, value);
        }
    }

    // Own "Enabled" flag (inspector checkbox, Unity's activeSelf): stays true while an ancestor is disabled. Set while an ancestor is off, it takes effect when that ancestor turns on.
    public bool IsEnabled
    {
        get => !IsPrefabAsset && InternalCalls.Entity_GetIsEnabled(ID);
        set
        {
            if (!IsPrefabAsset)
                InternalCalls.Entity_SetIsEnabled(ID, value);
        }
    }

    // Effective state (Unity's activeInHierarchy): true only when this entity and all ancestors are enabled; matches DisabledTag filtering used by engine systems.
    public bool IsEnabledInHierarchy
        => !IsPrefabAsset && InternalCalls.Entity_GetIsEnabledInHierarchy(ID);

    /// <summary>Returns a live-scene <see cref="EntityRef"/> for this entity, for deferred ops like <see cref="EntityCommandBuffer.SetEnabled"/> / <see cref="EntityCommandBuffer.Destroy"/>. Throws for prefab assets and the invalid entity.</summary>
    public EntityRef ToCommandBufferRef()
    {
        if (ID == 0 || IsPrefabAsset)
            throw new InvalidOperationException("ToCommandBufferRef requires a valid live scene entity.");
        return new EntityRef(ID);
    }

    /// <summary>Compatibility accessor for packages built against the original 2D transform API.</summary>
    [Obsolete("Use Transform2D for explicit 2D access.")]
    public Transform2D? Transform => Transform2D;

    /// <summary>Cached 2D component, or null when absent; never adds a transform.</summary>
    public Transform2D? Transform2D => GetComponent<Transform2D>();

    /// <summary>Cached 3D component, or null when absent; never adds a transform.</summary>
    public Transform3D? Transform3D => GetComponent<Transform3D>();

    /// <summary>Physics membership for this entity, including colliders added later. Combine layers with |.
    /// Assigning this overrides individual 2D collider layers; 3D compound bodies use their Rigidbody owner's layer.</summary>
    public PhysicsLayer Layer
    {
        get => IsPrefabAsset ? PhysicsLayer.None : PhysicsLayer.FromMask(InternalCalls.Entity_GetLayer(ID));
        set
        {
            if (IsPrefabAsset) throw new InvalidOperationException("Set Layer on a scene entity or prefab instance.");
            InternalCalls.Entity_SetLayer(ID, value.Mask);
        }
    }

    public string Name
    {
        get
        {
            if (IsPrefabAsset)
                return InternalCalls.Asset_GetDisplayName(m_PrefabAssetGUID);

            return GetComponent<NameComponent>()?.Name ?? "";
        }
        set
        {
            if (IsPrefabAsset)
                return;

            if (string.IsNullOrEmpty(value))
            {
                RemoveComponent<NameComponent>();
                return;
            }

            NameComponent? nameComp = GetComponent<NameComponent>() ?? AddComponent<NameComponent>();
            if (nameComp != null)
                nameComp.Name = value;
        }
    }

    public Entity? Child => GetChildAt(0);

    public Entity? Parent
    {
        get
        {
            if (IsPrefabAsset) return null;
            ulong parentId = InternalCalls.Entity_GetParent(ID);
            return parentId != 0 ? new Entity(parentId) : null;
        }
    }

    public int ChildCount => IsPrefabAsset ? 0 : InternalCalls.Entity_GetChildCount(ID);

    public Entity[] GetChildren()
    {
        if (IsPrefabAsset) return Array.Empty<Entity>();

        int count = InternalCalls.Entity_GetChildCount(ID);
        if (count <= 0) return Array.Empty<Entity>();

        ulong[] ids = new ulong[count];
        int actual = InternalCalls.Entity_GetChildren(ID, ids);

        var result = new List<Entity>(actual);
        for (int i = 0; i < actual; i++)
        {
            if (ids[i] == 0) continue;
            result.Add(new Entity(ids[i]));
        }
        return result.ToArray();
    }

    public Entity? GetChildAt(int index)
    {
        if (IsPrefabAsset || index < 0) return null;
        ulong childId = InternalCalls.Entity_GetChildAt(ID, index);
        return childId != 0 ? new Entity(childId) : null;
    }

    /// <summary>
    /// Reparents this entity under <paramref name="parent"/> (pass null to detach to the scene root).
    /// When <paramref name="worldPositionStays"/> is true the entity keeps its world position,
    /// rotation and scale — only its local transform is re-derived against the new parent.
    /// Pass false to keep the local transform instead, letting the entity move with the new parent's frame.
    /// </summary>
    public bool SetParent(Entity? parent, bool worldPositionStays = true)
    {
        if (IsPrefabAsset) return false;
        ulong parentId = parent != null && parent != Entity.Invalid ? parent.ID : 0;
        return InternalCalls.Entity_SetParent(ID, parentId, worldPositionStays);
    }

    private static readonly Dictionary<Type, string> s_BuiltInComponentNames = new()
    {
        { typeof(NameComponent),         "Name" },
        { typeof(Transform2D),           "Transform 2D" },
        { typeof(SpriteRenderer),        "Sprite Renderer" },
        { typeof(TextRenderer),          "Text Renderer" },
        { typeof(Camera2D),              "Camera 2D" },
        { typeof(Rigidbody2D),           "Rigidbody 2D" },
        { typeof(BoxCollider2D),         "Box Collider 2D" },
        { typeof(CircleCollider2D),      "Circle Collider 2D" },
        { typeof(PolygonCollider2D),     "Polygon Collider 2D" },
        { typeof(RevoluteJoint2D),       "Revolute Joint 2D" },
        { typeof(PrismaticJoint2D),      "Prismatic Joint 2D" },
        { typeof(WeldJoint2D),           "Weld Joint 2D" },
        { typeof(DistanceJoint2D),       "Distance Joint 2D" },
        { typeof(WheelJoint2D),          "Wheel Joint 2D" },
        { typeof(TerrainRenderer2D),     "Terrain Renderer 2D" },
        { typeof(MeshRenderer2D),        "Mesh Renderer 2D" },
        { typeof(AudioSource),           "Audio Source" },
        { typeof(ParticleSystem2D),      "Particle System 2D" },
        { typeof(Animator),              "Animator" },
        { typeof(PostProcessing2D),      "Post Processing" },
        { typeof(Transform3D),           "Transform 3D" },
        { typeof(Camera3D),              "Camera 3D" },
        { typeof(CameraFollowRig),       "Camera Follow Rig" },
        { typeof(MeshRenderer),          "Mesh Renderer" },
        { typeof(DirectionalLight),      "Directional Light" },
        { typeof(PointLight),            "Point Light" },
        { typeof(SpotLight),             "Spot Light" },
        { typeof(ReflectionProbe),       "Reflection Probe" },
        { typeof(LightProbeVolume),      "Light Probe Volume" },
        { typeof(PlanarReflection),      "Planar Reflection" },
        { typeof(ParticleSystem3D),      "Particle System 3D" },
        { typeof(SkinnedMeshRenderer),   "Skinned Mesh Renderer" },
        { typeof(Rigidbody3D),           "Rigidbody 3D" },
        { typeof(BoxCollider3D),         "Box Collider 3D" },
        { typeof(SphereCollider3D),      "Sphere Collider 3D" },
        { typeof(CapsuleCollider3D),     "Capsule Collider 3D" },
        { typeof(MeshCollider3D),        "Mesh Collider 3D" },
        { typeof(CharacterController3D), "Character Controller 3D" },
        { typeof(FixedJoint3D),          "Fixed Joint 3D" },
        { typeof(HingeJoint3D),          "Hinge Joint 3D" },
        { typeof(DistanceJoint3D),       "Distance Joint 3D" },

        // Strings must match native display names in BuiltInComponentRegistration.cpp; class names alone lack the "2D" suffix that RectTransform2DComponent uses on the C++ side.
        { typeof(Funke.UI.RectTransform),  "Rect Transform 2D" },
        { typeof(Funke.UI.Image),          "Image" },
        { typeof(Funke.UI.Interactable),   "Interactable" },
        { typeof(Funke.UI.Button),         "Button" },
        { typeof(Funke.UI.Slider),         "Slider" },
        { typeof(Funke.UI.Toggle),         "Toggle" },
        { typeof(Funke.UI.InputField),     "Input Field" },
        { typeof(Funke.UI.Dropdown),       "Dropdown" },

        { typeof(Funke.UI.ScrollRect),            "Scroll Rect" },
        { typeof(Funke.UI.Scrollbar),             "Scrollbar" },
        { typeof(Funke.UI.Mask),                  "Mask" },
        { typeof(Funke.UI.CircularSlider),        "Circular Slider" },
        { typeof(Funke.UI.HorizontalLayoutGroup), "Horizontal Layout Group" },
        { typeof(Funke.UI.VerticalLayoutGroup),   "Vertical Layout Group" },
        { typeof(Funke.UI.GridLayoutGroup),       "Grid Layout Group" },
        { typeof(Funke.UI.ContentSizeFitter),     "Content Size Fitter" },
        { typeof(Funke.UI.WidthConstraint),       "Width Constraint" },
        { typeof(Funke.UI.LocalizedText),         "Localized Text" },
    };

    private sealed class ComponentMetadata
    {
        public readonly ConcurrentDictionary<Type, string> NativeNames = new();
        public readonly ConcurrentDictionary<Type, uint> NativeTypeIds = new();
        public readonly HashSet<Module> InitializedModules = new();
        public bool Unloaded;

        public void Unload(AssemblyLoadContext context)
        {
            lock (this)
            {
                Unloaded = true;
                NativeNames.Clear();
                NativeTypeIds.Clear();
                InitializedModules.Clear();
                Interlocked.Increment(ref s_ComponentTypeVersion);
            }
        }
    }

    // A context owns its metadata until unload; the registry must not own the context.
    private static readonly ConditionalWeakTable<AssemblyLoadContext, ComponentMetadata> s_ComponentMetadata = new();

    private static ComponentMetadata GetComponentMetadata(Assembly assembly)
    {
        AssemblyLoadContext context = AssemblyLoadContext.GetLoadContext(assembly)!;
        if (s_ComponentMetadata.TryGetValue(context, out ComponentMetadata? metadata))
            return metadata;

        lock (s_ComponentMetadata)
        {
            if (s_ComponentMetadata.TryGetValue(context, out metadata))
                return metadata;
            metadata = new ComponentMetadata();
            if (context == AssemblyLoadContext.GetLoadContext(typeof(Entity).Assembly))
            {
                foreach (var pair in s_BuiltInComponentNames)
                    metadata.NativeNames.TryAdd(pair.Key, pair.Value);
            }
            context.Unloading += metadata.Unload;
            s_ComponentMetadata.Add(context, metadata);
            return metadata;
        }
    }

    private static bool TryGetRegisteredNativeName(Type type, out string? name)
    {
        ComponentMetadata metadata = GetComponentMetadata(type.Assembly);
        return metadata.NativeNames.TryGetValue(type, out name);
    }

    private static string? GetNativeName<T>() where T : Component, new() => GetComponentName(typeof(T));

    private static string? GetComponentName(Type type)
    {
        if (TryGetRegisteredNativeName(type, out string? name))
            return name;
        if (EnsureModuleInitialized(type.Module) && TryGetRegisteredNativeName(type, out name))
            return name;

        return type.IsSubclassOf(typeof(Component)) ? ScriptInstanceManager.TypeIdentity(type) : null;
    }

    // Package module initializers must register their wrappers before lookup completes.
    private static bool EnsureModuleInitialized(Module module)
    {
        if (module.Assembly == typeof(Entity).Assembly)
            return false;
        ComponentMetadata metadata = GetComponentMetadata(module.Assembly);
        lock (metadata)
        {
            if (metadata.Unloaded || metadata.InitializedModules.Contains(module))
                return false;
        }
        RuntimeHelpers.RunModuleConstructor(module.ModuleHandle);
        lock (metadata)
        {
            if (metadata.Unloaded)
                return false;
            metadata.InitializedModules.Add(module);
        }
        return true;
    }

    private static Type? FindRegisteredComponentType(string name)
    {
        GetComponentMetadata(typeof(Entity).Assembly);
        foreach (var entry in s_ComponentMetadata)
        {
            lock (entry.Value)
            {
                foreach (var pair in entry.Value.NativeNames)
                {
                    Type type = pair.Key;
                    if (string.Equals(pair.Value, name, StringComparison.Ordinal)
                        || string.Equals(type.Name, name, StringComparison.Ordinal)
                        || string.Equals(type.FullName, name, StringComparison.Ordinal))
                    {
                        return type;
                    }
                }
            }
        }
        return null;
    }

    private static Type? ResolveComponentTypeByName(string name)
    {
        if (string.IsNullOrWhiteSpace(name))
            return null;

        Type? registered = FindRegisteredComponentType(name);
        if (registered != null)
            return registered;

        bool initializedPackage = false;
        foreach (Assembly assembly in AppDomain.CurrentDomain.GetAssemblies())
        {
            if (assembly.GetName().Name?.StartsWith("Pkg.", StringComparison.Ordinal) == true)
                initializedPackage |= EnsureModuleInitialized(assembly.ManifestModule);
        }
        if (initializedPackage && (registered = FindRegisteredComponentType(name)) != null)
            return registered;

        bool canonical = name.StartsWith("type:", StringComparison.Ordinal);
        if (canonical) name = name[5..];
        Type? match = null;
        foreach (Assembly assembly in AppDomain.CurrentDomain.GetAssemblies())
        {
            AssemblyLoadContext context = AssemblyLoadContext.GetLoadContext(assembly)!;
            if (s_ComponentMetadata.TryGetValue(context, out ComponentMetadata? metadata))
            {
                lock (metadata)
                {
                    if (metadata.Unloaded)
                        continue;
                }
            }

            Type[] types;
            try { types = assembly.GetTypes(); }
            catch (ReflectionTypeLoadException ex)
            {
                List<Type> loadedTypes = new();
                foreach (Type? type in ex.Types)
                {
                    if (type != null)
                        loadedTypes.Add(type);
                }
                types = loadedTypes.ToArray();
            }

            foreach (Type type in types)
            {
                if (!type.IsSubclassOf(typeof(Component)))
                    continue;

                if ((!canonical && string.Equals(type.Name, name, StringComparison.Ordinal))
                    || string.Equals(type.FullName, name, StringComparison.Ordinal))
                {
                    if (match != null && match != type) return null;
                    match = type;
                }
            }
        }

        return match;
    }

    /// <summary>The prefab asset with this GUID (<see cref="PrefabGUID"/>), ready for <see cref="Instantiate(Entity)"/>; Invalid for 0.</summary>
    public static Entity FromPrefabGUID(ulong prefabGuid)
        => prefabGuid != 0 ? new Entity(0, prefabGuid) : Invalid;

    internal static string? GetNativeComponentName<T>() where T : Component, new() => GetNativeName<T>();
    /// <summary>
    /// For packages with a native layer: maps the C# wrapper of a package component to the name it
    /// was registered under natively, so GetComponent/AddComponent treat it like a built-in component.
    /// Call it once, e.g. from a [ModuleInitializer] in the package assembly.
    /// </summary>
    public static void RegisterNativeComponent<T>(string nativeName) where T : Component, new()
    {
        if (string.IsNullOrWhiteSpace(nativeName))
            throw new ArgumentException("A native component name is required.", nameof(nativeName));
        ComponentMetadata metadata = GetComponentMetadata(typeof(T).Assembly);
        bool renamed = false;
        lock (metadata)
        {
            if (!metadata.Unloaded)
            {
                renamed = metadata.NativeNames.TryGetValue(typeof(T), out string? previousName)
                    && !string.Equals(previousName, nativeName, StringComparison.Ordinal);
                metadata.NativeNames[typeof(T)] = nativeName;
                metadata.NativeTypeIds.TryRemove(typeof(T), out _);
                Interlocked.Increment(ref s_ComponentTypeVersion);
            }
        }
        if (renamed)
        {
            foreach (var pair in s_ManagedComponentStore)
            {
                if (pair.Value.Remove(typeof(T), out Component? component))
                    component.Invalidate();
                if (pair.Value.Count == 0)
                    s_ManagedComponentStore.Remove(pair.Key);
            }
        }
    }

    internal static bool TryGetNativeComponentName(Type type, out string? name)
    {
        if (TryGetRegisteredNativeName(type, out name))
            return true;
        if (EnsureModuleInitialized(type.Module) && TryGetRegisteredNativeName(type, out name))
            return true;

        if (type.IsValueType && typeof(IComponent).IsAssignableFrom(type))
        {
            name = ComponentTypes.TryGetNativeName(type);
            return name != null;
        }

        name = null;
        return false;
    }

    private void EnsureComponentCacheCurrent()
    {
        if (m_ComponentCacheVersion == s_ManagedComponentStoreVersion)
            return;
        m_ComponentCache = null;
        m_ComponentCacheVersion = s_ManagedComponentStoreVersion;
    }

    private void InvalidateCachedComponent(Type type)
    {
        if (m_ComponentCache != null && m_ComponentCache.Remove(type, out Component? cached))
            cached.Invalidate();

        InvalidateManagedComponent(ID, type);
    }

    private void InvalidateAllCachedComponents()
    {
        InvalidateManagedComponents(ID);
        if (m_ComponentCache != null)
        {
            foreach (var pair in m_ComponentCache)
                pair.Value.Invalidate();
            m_ComponentCache.Clear();
        }
    }

    private static void InvalidateManagedComponent(ulong entityID, Type type)
    {
        if (!s_ManagedComponentStore.TryGetValue(entityID, out Dictionary<Type, Component>? components))
            return;
        if (components.Remove(type, out Component? component))
            component.Invalidate();
        if (components.Count == 0)
            s_ManagedComponentStore.Remove(entityID);
    }

    private static void InvalidateManagedComponents(ulong entityID)
    {
        if (s_ManagedComponentStore.Count == 0 || !s_ManagedComponentStore.Remove(entityID, out Dictionary<Type, Component>? components))
            return;
        foreach (var pair in components)
            pair.Value.Invalidate();
        components.Clear();
    }

    internal static void OnNativeEntityDestroyed(ulong entityID)
    {
        InvalidateManagedComponents(entityID);
    }

    internal static bool HasManagedComponentWrappers => s_ManagedComponentStore.Count != 0;

    internal static bool TryInvalidateSparseEntityBatch(ReadOnlySpan<ulong> entityIDs)
    {
        if (s_ManagedComponentStore.Count == 0) return true;
        if (entityIDs.Length < 256 || s_ManagedComponentStore.Count > 64) return false;

        // Scene-thread playback can remove dictionary entries while enumerating them.
        // For a small wrapper cache, a vectorized ID scan avoids hashing every destroyed entity.
        foreach (var entry in s_ManagedComponentStore)
        {
            if (entityIDs.Contains(entry.Key))
                InvalidateManagedComponents(entry.Key);
        }
        return true;
    }

    internal static uint GetNativeComponentTypeId(Type type)
    {
        ComponentMetadata metadata = GetComponentMetadata(type.Assembly);
        if (metadata.NativeTypeIds.TryGetValue(type, out uint typeId))
            return typeId;
        string? name = GetComponentName(type);
        if (name == null)
            return 0;
        typeId = InternalCalls.Component_GetTypeId(name);
        if (typeId != 0)
            metadata.NativeTypeIds.TryAdd(type, typeId);
        return typeId;
    }

    internal static void OnNativeComponentRemoved(ulong entityID, uint nativeTypeId)
    {
        if (nativeTypeId == 0 || s_ManagedComponentStore.Count == 0 || !s_ManagedComponentStore.TryGetValue(entityID, out Dictionary<Type, Component>? components))
            return;
        foreach (var pair in components)
        {
            if (GetNativeComponentTypeId(pair.Key) != nativeTypeId)
                continue;
            pair.Value.Invalidate();
            components.Remove(pair.Key);
        }
        if (components.Count == 0)
            s_ManagedComponentStore.Remove(entityID);
    }

    // Play-exit keeps existing field references live; assembly unload invalidates them.
    internal static void ClearManagedComponentStore(bool invalidate = true)
    {
        if (invalidate)
        {
            foreach (var entity in s_ManagedComponentStore)
            {
                foreach (var component in entity.Value)
                    component.Value.Invalidate();
                entity.Value.Clear();
            }
        }
        s_ManagedComponentStore.Clear();
        s_ManagedComponentStoreVersion++;
        foreach (var entry in s_ComponentMetadata)
            entry.Value.NativeTypeIds.Clear();
        Interlocked.Increment(ref s_ComponentTypeVersion);
    }

    bool TryResolveScriptSlot(Type type, out string slot)
    {
        slot = ScriptInstanceManager.TypeIdentity(type);
        if (InternalCalls.Entity_HasScript(ID, slot)) return true;
        if (slot != type.Name && ScriptInstanceManager.IsUnambiguousScriptName(type.Name, type)
            && InternalCalls.Entity_HasScript(ID, type.Name)) {
            slot = type.Name;
            return true;
        }
        return false;
    }

    public T? AddComponent<T>() where T : Component, new()
    {
        if (IsPrefabAsset)
            return null;

        if (typeof(EntityScript).IsAssignableFrom(typeof(T)))
        {
            if (!TryResolveScriptSlot(typeof(T), out string slot) && !InternalCalls.Entity_AddScript(ID, slot))
                return null;
            return ScriptInstanceManager.GetScriptInstance(ID, typeof(T)) as T;
        }

        uint nativeTypeId = GetNativeComponentTypeId(typeof(T));
        bool added = nativeTypeId != 0
            ? InternalCalls.Entity_AddComponentByTypeId(ID, nativeTypeId)
            : GetNativeName<T>() is string name && InternalCalls.Entity_AddComponent(ID, name);
        if (!added)
            return null;

        return GetOrCreateComponentByType(typeof(T)) as T;
    }

    // IComponent variant — distinct name (not overload) because C# overload resolution ignores generic constraints (CS0111); use EntityCommandBuffer for bulk creation.
    public bool AddNativeComponent<T>() where T : unmanaged, IComponent
    {
        if (IsPrefabAsset)
            return false;

        return InternalCalls.Entity_AddComponentByTypeId(ID, ComponentTypes<T>.NativeId);
    }

    public bool HasComponent<T>() where T : Component, new()
    {
        if (IsPrefabAsset)
            return false;

        // Script branch (see AddComponent for the CS0111 rationale).
        if (ComponentType<T>.IsScript)
            return TryResolveScriptSlot(typeof(T), out _);

        uint nativeTypeId = GetNativeComponentTypeId<T>();
        return nativeTypeId != 0
            ? InternalCalls.Entity_HasComponentByTypeId(ID, nativeTypeId)
            : GetNativeName<T>() is string name && InternalCalls.Entity_HasComponent(ID, name);
    }

    /// Native (`IComponent`) variant — see <see cref="AddNativeComponent{T}"/>
    /// for the naming rationale.
    public bool HasNativeComponent<T>() where T : unmanaged, IComponent
    {
        if (IsPrefabAsset)
            return false;

        return InternalCalls.Entity_HasComponentByTypeId(ID, ComponentTypes<T>.NativeId);
    }

    public bool RemoveComponent<T>() where T : Component, new()
    {
        if (IsPrefabAsset)
            return false;

        // Script branch (see AddComponent for the CS0111 rationale).
        if (typeof(EntityScript).IsAssignableFrom(typeof(T))) {
            Type type = typeof(T);
            string canonical = ScriptInstanceManager.TypeIdentity(type);
            return InternalCalls.Entity_RemoveScript(ID, canonical)
                || (canonical != type.Name && ScriptInstanceManager.IsUnambiguousScriptName(type.Name, type)
                    && InternalCalls.Entity_RemoveScript(ID, type.Name));
        }

        uint nativeTypeId = GetNativeComponentTypeId(typeof(T));
        bool removed = nativeTypeId != 0
            ? InternalCalls.Entity_RemoveComponentByTypeId(ID, nativeTypeId)
            : GetNativeName<T>() is string name && InternalCalls.Entity_RemoveComponent(ID, name);
        if (removed || !HasComponent<T>())
            InvalidateCachedComponent(typeof(T));

        return removed;
    }

    public bool RemoveNativeComponent<T>() where T : unmanaged, IComponent
    {
        if (IsPrefabAsset)
            return false;

        return InternalCalls.Entity_RemoveComponentByTypeId(ID, ComponentTypes<T>.NativeId);
    }

    public T? GetComponent<T>() where T : Component, new()
    {
        if (IsPrefabAsset)
            return null;
        if (ComponentType<T>.IsScript)
            return ScriptInstanceManager.GetScriptInstance(ID, typeof(T)) as T;
        if (!HasComponent<T>())
        {
            InvalidateCachedComponent(typeof(T));
            return null;
        }
        return (T)GetOrCreateComponentByType(typeof(T));
    }

    public bool TryGetComponent<T>([NotNullWhen(true)] out T? value) where T : Component, new()
    {
        value = GetComponent<T>();
        return value != null;
    }

    public bool HasComponents<T1>()
        where T1 : Component, new()
        => HasComponent<T1>();

    public bool HasComponents<T1, T2>()
        where T1 : Component, new()
        where T2 : Component, new()
        => HasComponent<T1>() && HasComponent<T2>();

    public bool HasComponents<T1, T2, T3>()
        where T1 : Component, new()
        where T2 : Component, new()
        where T3 : Component, new()
        => HasComponent<T1>() && HasComponent<T2>() && HasComponent<T3>();

    public bool HasComponents<T1, T2, T3, T4>()
        where T1 : Component, new()
        where T2 : Component, new()
        where T3 : Component, new()
        where T4 : Component, new()
        => HasComponent<T1>() && HasComponent<T2>() && HasComponent<T3>()
           && HasComponent<T4>();

    public bool HasComponents<T1, T2, T3, T4, T5>()
        where T1 : Component, new()
        where T2 : Component, new()
        where T3 : Component, new()
        where T4 : Component, new()
        where T5 : Component, new()
        => HasComponent<T1>() && HasComponent<T2>() && HasComponent<T3>()
           && HasComponent<T4>() && HasComponent<T5>();

    public bool HasComponents<T1, T2, T3, T4, T5, T6>()
        where T1 : Component, new()
        where T2 : Component, new()
        where T3 : Component, new()
        where T4 : Component, new()
        where T5 : Component, new()
        where T6 : Component, new()
        => HasComponent<T1>() && HasComponent<T2>() && HasComponent<T3>()
           && HasComponent<T4>() && HasComponent<T5>() && HasComponent<T6>();

    public bool HasComponents<T1, T2, T3, T4, T5, T6, T7>()
        where T1 : Component, new()
        where T2 : Component, new()
        where T3 : Component, new()
        where T4 : Component, new()
        where T5 : Component, new()
        where T6 : Component, new()
        where T7 : Component, new()
        => HasComponent<T1>() && HasComponent<T2>() && HasComponent<T3>()
           && HasComponent<T4>() && HasComponent<T5>() && HasComponent<T6>()
           && HasComponent<T7>();

    public bool HasComponents<T1, T2, T3, T4, T5, T6, T7, T8>()
        where T1 : Component, new()
        where T2 : Component, new()
        where T3 : Component, new()
        where T4 : Component, new()
        where T5 : Component, new()
        where T6 : Component, new()
        where T7 : Component, new()
        where T8 : Component, new()
        => HasComponent<T1>() && HasComponent<T2>() && HasComponent<T3>()
           && HasComponent<T4>() && HasComponent<T5>() && HasComponent<T6>()
           && HasComponent<T7>() && HasComponent<T8>();

    public object? GetComponent(string componentOrScriptName)
    {
        Type? componentType = ResolveComponentTypeByName(componentOrScriptName);
        if (componentType != null)
            return GetComponentByType(componentType);

        return GetScript(componentOrScriptName);
    }

    public EntityScript? GetScript(string scriptName)
    {
        if (IsPrefabAsset)
            return null;

        return ScriptInstanceManager.GetScriptInstance(ID, scriptName);
    }

    /// <summary>Borrowed writable reference, or a null ref when absent (check Unsafe.IsNullRef before use).</summary>
    /// <remarks>Expires on structural changes; reacquire each frame. Ordinary assignment copies the struct. Transform access marks scene transforms dirty. Use GetRefOrThrow for required components.</remarks>
    public unsafe ref T GetNativeComponent<T>() where T : unmanaged, IComponent
    {
        void* p = InternalCalls.Entity_GetComponentPtr(ID, ComponentTypes<T>.NativeName);
        if (p == null) return ref Unsafe.NullRef<T>();
        return ref Unsafe.AsRef<T>(p);
    }

    /// <summary>Borrowed read-only reference, or a null ref when absent (check Unsafe.IsNullRef before use).</summary>
    /// <remarks>Expires on structural changes; reacquire each frame. Ordinary assignment copies the struct. Does not mark transforms dirty.</remarks>
    public unsafe ref readonly T GetNativeComponentReadOnly<T>() where T : unmanaged, IComponent
    {
        void* p = InternalCalls.Entity_GetComponentPtrReadOnly(ID, ComponentTypes<T>.NativeName);
        if (p == null) return ref Unsafe.NullRef<T>();
        return ref Unsafe.AsRef<T>(p);
    }

    /// <summary>Borrowed writable reference; throws InvalidOperationException when absent.</summary>
    /// <remarks>Expires on structural changes; reacquire each frame. Ordinary assignment copies the struct. Transform access marks scene transforms dirty.</remarks>
    public unsafe ref T GetRefOrThrow<T>() where T : unmanaged, IComponent
    {
        void* p = InternalCalls.Entity_GetComponentPtr(ID, ComponentTypes<T>.NativeName);
        if (p == null)
            throw new InvalidOperationException(
                $"Entity {ID} has no '{ComponentTypes<T>.NativeName}' component.");
        return ref Unsafe.AsRef<T>(p);
    }

    /// <summary>Borrowed writable 2D transform; throws InvalidOperationException when absent and marks scene transforms dirty.</summary>
    /// <remarks>Expires on structural changes; reacquire each frame. Use TransformRefReadOnly for reading.</remarks>
    /// <example><code>var copy = entity.TransformRefReadOnly;
    /// ref var transform = ref entity.TransformRef;</code>Only the second variable writes through to native storage; neither reference may outlive a structural change.</example>
    public unsafe ref Native.NativeTransform2D TransformRef
    {
        get
        {
            void* p = InternalCalls.Entity_GetComponentPtr(ID, Native.NativeTransform2D.NativeName);
            if (p == null)
                throw new InvalidOperationException(
                    $"Entity {ID} has no Transform 2D component.");
            return ref Unsafe.AsRef<Native.NativeTransform2D>(p);
        }
    }

    /// <summary>Borrowed read-only 2D transform; throws InvalidOperationException when absent without marking transforms dirty.</summary>
    /// <remarks>Expires on structural changes; reacquire each frame. Ordinary assignment copies the struct.</remarks>
    public unsafe ref readonly Native.NativeTransform2D TransformRefReadOnly
    {
        get
        {
            void* p = InternalCalls.Entity_GetComponentPtrReadOnly(ID, Native.NativeTransform2D.NativeName);
            if (p == null)
                throw new InvalidOperationException(
                    $"Entity {ID} has no Transform 2D component.");
            return ref Unsafe.AsRef<Native.NativeTransform2D>(p);
        }
    }

    /// <summary>Borrowed writable 3D transform; throws InvalidOperationException when absent.</summary>
    /// <remarks>Expires on structural changes; reacquire each frame. Use Transform3DRefReadOnly for reading.</remarks>
    public ref Native.NativeTransform3D Transform3DRef => ref GetRefOrThrow<Native.NativeTransform3D>();

    /// <summary>Borrowed read-only 3D transform; throws InvalidOperationException when absent.</summary>
    /// <remarks>Expires on structural changes; reacquire each frame. Ordinary assignment copies the struct.</remarks>
    public unsafe ref readonly Native.NativeTransform3D Transform3DRefReadOnly
    {
        get
        {
            void* p = InternalCalls.Entity_GetComponentPtrReadOnly(ID, Native.NativeTransform3D.NativeName);
            if (p == null)
                throw new InvalidOperationException($"Entity {ID} has no Transform 3D component.");
            return ref Unsafe.AsRef<Native.NativeTransform3D>(p);
        }
    }

    // Used by GetComponent<T> and script-field deserialization; both paths must return the same wrapper instance so UIEventDispatcher and user scripts share one subscription target.
    internal Component? GetComponentByType(Type type)
    {
        if (IsPrefabAsset)
            return null;

        if (typeof(EntityScript).IsAssignableFrom(type))
            return ScriptInstanceManager.GetScriptInstance(ID, type);

        uint nativeTypeId = GetNativeComponentTypeId(type);
        bool hasComponent = nativeTypeId != 0
            ? InternalCalls.Entity_HasComponentByTypeId(ID, nativeTypeId)
            : GetComponentName(type) is string name && InternalCalls.Entity_HasComponent(ID, name);
        if (!hasComponent)
        {
            InvalidateCachedComponent(type);
            return null;
        }

        return GetOrCreateComponentByType(type);
    }

    private Component GetOrCreateComponentByType(Type type)
    {
        EnsureComponentCacheCurrent();

        if (m_ComponentCache != null && m_ComponentCache.TryGetValue(type, out Component? cached) && cached.Entity.ID != 0)
            return cached;

        if (s_ManagedComponentStore.TryGetValue(ID, out Dictionary<Type, Component>? components))
        {
            m_ComponentCache = components;
            if (components.TryGetValue(type, out Component? storedComponent) && storedComponent.Entity.ID != 0)
                return storedComponent;
        }

        var component = (Component)Activator.CreateInstance(type)!;
        component.Entity = this;
        if (!TryGetRegisteredNativeName(type, out _))
            ApplyManagedFieldValues(component, InternalCalls.Entity_GetManagedComponentFields(ID, GetComponentName(type) ?? type.Name));

        m_ComponentCache ??= new Dictionary<Type, Component>();
        s_ManagedComponentStore[ID] = m_ComponentCache;
        m_ComponentCache[type] = component;
        return component;
    }

    private static void ApplyManagedFieldValues(Component component, string json)
    {
        if (string.IsNullOrWhiteSpace(json) || json == "{}")
            return;

        try
        {
            using JsonDocument doc = JsonDocument.Parse(json);
            if (doc.RootElement.ValueKind != JsonValueKind.Object)
                return;

            const BindingFlags k_Flags = BindingFlags.Public | BindingFlags.NonPublic | BindingFlags.Instance;
            Type type = component.GetType();
            foreach (JsonProperty property in doc.RootElement.EnumerateObject())
            {
                string raw = property.Value.GetString() ?? "";

                // Field path first (matches the historical behaviour and
                // is the cheap path).
                FieldInfo? field = type.GetField(property.Name, k_Flags);
                if (field != null)
                {
                    object? value = ParseManagedFieldValue(field.FieldType, raw);
                    if (value != null)
                        field.SetValue(component, value);
                    continue;
                }

                // Fall back to a public property setter — honours the same public-setter contract the inspector uses.
                PropertyInfo? prop = type.GetProperty(property.Name, k_Flags);
                if (prop == null) continue;
                if (!prop.CanWrite || prop.SetMethod == null || !prop.SetMethod.IsPublic) continue;

                object? propValue = ParseManagedFieldValue(prop.PropertyType, raw);
                if (propValue == null) continue;

                try
                {
                    prop.SetValue(component, propValue);
                }
                catch
                {
                }
            }
        }
        catch
        {
        }
    }

    private static object? ParseManagedFieldValue(Type type, string value)
    {
        CultureInfo ic = CultureInfo.InvariantCulture;

        if (type == typeof(string)) return value;
        if (type == typeof(bool)) return value == "true" || value == "True" || value == "1";
        if (type == typeof(float) && float.TryParse(value, NumberStyles.Float, ic, out float f)) return f;
        if (type == typeof(double) && double.TryParse(value, NumberStyles.Float, ic, out double d)) return d;
        if (type == typeof(int) && int.TryParse(value, NumberStyles.Integer, ic, out int i)) return i;
        if (type == typeof(uint) && uint.TryParse(value, NumberStyles.Integer, ic, out uint ui)) return ui;
        if (type == typeof(long) && long.TryParse(value, NumberStyles.Integer, ic, out long l)) return l;
        if (type == typeof(ulong) && ulong.TryParse(value, NumberStyles.Integer, ic, out ulong ul)) return ul;
        if (type == typeof(short) && short.TryParse(value, NumberStyles.Integer, ic, out short s)) return s;
        if (type == typeof(ushort) && ushort.TryParse(value, NumberStyles.Integer, ic, out ushort us)) return us;
        if (type == typeof(byte) && byte.TryParse(value, NumberStyles.Integer, ic, out byte b)) return b;
        if (type == typeof(sbyte) && sbyte.TryParse(value, NumberStyles.Integer, ic, out sbyte sb)) return sb;
        if (type == typeof(Entity)) return ParseEntityReference(value);
        if (type == typeof(Scene)) return Scene.FromAssetUUID(ParseAssetUUID(value));
        if (type == typeof(Texture)) return Texture.FromAssetUUID(ParseAssetUUID(value));
        if (type == typeof(Audio)) return Audio.FromAssetUUID(ParseAssetUUID(value));
        if (type == typeof(TextureRef)) return new TextureRef(ParseAssetUUID(value));
        if (type == typeof(AudioRef)) return new AudioRef(ParseAssetUUID(value));
        if (type == typeof(Material)) return Material.FromAssetUUID(ParseAssetUUID(value));
        if (type == typeof(ComputeShader)) return ComputeShader.FromAssetUUID(ParseAssetUUID(value));
        if (type == typeof(Mesh)) return Mesh.FromAssetUUID(ParseAssetUUID(value));
        if (type == typeof(AnimationClip)) return AnimationClip.FromAssetUUID(ParseAssetUUID(value));
        if (type == typeof(AnimatorController)) return AnimatorController.FromAssetUUID(ParseAssetUUID(value));

        string[] parts = value.Split(',', StringSplitOptions.TrimEntries);
        if (type == typeof(Vector2) && parts.Length >= 2)
            return new Vector2(float.Parse(parts[0], ic), float.Parse(parts[1], ic));
        if (type == typeof(Vector2Int) && parts.Length >= 2)
            return new Vector2Int(int.Parse(parts[0], ic), int.Parse(parts[1], ic));
        if (type == typeof(Vector3) && parts.Length >= 3)
            return new Vector3(float.Parse(parts[0], ic), float.Parse(parts[1], ic), float.Parse(parts[2], ic));
        if (type == typeof(Vector3Int) && parts.Length >= 3)
            return new Vector3Int(int.Parse(parts[0], ic), int.Parse(parts[1], ic), int.Parse(parts[2], ic));
        if (type == typeof(Vector4) && parts.Length >= 4)
            return new Vector4(float.Parse(parts[0], ic), float.Parse(parts[1], ic), float.Parse(parts[2], ic), float.Parse(parts[3], ic));
        if (type == typeof(Vector4Int) && parts.Length >= 4)
            return new Vector4Int(int.Parse(parts[0], ic), int.Parse(parts[1], ic), int.Parse(parts[2], ic), int.Parse(parts[3], ic));
        if (type == typeof(Color) && parts.Length >= 4)
            return new Color(float.Parse(parts[0], ic), float.Parse(parts[1], ic), float.Parse(parts[2], ic), float.Parse(parts[3], ic));

        return null;
    }

    internal static ulong ParseAssetUUID(string value)
    {
        if (string.IsNullOrWhiteSpace(value))
            return 0;

        if (ulong.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out ulong assetId))
            return assetId;

        return InternalCalls.Asset_GetOrCreateUUIDFromPath(value);
    }

    internal static Entity ParseEntityReference(string value)
    {
        if (string.IsNullOrWhiteSpace(value) || value == "0")
            return Invalid;

        if (value.StartsWith("prefab:", StringComparison.OrdinalIgnoreCase)
            && ulong.TryParse(value.AsSpan("prefab:".Length), NumberStyles.None, CultureInfo.InvariantCulture, out ulong prefabGuid))
        {
            return FromPrefabGUID(prefabGuid);
        }

        return ulong.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out ulong id) && id != 0
            ? new Entity(id)
            : Invalid;
    }

    public static Entity? FindByName(string name)
    {
        ulong id = InternalCalls.Entity_FindByName(name);
        return id != 0 ? new Entity(id) : null;
    }

    public static Entity Create(string? name = null)
    {
        ulong id = InternalCalls.Entity_Create(name);
        return id != 0 ? new Entity(id) : Invalid;
    }
    /// <summary>Creates a 2D entity (adds Transform2D) at a world position; Z is ignored. Prefer Create2D or Create3D, which name the space and the unit.</summary>
    public static Entity Create(string? name, Vector3 position)
    {
        ulong id = InternalCalls.Entity_Create(name);

        if (id != 0)
        {
            InternalCalls.Entity_AddComponent(id, GetNativeName<Transform2D>() ?? "");
            InternalCalls.Transform2D_SetPosition(id, position.X, position.Y);
        }

        return id != 0 ? new Entity(id) : Invalid;
    }
    /// <summary>Creates a 2D entity at a world position; Z is ignored. Prefer Create2D, which takes degrees. rotation is in radians, unlike Instantiate and Transform2D.Rotation, which use degrees.</summary>
    public static Entity Create(string? name, Vector3 position, float rotation)
    {
        ulong id = InternalCalls.Entity_Create(name);

        if (id != 0)
        {
            InternalCalls.Entity_AddComponent(id, GetNativeName<Transform2D>() ?? "");
            InternalCalls.Transform2D_SetPosition(id, position.X, position.Y);
            InternalCalls.Transform2D_SetRotation(id, rotation);
        }

        return id != 0 ? new Entity(id) : Invalid;
    }
    /// <summary>Creates a 2D entity under a parent; position and rotation are relative to the parent. Prefer Create2D, which takes degrees. rotation is in radians, unlike Instantiate and Transform2D.Rotation, which use degrees.</summary>
    public static Entity Create(string? name, Vector3 position, float rotation, Entity? parent)
    {
        ulong id = InternalCalls.Entity_Create(name);

        if (id != 0)
        {
            InternalCalls.Entity_AddComponent(id, GetNativeName<Transform2D>() ?? "");
            InternalCalls.Transform2D_SetPosition(id, position.X, position.Y);
            InternalCalls.Transform2D_SetRotation(id, rotation);

            ulong parentId = parent != null && parent != Entity.Invalid ? parent.ID : 0;
            // position/rotation are the local transform under the new parent; don't preserve world.
            InternalCalls.Entity_SetParent(id, parentId, worldPositionStays: false);
        }

        return id != 0 ? new Entity(id) : Invalid;
    }
    public static Entity Create(string? name, Entity? parent)
    {
        ulong id = InternalCalls.Entity_Create(name);

        if (id != 0)
        {
            InternalCalls.Entity_AddComponent(id, GetNativeName<Transform2D>() ?? "");

            ulong parentId = parent != null && parent != Entity.Invalid ? parent.ID : 0;
            InternalCalls.Entity_SetParent(id, parentId, worldPositionStays: false);
        }

        return id != 0 ? new Entity(id) : Invalid;
    }

    // Placed and parented first, so OnAwake sees the spawn position; OnStart still runs before the next OnUpdate.
    private static Entity Spawned(ulong id)
    {
        InternalCalls.Entity_CreateScriptInstances(id);
        return new Entity(id);
    }

    public static Entity Instantiate(Entity source)
    {
        if (source is null || source == Invalid)
            return Invalid;

        ulong id = source.IsPrefabAsset
            ? InternalCalls.Entity_InstantiatePrefab(source.PrefabGUID)
            : InternalCalls.Entity_Clone(source.ID);

        return id != 0 ? Spawned(id) : Invalid;
    }

    /// <summary>Clones a 2D entity or prefab under a parent and places it at a world position; Z is ignored. For 3D sources or parent-local values use Instantiate3D or Instantiate2D. rotation is the world rotation in degrees; Create(name, position, rotation) takes radians.</summary>
    public static Entity Instantiate(Entity source, Vector3 position, float rotation, Entity? parent)
    {
        if (source is null || source == Invalid)
            return Invalid;

        ulong id = source.IsPrefabAsset
            ? InternalCalls.Entity_InstantiatePrefab(source.PrefabGUID)
            : InternalCalls.Entity_Clone(source.ID);

        if (id == 0)
            return Invalid;

        // Set parent before position/rotation — world-space setters re-derive local values from the parent transform.
        if (parent != null && parent != Invalid)
            InternalCalls.Entity_SetParent(id, parent.ID, worldPositionStays: false);

        InternalCalls.Transform2D_SetPosition(id, position.X, position.Y);
        InternalCalls.Transform2D_SetRotation(id, rotation * Mathf.Deg2Rad);

        return Spawned(id);
    }

    /// <summary>Clones a 2D entity or prefab and places it at a world position; Z is ignored. For 3D sources use Instantiate3D. rotation is the world rotation in degrees; Create(name, position, rotation) takes radians.</summary>
    public static Entity Instantiate(Entity source, Vector3 position, float rotation)
    {
        if (source is null || source == Invalid)
            return Invalid;

        ulong id = source.IsPrefabAsset
            ? InternalCalls.Entity_InstantiatePrefab(source.PrefabGUID)
            : InternalCalls.Entity_Clone(source.ID);

        if (id == 0)
            return Invalid;

        InternalCalls.Transform2D_SetPosition(id, position.X, position.Y);
        InternalCalls.Transform2D_SetRotation(id, rotation * Mathf.Deg2Rad);

        return Spawned(id);
    }

    /// <summary>Clones a 2D entity or prefab and places it at a world position; Z is ignored. For 3D sources use Instantiate3D.</summary>
    public static Entity Instantiate(Entity source, Vector3 position)
    {
        if (source is null || source == Invalid)
            return Invalid;

        ulong id = source.IsPrefabAsset
            ? InternalCalls.Entity_InstantiatePrefab(source.PrefabGUID)
            : InternalCalls.Entity_Clone(source.ID);

        if (id == 0)
            return Invalid;

        InternalCalls.Transform2D_SetPosition(id, position.X, position.Y);

        return Spawned(id);
    }

    /// <summary>Clones a 2D entity or prefab and sets its world rotation in degrees.</summary>
    public static Entity Instantiate(Entity source, float rotation)
    {
        if (source is null || source == Invalid)
            return Invalid;

        ulong id = source.IsPrefabAsset
            ? InternalCalls.Entity_InstantiatePrefab(source.PrefabGUID)
            : InternalCalls.Entity_Clone(source.ID);

        if (id == 0)
            return Invalid;

        InternalCalls.Transform2D_SetRotation(id, rotation * Mathf.Deg2Rad);

        return Spawned(id);
    }

    public static Entity Instantiate(Entity source, Entity? parent)
    {
        if (source is null || source == Invalid)
            return Invalid;

        ulong id = source.IsPrefabAsset
            ? InternalCalls.Entity_InstantiatePrefab(source.PrefabGUID)
            : InternalCalls.Entity_Clone(source.ID);

        if (id == 0)
            return Invalid;

        if (parent != null && parent != Invalid)
            InternalCalls.Entity_SetParent(id, parent.ID, worldPositionStays: false);

        return Spawned(id);
    }

    public static Entity Create(Entity source) => Instantiate(source);

    /// <summary>Creates a 2D entity at a parent-local position and angle in degrees; null parent means scene root.</summary>
    public static Entity Create2D(string? name = null, Vector2 localPosition = default, float localRotationDegrees = 0, Entity? parent = null)
        => SpawnExplicit(null, name, false, new Vector3(localPosition.X, localPosition.Y, 0), new Vector3(0, 0, localRotationDegrees), parent);

    /// <summary>Creates a 3D entity at a parent-local position and Euler rotation in degrees; null parent means scene root.</summary>
    public static Entity Create3D(string? name = null, Vector3 localPosition = default, Vector3 localRotationDegrees = default, Entity? parent = null)
        => SpawnExplicit(null, name, true, localPosition, localRotationDegrees, parent);

    /// <summary>Clones a 2D source and sets parent-local values before Awake/Enable. Throws for a source without Transform2D.</summary>
    public static Entity Instantiate2D(Entity source, Vector2 localPosition = default, float localRotationDegrees = 0, Entity? parent = null)
        => source == null || source == Invalid ? Invalid : SpawnExplicit(source, null, false, new Vector3(localPosition.X, localPosition.Y, 0), new Vector3(0, 0, localRotationDegrees), parent);

    /// <summary>Clones a 3D source and sets parent-local values before Awake/Enable. Throws for a source without Transform3D.</summary>
    public static Entity Instantiate3D(Entity source, Vector3 localPosition = default, Vector3 localRotationDegrees = default, Entity? parent = null)
        => source == null || source == Invalid ? Invalid : SpawnExplicit(source, null, true, localPosition, localRotationDegrees, parent);

    private static Entity SpawnExplicit(Entity? source, string? name, bool threeD, Vector3 position, Vector3 rotation, Entity? parent)
    {
        if (parent != null && (parent == Invalid || parent.IsPrefabAsset))
            throw new ArgumentException("The spawn parent must be a live scene entity or null.", nameof(parent));
        ulong id = source == null ? InternalCalls.Entity_Create(name)
            : source.IsPrefabAsset ? InternalCalls.Entity_InstantiatePrefab(source.PrefabGUID) : InternalCalls.Entity_Clone(source.ID);
        if (id == 0) return Invalid;
        try {
            string transform = threeD ? "Transform 3D" : "Transform 2D";
            if (source == null) {
                string other = threeD ? "Transform 2D" : "Transform 3D";
                if (InternalCalls.Entity_HasComponent(id, other)) InternalCalls.Entity_RemoveComponent(id, other);
                if (!InternalCalls.Entity_HasComponent(id, transform) && !InternalCalls.Entity_AddComponent(id, transform))
                    throw new InvalidOperationException($"Cannot create {transform}; the required engine module may be disabled.");
            }
            if (!InternalCalls.Entity_HasComponent(id, transform))
                throw new InvalidOperationException($"Instantiation requires a source with {transform}; dimensional conversion is not supported.");
            if (!InternalCalls.Entity_SetParent(id, parent?.ID ?? 0, worldPositionStays: false))
                throw new InvalidOperationException("Cannot assign the requested spawn parent.");
            if (threeD) {
                InternalCalls.Transform3D_SetPosition(id, position);
                InternalCalls.Transform3D_SetRotation(id, rotation);
            }
            else {
                InternalCalls.Transform2D_SetLocalPosition(id, position.X, position.Y);
                InternalCalls.Transform2D_SetLocalRotation(id, rotation.Z * Mathf.Deg2Rad);
            }
        }
        catch {
            InternalCalls.Entity_Destroy(id);
            throw;
        }
        return Spawned(id);
    }

    // CreateWith/CreateWithNative: create + attach K components in one call. Use EntityCommandBuffer for high-volume spawning (~50-100x faster). Distinct names (not overloads) due to CS0111.

    public static Entity CreateWith<T1>(string? name = null)
        where T1 : Component, new()
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddComponent<T1>();
        return e;
    }

    public static Entity CreateWith<T1, T2>(string? name = null)
        where T1 : Component, new()
        where T2 : Component, new()
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddComponent<T1>();
        _ = e.AddComponent<T2>();
        return e;
    }

    public static Entity CreateWith<T1, T2, T3>(string? name = null)
        where T1 : Component, new()
        where T2 : Component, new()
        where T3 : Component, new()
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddComponent<T1>();
        _ = e.AddComponent<T2>();
        _ = e.AddComponent<T3>();
        return e;
    }

    public static Entity CreateWith<T1, T2, T3, T4>(string? name = null)
        where T1 : Component, new()
        where T2 : Component, new()
        where T3 : Component, new()
        where T4 : Component, new()
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddComponent<T1>();
        _ = e.AddComponent<T2>();
        _ = e.AddComponent<T3>();
        _ = e.AddComponent<T4>();
        return e;
    }

    public static Entity CreateWith<T1, T2, T3, T4, T5>(string? name = null)
        where T1 : Component, new()
        where T2 : Component, new()
        where T3 : Component, new()
        where T4 : Component, new()
        where T5 : Component, new()
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddComponent<T1>();
        _ = e.AddComponent<T2>();
        _ = e.AddComponent<T3>();
        _ = e.AddComponent<T4>();
        _ = e.AddComponent<T5>();
        return e;
    }

    public static Entity CreateWith<T1, T2, T3, T4, T5, T6>(string? name = null)
        where T1 : Component, new()
        where T2 : Component, new()
        where T3 : Component, new()
        where T4 : Component, new()
        where T5 : Component, new()
        where T6 : Component, new()
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddComponent<T1>();
        _ = e.AddComponent<T2>();
        _ = e.AddComponent<T3>();
        _ = e.AddComponent<T4>();
        _ = e.AddComponent<T5>();
        _ = e.AddComponent<T6>();
        return e;
    }

    public static Entity CreateWith<T1, T2, T3, T4, T5, T6, T7>(string? name = null)
        where T1 : Component, new()
        where T2 : Component, new()
        where T3 : Component, new()
        where T4 : Component, new()
        where T5 : Component, new()
        where T6 : Component, new()
        where T7 : Component, new()
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddComponent<T1>();
        _ = e.AddComponent<T2>();
        _ = e.AddComponent<T3>();
        _ = e.AddComponent<T4>();
        _ = e.AddComponent<T5>();
        _ = e.AddComponent<T6>();
        _ = e.AddComponent<T7>();
        return e;
    }

    public static Entity CreateWith<T1, T2, T3, T4, T5, T6, T7, T8>(string? name = null)
        where T1 : Component, new()
        where T2 : Component, new()
        where T3 : Component, new()
        where T4 : Component, new()
        where T5 : Component, new()
        where T6 : Component, new()
        where T7 : Component, new()
        where T8 : Component, new()
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddComponent<T1>();
        _ = e.AddComponent<T2>();
        _ = e.AddComponent<T3>();
        _ = e.AddComponent<T4>();
        _ = e.AddComponent<T5>();
        _ = e.AddComponent<T6>();
        _ = e.AddComponent<T7>();
        _ = e.AddComponent<T8>();
        return e;
    }

    public static Entity CreateWithNative<T1>(string? name = null)
        where T1 : unmanaged, IComponent
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddNativeComponent<T1>();
        return e;
    }

    public static Entity CreateWithNative<T1, T2>(string? name = null)
        where T1 : unmanaged, IComponent
        where T2 : unmanaged, IComponent
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddNativeComponent<T1>();
        _ = e.AddNativeComponent<T2>();
        return e;
    }

    public static Entity CreateWithNative<T1, T2, T3>(string? name = null)
        where T1 : unmanaged, IComponent
        where T2 : unmanaged, IComponent
        where T3 : unmanaged, IComponent
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddNativeComponent<T1>();
        _ = e.AddNativeComponent<T2>();
        _ = e.AddNativeComponent<T3>();
        return e;
    }

    public static Entity CreateWithNative<T1, T2, T3, T4>(string? name = null)
        where T1 : unmanaged, IComponent
        where T2 : unmanaged, IComponent
        where T3 : unmanaged, IComponent
        where T4 : unmanaged, IComponent
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddNativeComponent<T1>();
        _ = e.AddNativeComponent<T2>();
        _ = e.AddNativeComponent<T3>();
        _ = e.AddNativeComponent<T4>();
        return e;
    }

    public static Entity CreateWithNative<T1, T2, T3, T4, T5>(string? name = null)
        where T1 : unmanaged, IComponent
        where T2 : unmanaged, IComponent
        where T3 : unmanaged, IComponent
        where T4 : unmanaged, IComponent
        where T5 : unmanaged, IComponent
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddNativeComponent<T1>();
        _ = e.AddNativeComponent<T2>();
        _ = e.AddNativeComponent<T3>();
        _ = e.AddNativeComponent<T4>();
        _ = e.AddNativeComponent<T5>();
        return e;
    }

    public static Entity CreateWithNative<T1, T2, T3, T4, T5, T6>(string? name = null)
        where T1 : unmanaged, IComponent
        where T2 : unmanaged, IComponent
        where T3 : unmanaged, IComponent
        where T4 : unmanaged, IComponent
        where T5 : unmanaged, IComponent
        where T6 : unmanaged, IComponent
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddNativeComponent<T1>();
        _ = e.AddNativeComponent<T2>();
        _ = e.AddNativeComponent<T3>();
        _ = e.AddNativeComponent<T4>();
        _ = e.AddNativeComponent<T5>();
        _ = e.AddNativeComponent<T6>();
        return e;
    }

    public static Entity CreateWithNative<T1, T2, T3, T4, T5, T6, T7>(string? name = null)
        where T1 : unmanaged, IComponent
        where T2 : unmanaged, IComponent
        where T3 : unmanaged, IComponent
        where T4 : unmanaged, IComponent
        where T5 : unmanaged, IComponent
        where T6 : unmanaged, IComponent
        where T7 : unmanaged, IComponent
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddNativeComponent<T1>();
        _ = e.AddNativeComponent<T2>();
        _ = e.AddNativeComponent<T3>();
        _ = e.AddNativeComponent<T4>();
        _ = e.AddNativeComponent<T5>();
        _ = e.AddNativeComponent<T6>();
        _ = e.AddNativeComponent<T7>();
        return e;
    }

    public static Entity CreateWithNative<T1, T2, T3, T4, T5, T6, T7, T8>(string? name = null)
        where T1 : unmanaged, IComponent
        where T2 : unmanaged, IComponent
        where T3 : unmanaged, IComponent
        where T4 : unmanaged, IComponent
        where T5 : unmanaged, IComponent
        where T6 : unmanaged, IComponent
        where T7 : unmanaged, IComponent
        where T8 : unmanaged, IComponent
    {
        Entity e = Create(name);
        if (e == Invalid) return Invalid;
        _ = e.AddNativeComponent<T1>();
        _ = e.AddNativeComponent<T2>();
        _ = e.AddNativeComponent<T3>();
        _ = e.AddNativeComponent<T4>();
        _ = e.AddNativeComponent<T5>();
        _ = e.AddNativeComponent<T6>();
        _ = e.AddNativeComponent<T7>();
        _ = e.AddNativeComponent<T8>();
        return e;
    }

    public static void Destroy(Entity entity)
    {
        if (entity is null || entity == Invalid)
            return;
        entity.Destroy();
    }

    /// <summary>Schedule destruction <paramref name="delay"/> seconds in the future; non-positive delay is immediate. Cached components are invalidated up front.</summary>
    public static void Destroy(Entity entity, float delay)
    {
        if (entity is null || entity == Invalid)
            return;
        entity.Destroy(delay);
    }

    public void Destroy()
    {
        if (IsPrefabAsset)
            return;

        InvalidateAllCachedComponents();
        InternalCalls.Entity_Destroy(ID);
    }

    public void Destroy(float delay)
    {
        if (IsPrefabAsset)
            return;

        if (delay <= 0.0f)
        {
            Destroy();
            return;
        }

        // Don't invalidate cache here — entity stays live until the timer fires; cache is dropped by the eventual immediate-destroy on the native side.
        InternalCalls.Entity_DestroyDelayed(ID, delay);
    }

    public bool Equals(Entity? other)
        => other is not null && ID == other.ID && m_PrefabAssetGUID == other.m_PrefabAssetGUID;

    public override bool Equals(object? obj) => obj is Entity other && Equals(other);
    public override int GetHashCode() => HashCode.Combine(ID, m_PrefabAssetGUID);

    public static bool operator ==(Entity? a, Entity? b)
    {
        if (a is null) return b is null;
        return a.Equals(b);
    }

    public static bool operator !=(Entity? a, Entity? b) => !(a == b);

    public static implicit operator bool(Entity? entity)
    {
        if (entity is null || entity == Invalid)
            return false;

        return entity.IsPrefabAsset
            ? InternalCalls.Asset_IsValid(entity.m_PrefabAssetGUID)
            : InternalCalls.Entity_IsValid(entity.ID);
    }
}
