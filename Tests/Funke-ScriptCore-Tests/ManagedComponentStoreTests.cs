using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using Funke;
using Funke.Components;
using Funke.Interop;
using Xunit;

namespace FunkeScriptCoreTests;

[Collection(NativeCallbacksCollection.Name)]
public unsafe class ManagedComponentStoreTests
{
    public static class LeftPackage { public class Mover : EntityScript { } }
    public static class RightPackage { public class Mover : EntityScript { } }
    public sealed class RegisteredComponent : Component { }
    public sealed class ManagedData : Component
    {
        public int Value = -1;
        public string Label { get; set; } = "default";
    }
    public sealed class TestScript : EntityScript { }

    [StructLayout(LayoutKind.Sequential)]
    private struct NativeTransformMirror : IComponent
    {
        internal const string NativeName = "Transform 2D";
        public byte Value;
    }

    private const uint k_TransformType = 11;
    private const uint k_SpriteType = 12;
    private static readonly HashSet<(ulong Entity, uint Type)> s_Components = new();
    private static readonly HashSet<(ulong Entity, string Name)> s_ManagedComponents = new();
    private static int s_TypeLookups;
    private static int s_HasCalls;
    private static uint s_TransformType = k_TransformType;
    private static ulong s_CreateCalls;
    private static string? s_CreatedName;
    private static bool s_RejectRemoval;
    private static uint s_ManagedType;
    private static int s_LegacyAdds;
    private static int s_LegacyHas;
    private static int s_LegacyRemoves;
    private static int s_FieldReads;
    private static int s_ScriptCalls;

    [UnmanagedCallersOnly]
    private static ulong CreateEntity(byte* name)
    {
        s_CreatedName = name == null ? null : Marshal.PtrToStringUTF8((nint)name);
        return ++s_CreateCalls;
    }

    [UnmanagedCallersOnly]
    private static uint GetTypeId(byte* name)
    {
        s_TypeLookups++;
        ReadOnlySpan<byte> value = MemoryMarshal.CreateReadOnlySpanFromNullTerminated(name);
        if (value.SequenceEqual("Transform 2D"u8)) return s_TransformType;
        if (value.SequenceEqual("Sprite Renderer"u8)) return k_SpriteType;
        if (value.SequenceEqual("Cache Test First"u8)) return 31;
        if (value.SequenceEqual("Cache Test Second"u8)) return 32;
        if (Marshal.PtrToStringUTF8((nint)name) == "type:" + typeof(ManagedData).FullName) return s_ManagedType;
        return 0;
    }

    [UnmanagedCallersOnly]
    private static int AddManagedComponent(ulong id, byte* name)
    {
        s_LegacyAdds++;
        return s_ManagedComponents.Add((id, Marshal.PtrToStringUTF8((nint)name)!)) ? 1 : 0;
    }

    [UnmanagedCallersOnly]
    private static int HasManagedComponent(ulong id, byte* name)
    {
        s_LegacyHas++;
        return s_ManagedComponents.Contains((id, Marshal.PtrToStringUTF8((nint)name)!)) ? 1 : 0;
    }

    [UnmanagedCallersOnly]
    private static int RemoveManagedComponent(ulong id, byte* name)
    {
        s_LegacyRemoves++;
        return s_ManagedComponents.Remove((id, Marshal.PtrToStringUTF8((nint)name)!)) ? 1 : 0;
    }

    [UnmanagedCallersOnly]
    private static int GetManagedFields(ulong id, byte* name, byte* buffer, int capacity)
    {
        s_FieldReads++;
        ReadOnlySpan<byte> json = "{\"Value\":\"42\",\"Label\":\"restored\"}"u8;
        if (buffer != null && capacity > json.Length)
        {
            json.CopyTo(new Span<byte>(buffer, capacity));
            buffer[json.Length] = 0;
        }
        return json.Length;
    }

    [UnmanagedCallersOnly]
    private static int RejectAddScript(ulong id, byte* name)
    {
        s_ScriptCalls++;
        return 0;
    }

    [UnmanagedCallersOnly]
    private static int HasOrRemoveScript(ulong id, byte* name)
    {
        s_ScriptCalls++;
        return 1;
    }

