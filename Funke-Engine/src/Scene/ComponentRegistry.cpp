#include "pch.hpp"
#include "Scene/ComponentAccess.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/SceneManager.hpp"

#include <algorithm>

namespace Funke {
	void ComponentUtils::ThrowMissing(const entt::registry& registry, EntityHandle entity, const std::type_info& type) {
		if (!registry.valid(entity)) {
			FNK_THROW(FunkeErrorCode::InvalidHandle, "Cannot get component from invalid entity.");
		}
		FNK_THROW(FunkeErrorCode::Undefined, "Component of type '" + std::string(type.name()) + "' not found on entity.");
	}

	void ComponentUtils::ValidateAddition(const entt::registry& registry, EntityHandle entity, const std::type_info& type) {
		const auto& components = SceneManager::GetComponentRegistryOrBuiltIn();
		const auto found = components.All().find(type);
		if (found == components.All().end()) return;
		if (const auto* conflict = components.FindConflict(registry, entity, found->second)) {
			FNK_THROW(FunkeErrorCode::InvalidArgument, fmt::format(
				"Cannot add '{}' to entity {}: conflicts with '{}'.",
				found->second.serializedName, static_cast<uint64_t>(entity), conflict->serializedName));
		}
	}

    namespace {
        bool HasAddedComponent(const Entity& entity, const ComponentInfo& info) {
            const auto* registry = entity.GetRegistry();
            if (const auto has = info.has.RegistryCallback()) return has(*registry, entity.GetHandle());
            // Custom presence callbacks decide whether to add; native storage confirms the result without rerunning them.
            if (info.typeId != typeid(void)
                && (info.add.NativeType() == info.typeId || info.remove.NativeType() == info.typeId)) {
                const auto* storage = registry->storage(info.storageHash);
                return storage && storage->contains(entity.GetHandle());
            }
            return info.has(entity);
        }
    }

    const ComponentInfo* ComponentRegistry::PrepareRegistration(std::type_index id, ComponentInfo& info) {
        const auto existing = m_map.find(id);
        if (existing != m_map.end()) {
            if (info.serializedName.empty()) info.serializedName = existing->second.serializedName;
            if (!info.drawInspector) info.drawInspector = existing->second.drawInspector;
            if (info.properties.empty()) info.properties = existing->second.properties;
            if (info.conflictsWith.empty()) info.conflictsWith = existing->second.conflictsWith;
            if (info.dependsOn.empty()) info.dependsOn = existing->second.dependsOn;
            // Preserve serialize/deserialize: AttachInspector re-registers and would otherwise drop them.
            if (!info.serialize) info.serialize = existing->second.serialize;
            if (!info.deserialize) info.deserialize = existing->second.deserialize;
            if (!info.serializeFirst) info.serializeFirst = existing->second.serializeFirst;
            if (!info.serializeArchive) info.serializeArchive = existing->second.serializeArchive;
            if (info.serializationVersion == 1 && existing->second.serializationVersion != 1) {
                info.serializationVersion = existing->second.serializationVersion;
            }
            if (!info.onAdd) info.onAdd = existing->second.onAdd;
            // typeIdU32 is published to the managed side and embedded in ECB wire payloads — must survive re-registration.
            if (info.typeIdU32 == 0) info.typeIdU32 = existing->second.typeIdU32;
            if (!info.emplaceFromBytes) {
                info.emplaceFromBytes = existing->second.emplaceFromBytes;
                info.bytePayloadSize = existing->second.bytePayloadSize;
            }
            if (!info.writeBytes) info.writeBytes = existing->second.writeBytes;
            if (!info.defaultEmplace) info.defaultEmplace = existing->second.defaultEmplace;
        }

        // Ownership is fixed at first registration so a package re-registering a built-in can't take it down on unload.
        if (existing != m_map.end()) info.ownerId = existing->second.ownerId;
        else if (info.ownerId == 0) info.ownerId = m_registrationOwner;
        if (existing != m_map.end()) info.engineModule = existing->second.engineModule;
        else if (!info.engineModule) info.engineModule = m_registrationModule;

        info.typeId = id;
        return existing != m_map.end() ? &existing->second : nullptr;
    }

