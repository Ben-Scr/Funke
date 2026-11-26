#include <doctest/doctest.h>
#include <entt/signal/sigh.hpp>

#include "Core/Application.hpp"
#include "Jobs/JobSystem.hpp"
#include "Jobs/ParallelFor.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/ComponentAccess.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneExecutionContext.hpp"
#include "Scene/SceneManager.hpp"
#include "Scripting/EntityCommandBufferWire.hpp"
#include "Scripting/EntityCommandBufferParallel.hpp"
#include "Scripting/NativeEntityCommandBuffer.hpp"
#include "Scripting/ParallelEntityCommandBuffer.hpp"
#include "Scripting/ScriptBindings.hpp"
#include "Scripting/ScriptGlue.hpp"
#if FUNKE_WITH_2D
#include "Components/Tags.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/UUIDComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <exception>
#include <fstream>
#include <iomanip>
#include <limits>
#include <numeric>
#include <random>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace Funke;

namespace {

	constexpr uint32_t k_ParallelCount = 8193;

	class PlaybackTrace {
	public:
		PlaybackTrace() : m_Subscription(Log::OnLog.Add([this](const Log::Entry& entry) {
			if (entry.Message.starts_with("[EcbParallel]")) m_Last = entry.Message;
		})) {}
		~PlaybackTrace() { Log::OnLog.Remove(m_Subscription); }
		void Expect(const std::string& selection) const {
			if (!EcbParallelDiagnosticsEnabled()) return;
			CAPTURE(m_Last);
			CHECK(m_Last.find(selection) != std::string::npos);
		}
	private:
		EventId m_Subscription;
		std::string m_Last;
	};

	class ScopedEcbWorkers {
	public:
		explicit ScopedEcbWorkers(int count)
			: m_WasInitialized(JobSystem::IsInitialized()), m_PreviousCount(JobSystem::GetWorkerCount()) {
			JobSystem::Shutdown();
			if (count > 0) {
				JobSystemSpec spec;
				spec.WorkerCount = count;
				JobSystem::Initialize(spec);
			}
		}
		~ScopedEcbWorkers() {
			JobSystem::Shutdown();
			if (m_WasInitialized) {
				JobSystemSpec spec;
				spec.WorkerCount = m_PreviousCount;
				JobSystem::Initialize(spec);
			}
		}
	private:
		bool m_WasInitialized;
		int m_PreviousCount;
	};

	class ParallelTestBuffer {
	public:
		explicit ParallelTestBuffer(uint32_t entities = 0)
			: m_Header{ entities, 0 }, m_Bytes(sizeof(EcbHeader) + entities * sizeof(uint32_t), 0xff) {
			std::memcpy(m_Bytes.data(), &m_Header, sizeof(m_Header));
		}
		void Append(uint8_t opcode, uint32_t index, uint32_t typeId, const void* payload = nullptr, uint16_t size = 0) {
			const size_t offset = m_Bytes.size();
			m_Bytes.resize(offset + 11 + size);
			m_Bytes[offset] = opcode;
			std::memcpy(m_Bytes.data() + offset + 1, &index, sizeof(index));
			std::memcpy(m_Bytes.data() + offset + 5, &typeId, sizeof(typeId));
			std::memcpy(m_Bytes.data() + offset + 9, &size, sizeof(size));
			if (size != 0) std::memcpy(m_Bytes.data() + offset + 11, payload, size);
			++m_Header.commandCount;
			std::memcpy(m_Bytes.data(), &m_Header, sizeof(m_Header));
		}
		void Live(uint8_t opcode, uint64_t id, uint32_t typeId = 0, const void* payload = nullptr, uint16_t size = 0) {
			std::vector<uint8_t> data(sizeof(id) + size);
			std::memcpy(data.data(), &id, sizeof(id));
			if (size != 0) std::memcpy(data.data() + sizeof(id), payload, size);
			Append(opcode, kEcbNoName, typeId, data.data(), static_cast<uint16_t>(data.size()));
		}
		int Play(const NativeBindings& bindings, int mode, std::span<uint64_t> output = {}) const {
			return bindings.Ecb_PlaybackWithMode(m_Bytes.data(), static_cast<int>(m_Bytes.size()),
				output.data(), static_cast<int>(output.size()), mode);
		}
	private:
		EcbHeader m_Header;
		std::vector<uint8_t> m_Bytes;
	};

	NativeBindings ParallelBindings() {
		NativeBindings bindings{};
		ScriptBindings::PopulateNativeBindings(bindings);
		return bindings;
	}

#if FUNKE_WITH_2D
	struct ParallelTypes {
		uint32_t Transform;
		uint32_t Sprite;
		uint16_t SpriteBytes;
	};

	ParallelTypes RegisterParallelTypes() {
		auto& components = SceneManager::GetComponentRegistry();
		RegisterBuiltInComponents(components);
		return { components.GetInfo<Transform2DComponent>()->typeIdU32,
			components.GetInfo<SpriteRendererComponent>()->typeIdU32,
			static_cast<uint16_t>(components.GetInfo<SpriteRendererComponent>()->bytePayloadSize) };
	}

	Transform2DComponent ParallelTransform(uint32_t index) {
		return Transform2DComponent({ static_cast<float>(index), -3.0f }, { 2.0f, 4.0f }, 0.25f);
	}

	SpriteRendererComponent ParallelSprite(uint32_t index) {
		SpriteRendererComponent result;
		result.SortingOrder = static_cast<short>(index % 127);
		result.Color = Color{ static_cast<float>(index % 16) / 16.0f, 0.5f, 0.75f, 1.0f };
		result.PixelsPerUnit = 32.0f;
		result.FlipX = (index & 1) != 0;
		return result;
	}

	ParallelTestBuffer CreationBuffer(uint32_t count, ParallelTypes types, bool payload, bool sprite = true) {
		ParallelTestBuffer buffer(count);
		for (uint32_t index = 0; index < count; ++index) {
			if (payload) {
				const auto transform = ParallelTransform(index);
				const auto value = ParallelSprite(index);
				buffer.Append(Ecb_AddComponent, index, types.Transform, &transform, sizeof(transform));
				if (sprite) buffer.Append(Ecb_AddComponent, index, types.Sprite, &value, types.SpriteBytes);
			}
			else {
				buffer.Append(Ecb_DefaultConstructComponent, index, types.Transform);
				if (sprite) buffer.Append(Ecb_DefaultConstructComponent, index, types.Sprite);
			}
		}
		return buffer;
	}

	EntityHandle ResolveParallelEntity(Scene& scene, uint64_t id) {
		EntityHandle handle = entt::null;
		REQUIRE(id != 0);
		REQUIRE(scene.TryResolveEntityRef(id, handle));
		REQUIRE(scene.IsValid(handle));
		return handle;
	}

	void CheckParallelValues(Scene& scene, EntityHandle handle, uint32_t index, bool payload, bool sprite = true) {
		const auto expectedTransform = payload ? ParallelTransform(index) : Transform2DComponent{};
		const auto& transform = scene.GetRegistry().get<Transform2DComponent>(handle);
		CHECK(transform == expectedTransform);
		CHECK(transform.LocalPosition.x == expectedTransform.LocalPosition.x);
		CHECK(transform.LocalPosition.y == expectedTransform.LocalPosition.y);
		CHECK(transform.LocalScale.x == expectedTransform.LocalScale.x);
		CHECK(transform.LocalScale.y == expectedTransform.LocalScale.y);
		CHECK(transform.LocalRotation == expectedTransform.LocalRotation);
		if (!sprite) return;
		const auto expectedSprite = payload ? ParallelSprite(index) : SpriteRendererComponent{};
		const auto& value = scene.GetRegistry().get<SpriteRendererComponent>(handle);
		CHECK(value.SortingOrder == expectedSprite.SortingOrder);
		CHECK(value.Color.ToArray() == expectedSprite.Color.ToArray());
		CHECK(value.PixelsPerUnit == expectedSprite.PixelsPerUnit);
		CHECK(value.FlipX == expectedSprite.FlipX);
		CHECK(value.TextureHandle == expectedSprite.TextureHandle);
	}

	struct ParallelSignalObserver {
		Scene& Owner;
		std::vector<EntityHandle> Order;
		std::vector<size_t> SpriteCounts;
		std::vector<size_t> TransformCounts;
		std::vector<size_t> EntityCounts;
		bool MainThread = true;
		void Observe(entt::registry& registry, EntityHandle entity) {
			MainThread &= Application::IsMainThread();
			Order.push_back(entity);
			SpriteCounts.push_back(registry.storage<SpriteRendererComponent>().size());
			TransformCounts.push_back(registry.storage<Transform2DComponent>().size());
			EntityCounts.push_back(Owner.GetEntityCount());
		}
	};

	struct RestoreParallelComponentInfo {
		ComponentInfo& Info;
		ComponentInfo Saved;
		explicit RestoreParallelComponentInfo(ComponentInfo& info) : Info(info), Saved(info) {}
		~RestoreParallelComponentInfo() { Info = std::move(Saved); }
	};