    [UnmanagedCallersOnly]
    private static int GetComponentSize(byte* name)
        => MemoryMarshal.CreateReadOnlySpanFromNullTerminated(name).SequenceEqual("Transform 2D"u8)
            ? sizeof(NativeTransformMirror) : 0;

    [UnmanagedCallersOnly]
    private static int GetComponentLayout(byte* name, byte* output, int capacity)
    {
        ReadOnlySpan<byte> json = "{\"version\":1,\"dynamic\":false,\"size\":1,\"managedSize\":1,\"fields\":[{\"path\":\"Value\",\"type\":\"u8\",\"offset\":0,\"size\":1}]}"u8;
        if (output != null && capacity > json.Length)
        {
            json.CopyTo(new Span<byte>(output, json.Length));
            output[json.Length] = 0;
        }
        return json.Length;
    }

    [UnmanagedCallersOnly]
    private static int HasComponent(ulong id, uint typeId)
    {
        s_HasCalls++;
        return s_Components.Contains((id, typeId)) ? 1 : 0;
    }

    [UnmanagedCallersOnly]
    private static int AddComponent(ulong id, uint typeId)
    {
        s_Components.Add((id, typeId));
        return 1;
    }

    [UnmanagedCallersOnly]
    private static int RemoveComponent(ulong id, uint typeId)
        => !s_RejectRemoval && s_Components.Remove((id, typeId)) ? 1 : 0;

    [UnmanagedCallersOnly]
    private static void DestroyEntity(ulong id)
    {
        s_Components.Remove((id, s_TransformType));
        s_Components.Remove((id, k_SpriteType));
        Entity.OnNativeEntityDestroyed(id);
    }

    private static void WithBindings(Action body)
    {
        NativeBindingsStruct previous = NativeCallbacks.Bindings;
        var previousLayout = ComponentTypes.NativeLayoutQuery;
        Entity.ClearManagedComponentStore();
        s_Components.Clear();
        s_ManagedComponents.Clear();
        s_TypeLookups = 0;
        s_HasCalls = 0;
        s_TransformType = k_TransformType;
        s_CreateCalls = 0;
        s_CreatedName = null;
        s_RejectRemoval = false;
        s_ManagedType = 0;
        s_LegacyAdds = s_LegacyHas = s_LegacyRemoves = s_FieldReads = s_ScriptCalls = 0;
        try
        {
            NativeBindingsStruct bindings = previous;
            bindings.Component_GetTypeId = &GetTypeId;
            bindings.Entity_GetComponentSize = &GetComponentSize;
            bindings.Entity_HasComponentByTypeId = &HasComponent;
            bindings.Entity_AddComponentByTypeId = &AddComponent;
            bindings.Entity_RemoveComponentByTypeId = &RemoveComponent;
            bindings.Entity_AddComponent = &AddManagedComponent;
            bindings.Entity_HasComponent = &HasManagedComponent;
            bindings.Entity_RemoveComponent = &RemoveManagedComponent;
            bindings.Entity_GetManagedComponentFieldsBuffer = &GetManagedFields;
            bindings.Entity_AddScript = &RejectAddScript;
            bindings.Entity_HasScript = &HasOrRemoveScript;
            bindings.Entity_RemoveScript = &HasOrRemoveScript;
            bindings.Entity_Destroy = &DestroyEntity;
            bindings.Entity_Create = &CreateEntity;
            NativeCallbacks.Bindings = bindings;
            ComponentTypes.NativeLayoutQuery = &GetComponentLayout;
            body();
        }
        finally
        {
            Entity.ClearManagedComponentStore();
            s_Components.Clear();
            s_ManagedComponents.Clear();
            s_CreatedName = null;
            NativeCallbacks.Bindings = previous;
            ComponentTypes.NativeLayoutQuery = previousLayout;
        }
    }