    void ComponentRegistry::FinishRegistration(std::type_index id, ComponentInfo&& info, const ComponentInfo* existing) {
        info.serializedNameHash = info.serializedName.empty()
            ? 0u
            : detail::FnvHash64(info.serializedName);

        if (existing != nullptr) {
            const uint64_t oldHash = existing->serializedNameHash;
            if (oldHash != 0 && oldHash != info.serializedNameHash) {
                const auto oldIt = m_hashIndex.find(oldHash);
                if (oldIt != m_hashIndex.end() && oldIt->second == existing) {
                    m_hashIndex.erase(oldIt);
                }
            }
        }

        if (info.typeIdU32 == 0) {
            if (m_byTypeId.empty()) {
                m_byTypeId.push_back(nullptr); // reserve slot 0 as null
            }
            info.typeIdU32 = static_cast<uint32_t>(m_byTypeId.size());
            m_byTypeId.push_back(nullptr); // placeholder, fixed up below
        }

        auto inserted = m_map.insert_or_assign(id, std::move(info));
        ComponentInfo& stored = inserted.first->second;
        if (stored.serializedNameHash != 0) {
            m_hashIndex[stored.serializedNameHash] = &stored;
        }
        if (stored.typeIdU32 != 0 && stored.typeIdU32 < m_byTypeId.size()) {
            m_byTypeId[stored.typeIdU32] = &stored;
        }
        ++m_generation;
    }

    void ComponentRegistry::SetDynamicProperties(uint32_t typeId, std::vector<PropertyDescriptor> properties) {
        const auto found = m_dynamicMap.find(typeId);
        if (found == m_dynamicMap.end()) throw std::invalid_argument("Unknown dynamic component");
        found->second.properties = std::move(properties);
        ++m_generation;
    }

    void ComponentRegistry::SetDynamicRestoreContract(uint32_t typeId, ComponentRestoreContract contract) {
        const auto found = m_dynamicMap.find(typeId);
        if (found == m_dynamicMap.end()) throw std::invalid_argument("Unknown dynamic component");
        found->second.restoreContract = std::move(contract);
        ++m_generation;
    }

