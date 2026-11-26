#pragma once
#include "Core/Application.hpp"
#include "Scripting/Bolt/NativeComponentLayout.hpp"
#include "Scripting/EntityCommandBufferWire.hpp"
#include <map>
#include <mutex>
#include <thread>

namespace Funke::BoltScriptHost::Commands {
    enum class Operation : uint64_t {
        Open, Release, Create, Instantiate, Destroy, Enable, Add, DefaultAdd, Remove,
        Playback, Created, Clear, Count, Commands, PlaybackInto, CreateWithValues
    };
    struct Request {
        Operation Op;
        uint64_t Ticket, Live, Argument;
        uint32_t Size, NameLength;
        const char* Name;
    };
    constexpr uint32_t NoLayout = UINT32_MAX;
    constexpr uint64_t Invalid = UINT64_MAX;
    struct Layout {
        std::string Name;
        uint32_t Size;
    };
    struct Record {
        uint8_t Op;
        uint32_t Index;
        uint64_t Live = 0, Argument = 0;
        uint32_t LayoutIndex = NoLayout, Count = 1;
        size_t ValueOffset = 0;
    };
    struct Stream {
        uint32_t Id = 0, Count = 0, CommandCount = 0;
        size_t WireBytes = 0;
        std::vector<Record> Records;
        std::vector<uint8_t> Values;
    };
    struct Buffer {
        std::mutex Mutex;
        std::thread::id Main = std::this_thread::get_id();
        std::map<std::thread::id, Stream> Streams;
        std::vector<uint64_t> Created;
        std::vector<Layout> Layouts;
        uint32_t LastLayout = NoLayout;
        uint32_t NextId = 1;

        uint32_t InternLayout(const Request& req) {
            const std::string_view name(req.Name, req.NameLength);
            auto matches = [&](uint32_t index) {
                return Layouts[index].Size == req.Size && Layouts[index].Name == name;
            };
            if (LastLayout != NoLayout && matches(LastLayout)) return LastLayout;
            for (uint32_t i = 0; i < Layouts.size(); ++i)
                if (matches(i)) return LastLayout = i;
            if (Layouts.size() == NoLayout) throw std::length_error("Too many ECB component layouts");
            Layouts.push_back({std::string(name), req.Size});
            return LastLayout = static_cast<uint32_t>(Layouts.size() - 1);
        }
    };
    inline std::mutex s_Mutex;
    inline std::map<uint64_t, std::shared_ptr<Buffer>> s_Buffers;
    inline uint64_t s_Next = 1;

    template <class T> void Write(uint8_t*& to, T value) {
        std::memcpy(to, &value, sizeof(value));
        to += sizeof(value);
    }

    inline uint32_t ResolveLayout(const Layout& layout) {
        const auto* builtin = BuiltInLayoutName(layout.Name);
        const auto* info = NativeLayout(builtin ? builtin : "bolt:" + layout.Name, layout.Size);
        if (!info && !builtin) info = NativeLayout("type:" + layout.Name, layout.Size);
        return info ? info->typeIdU32 : 0;
    }

    inline bool RecordCommand(Stream& stream, Record record, const void* value, uint32_t valueSize) {
        const size_t extra = (record.Live ? 8u : 0u) + (record.Op == Ecb_SetEntityEnabled ? 1u : 0u)
                             + (record.Op == Ecb_InstantiatePrefab ? 8u : 0u);
        const uint64_t wireBytes = uint64_t{record.Count} * (11 + valueSize + extra);
        if (wireBytes > INT_MAX - stream.WireBytes || record.Count > INT_MAX - stream.CommandCount) return false;
        record.ValueOffset = stream.Values.size();
        const size_t bytes = size_t{record.Count} * valueSize;
        if (bytes) {
            auto source = static_cast<const uint8_t*>(value);
            stream.Values.insert(stream.Values.end(), source, source + bytes);
        }
        // Consecutive adds of the same type to successive new entities share one descriptor.
        auto* last = stream.Records.empty() ? nullptr : &stream.Records.back();
        if (!record.Live && record.Op == Ecb_AddComponent && last && !last->Live && last->Op == record.Op
            && last->LayoutIndex == record.LayoutIndex && uint64_t{last->Index} + last->Count == record.Index) {
            last->Count += record.Count;
        } else {
            try { stream.Records.push_back(record); }
            catch (...) { stream.Values.resize(record.ValueOffset); throw; }
        }
        stream.CommandCount += record.Count;
        stream.WireBytes += static_cast<size_t>(wireBytes);
        return true;
    }