    [Fact]
    public void ScriptSlotsUseFullNamesAndRecognizeLegacyNames()
    {
        WithBindings(() => {
            var bindings = NativeCallbacks.Bindings;
            bindings.Entity_AddScript = &AddManagedComponent;
            bindings.Entity_HasScript = &HasManagedComponent;
            bindings.Entity_RemoveScript = &RemoveManagedComponent;
            NativeCallbacks.Bindings = bindings;
            var entity = Create(9123);
            string canonical = "type:" + typeof(TestScript).FullName!;
            entity.AddComponent<TestScript>();
            Assert.Contains((entity.ID, canonical), s_ManagedComponents);
            Assert.True(entity.HasComponent<TestScript>());
            entity.AddComponent<TestScript>();
            Assert.Single(s_ManagedComponents);
            Assert.True(entity.RemoveComponent<TestScript>());
            s_ManagedComponents.Add((entity.ID, nameof(TestScript)));
            Assert.True(entity.HasComponent<TestScript>());
            entity.AddComponent<TestScript>();
            Assert.Single(s_ManagedComponents);
            Assert.True(entity.RemoveComponent<TestScript>());
            Assert.Empty(s_ManagedComponents);
        });
    }

    private static Entity Create(ulong id)
    {
        s_Components.Add((id, s_TransformType));
        s_Components.Add((id, k_SpriteType));
        return Entity.FromID(id);
    }

    [Fact]
    public void SameShortScriptNamesKeepIndependentCanonicalSlots()
    {
        WithBindings(() => {
            var bindings = NativeCallbacks.Bindings;
            bindings.Entity_AddScript = &AddManagedComponent;
            bindings.Entity_HasScript = &HasManagedComponent;
            bindings.Entity_RemoveScript = &RemoveManagedComponent;
            NativeCallbacks.Bindings = bindings;
            var entity = Create(9124);
            entity.AddComponent<LeftPackage.Mover>();
            entity.AddComponent<RightPackage.Mover>();
            entity.AddComponent<LeftPackage.Mover>();
            Assert.Equal(2, s_ManagedComponents.Count);
            Assert.Contains((entity.ID, "type:" + typeof(LeftPackage.Mover).FullName), s_ManagedComponents);
            Assert.Contains((entity.ID, "type:" + typeof(RightPackage.Mover).FullName), s_ManagedComponents);
            Assert.True(entity.HasComponent<LeftPackage.Mover>());
            Assert.True(entity.HasComponent<RightPackage.Mover>());
            Assert.True(entity.RemoveComponent<LeftPackage.Mover>());
            Assert.False(entity.HasComponent<LeftPackage.Mover>());
            Assert.True(entity.HasComponent<RightPackage.Mover>());
            Assert.True(entity.RemoveComponent<RightPackage.Mover>());
            s_ManagedComponents.Add((entity.ID, "Mover"));
            Assert.False(entity.HasComponent<LeftPackage.Mover>());
            Assert.False(entity.HasComponent<RightPackage.Mover>());
        });
    }

    [Theory]
    [InlineData(null)]
    [InlineData("")]
    [InlineData("Player")]
    [InlineData("Größe 🌍")]
    public void CreationForwardsUtf8NamesAndNullForUnnamedEntities(string? name)
    {
        WithBindings(() =>
        {
            Entity entity = Entity.Create(name);
            Assert.Equal(1ul, entity.ID);
            Assert.Equal(string.IsNullOrEmpty(name) ? null : name, s_CreatedName);
            Assert.Equal(1ul, s_CreateCalls);
        });
    }

    [Fact]
    public void UnnamedCreationInteropAllocatesNothing()
    {
        WithBindings(() =>
        {
            _ = InternalCalls.Entity_Create(null);
            _ = InternalCalls.Entity_Create("");
            long allocated = GC.GetAllocatedBytesForCurrentThread();
            for (int i = 0; i < 2048; i++)
            {
                _ = InternalCalls.Entity_Create(null);
                _ = InternalCalls.Entity_Create("");
            }
            Assert.Equal(0, GC.GetAllocatedBytesForCurrentThread() - allocated);
            Assert.Equal(4098ul, s_CreateCalls);
            Assert.Null(s_CreatedName);
        });
    }