	struct NativeEcbCustomValue { int Value = 7; };
	struct NativeEcbRecycleOnConstruct {
		Scene& Owner;
		EntityHandle Trigger;
		EntityHandle Victim;
		EntityHandle Replacement = entt::null;
		void OnConstruct(entt::registry&, EntityHandle entity) {
			if (entity != Trigger) return;
			Owner.DestroyEntity(Victim);
			Replacement = Owner.CreateRuntimeEntity().GetHandle();
		}
	};

	template<typename Fn>
	void RecordNativeWriters(ParallelEntityCommandBuffer& buffer, uint32_t count, Fn action) {
		std::array<std::thread, 4> threads;
		std::array<std::exception_ptr, 4> failures{};
		for (size_t slot = 0; slot < threads.size(); ++slot) {
			threads[slot] = std::thread([&, slot] {
				try {
					auto& writer = buffer.AsWriter(slot);
					for (uint32_t index = static_cast<uint32_t>(slot); index < count; index += 4) action(writer, index);
				}
				catch (...) { failures[slot] = std::current_exception(); }
			});
		}
		for (auto& thread : threads) thread.join();
		for (const auto& failure : failures) if (failure) std::rethrow_exception(failure);
	}
#endif
}

#if FUNKE_WITH_2D
TEST_CASE("Public native parallel ECB records external threads and mutates live entities")
{
	Application app;
	ScopedEcbWorkers workers(4);
	RegisterParallelTypes();
	auto scene = Scene::CreateDetachedScene("Public Native Parallel ECB");
	ParallelEntityCommandBuffer commands(4);
	RecordNativeWriters(commands, k_ParallelCount, [](auto& writer, uint32_t) {
		writer.template CreateWith<Transform2DComponent>();
	});
	CHECK(scene->GetEntityCount() == 0);
	CHECK(commands.EntityCount() == k_ParallelCount);
	REQUIRE(commands.Playback(*scene, EntityCommandBufferPlaybackMode::Parallel) == k_ParallelCount);
	std::vector<Entity> entities;
	std::vector<NativeEntityCommandBuffer::EntityRef> liveRefs;
	std::vector<uint64_t> identities;
	std::unordered_set<uint64_t> unique;
	for (uint32_t index = 0; index < k_ParallelCount; ++index) {
		const auto handle = commands.GetCreatedEntity(index);
		REQUIRE(scene->IsValid(handle));
		CHECK(scene->GetRegistry().all_of<Transform2DComponent>(handle));
		CHECK_FALSE(scene->GetRegistry().all_of<SpriteRendererComponent>(handle));
		const uint64_t id = scene->GetEntityPersistentID(handle);
		CHECK(id != 0);
		CHECK(unique.insert(id).second);
		entities.push_back(scene->GetEntity(handle));
		liveRefs.push_back(NativeEntityCommandBuffer::Existing(entities.back()));
		identities.push_back(id);
	}
	commands.Clear();
	RecordNativeWriters(commands, k_ParallelCount, [&](auto& writer, uint32_t index) {
		writer.template AddComponent<SpriteRendererComponent>(liveRefs[index]);
	});
	for (const auto& entity : entities) CHECK_FALSE(entity.HasComponent<SpriteRendererComponent>());
	REQUIRE(commands.Playback(*scene, EntityCommandBufferPlaybackMode::Parallel) == 0);
	for (const auto& entity : entities) CHECK(entity.HasComponent<SpriteRendererComponent>());
	commands.Clear();
	RecordNativeWriters(commands, k_ParallelCount, [&](auto& writer, uint32_t index) {
		writer.template RemoveComponent<SpriteRendererComponent>(liveRefs[index]);
	});
	REQUIRE(commands.Playback(*scene, EntityCommandBufferPlaybackMode::Parallel) == 0);
	for (const auto& entity : entities) {
		CHECK(entity.HasComponent<Transform2DComponent>());
		CHECK_FALSE(entity.HasComponent<SpriteRendererComponent>());
	}
	commands.Clear();
	RecordNativeWriters(commands, k_ParallelCount, [&](auto& writer, uint32_t index) {
		writer.Destroy(liveRefs[index]);
	});
	REQUIRE(commands.Playback(*scene, EntityCommandBufferPlaybackMode::Parallel) == 0);
	CHECK(scene->GetEntityCount() == 0);
	for (size_t index = 0; index < identities.size(); ++index) {
		EntityHandle resolved = entt::null;
		CHECK_FALSE(entities[index].IsValid());
		CHECK_FALSE(scene->TryResolveEntityRef(identities[index], resolved));
	}
}

TEST_CASE("Public native parallel ECB keeps worker local references valid until playback")
{
	for (int workerCount : { 0, 4 }) {
		CAPTURE(workerCount);
		Application app;
		ScopedEcbWorkers workers(workerCount);
		RegisterParallelTypes();
		auto scene = Scene::CreateDetachedScene("Native ECB Job Writers");
		ParallelEntityCommandBuffer commands;
		ParallelFor(0, 257, [&](size_t index) {
			auto& writer = commands.AsWriter();
			const auto local = writer.CreateWith<Transform2DComponent>();
			writer.AddComponent<NativeEcbCustomValue>(local, NativeEcbCustomValue{ static_cast<int>(index) });
		}, 16);
		REQUIRE(commands.Playback(*scene, EntityCommandBufferPlaybackMode::Parallel) == 257);
		std::array<bool, 257> visited{};
		for (int index = 0; index < 257; ++index) {
			const auto handle = commands.GetCreatedEntity(index);
			REQUIRE(scene->IsValid(handle));
			CHECK(scene->GetRegistry().all_of<Transform2DComponent>(handle));
			const int value = scene->GetRegistry().get<NativeEcbCustomValue>(handle).Value;
			REQUIRE(value >= 0);
			REQUIRE(value < 257);
			CHECK_FALSE(visited[value]);
			visited[value] = true;
		}
	}
}

TEST_CASE("Public native ECB preserves mixed command order and custom callbacks")
{
	Application app;
	ScopedEcbWorkers workers(4);
	RegisterParallelTypes();
	for (auto mode : { EntityCommandBufferPlaybackMode::Sequential, EntityCommandBufferPlaybackMode::Parallel, EntityCommandBufferPlaybackMode::Auto }) {
		auto scene = Scene::CreateDetachedScene("Native ECB Ordered Mutations");
		NativeEntityCommandBuffer commands;
		const auto local = commands.CreateWith<Transform2DComponent>();
		commands.AddComponent<NativeEcbCustomValue>(local, [](auto& component) { component.Value = 91; });
		commands.RemoveComponent<NativeEcbCustomValue>(local);
		commands.RemoveComponent<NativeEcbCustomValue>(local);
		commands.AddComponent<NativeEcbCustomValue>(local);
		commands.AddComponent<SpriteRendererComponent>(local);
		commands.RemoveComponent<SpriteRendererComponent>(local);
		commands.AddComponent<SpriteRendererComponent>(local);
		commands.SetEnabled(local, false);
		PlaybackTrace trace;
		REQUIRE(commands.Playback(*scene, mode) == 1);
		trace.Expect(mode == EntityCommandBufferPlaybackMode::Sequential
			? "path=ordered reason=sequential_requested" : "path=ordered reason=native_custom_command");
		const auto handle = commands.GetCreatedEntity(0);
		Entity entity = scene->GetEntity(handle);
		CHECK(entity.GetComponent<NativeEcbCustomValue>().Value == 7);
		CHECK(entity.HasComponent<SpriteRendererComponent>());
		CHECK(entity.HasComponent<DisabledTag>());
		commands.Clear();
		const auto live = commands.Existing(entity);
		commands.SetEnabled(live, true);
		commands.Destroy(live);
		commands.Destroy(live);
		commands.AddComponent<SpriteRendererComponent>(live);
		commands.RemoveComponent<Transform2DComponent>(live);
		REQUIRE(commands.Playback(*scene, mode) == 0);
		CHECK_FALSE(entity.IsValid());
		CHECK(scene->GetEntityCount() == 0);
	}
}

TEST_CASE("Public native ECB rejects a foreign playback scene before creating entities")
{
	Application app;
	RegisterParallelTypes();
	auto owner = Scene::CreateDetachedScene("Native ECB Owner");
	auto foreign = Scene::CreateDetachedScene("Native ECB Foreign");
	Entity entity = owner->CreateRuntimeEntity();
	for (auto mode : { EntityCommandBufferPlaybackMode::Sequential, EntityCommandBufferPlaybackMode::Parallel }) {
		NativeEntityCommandBuffer commands;
		commands.CreateWith<Transform2DComponent>();
		commands.AddComponent<SpriteRendererComponent>(commands.Existing(entity));
		CHECK_THROWS_AS(commands.Playback(*foreign, mode), std::invalid_argument);
		CHECK(owner->GetEntityCount() == 1);
		CHECK(foreign->GetEntityCount() == 0);
		CHECK_FALSE(entity.HasComponent<SpriteRendererComponent>());
	}
}