    uint32_t ComponentRegistry::RegisterDynamic(
        const std::string& displayName,
        const std::string& serializedName,
        const std::string& subcategory,
        ComponentCategory category,
        uint32_t size,
        uint32_t alignment) {
        if (size == 0) {
            FNK_CORE_WARN_TAG("ComponentRegistry",
                "RegisterDynamic refused '{}': size is zero", displayName);
            return 0;
        }
        if (alignment == 0 || (alignment & (alignment - 1)) != 0) {
            FNK_CORE_WARN_TAG("ComponentRegistry",
                "RegisterDynamic refused '{}': alignment {} is not a power of two",
                displayName, alignment);
            return 0;
        }
        if (alignment > alignof(std::max_align_t)) {
            FNK_CORE_WARN_TAG("ComponentRegistry",
                "RegisterDynamic refused '{}': alignment {} exceeds max_align_t ({})",
                displayName, alignment, static_cast<uint32_t>(alignof(std::max_align_t)));
            return 0;
        }
        if ((size % alignment) != 0) {
            FNK_CORE_WARN_TAG("ComponentRegistry",
                "RegisterDynamic refused '{}': size {} is not a multiple of alignment {} "
                "(successive elements would land at misaligned offsets)",
                displayName, size, alignment);
            return 0;
        }
        const uint64_t serializedHash = serializedName.empty()
            ? 0u : detail::FnvHash64(serializedName);
        if (serializedHash != 0 && m_hashIndex.find(serializedHash) != m_hashIndex.end()) {
            FNK_CORE_WARN_TAG("ComponentRegistry",
                "RegisterDynamic refused '{}': serializedName '{}' already taken",
                displayName, serializedName);
            return 0;
        }

        auto storage = std::make_unique<DynamicComponentStorage>(size, alignment);
        DynamicComponentStorage* storagePtr = storage.get();

        ComponentInfo info{};
        info.displayName       = displayName;
        info.serializedName    = serializedName;
        info.subcategory       = subcategory;
        info.category          = category;
        info.serializedNameHash = serializedHash;
        info.isDynamic         = true;
        info.icon = info.IsBoltStruct() ? "script_bolt" : "script";
        info.rawSize           = size;
        info.bytePayloadSize   = size;
        info.dynamicStorage    = storagePtr;
        info.has.SetNative<DynamicComponentStorage>([storagePtr](Entity e) -> bool {
            return e.IsValid() && storagePtr->Contains(*e.GetRegistry(), e.GetHandle());
        }, nullptr);
        info.add = [storagePtr](Entity e) {
            if (e.IsValid()) storagePtr->Add(*e.GetRegistry(), e.GetHandle());
        };
        info.remove.SetNative<DynamicComponentStorage>([storagePtr](Entity e) {
            if (e.IsValid()) storagePtr->Remove(*e.GetRegistry(), e.GetHandle());
        }, nullptr, storagePtr);
        info.getRaw = [storagePtr](Entity e) -> void* {
            if (!e.IsValid()) return nullptr;
            return storagePtr->Get(*e.GetRegistry(), e.GetHandle());
        };
        info.emplaceFromBytes.SetNative<DynamicComponentStorage>([storagePtr](entt::registry& registry, EntityHandle e,
            const void* bytes, size_t byteSize) {
            if (byteSize != storagePtr->ElementSize()) {
                FNK_THROW(FunkeErrorCode::InvalidValue,
                    "Dynamic component emplaceFromBytes size mismatch");
            }
            if (bytes == nullptr) {
                FNK_THROW(FunkeErrorCode::NullReference,
                    "Dynamic component emplaceFromBytes payload is null");
            }
            if (!registry.valid(e)) {
                FNK_THROW(FunkeErrorCode::InvalidHandle,
                    "Dynamic component emplaceFromBytes entity is invalid");
            }
            storagePtr->EmplaceOrReplace(registry, e, bytes);
        }, size, storagePtr);
        info.defaultEmplace = [storagePtr](entt::registry& registry, EntityHandle e) {
            storagePtr->Add(registry, e);
        };
        info.copyTo = [storagePtr](Entity src, Entity dst) {
            if (!src.IsValid() || !dst.IsValid()) return;
            const void* srcBytes = storagePtr->Get(*src.GetRegistry(), src.GetHandle());
            if (!srcBytes) return;
            if (src.GetRegistry() == dst.GetRegistry()) {
                if (src.GetHandle() == dst.GetHandle()) return;
                // Appending the destination can relocate the source bytes in the same dense pool.
                storagePtr->Add(*dst.GetRegistry(), dst.GetHandle());
                srcBytes = storagePtr->Get(*src.GetRegistry(), src.GetHandle());
            }
            storagePtr->EmplaceOrReplace(*dst.GetRegistry(), dst.GetHandle(), srcBytes);
        };
        info.fillRawPointers = [storagePtr](entt::registry& reg, void** outPointers,
            int maxRows, int enableFilter) -> int {
				auto view = storagePtr->GetSceneView(reg);
				int count = 0;
				for (EntityHandle e : view.Entities()) {
                if (enableFilter == 1 && reg.all_of<DisabledTag>(e)) continue;
                if (enableFilter == 2 && !reg.all_of<DisabledTag>(e)) continue;
                if (outPointers && count < maxRows) {
                    outPointers[count] = view.Get(e);
                }
                ++count;
            }
            return count;
        };

        info.serialize = [storagePtr](Entity e) -> Json::Value {
            if (!e.IsValid() || !storagePtr) return Json::Value::MakeObject();
            const void* bytes = storagePtr->Get(*e.GetRegistry(), e.GetHandle());
            if (!bytes || storagePtr->ElementSize() == 0) {
                return Json::Value::MakeObject();
            }
            static constexpr char kHex[] = "0123456789abcdef";
            std::string hex;
            const uint32_t n = storagePtr->ElementSize();
            hex.resize(static_cast<std::size_t>(n) * 2);
            const std::uint8_t* src = static_cast<const std::uint8_t*>(bytes);
            for (uint32_t i = 0; i < n; ++i) {
                hex[i * 2 + 0] = kHex[(src[i] >> 4) & 0x0F];
                hex[i * 2 + 1] = kHex[(src[i] >> 0) & 0x0F];
            }
            Json::Value out = Json::Value::MakeObject();
            out.AddMember("data", Json::Value(std::move(hex)));
            return out;
        };

        info.deserialize = [storagePtr, componentName = std::string(serializedName)](Entity e, const Json::Value& v) {
            if (!e.IsValid() || !storagePtr) return;
            if (!v.IsObject()) return;
            const Json::Value* dataNode = v.FindMember("data");
            if (!dataNode || !dataNode->IsString()) return;
            const std::string hex = dataNode->AsStringOr();
            const std::size_t byteCount = hex.size() / 2;
            const std::size_t elementSize = storagePtr->ElementSize();
            if (byteCount == 0 || elementSize == 0) return;
            if (byteCount != elementSize) {
                // The C# struct layout changed since this value was saved. Previously this
                // returned silently, leaving the component zeroed — and the next save made
                // the loss permanent. Keep the overlapping prefix instead: with sequential
                // layout, fields appended to the end (the common edit) keep their offsets,
                // so existing values survive and new fields start at their default (zero).
                static std::unordered_set<std::string> s_WarnedLayoutChanges;
                if (s_WarnedLayoutChanges.insert(componentName).second) {
                    FNK_CORE_WARN_TAG("ComponentRegistry",
                        "Component '{}' was saved with {} bytes but is now {} bytes. Kept the first {} bytes; "
                        "fields that were reordered, removed or inserted before existing fields may hold wrong values "
                        "— review this component's values before saving.",
                        componentName, byteCount, elementSize, (std::min)(byteCount, elementSize));
                }
            }
            std::vector<std::uint8_t> bytes(elementSize, 0);
            auto fromHex = [](char c) -> int {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
                if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
                return -1;
            };
            const std::size_t copyCount = (std::min)(byteCount, elementSize);
            for (std::size_t i = 0; i < copyCount; ++i) {
                const int hi = fromHex(hex[i * 2 + 0]);
                const int lo = fromHex(hex[i * 2 + 1]);
                if (hi < 0 || lo < 0) return; // malformed hex — leave zero-init
                bytes[i] = static_cast<std::uint8_t>((hi << 4) | lo);
            }
            storagePtr->EmplaceOrReplace(*e.GetRegistry(), e.GetHandle(), bytes.data());
        };

        if (m_byTypeId.empty()) m_byTypeId.push_back(nullptr);
        info.typeIdU32 = static_cast<uint32_t>(m_byTypeId.size());
        m_byTypeId.push_back(nullptr); // placeholder; patched below

        info.storageHash = static_cast<entt::id_type>(serializedHash != 0
            ? serializedHash : static_cast<uint64_t>(info.typeIdU32));

        const uint32_t typeIdU32 = info.typeIdU32;
        m_dynamicStorages.emplace(typeIdU32, std::move(storage));
        auto inserted = m_dynamicMap.emplace(typeIdU32, std::move(info));
        ComponentInfo& stored = inserted.first->second;
        if (stored.serializedNameHash != 0) {
            m_hashIndex[stored.serializedNameHash] = &stored;
        }
        if (stored.typeIdU32 < m_byTypeId.size()) {
            m_byTypeId[stored.typeIdU32] = &stored;
        }
        ++m_generation;
        return typeIdU32;
    }