    [Fact]
    public void DropsOnlyTheDestroyedEntitysWrappers()
    {
        WithBindings(() =>
        {
            Entity destroyed = Create(1);
            Entity survivor = Create(2);
            Component transform = destroyed.GetComponent<Transform2D>()!;
            SpriteRenderer sprite = destroyed.GetComponent<SpriteRenderer>()!;
            Component other = survivor.GetComponent<Transform2D>()!;
            Assert.Same(transform, Entity.FromID(1).GetComponent<Transform2D>());

            Entity.OnNativeEntityDestroyed(1);

            Assert.Same(Entity.Invalid, transform.Entity);
            Assert.Same(Entity.Invalid, sprite.Entity);
            Assert.Same(survivor, other.Entity);
            Assert.Same(other, Entity.FromID(2).GetComponent<Transform2D>());
        });
    }

    [Fact]
    public void BatchDestructionInvalidatesOnlySelectedEntitiesAndSharedWrappers()
    {
        WithBindings(() =>
        {
            Entity first = Create(1);
            Entity survivor = Create(2);
            Entity third = Create(3);
            Component firstTransform = first.Transform2D!;
            SpriteRenderer firstSprite = first.GetComponent<SpriteRenderer>()!;
            Component thirdTransform = third.Transform2D!;
            Component survivorTransform = survivor.Transform2D!;
            Entity alias = Entity.FromID(1);
            Assert.Same(firstTransform, alias.Transform2D);

            ulong* ids = stackalloc ulong[] { 1, 0, 3, 1, 999 };
            delegate* unmanaged<ulong*, int, void> notify = &ScriptInstanceManager.NotifyEntitiesDestroyed;
            notify(ids, 5);

            Assert.Same(Entity.Invalid, firstTransform.Entity);
            Assert.Same(Entity.Invalid, firstSprite.Entity);
            Assert.Same(Entity.Invalid, thirdTransform.Entity);
            Assert.Same(survivorTransform, Entity.FromID(2).Transform2D);
            Assert.NotSame(firstTransform, alias.Transform2D);
            Assert.Same(alias.Transform2D, first.Transform2D);
        });
    }

    [Fact]
    public void SparseBatchDestructionInvalidatesLiveAliasesWithoutAllocating()
    {
        WithBindings(() =>
        {
            Entity first = Create(13);
            Entity last = Create(29);
            Entity survivor = Create(37);
            Component firstTransform = first.Transform2D!;
            Component firstSprite = first.GetComponent<SpriteRenderer>()!;
            Component lastTransform = last.Transform2D!;
            Component survivorTransform = survivor.Transform2D!;
            Assert.Same(firstTransform, Entity.FromID(13).Transform2D);

            var ids = new ulong[10000];
            for (int i = 0; i < ids.Length; ++i) ids[i] = (ulong)i + 100;
            delegate* unmanaged<ulong*, int, void> notify = &ScriptInstanceManager.NotifyEntitiesDestroyed;
            fixed (ulong* data = ids)
            {
                notify(data, ids.Length);
                ids[0] = ids[1] = first.ID;
                ids[^1] = last.ID;
                long allocated = GC.GetAllocatedBytesForCurrentThread();
                notify(data, ids.Length);
                Assert.Equal(0, GC.GetAllocatedBytesForCurrentThread() - allocated);
            }

            Assert.Same(Entity.Invalid, firstTransform.Entity);
            Assert.Same(Entity.Invalid, firstSprite.Entity);
            Assert.Same(Entity.Invalid, lastTransform.Entity);
            Assert.Same(survivor, survivorTransform.Entity);
            Assert.Same(survivorTransform, Entity.FromID(37).Transform2D);
        });
    }