TEST_CASE("Public native ECB stale live references cannot mutate recycled entity slots")
{
	Application app;
	RegisterParallelTypes();
	auto scene = Scene::CreateDetachedScene("Native ECB Stale Identity");
	NativeEntityCommandBuffer commands;
	Entity old = scene->CreateRuntimeEntity();
	const auto stale = commands.Existing(old);
	commands.AddComponent<SpriteRendererComponent>(stale);
	commands.RemoveComponent<Transform2DComponent>(stale);
	commands.Destroy(stale);
	scene->DestroyEntity(old);
	Entity replacement = scene->CreateRuntimeEntity();
	const uint64_t replacementId = scene->GetEntityPersistentID(replacement.GetHandle());
	REQUIRE(commands.Playback(*scene, EntityCommandBufferPlaybackMode::Parallel) == 0);
	CHECK(replacement.IsValid());
	CHECK(replacement.HasComponent<Transform2DComponent>());
	CHECK_FALSE(replacement.HasComponent<SpriteRendererComponent>());
	CHECK(scene->GetEntityPersistentID(replacement.GetHandle()) == replacementId);
	CHECK(scene->GetEntityCount() == 1);
}

TEST_CASE("Public native ECB handles stay bound to their entity during UUID remapping")
{
	Application app;
	RegisterParallelTypes();
	for (auto mode : { EntityCommandBufferPlaybackMode::Sequential, EntityCommandBufferPlaybackMode::Parallel }) {
		auto scene = Scene::CreateDetachedScene("Native ECB Handle Identity");
		Entity original = scene->CreateRuntimeEntity();
		Entity remapped = scene->CreateRuntimeEntity();
		NativeEntityCommandBuffer commands;
		const auto target = commands.Existing(original);
		scene->PushEntityRefRemap();
		scene->RegisterEntityRefRemap(scene->GetEntityPersistentID(original.GetHandle()),
			scene->GetEntityPersistentID(remapped.GetHandle()));
		commands.AddComponent<SpriteRendererComponent>(target);
		REQUIRE(commands.Playback(*scene, mode) == 0);
		CHECK(original.HasComponent<SpriteRendererComponent>());
		CHECK_FALSE(remapped.HasComponent<SpriteRendererComponent>());
		commands.Clear();
		commands.RemoveComponent<SpriteRendererComponent>(target);
		commands.SetEnabled(target, false);
		REQUIRE(commands.Playback(*scene, mode) == 0);
		CHECK_FALSE(original.HasComponent<SpriteRendererComponent>());
		CHECK(original.HasComponent<DisabledTag>());
		CHECK_FALSE(remapped.HasComponent<DisabledTag>());
		commands.Clear();
		commands.Destroy(target);
		REQUIRE(commands.Playback(*scene, mode) == 0);
		CHECK_FALSE(original.IsValid());
		CHECK(remapped.IsValid());
		scene->PopEntityRefRemap();
	}
}

TEST_CASE("Public native ECB falls back atomically for an unregistered default component")
{
	Application app;
	RegisterParallelTypes();
	auto scene = Scene::CreateDetachedScene("Native ECB Default Fallback");
	NativeEntityCommandBuffer commands;
	for (int index = 0; index < 513; ++index)
		commands.CreateWith<Transform2DComponent, SpriteRendererComponent, NativeEcbCustomValue>();
	PlaybackTrace trace;
	REQUIRE(commands.Playback(*scene, EntityCommandBufferPlaybackMode::Parallel) == 513);
	trace.Expect("path=ordered reason=native_component_not_serializable");
	CHECK(scene->GetEntityCount() == 513);
	for (int index = 0; index < 513; ++index) {
		const auto handle = commands.GetCreatedEntity(index);
		REQUIRE(scene->IsValid(handle));
		CHECK(scene->GetRegistry().all_of<Transform2DComponent, SpriteRendererComponent, NativeEcbCustomValue>(handle));
		CHECK(scene->GetRegistry().get<NativeEcbCustomValue>(handle).Value == 7);
	}
}

TEST_CASE("Public native ECB modes preserve custom callback exceptions and release playback guard")
{
	Application app;
	RegisterParallelTypes();
	for (auto mode : { EntityCommandBufferPlaybackMode::Auto, EntityCommandBufferPlaybackMode::Sequential, EntityCommandBufferPlaybackMode::Parallel }) {
		auto scene = Scene::CreateDetachedScene("Native ECB Custom Error");
		NativeEntityCommandBuffer commands;
		const auto local = commands.CreateEntity();
		commands.AddComponent<NativeEcbCustomValue>(local, [](auto&) { throw std::runtime_error("ECB custom regression callback"); });
		CHECK_THROWS_AS(commands.Playback(*scene, mode), std::runtime_error);
		CHECK(scene->GetEntityCount() == 1);
		CHECK_NOTHROW(commands.Clear());
		CHECK(commands.EntityCount() == 0);
		CHECK(commands.CommandCount() == 0);
		CHECK(commands.GetCreatedEntity(0) == entt::null);
		CHECK(commands.Playback(*scene, mode) == 0);
	}
}

TEST_CASE("Public native ECB revalidates handles recycled by earlier command callbacks")
{
	Application app;
	RegisterParallelTypes();
	for (auto mode : { EntityCommandBufferPlaybackMode::Sequential, EntityCommandBufferPlaybackMode::Parallel }) {
		auto scene = Scene::CreateDetachedScene("Native ECB Reentrant Recycling");
		Entity first = scene->CreateRuntimeEntity();
		Entity victim = scene->CreateRuntimeEntity();
		NativeEcbRecycleOnConstruct callback{ *scene, first.GetHandle(), victim.GetHandle() };
		scene->GetRegistry().on_construct<SpriteRendererComponent>().connect<&NativeEcbRecycleOnConstruct::OnConstruct>(&callback);
		NativeEntityCommandBuffer commands;
		commands.AddComponent<SpriteRendererComponent>(commands.Existing(first));
		commands.AddComponent<SpriteRendererComponent>(commands.Existing(victim));
		REQUIRE(commands.Playback(*scene, mode) == 0);
		CHECK(first.HasComponent<SpriteRendererComponent>());
		CHECK_FALSE(victim.IsValid());
		REQUIRE(scene->IsValid(callback.Replacement));
		CHECK(entt::to_entity(callback.Replacement) == entt::to_entity(victim.GetHandle()));
		CHECK_FALSE(scene->GetRegistry().all_of<SpriteRendererComponent>(callback.Replacement));
		scene->GetRegistry().on_construct<SpriteRendererComponent>().disconnect<&NativeEcbRecycleOnConstruct::OnConstruct>(&callback);
	}
}

TEST_CASE("Public native ECB local references reject another writer and reuse after Clear")
{
	NativeEntityCommandBuffer first;
	NativeEntityCommandBuffer second;
	const auto local = first.CreateEntity();
	CHECK_THROWS_AS(second.AddComponent<Transform2DComponent>(local), std::invalid_argument);
	CHECK(second.CommandCount() == 0);
	first.Clear();
	CHECK_THROWS_AS(first.AddComponent<Transform2DComponent>(local), std::invalid_argument);
	CHECK(first.CommandCount() == 0);
	CHECK(first.EntityCount() == 0);
}

TEST_CASE("Public native ECB rejects worker playback without consuming commands")
{
	Application app;
	RegisterParallelTypes();
	auto scene = Scene::CreateDetachedScene("Native ECB Playback Thread");
	auto exercise = [&](auto& commands, NativeEntityCommandBuffer& writer) {
		writer.CreateWith<Transform2DComponent>();
		bool rejected = false;
		std::exception_ptr unexpected;
		std::thread worker([&] {
			try { commands.Playback(*scene, EntityCommandBufferPlaybackMode::Parallel); }
			catch (const std::logic_error&) { rejected = true; }
			catch (...) { unexpected = std::current_exception(); }
		});
		worker.join();
		if (unexpected) std::rethrow_exception(unexpected);
		REQUIRE(rejected);
		CHECK(scene->GetEntityCount() == 0);
		CHECK(commands.EntityCount() == 1);
		REQUIRE(commands.Playback(*scene, EntityCommandBufferPlaybackMode::Parallel) == 1);
		CHECK(scene->GetEntityCount() == 1);
		CHECK(scene->GetRegistry().all_of<Transform2DComponent>(commands.GetCreatedEntity(0)));
	};
	SUBCASE("single writer") {
		NativeEntityCommandBuffer commands;
		exercise(commands, commands);
	}
	SUBCASE("parallel writer collection") {
		ParallelEntityCommandBuffer commands;
		exercise(commands, commands.AsWriter());
	}
}
#endif

TEST_CASE("ECB playback modes validate before touching output or scene")
{
	Application app;
	auto scene = Scene::CreateDetachedScene("ECB Mode Validation");
	SceneExecutionScope scope(*scene);
	const NativeBindings bindings = ParallelBindings();
	REQUIRE(bindings.Ecb_PlaybackWithMode != nullptr);
	ParallelTestBuffer empty;
	ParallelTestBuffer create(1);
	std::array<uint64_t, 1> output{ 123 };
	for (int mode : { -1, 3, (std::numeric_limits<int>::max)() }) {
		CHECK(empty.Play(bindings, mode) == kEcbErrorInvalidMode);
		CHECK(create.Play(bindings, mode, output) == kEcbErrorInvalidMode);
		CHECK(output[0] == 123);
		CHECK(scene->GetEntityCount() == 0);
	}
	for (int mode : { 0, 1, 2 }) {
		CHECK(empty.Play(bindings, mode) == 0);
		CHECK(create.Play(bindings, mode) == kEcbErrorOutputTooSmall);
		CHECK(scene->GetEntityCount() == 0);
	}
}