    void ComponentRegistry::ScrubEntity(const entt::registry& registry, EntityHandle e) {
        ForEachDynamicStorage([&](DynamicComponentStorage& storage) { storage.Remove(registry, e); });
    }

    void ComponentRegistry::ScrubRegistry(const entt::registry& registry) {
        ForEachDynamicStorage([&](DynamicComponentStorage& storage) { storage.Clear(registry); });
    }

    void ComponentRegistry::UnregisterAllDynamic() {
        UnregisterDynamic(false);
    }

    void ComponentRegistry::UnregisterManagedDynamic() {
        UnregisterDynamic(true);
    }

    void ComponentRegistry::UnregisterDynamic(bool managedOnly) {
        ComponentAccess::RequireNoBorrows();
        std::erase_if(m_dynamicMap, [&](const auto& entry) {
            const auto& [typeIdU32, info] = entry;
            if (managedOnly && !info.serializedName.starts_with("type:")) return false;
            if (info.serializedNameHash != 0) {
                const auto it = m_hashIndex.find(info.serializedNameHash);
                if (it != m_hashIndex.end() && it->second == &info) {
                    m_hashIndex.erase(it);
                }
            }
            if (typeIdU32 < m_byTypeId.size()) {
                m_byTypeId[typeIdU32] = nullptr;
            }
            m_dynamicStorages.erase(typeIdU32);
            return true;
        });
        ++m_generation;
    }