    [Fact]
    public void BatchRemovalPreservesOtherComponentsAndReaddReplacesCachedWrappers()
    {
        WithBindings(() =>
        {
            Entity first = Create(1);
            Entity survivor = Create(2);
            Entity third = Create(3);
            Entity alias = Entity.FromID(1);
            Component firstTransform = first.Transform2D!;
            Component thirdTransform = third.Transform2D!;
            Component survivorTransform = survivor.Transform2D!;
            SpriteRenderer firstSprite = first.GetComponent<SpriteRenderer>()!;
            ManagedData managed = first.AddComponent<ManagedData>()!;
            Assert.Same(firstTransform, alias.Transform2D);
            s_Components.Remove((1, k_TransformType));
            s_Components.Remove((3, k_TransformType));

            ulong* ids = stackalloc ulong[] { 1, 3, 1, 0, 999 };
            delegate* unmanaged<ulong*, int, uint, void> notify = &ScriptInstanceManager.NotifyComponentsRemoved;
            notify(ids, 5, k_TransformType);

            Assert.Same(Entity.Invalid, firstTransform.Entity);
            Assert.Same(Entity.Invalid, thirdTransform.Entity);
            Assert.Same(survivorTransform, Entity.FromID(2).Transform2D);
            Assert.Same(firstSprite, alias.GetComponent<SpriteRenderer>());
            Assert.Same(managed, alias.GetComponent<ManagedData>());
            Assert.Null(alias.Transform2D);
            s_Components.Add((1, k_TransformType));
            Component replacement = alias.Transform2D!;
            Assert.NotSame(firstTransform, replacement);
            Assert.Same(replacement, first.Transform2D);
        });
    }

    [Fact]
    public void EmptyOrInvalidInvalidationBatchesAreNoOps()
    {
        WithBindings(() =>
        {
            Entity entity = Create(1);
            Component transform = entity.Transform2D!;
            ulong id = 1;
            delegate* unmanaged<ulong*, int, void> destroy = &ScriptInstanceManager.NotifyEntitiesDestroyed;
            delegate* unmanaged<ulong*, int, uint, void> remove = &ScriptInstanceManager.NotifyComponentsRemoved;
            destroy(null, 1);
            destroy(&id, 0);
            destroy(&id, -1);
            remove(null, 1, k_TransformType);
            remove(&id, 0, k_TransformType);
            remove(&id, -1, k_TransformType);
            remove(&id, 1, 0);
            remove(&id, 1, 999);
            Assert.Same(transform, entity.Transform2D);
            Assert.Same(entity, transform.Entity);
        });
    }

    [Fact]
    public void UnknownEntityAndComponentAreNoOps()
    {
        WithBindings(() =>
        {
            Entity entity = Create(1);
            Component transform = entity.GetComponent<Transform2D>()!;
            Entity.OnNativeEntityDestroyed(2);
            Entity.OnNativeComponentRemoved(2, k_TransformType);
            Entity.OnNativeComponentRemoved(1, 999);
            Assert.Same(entity, transform.Entity);
            Assert.Same(transform, entity.GetComponent<Transform2D>());
        });
    }

#pragma warning disable CS0618
    [Fact]
    public void NativeRemovalAndReaddReplaceSharedAndTransformCaches()
    {
        WithBindings(() =>
        {
            Entity entity = Create(1);
            Entity alias = Entity.FromID(1);
            Component old = entity.Transform2D!;
            Assert.Same(old, alias.Transform2D);
            Assert.Same(old, alias.Transform2D);
            SpriteRenderer sprite = entity.GetComponent<SpriteRenderer>()!;

            s_Components.Remove((1, k_TransformType));
            delegate* unmanaged<ulong, uint, void> notifyRemoved = &ScriptInstanceManager.NotifyComponentRemoved;
            notifyRemoved(1, k_TransformType);
            Assert.Null(alias.Transform2D);
            s_Components.Add((1, k_TransformType));

            Component replacement = alias.Transform2D!;
            Assert.NotSame(old, replacement);
            Assert.Same(Entity.Invalid, old.Entity);
            Assert.Same(replacement, entity.Transform2D);
            Assert.Same(replacement, Entity.FromID(1).GetComponent<Transform2D>());
            Assert.Same(replacement, entity.Transform2D);
            Assert.Same(sprite, alias.GetComponent<SpriteRenderer>());
            Assert.Same(entity, sprite.Entity);
        });
    }
#pragma warning restore CS0618