#if FUNKE_WITH_2D
TEST_CASE("Synchronous batch destruction preserves dynamic survivors and rejects observable teardown")
{
	Application app;
	ScopedEcbWorkers workers(2);
	auto scene = Scene::CreateDetachedScene("Runtime dynamic batch destroy");
	SceneExecutionScope scope(*scene);
	auto& components = SceneManager::GetComponentRegistry();
	const auto type = components.RegisterDynamic("Destroy Row", "BatchDestroyRow", "",
		ComponentCategory::Component, sizeof(uint32_t), alignof(uint32_t));
	auto* row = components.GetByTypeId(type);
	REQUIRE(row);
	constexpr size_t count = 4099;
	ParallelTestBuffer creation(count);
	for (uint32_t i = 0; i < count; ++i) creation.Append(Ecb_AddComponent, i, type, &i, sizeof(i));
	std::array<uint64_t, count> ids{};
	REQUIRE(creation.Play(ParallelBindings(), 2, ids) == count);
	const auto handles = row->dynamicStorage->Entities(scene->GetRegistry());
	REQUIRE(handles.size() == count);
	const size_t survivors = 7;
	auto tail = std::span(ids).subspan(survivors);
	auto expectUnchanged = [&] {
		CHECK_FALSE(scene->TryDestroyRuntimeEntityBatch(tail));
		CHECK(scene->GetEntityCount() == count);
		CHECK(row->dynamicStorage->Size(scene->GetRegistry()) == count);
	};
	SUBCASE("duplicate or stale IDs") {
		const auto last = tail.back();
		tail.back() = tail.front();
		expectUnchanged();
		tail.back() = 0;
		expectUnchanged();
		tail.back() = last;
	}
	SUBCASE("a borrowed scene or active query job blocks the entire batch") {
		const auto borrow = ComponentAccess::BeginBorrow(scene->GetRegistry());
		REQUIRE(borrow);
		expectUnchanged();
		ComponentAccess::EndBorrow(borrow);
		const std::array writes{type};
		const auto job = ComponentAccess::BeginJobBorrow(scene->GetRegistry(), writes, {});
		REQUIRE(job);
		expectUnchanged();
		ComponentAccess::EndJobBorrow(job);
	}
	SUBCASE("custom dynamic remover") {
		const auto saved = row->remove;
		auto& descriptor = const_cast<ComponentInfo&>(*row);
		descriptor.remove = [](Entity) {};
		expectUnchanged();
		descriptor.remove = saved;
	}
	SUBCASE("script observer") {
		struct Observer { void Destroy(entt::registry&, EntityHandle) {} } observer;
		entt::scoped_connection hook = scene->GetRegistry().on_destroy<ScriptComponent>().connect<&Observer::Destroy>(&observer);
		expectUnchanged();
	}
	SUBCASE("bound script") {
		auto& script = scene->GetComponent<ScriptComponent>(handles.back()).Scripts.front();
		script.Bind(handles.back());
		expectUnchanged();
		script.Unbind();
	}
	SUBCASE("another component on only one target") {
		scene->AddComponent<Transform2DComponent>(handles.back());
		expectUnchanged();
		scene->RemoveComponent<Transform2DComponent>(handles.back());
	}
	SUBCASE("another dynamic pool on only one target") {
		const auto extra = components.RegisterDynamic("Extra Destroy Row", "SecondBatchDestroyRow", "",
			ComponentCategory::Component, sizeof(uint32_t), alignof(uint32_t));
		auto* second = components.GetByTypeId(extra)->dynamicStorage;
		second->Add(scene->GetRegistry(), handles.back());
		expectUnchanged();
		second->Remove(scene->GetRegistry(), handles.back());
	}
	SUBCASE("shuffled selection with earlier and later survivors") {
		std::vector<uint64_t> selection;
		std::array<bool, count> removed{};
		for (size_t i = 0; i < 2305; ++i) {
			const auto index = (i * 113 + 19) % count;
			selection.push_back(ids[index]);
			removed[index] = true;
		}
		REQUIRE(scene->TryDestroyRuntimeEntityBatch(selection));
		CHECK(scene->GetEntityCount() == count - selection.size());
		const auto view = row->dynamicStorage->GetSceneView(scene->GetRegistry());
		for (size_t i = 0; i < count; ++i) {
			CHECK(scene->IsValid(handles[i]) == !removed[i]);
			CHECK(view.Contains(handles[i]) == !removed[i]);
			if (!removed[i]) CHECK(*static_cast<uint32_t*>(view.Get(handles[i])) == i);
		}
		return;
	}
	// Keep a view alive across destruction; stale views must see the same row removals as scalar calls.
	const auto view = row->dynamicStorage->GetSceneView(scene->GetRegistry());
	REQUIRE(scene->TryDestroyRuntimeEntityBatch(tail));
	CHECK(scene->GetEntityCount() == survivors);
	CHECK(view.Size() == survivors);
	for (size_t i = 0; i < count; ++i) {
		EntityHandle resolved = entt::null;
		CHECK(scene->TryResolveEntityRef(ids[i], resolved) == (i < survivors));
		CHECK(scene->IsValid(handles[i]) == (i < survivors));
		CHECK(view.Contains(handles[i]) == (i < survivors));
		CHECK(scene->GetRegistry().all_of<ScriptComponent>(handles[i]) == (i < survivors));
		if (i < survivors) CHECK(*static_cast<uint32_t*>(view.Get(handles[i])) == i);
	}
	CHECK_FALSE(scene->TryDestroyRuntimeEntityBatch(tail));
}

TEST_CASE("ECB staged dynamic creation preserves payloads, script membership and ordered observers")
{
	Application app;
	ScopedEcbWorkers workers(2);
	auto& components = SceneManager::GetComponentRegistry();
	const uint32_t type = components.RegisterDynamic("Dynamic ECB Row", "DynamicEcbRow", "",
		ComponentCategory::Component, sizeof(uint32_t), alignof(uint32_t));
	auto* info = components.GetByTypeId(type);
	REQUIRE(info);
	auto scene = Scene::CreateDetachedScene("Dynamic ECB");
	SceneExecutionScope scope(*scene);
	constexpr uint32_t count = 513;
	ParallelTestBuffer buffer(count);
	for (uint32_t index = 0; index < count; ++index) buffer.Append(Ecb_AddComponent, index, type, &index, sizeof(index));
	std::array<uint64_t, count> ids{};
	PlaybackTrace trace;
	struct Observer {
		const ComponentInfo& Info;
		size_t Calls = 0;
		void Construct(entt::registry& registry, EntityHandle entity) {
			CHECK(Application::IsMainThread());
			CHECK(Info.dynamicStorage->Size(registry) == ++Calls);
			CHECK(Info.dynamicStorage->Contains(registry, entity));
			CHECK(registry.get<ScriptComponent>(entity).Scripts.empty());
		}
	} observer{ *info };
	entt::scoped_connection connection;
	bool ordered = false;
	bool observesConstruction = false;
	SUBCASE("stock rows") {}
	SUBCASE("script construction listener") {
		connection = scene->GetRegistry().on_construct<ScriptComponent>().connect<&Observer::Construct>(&observer);
		observesConstruction = true;
		ordered = true;
	}
	SUBCASE("script destruction listener") {
		connection = scene->GetRegistry().on_destroy<ScriptComponent>().connect<&Observer::Construct>(&observer);
		ordered = true;
	}
	REQUIRE(buffer.Play(ParallelBindings(), 2, ids) == count);
	trace.Expect(ordered ? "path=ordered" : "path=staged");
	CHECK(observer.Calls == (observesConstruction ? count : 0));
	CHECK(info->dynamicStorage->Size(scene->GetRegistry()) == count);
	for (uint32_t index = 0; index < count; ++index) {
		auto entity = scene->GetEntity(ResolveParallelEntity(*scene, ids[index]));
		auto* value = static_cast<const uint32_t*>(info->getRaw(entity));
		REQUIRE(value);
		CHECK(*value == index);
		const auto& scripts = entity.GetComponent<ScriptComponent>();
		REQUIRE(scripts.Scripts.size() == 1);
		CHECK(scripts.HasScript("DynamicEcbRow", ScriptType::Managed));
	}
}