    size_t ComponentRegistry::UnregisterOwner(uint32_t owner) {
        if (owner == 0) return 0;

        std::vector<std::type_index> removed;
        for (auto it = m_map.begin(); it != m_map.end();) {
            ComponentInfo& info = it->second;
            if (info.ownerId != owner) {
                ++it;
                continue;
            }
            if (info.serializedNameHash != 0) {
                const auto hashIt = m_hashIndex.find(info.serializedNameHash);
                if (hashIt != m_hashIndex.end() && hashIt->second == &info) {
                    m_hashIndex.erase(hashIt);
                }
            }
            if (info.typeIdU32 < m_byTypeId.size() && m_byTypeId[info.typeIdU32] == &info) {
                m_byTypeId[info.typeIdU32] = nullptr;
            }
            removed.push_back(it->first);
            it = m_map.erase(it);
        }
        if (removed.empty()) return 0;
        ++m_generation;

        const auto isRemoved = [&removed](const std::type_index& type) {
            return std::find(removed.begin(), removed.end(), type) != removed.end();
        };
        const auto scrub = [&isRemoved](ComponentInfo& info) {
            std::erase_if(info.conflictsWith, isRemoved);
            std::erase_if(info.dependsOn, isRemoved);
        };
        for (auto& [id, info] : m_map) {
            (void)id;
            scrub(info);
        }
        for (auto& [tid, info] : m_dynamicMap) {
            (void)tid;
            scrub(info);
        }
        return removed.size();
    }

    void ComponentRegistry::CopyComponents(Entity src, Entity dst) const {
        for (const auto& [id, info] : m_map) {
            (void)id;
            if (info.copyTo) {
                info.copyTo(src, dst);
            }
        }
    }

    const ComponentInfo* ComponentRegistry::FindConflict(Entity entity, std::type_index proposed) const {
        const entt::registry* registry = entity.GetRegistry();
        if (registry == nullptr || !registry->valid(entity.GetHandle())) return nullptr;
        const auto proposedIt = m_map.find(proposed);
        if (proposedIt != m_map.end()) {
            return FindConflict(*registry, entity.GetHandle(), proposedIt->second);
        }
        for (const auto& [existingId, existingInfo] : m_map) {
            for (const std::type_index& conflict : existingInfo.conflictsWith) {
                if (conflict != proposed || !existingInfo.has) continue;
                const auto* storage = registry->storage(existingInfo.storageHash);
                if (storage != nullptr && storage->contains(entity.GetHandle())) return &existingInfo;
            }
        }
        return nullptr;
    }