    inline bool Serialize(Buffer& buffer, std::vector<uint8_t>& wire, uint32_t& entityCount) {
        uint64_t entities = 0, records = 0, bytes = sizeof(EcbHeader);
        for (const auto& [id, stream] : buffer.Streams) {
            entities += stream.Count;
            records += stream.CommandCount;
            bytes += uint64_t{stream.Count} * sizeof(uint32_t) + stream.WireBytes;
            if (bytes > INT_MAX) return false;
        }
        entityCount = static_cast<uint32_t>(entities);
        std::vector<uint32_t> types(buffer.Layouts.size());
        wire.resize(static_cast<size_t>(bytes));
        auto* dest = wire.data();
        Write(dest, EcbHeader{entityCount, static_cast<uint32_t>(records)});
        std::memset(dest, 0xff, entityCount * sizeof(uint32_t));
        dest += entityCount * sizeof(uint32_t);
        uint32_t base = 0;
        auto writeStream = [&](const Stream& stream) {
            for (const auto& rec : stream.Records) {
                uint32_t type = 0, valueSize = 0;
                if (rec.LayoutIndex != NoLayout) {
                    auto& resolved = types[rec.LayoutIndex];
                    const auto& layout = buffer.Layouts[rec.LayoutIndex];
                    if (!resolved) resolved = ResolveLayout(layout);
                    if (!resolved) return false;
                    type = resolved;
                    if (rec.Op == Ecb_AddComponent) valueSize = layout.Size;
                }
                const auto payloadSize = static_cast<uint16_t>(valueSize + (rec.Live ? 8u : 0u)
                    + (rec.Op == Ecb_SetEntityEnabled ? 1u : 0u) + (rec.Op == Ecb_InstantiatePrefab ? 8u : 0u));
                for (uint32_t i = 0; i < rec.Count; ++i) {
                    Write(dest, rec.Op);
                    Write(dest, rec.Live ? kEcbNoName : base + rec.Index + i);
                    Write(dest, type);
                    Write(dest, payloadSize);
                    if (rec.Op == Ecb_SetEntityEnabled) Write(dest, static_cast<uint8_t>(rec.Argument != 0));
                    if (rec.Live) Write(dest, rec.Live);
                    if (rec.Op == Ecb_InstantiatePrefab) Write(dest, rec.Argument);
                    if (valueSize) {
                        std::memcpy(dest, stream.Values.data() + rec.ValueOffset + size_t{i} * valueSize, valueSize);
                        dest += valueSize;
                    }
                }
            }
            base += stream.Count;
            return true;
        };
        if (auto main = buffer.Streams.find(buffer.Main); main != buffer.Streams.end() && !writeStream(main->second))
            return false;
        for (const auto& [id, stream] : buffer.Streams)
            if (id != buffer.Main && !writeStream(stream)) return false;
        return true;
    }

    inline uint64_t Playback(Buffer& buffer, int mode, bool external, uint64_t* destination, uint32_t capacity) {
        if (!Application::IsMainThread() || mode < 0 || mode > 2) return Invalid;
        std::vector<uint8_t> wire;
        std::vector<uint64_t> ids;
        {
            std::lock_guard lock(buffer.Mutex);
            uint32_t count = 0;
            if (!Serialize(buffer, wire, count)) return Invalid;
            if (external) {
                if (count > capacity || (count && !destination) || capacity > INT_MAX) return Invalid;
            } else {
                ids.resize(count);
                destination = ids.data();
                capacity = count;
            }
        }
        const int count = ScriptApi().Ecb_PlaybackWithMode(wire.data(), static_cast<int>(wire.size()), destination,
                                                        static_cast<int>(capacity), mode);
        if (count < 0) return Invalid;
        if (!external) {
            std::lock_guard lock(buffer.Mutex);
            buffer.Created = std::move(ids);
        }
        return static_cast<uint64_t>(count);
    }