TEST_CASE("ECB copied dynamic emplacers retain their original storage and force ordered playback")
{
	Application app;
	auto scene = Scene::CreateDetachedScene("Copied dynamic emplacer");
	SceneExecutionScope scope(*scene);
	auto& components = SceneManager::GetComponentRegistry();
	ComponentRegistry foreign;
	auto registerValue = [](ComponentRegistry& owner, const char* name) {
		return owner.RegisterDynamic(name, name, "", ComponentCategory::Component, sizeof(uint32_t), alignof(uint32_t));
	};
	const uint32_t localType = registerValue(components, "LocalRow");
	const auto* other = foreign.GetByTypeId(registerValue(foreign, "OtherRow"));
	auto& local = *const_cast<ComponentInfo*>(components.GetByTypeId(localType));
	RestoreParallelComponentInfo restore(local);
	auto* originalStorage = local.dynamicStorage;
	local.emplaceFromBytes = other->emplaceFromBytes;
	SUBCASE("only the callable was copied") {}
	SUBCASE("both the callable and the exposed storage pointer were copied") { local.dynamicStorage = other->dynamicStorage; }
	ParallelTestBuffer buffer(2);
	std::array<uint64_t, 2> ids{};
	for (uint32_t index = 0; index < ids.size(); ++index) buffer.Append(Ecb_AddComponent, index, localType, &index, sizeof(index));
	PlaybackTrace trace;
	REQUIRE(buffer.Play(ParallelBindings(), 2, ids) == ids.size());
	trace.Expect("path=ordered");
	CHECK(originalStorage->Size(scene->GetRegistry()) == 0);
	for (uint32_t index = 0; index < ids.size(); ++index) {
		const auto handle = ResolveParallelEntity(*scene, ids[index]);
		auto* value = static_cast<const uint32_t*>(other->dynamicStorage->Get(scene->GetRegistry(), handle));
		REQUIRE(value);
		CHECK(*value == index);
		CHECK(scene->GetComponent<ScriptComponent>(handle).HasScript("LocalRow", ScriptType::Managed));
	}
	foreign.ScrubRegistry(scene->GetRegistry());
}

TEST_CASE("ECB rollback scrubs partially populated dynamic batches and preserves survivors")
{
	Application app;
	auto scene = Scene::CreateDetachedScene("Partial dynamic rollback");
	SceneExecutionScope scope(*scene);
	auto& components = SceneManager::GetComponentRegistry();
	const uint32_t type = components.RegisterDynamic("RollbackRow", "RollbackRow", "",
		ComponentCategory::Component, sizeof(uint32_t), alignof(uint32_t));
	auto* pool = components.GetByTypeId(type)->dynamicStorage;
	std::array<EntityHandle, 4> handles{};
	scene->CreateEntitiesBulk(handles.size(), handles);
	scene->SetRuntimeEntityMetaDataBulk(handles);
	const std::array<uint32_t, 3> values{17, 53, 91};
	REQUIRE(pool->TryAppendCreated(scene->GetRegistry(), std::span(handles).first(3),
		reinterpret_cast<const uint8_t*>(values.data()), sizeof(values[0])));
	for (auto handle : std::span(handles).first(2)) scene->AddComponent<ScriptComponent>(handle).AddScript("RollbackRow");
	std::array<uint64_t, 4> ids{};
	for (size_t i = 0; i < ids.size(); ++i) ids[i] = scene->GetEntityPersistentID(handles[i]);
	scene->RollbackParallelEcbCreatedEntities(std::span(handles).subspan(1));
	REQUIRE(scene->GetEntityCount() == 1);
	CHECK(ResolveParallelEntity(*scene, ids[0]) == handles[0]);
	CHECK(scene->GetComponent<ScriptComponent>(handles[0]).HasScript("RollbackRow"));
	REQUIRE(pool->Size(scene->GetRegistry()) == 1);
	CHECK(*static_cast<uint32_t*>(pool->Get(scene->GetRegistry(), handles[0])) == 17);
	for (size_t i = 1; i < ids.size(); ++i) {
		EntityHandle resolved = entt::null;
		CHECK_FALSE(scene->TryResolveEntityRef(ids[i], resolved));
		CHECK_FALSE(scene->IsValid(handles[i]));
		CHECK_FALSE(pool->Contains(scene->GetRegistry(), handles[i]));
	}
}

TEST_CASE("ECB parallel and sequential playback preserve large default and payload mutation batches")
{
	Application app;
	ScopedEcbWorkers workers(4);
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	for (bool payload : { false, true }) {
		const auto create = CreationBuffer(k_ParallelCount, types, payload);
		for (int mode : { 1, 2, 0 }) {
			CAPTURE(payload);
			CAPTURE(mode);
			auto scene = Scene::CreateDetachedScene("ECB Parallel Equivalence");
			SceneExecutionScope scope(*scene);
			PlaybackTrace trace;
			std::vector<uint64_t> ids(k_ParallelCount);
			REQUIRE(create.Play(bindings, mode, ids) == k_ParallelCount);
			trace.Expect(mode == 1 ? "path=ordered reason=sequential_requested" : "path=staged");
			CHECK(scene->GetEntityCount() == k_ParallelCount);
			std::unordered_set<uint64_t> unique(ids.begin(), ids.end());
			CHECK(unique.size() == k_ParallelCount);
			std::vector<EntityHandle> handles;
			for (uint32_t index = 0; index < k_ParallelCount; ++index) {
				handles.push_back(ResolveParallelEntity(*scene, ids[index]));
				CheckParallelValues(*scene, handles.back(), index, payload);
			}
			ParallelTestBuffer remove, add, destroy;
			for (uint32_t index = k_ParallelCount; index-- != 0;) {
				remove.Live(Ecb_RemoveComponent, ids[index], types.Sprite);
				if (payload) {
					const auto value = ParallelSprite(index);
					add.Live(Ecb_AddComponent, ids[index], types.Sprite, &value, types.SpriteBytes);
				}
				else add.Live(Ecb_DefaultConstructComponent, ids[index], types.Sprite);
				destroy.Live(Ecb_DestroyEntity, ids[index]);
			}
			REQUIRE(remove.Play(bindings, mode) == 0);
			for (uint32_t index = 0; index < k_ParallelCount; ++index) {
				CHECK_FALSE(scene->GetRegistry().all_of<SpriteRendererComponent>(handles[index]));
				CheckParallelValues(*scene, handles[index], index, payload, false);
			}
			REQUIRE(add.Play(bindings, mode) == 0);
			for (uint32_t index = 0; index < k_ParallelCount; ++index)
				CheckParallelValues(*scene, handles[index], index, payload);
			REQUIRE(destroy.Play(bindings, mode) == 0);
			CHECK(scene->GetEntityCount() == 0);
			for (EntityHandle handle : handles) CHECK_FALSE(scene->IsValid(handle));
			for (uint64_t id : ids) {
				EntityHandle handle = entt::null;
				CHECK_FALSE(scene->TryResolveEntityRef(id, handle));
			}
		}
	}
}

TEST_CASE("ECB parallel partial removals preserve shuffled survivors and recycled entity versions")
{
	Application app;
	ScopedEcbWorkers workers(4);
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	auto scene = Scene::CreateDetachedScene("ECB Partial Recycle");
	SceneExecutionScope scope(*scene);
	std::vector<uint64_t> ids(k_ParallelCount);
	REQUIRE(CreationBuffer(k_ParallelCount, types, true).Play(bindings, 2, ids) == k_ParallelCount);
	std::vector<EntityHandle> handles;
	std::vector<uint32_t> order(k_ParallelCount);
	std::iota(order.begin(), order.end(), 0u);
	std::mt19937 random(701);
	std::shuffle(order.begin(), order.end(), random);
	for (uint32_t index = 0; index < k_ParallelCount; ++index) {
		handles.push_back(ResolveParallelEntity(*scene, ids[index]));
		scene->GetRegistry().get<SpriteRendererComponent>(handles.back()).SpriteName = "sprite-" + std::to_string(index);
	}
	ParallelTestBuffer remove, destroy;
	uint32_t destroyed = 0;
	for (uint32_t index : order) {
		if (index % 3 != 1) remove.Live(Ecb_RemoveComponent, ids[index], types.Sprite);
		if ((index & 1) == 0) { destroy.Live(Ecb_DestroyEntity, ids[index]); ++destroyed; }
	}
	REQUIRE(remove.Play(bindings, 2) == 0);
	for (uint32_t index = 0; index < k_ParallelCount; ++index) {
		CHECK(scene->GetRegistry().all_of<SpriteRendererComponent>(handles[index]) == (index % 3 == 1));
		CheckParallelValues(*scene, handles[index], index, true, index % 3 == 1);
		if (index % 3 == 1) CHECK(scene->GetRegistry().get<SpriteRendererComponent>(handles[index]).SpriteName == "sprite-" + std::to_string(index));
	}
	REQUIRE(destroy.Play(bindings, 2) == 0);
	CHECK(scene->GetEntityCount() == k_ParallelCount - destroyed);
	std::vector<uint64_t> replacements(destroyed);
	REQUIRE(CreationBuffer(destroyed, types, false).Play(bindings, 2, replacements) == destroyed);
	CHECK(scene->GetEntityCount() == k_ParallelCount);
	for (uint32_t index = 0; index < k_ParallelCount; ++index) {
		if ((index & 1) == 0) {
			CHECK_FALSE(scene->IsValid(handles[index]));
			EntityHandle stale = entt::null;
			CHECK_FALSE(scene->TryResolveEntityRef(ids[index], stale));
		}
		else CheckParallelValues(*scene, handles[index], index, true, index % 3 == 1);
	}
	for (uint64_t id : replacements) CheckParallelValues(*scene, ResolveParallelEntity(*scene, id), 0, false);
}