    const ComponentInfo* ComponentRegistry::FindConflict(const entt::registry& registry, EntityHandle entity,
        const ComponentInfo& proposed) const {
        if (proposed.conflictsWith.empty() || !registry.valid(entity)) return nullptr;
        struct ResolvedConflicts {
            std::vector<std::type_index> Types;
            std::vector<const ComponentInfo*> Components;
        };
        struct ConflictCache {
            const ComponentRegistry* Owner = nullptr;
            uint64_t Generation = 0;
            std::vector<ResolvedConflicts> Entries;
        };
        static thread_local ConflictCache s_Cache;
        if (s_Cache.Owner != this || s_Cache.Generation != m_generation) {
            s_Cache.Entries.clear();
            s_Cache.Entries.resize(m_byTypeId.size() + 1);
            s_Cache.Generation = m_generation;
            s_Cache.Owner = this;
        }
        const size_t index = proposed.typeIdU32 < m_byTypeId.size() ? proposed.typeIdU32 : m_byTypeId.size();
        ResolvedConflicts& resolved = s_Cache.Entries[index];
        // Mutable component descriptors can change conflicts without bumping the registration generation.
        if (resolved.Types != proposed.conflictsWith) {
            ResolvedConflicts replacement;
            replacement.Types = proposed.conflictsWith;
            replacement.Components.reserve(replacement.Types.size());
            for (const std::type_index& conflict : replacement.Types) {
                const auto existing = m_map.find(conflict);
                if (existing != m_map.end()) replacement.Components.push_back(&existing->second);
            }
            resolved = std::move(replacement);
        }
        for (const ComponentInfo* existing : resolved.Components) {
            if (!existing->has) continue;
            const auto* storage = registry.storage(existing->storageHash);
            if (storage != nullptr && storage->contains(entity)) return existing;
        }
        return nullptr;
    }

    std::pair<const ComponentInfo*, const ComponentInfo*> ComponentRegistry::FindConflictingPair(Entity entity) const {
        const entt::registry* registry = entity.GetRegistry();
        if (registry == nullptr || !registry->valid(entity.GetHandle())) return { nullptr, nullptr };
        for (const auto& [id, info] : m_map) {
            if (info.conflictsWith.empty() || !info.has) continue;
            const auto* storage = registry->storage(info.storageHash);
            if (storage == nullptr || !storage->contains(entity.GetHandle())) continue;
            if (const ComponentInfo* conflict = FindConflict(*registry, entity.GetHandle(), info)) {
                return { &info, conflict };
            }
        }
        return { nullptr, nullptr };
    }

    void ComponentRegistry::DeclareConflict(std::type_index a, std::type_index b) {
        if (a == b) return;
        const auto ai = m_map.find(a);
        const auto bi = m_map.find(b);
        if (ai == m_map.end() || bi == m_map.end()) return;
        if (std::find(ai->second.conflictsWith.begin(), ai->second.conflictsWith.end(), b) == ai->second.conflictsWith.end()) {
            ai->second.conflictsWith.push_back(b);
        }
        if (std::find(bi->second.conflictsWith.begin(), bi->second.conflictsWith.end(), a) == bi->second.conflictsWith.end()) {
            bi->second.conflictsWith.push_back(a);
        }
    }

    bool ComponentRegistry::AddWithDependencies(const Entity& entity, std::type_index type) const {
        const auto it = m_map.find(type);
        if (it == m_map.end()) return false;
        return AddWithDependencies(entity, it->second);
    }