    [Fact]
    public void ManagedAddUsesSuccessfulNativeResultWithoutAnExtraHasCall()
    {
        WithBindings(() =>
        {
            Entity entity = Entity.FromID(1);
            Component added = entity.AddComponent<Transform2D>()!;
            Assert.NotNull(added);
            Assert.Equal(0, s_HasCalls);
            Assert.Same(added, Entity.FromID(1).GetComponent<Transform2D>());
            Assert.True(entity.RemoveComponent<Transform2D>());
            Assert.Same(Entity.Invalid, added.Entity);
            Assert.NotSame(added, entity.AddComponent<Transform2D>());
        });
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void DirectNativeRemovalInvalidatesOnlyTheRemovedComponentWhenSuccessful(bool rejectRemoval)
    {
        WithBindings(() =>
        {
            Entity entity = Create(1);
            Entity alias = Entity.FromID(1);
            Component old = entity.Transform2D!;
            Assert.Same(old, alias.Transform2D);
            SpriteRenderer sprite = entity.GetComponent<SpriteRenderer>()!;
            s_RejectRemoval = rejectRemoval;

            Assert.Equal(!rejectRemoval, alias.RemoveNativeComponent<NativeTransformMirror>());
            Assert.Same(rejectRemoval ? entity : Entity.Invalid, old.Entity);
            Assert.Same(sprite, entity.GetComponent<SpriteRenderer>());
            Assert.Same(entity, sprite.Entity);
            if (rejectRemoval)
            {
                Assert.Same(old, alias.Transform2D);
                return;
            }

            Assert.True(alias.AddNativeComponent<NativeTransformMirror>());
            Component replacement = alias.Transform2D!;
            Assert.NotSame(old, replacement);
            Assert.Same(replacement, entity.Transform2D);
        });
    }

    [Fact]
    public void PlainManagedComponentsRestoreFieldsShareAliasesAndInvalidateOnRemoval()
    {
        WithBindings(() =>
        {
            Entity entity = Entity.FromID(1);
            Entity alias = Entity.FromID(1);
            Assert.False(entity.HasComponent<ManagedData>());
            Assert.Null(entity.GetComponent<ManagedData>());

            ManagedData data = entity.AddComponent<ManagedData>()!;
            Assert.NotNull(data);
            Assert.Equal(42, data.Value);
            Assert.Equal("restored", data.Label);
            Assert.Equal(2, s_FieldReads);
            Assert.True(alias.HasComponent<ManagedData>());
            Assert.Same(data, alias.GetComponent<ManagedData>());
            Assert.Same(data, alias.GetComponent(nameof(ManagedData)));
            data.Value = 17;
            Assert.Equal(17, alias.GetComponent<ManagedData>()!.Value);
            Assert.Equal(2, s_FieldReads);

            Assert.True(alias.RemoveComponent<ManagedData>());
            Assert.Same(Entity.Invalid, data.Entity);
            Assert.False(entity.HasComponent<ManagedData>());
            Assert.Null(entity.GetComponent<ManagedData>());
            Assert.False(entity.RemoveComponent<ManagedData>());

            ManagedData replacement = alias.AddComponent<ManagedData>()!;
            Assert.NotSame(data, replacement);
            Assert.Equal(42, replacement.Value);
            Assert.Same(replacement, entity.GetComponent<ManagedData>());
            Assert.Equal(2, s_LegacyAdds);
            Assert.Equal(2, s_LegacyRemoves);
            Assert.Equal(0, s_HasCalls);
            Assert.Empty(s_Components);
        });
    }

    [Fact]
    public void MissingNativeTypeIdsAreRetriedAfterLaterRegistration()
    {
        WithBindings(() =>
        {
            Entity entity = Entity.FromID(1);
            Assert.False(entity.HasComponent<ManagedData>());
            Assert.Equal(1, s_LegacyHas);
            s_ManagedType = 45;
            s_Components.Add((1, s_ManagedType));
            Assert.True(entity.HasComponent<ManagedData>());
            Assert.Equal(1, s_LegacyHas);
            Assert.Equal(1, s_HasCalls);
            Assert.Equal(2, s_TypeLookups);
        });
    }

    [Fact]
    public void EntityScriptsKeepTheirDedicatedBindingPath()
    {
        WithBindings(() =>
        {
            Entity entity = Entity.FromID(1);
            Assert.Null(entity.AddComponent<TestScript>());
            Assert.True(entity.HasComponent<TestScript>());
            Assert.True(entity.RemoveComponent<TestScript>());
            Assert.Null(Entity.Invalid.GetComponent<TestScript>());
            Assert.Equal(3, s_ScriptCalls);
            Assert.Equal(0, s_TypeLookups);
            Assert.Equal(0, s_LegacyAdds + s_LegacyHas + s_LegacyRemoves + s_FieldReads);
        });
    }

    [Fact]
    public void MetadataResolvesOncePerTypeAndRefreshesAfterStoreReset()
    {
        WithBindings(() =>
        {
            Entity first = Create(1);
            Entity second = Create(2);
            _ = first.GetComponent<Transform2D>();
            _ = second.GetComponent<Transform2D>();
            Entity.OnNativeComponentRemoved(1, k_TransformType);
            Entity.OnNativeComponentRemoved(2, k_TransformType);
            Assert.Equal(1, s_TypeLookups);

            Entity.ClearManagedComponentStore();
            s_TransformType = 21;
            s_Components.Add((1, s_TransformType));
            Component replacement = first.GetComponent<Transform2D>()!;
            Assert.Equal(2, s_TypeLookups);
            Entity.OnNativeComponentRemoved(1, k_TransformType);
            Assert.Same(first, replacement.Entity);
            Entity.OnNativeComponentRemoved(1, s_TransformType);
            Assert.Same(Entity.Invalid, replacement.Entity);
        });
    }

    [Fact]
    public void NativeWrapperReregistrationResolvesItsReplacementTypeId()
    {
        WithBindings(() =>
        {
            Entity.RegisterNativeComponent<RegisteredComponent>("Cache Test First");
            Entity entity = Entity.FromID(1);
            RegisteredComponent original = entity.AddComponent<RegisteredComponent>()!;
            Assert.NotNull(original);
            Assert.Contains((1ul, 31u), s_Components);

            Entity.RegisterNativeComponent<RegisteredComponent>("Cache Test Second");
            Assert.Same(Entity.Invalid, original.Entity);
            Assert.NotSame(original, entity.AddComponent<RegisteredComponent>());
            Assert.NotNull(Entity.FromID(2).AddComponent<RegisteredComponent>());
            Assert.Contains((2ul, 32u), s_Components);
            Assert.DoesNotContain((2ul, 31u), s_Components);
            Assert.Equal(2, s_TypeLookups);
        });
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void StoreResetRefreshesLocalCachesAndHonorsExistingReferenceLifetime(bool invalidate)
    {
        WithBindings(() =>
        {
            Entity entity = Create(1);
            Component old = entity.Transform2D!;
            Entity.ClearManagedComponentStore(invalidate);

            Component replacement = entity.Transform2D!;
            Assert.NotSame(old, replacement);
            Assert.Same(replacement, Entity.FromID(1).GetComponent<Transform2D>());
            Assert.Same(invalidate ? Entity.Invalid : entity, old.Entity);
            Assert.Same(entity, replacement.Entity);
        });
    }

    [Fact]
    public void BulkDestroyAllocatesNothingForPopulatedOrPreviouslyEmptiedCaches()
    {
        WithBindings(() =>
        {
            Entity warm = Create(5000);
            _ = warm.GetComponent<Transform2D>();
            _ = warm.GetComponent<SpriteRenderer>();
            warm.Destroy();

            var entities = new Entity[2048];
            for (int i = 0; i < entities.Length; i++)
            {
                entities[i] = Create((ulong)i + 1);
                _ = entities[i].GetComponent<Transform2D>();
                _ = entities[i].GetComponent<SpriteRenderer>();
            }

            long allocated = GC.GetAllocatedBytesForCurrentThread();
            foreach (Entity entity in entities) entity.Destroy();
            Assert.Equal(0, GC.GetAllocatedBytesForCurrentThread() - allocated);

            allocated = GC.GetAllocatedBytesForCurrentThread();
            foreach (Entity entity in entities) entity.Destroy();
            Assert.Equal(0, GC.GetAllocatedBytesForCurrentThread() - allocated);
        });
    }
}