TEST_CASE("ECB parallel mode falls back for external signals and preserves observable intermediate counts")
{
	Application app;
	ScopedEcbWorkers workers(4);
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	auto scene = Scene::CreateDetachedScene("ECB Signal Fallback");
	SceneExecutionScope scope(*scene);
	ParallelSignalObserver constructed{ *scene }, removed{ *scene }, destroyed{ *scene };
	PlaybackTrace trace;
	entt::scoped_connection onConstruct = scene->GetRegistry().on_construct<SpriteRendererComponent>()
		.connect<&ParallelSignalObserver::Observe>(&constructed);
	entt::scoped_connection onRemove = scene->GetRegistry().on_destroy<SpriteRendererComponent>()
		.connect<&ParallelSignalObserver::Observe>(&removed);
	entt::scoped_connection onDestroy = scene->GetRegistry().on_destroy<UUIDComponent>()
		.connect<&ParallelSignalObserver::Observe>(&destroyed);
	std::vector<uint64_t> ids(k_ParallelCount);
	REQUIRE(CreationBuffer(k_ParallelCount, types, false).Play(bindings, 2, ids) == k_ParallelCount);
	trace.Expect("path=ordered reason=creation_signals");
	REQUIRE(constructed.Order.size() == k_ParallelCount);
	CHECK(constructed.MainThread);
	ParallelTestBuffer remove, destroy;
	for (uint32_t index = 0; index < k_ParallelCount; ++index) {
		CHECK(constructed.Order[index] == ResolveParallelEntity(*scene, ids[index]));
		CHECK(constructed.SpriteCounts[index] == index + 1);
		CHECK(constructed.TransformCounts[index] == index + 1);
		CHECK(constructed.EntityCounts[index] == k_ParallelCount);
		remove.Live(Ecb_RemoveComponent, ids[k_ParallelCount - index - 1], types.Sprite);
		destroy.Live(Ecb_DestroyEntity, ids[k_ParallelCount - index - 1]);
	}
	REQUIRE(remove.Play(bindings, 2) == 0);
	trace.Expect("path=ordered reason=component_signals");
	REQUIRE(removed.Order.size() == k_ParallelCount);
	CHECK(removed.MainThread);
	for (uint32_t index = 0; index < k_ParallelCount; ++index) {
		CHECK(removed.Order[index] == constructed.Order[k_ParallelCount - index - 1]);
		CHECK(removed.SpriteCounts[index] == k_ParallelCount - index);
		CHECK(removed.TransformCounts[index] == k_ParallelCount);
	}
	REQUIRE(destroy.Play(bindings, 2) == 0);
	trace.Expect("path=ordered reason=destroy_lifecycle_or_storage");
	REQUIRE(destroyed.Order.size() == k_ParallelCount);
	CHECK(destroyed.MainThread);
	for (uint32_t index = 0; index < k_ParallelCount; ++index)
		CHECK(destroyed.EntityCounts[index] == k_ParallelCount - index);
	CHECK(scene->GetEntityCount() == 0);
}

TEST_CASE("ECB parallel mode honors overridden component emplace add and remove callbacks")
{
	Application app;
	ScopedEcbWorkers workers(4);
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	auto scene = Scene::CreateDetachedScene("ECB Callback Fallback");
	SceneExecutionScope scope(*scene);
	auto& info = *SceneManager::GetComponentRegistry().GetInfo<Transform2DComponent>();
	RestoreParallelComponentInfo restore(info);
	std::vector<uint64_t> ids(k_ParallelCount);
	size_t calls = 0;
	bool mainThread = true;
	SUBCASE("payload emplacer") {
		auto original = info.emplaceFromBytes;
		info.emplaceFromBytes = [&](entt::registry& registry, EntityHandle entity, const void* bytes, size_t size) {
			++calls;
			mainThread &= Application::IsMainThread();
			original(registry, entity, bytes, size);
			registry.get<Transform2DComponent>(entity).LocalPosition.x = 771.0f;
		};
		REQUIRE(CreationBuffer(k_ParallelCount, types, true, false).Play(bindings, 2, ids) == k_ParallelCount);
		for (uint64_t id : ids) CHECK(scene->GetRegistry().get<Transform2DComponent>(ResolveParallelEntity(*scene, id)).LocalPosition.x == 771.0f);
	}
	SUBCASE("default emplacer") {
		auto original = info.defaultEmplace;
		info.defaultEmplace = [&](entt::registry& registry, EntityHandle entity) {
			++calls;
			mainThread &= Application::IsMainThread();
			original(registry, entity);
		};
		REQUIRE(CreationBuffer(k_ParallelCount, types, false, false).Play(bindings, 2, ids) == k_ParallelCount);
	}
	SUBCASE("live add") {
		REQUIRE(ParallelTestBuffer(k_ParallelCount).Play(bindings, 1, ids) == k_ParallelCount);
		auto original = info.add;
		info.add = [&](Entity entity) {
			++calls;
			mainThread &= Application::IsMainThread();
			original(entity);
		};
		ParallelTestBuffer add;
		for (uint64_t id : ids) add.Live(Ecb_DefaultConstructComponent, id, types.Transform);
		REQUIRE(add.Play(bindings, 2) == 0);
	}
	SUBCASE("live remove") {
		REQUIRE(CreationBuffer(k_ParallelCount, types, false, false).Play(bindings, 1, ids) == k_ParallelCount);
		auto original = info.remove;
		info.remove = [&](Entity entity) {
			++calls;
			mainThread &= Application::IsMainThread();
			original(entity);
		};
		ParallelTestBuffer remove;
		for (uint64_t id : ids) remove.Live(Ecb_RemoveComponent, id, types.Transform);
		REQUIRE(remove.Play(bindings, 2) == 0);
		for (uint64_t id : ids) CHECK_FALSE(scene->GetRegistry().all_of<Transform2DComponent>(ResolveParallelEntity(*scene, id)));
	}
	CHECK(calls == k_ParallelCount);
	CHECK(mainThread);
	CHECK(scene->GetEntityCount() == k_ParallelCount);
}

TEST_CASE("ECB parallel live additions preserve command order for cross component conflicts")
{
	Application app;
	ScopedEcbWorkers workers(4);
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	auto& components = SceneManager::GetComponentRegistry();
	RestoreParallelComponentInfo restoreTransform(*components.GetInfo<Transform2DComponent>());
	RestoreParallelComponentInfo restoreSprite(*components.GetInfo<SpriteRendererComponent>());
	components.DeclareConflict(typeid(Transform2DComponent), typeid(SpriteRendererComponent));
	for (int mode : { 1, 2, 0 }) {
		CAPTURE(mode);
		auto scene = Scene::CreateDetachedScene("ECB Live Conflict Fallback");
		SceneExecutionScope scope(*scene);
		std::vector<uint64_t> ids(k_ParallelCount);
		REQUIRE(ParallelTestBuffer(k_ParallelCount).Play(bindings, 1, ids) == k_ParallelCount);
		ParallelTestBuffer add;
		for (uint32_t index = 0; index < k_ParallelCount; ++index) {
			const auto transform = ParallelTransform(index);
			const auto sprite = ParallelSprite(index);
			if ((index & 1) == 0) {
				add.Live(Ecb_AddComponent, ids[index], types.Transform, &transform, sizeof(transform));
				add.Live(Ecb_AddComponent, ids[index], types.Sprite, &sprite, types.SpriteBytes);
			}
			else {
				add.Live(Ecb_AddComponent, ids[index], types.Sprite, &sprite, types.SpriteBytes);
				add.Live(Ecb_AddComponent, ids[index], types.Transform, &transform, sizeof(transform));
			}
		}
		REQUIRE(add.Play(bindings, mode) == 0);
		CHECK(scene->GetEntityCount() == k_ParallelCount);
		for (uint32_t index = 0; index < k_ParallelCount; ++index) {
			const EntityHandle handle = ResolveParallelEntity(*scene, ids[index]);
			CHECK(scene->GetRegistry().all_of<Transform2DComponent>(handle) == ((index & 1) == 0));
			CHECK(scene->GetRegistry().all_of<SpriteRendererComponent>(handle) == ((index & 1) != 0));
			if ((index & 1) == 0) CheckParallelValues(*scene, handle, index, true, false);
			else {
				const auto& actual = scene->GetRegistry().get<SpriteRendererComponent>(handle);
				const auto expected = ParallelSprite(index);
				CHECK(actual.SortingOrder == expected.SortingOrder);
				CHECK(actual.Color.ToArray() == expected.Color.ToArray());
			}
		}
	}
}

TEST_CASE("ECB parallel preflight rejects a late unknown command before any mutation")
{
	Application app;
	ScopedEcbWorkers workers(4);
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	auto scene = Scene::CreateDetachedScene("ECB Parallel Preflight");
	SceneExecutionScope scope(*scene);
	for (int mode : { 0, 1, 2 }) {
		auto buffer = CreationBuffer(k_ParallelCount, types, false);
		buffer.Append(255, 0, 0);
		std::vector<uint64_t> ids(k_ParallelCount, 123);
		CHECK(buffer.Play(bindings, mode, ids) == kEcbErrorTruncated);
		CHECK(scene->GetEntityCount() == 0);
		CHECK(std::all_of(ids.begin(), ids.end(), [](uint64_t id) { return id == 123; }));
	}
}