    bool ComponentRegistry::AddWithDependencies(const Entity& entity, const ComponentInfo& info) const {
        if (!entity.IsValid()) return false;
        const auto* registry = entity.GetRegistry();
        if (info.dependsOn.empty() && GetByTypeId(info.typeIdU32) == &info) {
            if (!info.IsModuleActive() || !info.add || !info.has) return false;
            const ComponentInfo* conflict = nullptr;
            // Leaf additions need no dependency graph or snapshot of every attached component.
            // Inspect present components before comparing RTTI/conflict lists; most registered
            // types are absent. Both directions include edits without a generation bump.
            ForEachComponentInfo([&](auto, const ComponentInfo& candidate) {
                if (conflict || !candidate.has) return;
                const auto* storage = registry->storage(candidate.storageHash);
                if (((storage && storage->contains(entity.GetHandle()))
                    || (candidate.dynamicStorage && candidate.dynamicStorage->Contains(*registry, entity.GetHandle())))
                    && TypesConflict(info.typeId, candidate.typeId)) conflict = &candidate;
            });
            if (conflict) {
                FNK_CORE_WARN_TAG("ComponentRegistry", "Component dependency conflict: {} / {}", info.displayName, conflict->displayName);
                return false;
            }
            const uint32_t typeId = info.typeIdU32;
            std::unordered_set<std::type_index> visited;
            if (!AddWithDependenciesImpl(entity, info, visited, /*isRoot=*/true)) return false;
            const auto* current = GetByTypeId(typeId);
            return entity.IsValid() && current && current->has && HasAddedComponent(entity, *current);
        }
        std::vector<const ComponentInfo*> existing;
        ForEachComponentInfo([&](auto, const ComponentInfo& candidate) {
            if (!candidate.has) return;
            const auto* storage = registry->storage(candidate.storageHash);
            if ((storage && storage->contains(entity.GetHandle()))
                || (candidate.dynamicStorage && candidate.dynamicStorage->Contains(*registry, entity.GetHandle()))) existing.push_back(&candidate);
        });
        std::vector<uint32_t> plan;
        std::string error;
        if (!PlanAddition(info, existing, plan, error)) {
            FNK_CORE_WARN_TAG("ComponentRegistry", "{}", error);
            return false;
        }
        std::unordered_set<std::type_index> visited;
        if (!AddWithDependenciesImpl(entity, info, visited, /*isRoot=*/true)) return false;
        for (uint32_t id : plan) {
            const auto* current = GetByTypeId(id);
            if (!entity.IsValid() || !current || !current->has || !HasAddedComponent(entity, *current)) return false;
        }
        return true;
    }

    bool ComponentRegistry::PlanAddition(const ComponentInfo& info, std::span<const ComponentInfo* const> existing,
        std::vector<uint32_t>& additions, std::string& error) const {
        additions.clear();
        error.clear();
        std::unordered_set<uint32_t> visited;
        std::vector<const ComponentInfo*> planned;
        const auto visit = [&](const auto& self, const ComponentInfo& current) -> bool {
            if (!visited.insert(current.typeIdU32).second) return true;
            if (!current.IsModuleActive() || !current.add || !current.has) {
                error = "Component is unavailable: " + current.displayName;
                return false;
            }
            for (const auto& dependency : current.dependsOn) {
                const auto found = m_map.find(dependency);
                if (found == m_map.end()) { error = "Missing dependency of " + current.displayName; return false; }
                if (!self(self, found->second)) return false;
            }
            planned.push_back(&current);
            return true;
        };
        if (!visit(visit, info)) return false;
        for (const auto* current : planned) {
            for (const auto* other : existing) if (current != other && TypesConflict(current->typeId, other->typeId)) {
                error = "Component dependency conflict: " + current->displayName + " / " + other->displayName;
                return false;
            }
            for (const auto* other : planned) if (current != other && TypesConflict(current->typeId, other->typeId)) {
                error = "Component dependencies conflict: " + current->displayName + " / " + other->displayName;
                return false;
            }
        }
        for (const auto* current : planned) additions.push_back(current->typeIdU32);
        return true;
    }