    inline uint64_t Call(uint64_t handle, void* packet, void* value) noexcept {
        if (!packet) return Invalid;
        try {
            const auto& req = *static_cast<const Request*>(packet);
            std::shared_ptr<Buffer> buffer;
            {
                std::lock_guard lock(s_Mutex);
                if (req.Op == Operation::Open) {
                    auto id = s_Next++;
                    s_Buffers.emplace(id, std::make_shared<Buffer>());
                    return id;
                }
                auto it = s_Buffers.find(handle);
                if (it == s_Buffers.end()) return Invalid;
                buffer = it->second;
                if (req.Op == Operation::Release) {
                    s_Buffers.erase(it);
                    return 0;
                }
            }
            if (req.Op == Operation::Playback || req.Op == Operation::PlaybackInto)
                return Playback(*buffer, static_cast<int>(req.Argument), req.Op == Operation::PlaybackInto,
                                static_cast<uint64_t*>(value), req.Size);
            std::lock_guard lock(buffer->Mutex);
            if (req.Op == Operation::Created)
                return req.Argument < buffer->Created.size() ? buffer->Created[static_cast<size_t>(req.Argument)] : Invalid;
            if (req.Op == Operation::Clear) {
                buffer->Streams.clear();
                buffer->Created.clear();
                buffer->Layouts.clear();
                buffer->LastLayout = NoLayout;
                return 0;
            }
            if (req.Op == Operation::Count || req.Op == Operation::Commands) {
                uint64_t total = 0;
                for (auto& [key, stream] : buffer->Streams)
                    total += req.Op == Operation::Count ? stream.Count : stream.CommandCount;
                return total;
            }
            auto& stream = buffer->Streams[std::this_thread::get_id()];
            if (!stream.Id) {
                if (!buffer->NextId) return Invalid;
                stream.Id = buffer->NextId++;
            }
            if (req.Op == Operation::Create || req.Op == Operation::Instantiate) {
                if (stream.Count == UINT32_MAX || (req.Op == Operation::Instantiate && !req.Argument)) return Invalid;
                if (req.Op == Operation::Instantiate
                    && !RecordCommand(stream, {Ecb_InstantiatePrefab, stream.Count, 0, req.Argument}, nullptr, 0)) return Invalid;
                return (uint64_t(stream.Id) << 32) | stream.Count++;
            }
            const bool bulk = req.Op == Operation::CreateWithValues;
            if (bulk && !req.Argument) return 0;
            if (bulk && (req.Live || req.Argument > INT_MAX || req.Argument > UINT32_MAX - stream.Count)) return Invalid;
            const uint32_t index = bulk ? stream.Count : static_cast<uint32_t>(req.Ticket);
            if (!bulk && !req.Live && (req.Ticket >> 32 != stream.Id || index >= stream.Count)) return Invalid;
            Record cmd{0, index, req.Live, req.Argument};
            uint32_t valueSize = 0;
            switch (req.Op) {
            case Operation::Destroy: cmd.Op = Ecb_DestroyEntity; break;
            case Operation::Enable: cmd.Op = Ecb_SetEntityEnabled; break;
            case Operation::CreateWithValues:
            case Operation::Add:
            case Operation::DefaultAdd:
            case Operation::Remove:
                if (!req.Name || !req.NameLength || req.NameLength > 4096 || req.Size > UINT16_MAX - 8) return Invalid;
                cmd.LayoutIndex = buffer->InternLayout(req);
                cmd.Op = req.Op == Operation::Remove ? Ecb_RemoveComponent
                         : req.Op == Operation::DefaultAdd ? Ecb_DefaultConstructComponent : Ecb_AddComponent;
                if (cmd.Op == Ecb_AddComponent) {
                    if (!value) return Invalid;
                    valueSize = req.Size;
                }
                if (bulk) cmd.Count = static_cast<uint32_t>(req.Argument);
                break;
            default: return Invalid;
            }
            if (!RecordCommand(stream, cmd, value, valueSize)) return Invalid;
            if (bulk) {
                stream.Count += cmd.Count;
                return uint64_t{stream.Id} << 32 | index;
            }
            return 0;
        } catch (...) { return Invalid; }
    }
} // namespace Funke::BoltScriptHost::Commands