TEST_CASE("ECB parallel mode completes safely without a native worker pool")
{
	Application app;
	ScopedEcbWorkers workers(0);
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	auto scene = Scene::CreateDetachedScene("ECB Inline Parallel Fallback");
	SceneExecutionScope scope(*scene);
	PlaybackTrace trace;
	std::vector<uint64_t> ids(k_ParallelCount);
	REQUIRE(CreationBuffer(k_ParallelCount, types, true).Play(bindings, 2, ids) == k_ParallelCount);
	trace.Expect("path=staged execution=inline reason=workers_unavailable");
	CHECK_FALSE(JobSystem::IsInitialized());
	for (uint32_t index = 0; index < k_ParallelCount; ++index)
		CheckParallelValues(*scene, ResolveParallelEntity(*scene, ids[index]), index, true);
	CHECK(scene->GetEntityCount() == k_ParallelCount);
}

TEST_CASE("ECB playback mode thresholds preserve metadata only creation")
{
	Application app;
	ScopedEcbWorkers workers(0);
	const NativeBindings bindings = ParallelBindings();
	for (uint32_t count : { 511u, 512u, 8191u, 8192u }) {
		for (int mode : { 0, 1, 2 }) {
			CAPTURE(count);
			CAPTURE(mode);
			auto scene = Scene::CreateDetachedScene("ECB Selection Thresholds");
			SceneExecutionScope scope(*scene);
			PlaybackTrace trace;
			std::vector<uint64_t> ids(count);
			REQUIRE(ParallelTestBuffer(count).Play(bindings, mode, ids) == count);
			trace.Expect("mode=" + std::to_string(mode));
			if (mode == 1) trace.Expect("path=ordered reason=sequential_requested");
			else if (mode == 0 && count < 512) trace.Expect("path=ordered reason=auto_below_threshold");
			else trace.Expect(mode == 0 && count < 8192
				? "path=staged execution=inline reason=auto_inline_threshold"
				: "path=staged execution=inline reason=workers_unavailable");
			CHECK(scene->GetEntityCount() == count);
			CHECK(std::unordered_set<uint64_t>(ids.begin(), ids.end()).size() == count);
			for (uint64_t id : ids) {
				const auto handle = ResolveParallelEntity(*scene, id);
				CHECK(scene->GetEntityPersistentID(handle) == id);
				CHECK_FALSE(scene->GetRegistry().all_of<Transform2DComponent>(handle));
				CHECK_FALSE(scene->GetRegistry().all_of<SpriteRendererComponent>(handle));
			}
		}
	}
}

TEST_CASE("ECB playback modes preserve ordered duplicate and mixed mutations")
{
	int scenario = 0;
	SUBCASE("duplicate payload replaces the earlier default") { scenario = 0; }
	SUBCASE("duplicate default retains the earlier payload") { scenario = 1; }
	SUBCASE("destroy after creation leaves a zero output slot") { scenario = 2; }
	Application app;
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	for (int mode : { 0, 1, 2 }) {
		CAPTURE(mode);
		auto scene = Scene::CreateDetachedScene("ECB Ordered Mutation Matrix");
		SceneExecutionScope scope(*scene);
		PlaybackTrace trace;
		auto buffer = CreationBuffer(512, types, false, false);
		const char* reason = "duplicate_component";
		bool destroyed = false;
		float expectedPosition = 0.0f;
		if (scenario == 0) {
			const auto transform = ParallelTransform(23);
			buffer.Append(Ecb_AddComponent, 0, types.Transform, &transform, sizeof(transform));
			expectedPosition = 23.0f;
		}
		else if (scenario == 1) {
			buffer = CreationBuffer(512, types, true, false);
			buffer.Append(Ecb_DefaultConstructComponent, 0, types.Transform);
		}
		else {
			buffer.Append(Ecb_DestroyEntity, 0, 0);
			reason = "mixed_operations";
			destroyed = true;
		}
		std::vector<uint64_t> ids(512, 123);
		REQUIRE(buffer.Play(bindings, mode, ids) == 512);
		trace.Expect(std::string("path=ordered reason=") + (mode == 1 ? "sequential_requested" : reason));
		CHECK(scene->GetEntityCount() == (destroyed ? 511 : 512));
		if (destroyed) CHECK(ids[0] == 0);
		else CHECK(scene->GetRegistry().get<Transform2DComponent>(ResolveParallelEntity(*scene, ids[0])).LocalPosition.x == expectedPosition);
		for (size_t index = 1; index < ids.size(); ++index) ResolveParallelEntity(*scene, ids[index]);
	}
}

TEST_CASE("ECB playback modes preserve missing and already present component semantics")
{
	int scenario = 0;
	SUBCASE("payload replaces existing component") { scenario = 0; }
	SUBCASE("default add retains existing component") { scenario = 1; }
	SUBCASE("missing removal is a no op but later removals still execute") { scenario = 2; }
	Application app;
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	for (int mode : { 0, 1, 2 }) {
		CAPTURE(mode);
		auto scene = Scene::CreateDetachedScene("ECB Existing Component Matrix");
		SceneExecutionScope scope(*scene);
		std::vector<uint64_t> ids(512);
		REQUIRE(CreationBuffer(512, types, true).Play(bindings, 1, ids) == 512);
		const auto first = ResolveParallelEntity(*scene, ids[0]);
		ParallelTestBuffer buffer;
		const char* reason = "component_already_present";
		bool removed = false;
		float expectedPosition = 0.0f;
		if (scenario == 0) {
			for (uint64_t id : ids) {
				const auto value = ParallelTransform(31);
				buffer.Live(Ecb_AddComponent, id, types.Transform, &value, sizeof(value));
			}
			expectedPosition = 31.0f;
		}
		else if (scenario == 1) {
			for (uint64_t id : ids) buffer.Live(Ecb_DefaultConstructComponent, id, types.Transform);
		}
		else {
			scene->GetRegistry().remove<Transform2DComponent>(first);
			for (uint64_t id : ids) buffer.Live(Ecb_RemoveComponent, id, types.Transform);
			reason = "component_missing";
			removed = true;
		}
		PlaybackTrace trace;
		REQUIRE(buffer.Play(bindings, mode) == 0);
		trace.Expect(std::string("path=ordered reason=") + (mode == 1 ? "sequential_requested" : reason));
		CHECK(scene->GetEntityCount() == 512);
		if (!removed) {
			CHECK(scene->GetRegistry().get<Transform2DComponent>(first).LocalPosition.x == expectedPosition);
			CHECK(scene->GetRegistry().get<Transform2DComponent>(first).LocalScale.x == 2.0f);
		}
		for (uint64_t id : ids) {
			const auto handle = ResolveParallelEntity(*scene, id);
			CHECK(scene->GetRegistry().all_of<Transform2DComponent>(handle) == !removed);
			CHECK(scene->GetRegistry().all_of<SpriteRendererComponent>(handle));
		}
	}
}

TEST_CASE("ECB playback modes return identical component validation and callback errors")
{
	int scenario = 0;
	SUBCASE("unknown type after valid commands") { scenario = 0; }
	SUBCASE("wrong payload after valid commands") { scenario = 1; }
	SUBCASE("overridden callback throws through the guarded backend") { scenario = 2; }
	Application app;
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	auto& info = *SceneManager::GetComponentRegistry().GetInfo<Transform2DComponent>();
	RestoreParallelComponentInfo restore(info);
	for (int mode : { 0, 1, 2 }) {
		CAPTURE(mode);
		auto scene = Scene::CreateDetachedScene("ECB Error Equivalence");
		SceneExecutionScope scope(*scene);
		auto buffer = CreationBuffer(512, types, false, false);
		int expectedError = kEcbErrorUnknownComponent;
		bool executionStarted = false;
		if (scenario == 0) {
			buffer.Append(Ecb_DefaultConstructComponent, 0, UINT32_MAX);
		}
		else if (scenario == 1) {
			const uint8_t byte = 0;
			buffer.Append(Ecb_AddComponent, 0, types.Transform, &byte, sizeof(byte));
			expectedError = kEcbErrorTruncated;
		}
		else {
			info.defaultEmplace = [](entt::registry&, EntityHandle) { throw std::runtime_error("ECB regression callback"); };
			expectedError = kEcbErrorInternal;
			executionStarted = true;
		}
		PlaybackTrace trace;
		std::vector<uint64_t> ids(512, 123);
		CHECK(buffer.Play(bindings, mode, ids) == expectedError);
		CHECK(scene->GetEntityCount() == (executionStarted ? 512 : 0));
		CHECK(std::all_of(ids.begin(), ids.end(), [](uint64_t id) { return id == 123; }));
		if (executionStarted) trace.Expect(mode == 1 ? "reason=sequential_requested" : "reason=uncertified_component");
	}
}