    void ComponentRegistry::AddDependencies(const Entity& entity, std::type_index type) const {
        const auto it = m_map.find(type);
        if (it == m_map.end() || it->second.dependsOn.empty()) return;
        std::unordered_set<std::type_index> visited{ type };
        const uint32_t typeId = it->second.typeIdU32;
        const ComponentInfo* root = &it->second;
        uint64_t generation = m_generation;
        for (size_t index = 0; index < root->dependsOn.size(); ++index) {
            const std::type_index dependency = root->dependsOn[index];
            const auto dependencyIt = m_map.find(dependency);
            if (dependencyIt != m_map.end()) {
                AddWithDependenciesImpl(entity, dependencyIt->second, visited, /*isRoot=*/false);
                if (!entity.IsValid()) return;
                if (generation != m_generation) {
                    root = GetByTypeId(typeId);
                    if (root == nullptr) return;
                    generation = m_generation;
                }
            }
        }
    }

    bool ComponentRegistry::TypesConflict(std::type_index a, std::type_index b) const {
        if (a == b) return false;
        const auto ai = m_map.find(a);
        if (ai != m_map.end()) {
            for (const std::type_index& c : ai->second.conflictsWith) {
                if (c == b) return true;
            }
        }
        const auto bi = m_map.find(b);
        if (bi != m_map.end()) {
            for (const std::type_index& c : bi->second.conflictsWith) {
                if (c == a) return true;
            }
        }
        return false;
    }

    bool ComponentRegistry::AddWithDependenciesImpl(const Entity& entity, const ComponentInfo& info,
        std::unordered_set<std::type_index>& visited, bool isRoot) const {
        if (!info.add || !info.has || !info.IsModuleActive()) return false;
        entt::registry* registry = const_cast<entt::registry*>(entity.GetRegistry());
        const EntityHandle handle = entity.GetHandle();
        if (registry == nullptr || !registry->valid(handle)) return false;
        const uint32_t typeId = info.typeIdU32;
        uint64_t generation = m_generation;
        const ComponentInfo* current = &info;
        const auto refresh = [&]() {
            if (generation != m_generation) {
                current = GetByTypeId(typeId);
                generation = m_generation;
            }
            return current != nullptr && current->has && current->add && current->IsModuleActive();
        };
        if (const auto has = current->has.RegistryCallback()) {
            if (has(*registry, handle)) return true;
        }
        else {
            const bool present = current->has(entity);
            if (!entity.IsValid() || !refresh()) return false;
            if (present) return true;
        }
        // Leaf components cannot form cycles and need no per-add visited-set allocation.
        if (!current->dependsOn.empty() && !visited.insert(current->typeId).second) return true;

        if (const ComponentInfo* conflict = FindConflict(*registry, handle, *current)) {
            const std::string& name = current->displayName.empty() ? current->serializedName : current->displayName;
            const std::string& conflictName = conflict->displayName.empty() ? conflict->serializedName : conflict->displayName;
            if (isRoot) {
                FNK_CORE_WARN_TAG("ComponentRegistry", "Cannot add '{}': the entity has '{}', which it can't be combined with",
                    name, conflictName);
            }
            else {
                FNK_CORE_WARN_TAG("ComponentRegistry",
                    "Skipping auto-add of dependency '{}' — conflicts with '{}' on the entity", name, conflictName);
            }
            return false;
        }

        for (size_t index = 0; index < current->dependsOn.size(); ++index) {
            const std::type_index dep = current->dependsOn[index];
            const auto dependency = m_map.find(dep);
            if (dependency != m_map.end()) {
                if (!AddWithDependenciesImpl(entity, dependency->second, visited, /*isRoot=*/false)) return false;
                if (!entity.IsValid() || !refresh()) return false;
            }
        }

        if (const auto add = current->add.RegistryCallback()) {
            add(*registry, handle);
        }
        else {
            current->add(entity);
        }
        if (!refresh()) return false;
        if (current->onAdd) {
            if (!entity.IsValid()) return false;
            current->onAdd(entity);
        }
        if (!entity.IsValid() || !refresh()) return false;
        return HasAddedComponent(entity, *current);
    }
}