TEST_CASE("ECB parallel plan certifies default and payload commands independently")
{
	Application app;
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	auto scene = Scene::CreateDetachedScene("ECB Mixed Opcode Certification");
	SceneExecutionScope scope(*scene);
	auto& info = *SceneManager::GetComponentRegistry().GetInfo<Transform2DComponent>();
	RestoreParallelComponentInfo restore(info);
	ParallelTestBuffer buffer(2);
	const auto transform = ParallelTransform(17);
	size_t calls = 0;
	SUBCASE("custom payload follows certified default") {
		const auto original = info.emplaceFromBytes;
		info.emplaceFromBytes = [&, original](entt::registry& registry, EntityHandle entity, const void* bytes, size_t size) {
			++calls;
			original(registry, entity, bytes, size);
			registry.get<Transform2DComponent>(entity).LocalPosition.x = 771.0f;
		};
		buffer.Append(Ecb_DefaultConstructComponent, 0, types.Transform);
		buffer.Append(Ecb_AddComponent, 1, types.Transform, &transform, sizeof(transform));
	}
	SUBCASE("custom default follows certified payload") {
		const auto original = info.defaultEmplace;
		info.defaultEmplace = [&, original](entt::registry& registry, EntityHandle entity) {
			++calls;
			original(registry, entity);
			registry.get<Transform2DComponent>(entity).LocalPosition.x = 771.0f;
		};
		buffer.Append(Ecb_AddComponent, 0, types.Transform, &transform, sizeof(transform));
		buffer.Append(Ecb_DefaultConstructComponent, 1, types.Transform);
	}
	std::array<uint64_t, 2> ids{};
	REQUIRE(buffer.Play(bindings, 2, ids) == 2);
	CHECK(calls == 1);
	CHECK(scene->GetRegistry().get<Transform2DComponent>(ResolveParallelEntity(*scene, ids[1])).LocalPosition.x == 771.0f);
}

TEST_CASE("ECB parallel plan refreshes conflicts and pool pointers between playbacks")
{
	Application app;
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	auto scene = Scene::CreateDetachedScene("ECB Plan Conflict Refresh");
	SceneExecutionScope scope(*scene);
	std::array<uint64_t, 2> ids{};
	REQUIRE(ParallelTestBuffer(2).Play(bindings, 2, ids) == 2);
	ParallelTestBuffer first;
	first.Live(Ecb_DefaultConstructComponent, ids[0], types.Sprite);
	REQUIRE(first.Play(bindings, 2) == 0);
	const EntityHandle second = ResolveParallelEntity(*scene, ids[1]);
	scene->GetRegistry().emplace<Transform2DComponent>(second);
	auto& info = *SceneManager::GetComponentRegistry().GetInfo<SpriteRendererComponent>();
	RestoreParallelComponentInfo restore(info);
	const auto previousConflicts = info.conflictsWith;
	info.conflictsWith.push_back(typeid(Transform2DComponent));
	ParallelTestBuffer next;
	next.Live(Ecb_DefaultConstructComponent, ids[1], types.Sprite);
	REQUIRE(next.Play(bindings, 2) == 0);
	CHECK_FALSE(scene->GetRegistry().all_of<SpriteRendererComponent>(second));
	info.conflictsWith = previousConflicts;
	REQUIRE(next.Play(bindings, 2) == 0);
	CHECK(scene->GetRegistry().all_of<SpriteRendererComponent>(second));
}

TEST_CASE("ECB parallel scratch remains reusable after fallback and nested playback")
{
	struct NestedConstruct {
		const NativeBindings& Bindings;
		ParallelTypes Types;
		std::vector<uint64_t> Created;
		int Result = -1;
		void OnConstruct(entt::registry&, EntityHandle) {
			if (!Created.empty()) return;
			Created.resize(128);
			Result = CreationBuffer(128, Types, true, false).Play(Bindings, 2, Created);
		}
	};
	Application app;
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	auto scene = Scene::CreateDetachedScene("ECB Plan Scratch Reuse");
	SceneExecutionScope scope(*scene);
	NestedConstruct nested{ bindings, types };
	std::array<uint64_t, 3> outer{};
	{
		entt::scoped_connection connection = scene->GetRegistry().on_construct<SpriteRendererComponent>()
			.connect<&NestedConstruct::OnConstruct>(&nested);
		REQUIRE(CreationBuffer(3, types, true).Play(bindings, 2, outer) == 3);
	}
	REQUIRE(nested.Result == 128);
	for (uint32_t index = 0; index < outer.size(); ++index)
		CheckParallelValues(*scene, ResolveParallelEntity(*scene, outer[index]), index, true);
	for (uint32_t index = 0; index < nested.Created.size(); ++index)
		CheckParallelValues(*scene, ResolveParallelEntity(*scene, nested.Created[index]), index, true, false);
	std::array<uint64_t, 2> later{};
	REQUIRE(CreationBuffer(2, types, false).Play(bindings, 2, later) == 2);
	for (uint64_t id : later) CheckParallelValues(*scene, ResolveParallelEntity(*scene, id), 0, false);
	CHECK(scene->GetEntityCount() == 133);
}

TEST_CASE("ECB structural playback benchmark (opt-in)")
{
	const char* output = std::getenv("FUNKE_ECB_STRUCTURAL_BENCH_OUTPUT");
	if (!output || !*output) return;
	Application app;
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	ScopedEcbWorkers workers(4);
	std::ofstream csv(output);
	REQUIRE(csv.is_open());
	csv << "population,affected,operation,mode,sample,playback_ms\n" << std::setprecision(9);
	for (const auto [population, affected] : { std::pair{1000u, 1000u}, {10000u, 10000u},
		{100000u, 100000u}, {100000u, 512u} }) {
		for (const std::string operation : { "add_default", "add_payload", "remove", "destroy" }) {
			for (int mode : { 1, 0 }) {
				auto scene = Scene::CreateDetachedScene("ECB Structural Benchmark");
				SceneExecutionScope scope(*scene);
				std::vector<uint64_t> ids(population);
				std::vector<uint32_t> order(population);
				std::iota(order.begin(), order.end(), 0u);
				std::mt19937 random(3711);
				std::shuffle(order.begin(), order.end(), random);
				const bool adding = operation.starts_with("add_");
				const auto creation = adding ? ParallelTestBuffer(population) : CreationBuffer(population, types, true);
				for (int sample = -2; sample < 9; ++sample) {
					REQUIRE(creation.Play(bindings, 0, ids) == population);
					ParallelTestBuffer commands;
					for (uint32_t n = 0; n < affected; ++n) {
						const uint32_t index = order[n];
						const auto id = ids[index];
						if (operation == "destroy") commands.Live(Ecb_DestroyEntity, id);
						else if (operation == "add_payload") {
							const auto transform = ParallelTransform(index);
							const auto sprite = ParallelSprite(index);
							commands.Live(Ecb_AddComponent, id, types.Transform, &transform, sizeof(transform));
							commands.Live(Ecb_AddComponent, id, types.Sprite, &sprite, types.SpriteBytes);
						}
						else {
							const auto opcode = adding ? Ecb_DefaultConstructComponent : Ecb_RemoveComponent;
							commands.Live(opcode, id, types.Transform);
							commands.Live(opcode, id, types.Sprite);
						}
					}
					const auto begin = std::chrono::steady_clock::now();
					const int created = commands.Play(bindings, mode);
					const auto end = std::chrono::steady_clock::now();
					REQUIRE(created == 0);
					REQUIRE(scene->GetEntityCount() == (operation == "destroy" ? population - affected : population));
					const auto probe = order.front();
					if (adding) CheckParallelValues(*scene, ResolveParallelEntity(*scene, ids[probe]), probe, operation == "add_payload");
					else if (operation == "remove")
						CHECK_FALSE(scene->GetRegistry().any_of<Transform2DComponent, SpriteRendererComponent>(ResolveParallelEntity(*scene, ids[probe])));
					if (affected < population)
						REQUIRE(scene->IsValid(ResolveParallelEntity(*scene, ids[order.back()])));
					if (sample >= 0)
						csv << population << ',' << affected << ',' << operation << ',' << mode << ',' << sample << ','
							<< std::chrono::duration<double, std::milli>(end - begin).count() << '\n';
					scene->ClearEntities();
					REQUIRE(scene->GetEntityCount() == 0);
				}
			}
		}
	}
}

TEST_CASE("ECB creation playback benchmark (opt-in)")
{
	const char* output = std::getenv("FUNKE_ECB_CREATION_BENCH_OUTPUT");
	if (!output || !*output) return;
	Application app;
	const auto types = RegisterParallelTypes();
	const NativeBindings bindings = ParallelBindings();
	ScopedEcbWorkers workers(4);
	std::ofstream csv(output);
	REQUIRE(csv.is_open());
	csv << "count,payload,mode,sample,playback_ms\n" << std::setprecision(9);
	for (uint32_t count : { 1000u, 10000u, 100000u }) {
		for (bool payload : { false, true }) {
			const auto buffer = CreationBuffer(count, types, payload);
			for (int mode : { 1, 2, 0 }) {
				auto scene = Scene::CreateDetachedScene("ECB Creation Benchmark");
				SceneExecutionScope scope(*scene);
				std::vector<uint64_t> ids(count);
				for (int sample = -3; sample < 15; ++sample) {
					const auto begin = std::chrono::steady_clock::now();
					const int created = buffer.Play(bindings, mode, ids);
					const auto end = std::chrono::steady_clock::now();
					REQUIRE(created == count);
					REQUIRE(scene->GetEntityCount() == count);
					CheckParallelValues(*scene, ResolveParallelEntity(*scene, ids.front()), 0, payload);
					CheckParallelValues(*scene, ResolveParallelEntity(*scene, ids.back()), count - 1, payload);
					if (sample >= 0)
						csv << count << ',' << payload << ',' << mode << ',' << sample << ','
							<< std::chrono::duration<double, std::milli>(end - begin).count() << '\n';
					for (uint64_t id : ids) scene->DestroyEntity(ResolveParallelEntity(*scene, id));
					REQUIRE(scene->GetEntityCount() == 0);
				}
			}
		}
	}
}
#endif
