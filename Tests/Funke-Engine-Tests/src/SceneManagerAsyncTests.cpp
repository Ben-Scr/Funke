#include <doctest/doctest.h>

#include "Core/Application.hpp"
#include "Core/UUID.hpp"
#include "Assets/AssetLoader.hpp"
#include "Assets/AssetRegistry.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Physics/BoxCollider2DComponent.hpp"
#include "Components/Physics/CircleCollider2DComponent.hpp"
#include "Components/Physics/PolygonCollider2DComponent.hpp"
#include "Physics/PhysicsSystem2D.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Scene/SceneDefinition.hpp"
#include "Scene/SceneManager.hpp"
#include "Scene/SceneSystem.hpp"
#include "Serialization/SceneSerializer.hpp"
#include "Serialization/SceneFileReader.hpp"
#include "Serialization/SceneSerializerStorage.hpp"
#include "Serialization/Json.hpp"

#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

using namespace Funke;

namespace {
	template<typename T>
	void ConfigureHydrationCollider(Scene& scene, const char* name, float x) {
		auto entity = scene.CreateEntity(name);
		entity.GetComponent<Transform2DComponent>().SetPosition({ x, 0 });
		entity.AddComponent<Rigidbody2DComponent>().SetBodyType(BodyType::Dynamic);
		auto& collider = entity.AddComponent<T>();
		collider.SetCenter({ 0.25f, 0.5f }, scene);
		collider.SetFriction(0.7f);
		collider.SetBounciness(0.6f);
		collider.SetDensity(3.0f);
		collider.SetLayer(8);
		collider.SetCollisionMask(16);
		collider.SetGroupIndex(-7);
		collider.SetRegisterContacts(true);
		collider.SetSensor(true, scene);
		CHECK_FALSE(collider.IsValid());
	}

	template<typename T>
	void CheckHydrationCollider(Scene& scene) {
		for (auto&& [entity, collider] : scene.GetRegistry().view<T>().each()) {
			REQUIRE(collider.IsValid());
			CHECK(collider.IsSensor());
			CHECK(collider.CanRegisterContacts());
			CHECK(collider.GetFriction() == doctest::Approx(0.7f));
			CHECK(collider.GetBounciness() == doctest::Approx(0.6f));
			CHECK(collider.GetDensity() == doctest::Approx(3.0f));
			CHECK(collider.GetLayer() == 8);
			CHECK(collider.GetCollisionMask() == 16);
			CHECK(collider.GetGroupIndex() == -7);
			CHECK(collider.GetCenter().x == doctest::Approx(0.25f));
			CHECK(collider.GetCenter().y == doctest::Approx(0.5f));
			CHECK(scene.GetComponent<Rigidbody2DComponent>(entity).GetMass() > 0);
		}
	}

	class ColliderHydrationApplication final : public Application {
	public:
		ColliderHydrationApplication(std::string path, int mode) : m_Path(std::move(path)), m_Mode(mode) {}
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Headless();
			config.EnablePhysics2D = true;
			config.EnableAudio = false;
			config.EnableScripting = false;
			config.EnablePackageHost = false;
			config.JobSystemWorkerCount = 1;
			return config;
		}
		void ConfigureScenes() override {
			SceneManager::RegisterScene("Hydration sentinel").WithoutDefaultCamera2D().SetAsStartupScene();
			SceneManager::RegisterScene("Collider hydration").WithoutDefaultCamera2D().OnLoadFromFile(m_Path);
		}
		void Start() override {
			m_Started = std::chrono::steady_clock::now();
			if (m_Mode == 0) Complete(SceneManager::TryLoadScene("Collider hydration"));
			else if (m_Mode == 1) SceneManager::LoadSceneAsync("Collider hydration", false,
				[this](uint64_t, const SceneLoadResult& result) { Complete(result); });
			else SceneManager::PreloadSceneAsync("Collider hydration", [this](uint64_t id, const SceneLoadResult& result) {
				REQUIRE(result.Succeeded());
				CHECK_FALSE(SceneManager::IsSceneLoaded("Collider hydration"));
				CHECK(PhysicsSystem2D::GetMainPhysicsWorld().GetResourceCounts().bodyCount == 0);
				CHECK(SceneManager::ActivatePreloadedScene(id, false,
					[this](uint64_t, const SceneLoadResult& activated) { Complete(activated); }));
			});
		}
		void Update() override {
			if (Completed || std::chrono::steady_clock::now() - m_Started > std::chrono::seconds(10)) Application::Quit();
		}
		bool Completed = false;
	private:
		void Complete(const SceneLoadResult& result) {
			REQUIRE(result.Succeeded());
			auto scene = result.LoadedScene.lock();
			REQUIRE(scene);
			CHECK(scene->GetEntityCount() == 3);
			for (int step = 0; step < 2; ++step) {
				CheckHydrationCollider<BoxCollider2DComponent>(*scene);
				CheckHydrationCollider<CircleCollider2DComponent>(*scene);
				CheckHydrationCollider<PolygonCollider2DComponent>(*scene);
				PhysicsSystem2D physics;
				physics.FixedUpdate(1.0f / 60.0f);
			}
			for (float x : {0.0f, 10.0f, 20.0f}) for (bool filtered : {false, true}) {
				auto visitor = scene->CreateEntity(filtered ? "Filtered visitor" : "Allowed visitor");
				visitor.GetComponent<Transform2DComponent>().SetPosition({x + 0.25f, 0.5f});
				auto& collider = visitor.AddComponent<BoxCollider2DComponent>();
				collider.SetLayer(filtered ? 32 : 16);
				collider.SetCollisionMask(8);
				collider.SetRegisterContacts(true);
				collider.OnCollisionEnter([this, filtered](const Collision2D& collision) {
					CHECK(collision.isTrigger);
					if (filtered) ++m_FilteredContacts;
					else ++m_AllowedContacts;
				});
			}
			PhysicsSystem2D physics;
			physics.FixedUpdate(1.0f / 60.0f);
			CHECK(m_AllowedContacts == 3);
			CHECK(m_FilteredContacts == 0);
			Completed = true;
		}
		std::string m_Path;
		int m_Mode;
		int m_AllowedContacts = 0;
		int m_FilteredContacts = 0;
		std::chrono::steady_clock::time_point m_Started;
	};
}

namespace {

	constexpr const char* k_StableName = "Async Stable";
	constexpr const char* k_TargetName = "Async Target";

	struct SceneFileFixture {
		SceneFileFixture()
			: Path(std::filesystem::temp_directory_path()
				/ ("funke_async_scene_" + std::to_string(static_cast<uint64_t>(Funke::UUID())) + ".scene")) {}

		~SceneFileFixture() {
			std::error_code error;
			std::filesystem::remove(Path, error);
			std::filesystem::remove(Path.string() + ".obj", error);
		}

		bool Write(SceneSerializationFormat format, uint64_t meshGuid = 0) const {
			auto source = Scene::CreateDetachedScene(k_TargetName);
			auto first = source->CreateEntity("First");
			if (meshGuid != 0) {
				first.RemoveComponent<Transform2DComponent>();
				first.AddComponent<Transform3DComponent>();
				const auto meshPath = Path.string() + ".obj";
				std::ofstream mesh(meshPath);
				mesh << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
				mesh.close();
				AssetRegistry::RegisterBuiltInAsset(meshPath, meshGuid, AssetKind::Mesh);
				first.AddComponent<MeshRendererComponent>().CustomMesh = meshGuid;
			}
			source->CreateEntity("Second");
			return SceneSerializer::SaveToFile(*source, Path.string(), format);
		}

		std::filesystem::path Path;
	};

	struct LifecycleTrace {
		void Record(const std::string& stage) {
			MainThreadOnly = MainThreadOnly && std::this_thread::get_id() == MainThread;
			Stages.push_back(stage);
		}

		std::thread::id MainThread = std::this_thread::get_id();
		bool MainThreadOnly = true;
		std::vector<std::string> Stages;
	};

	class AsyncLifecycleSystem final : public SceneSystem {
	public:
		explicit AsyncLifecycleSystem(LifecycleTrace* trace) : m_Trace(trace) {}
		void Awake(Scene&) override { m_Trace->Record("Awake"); }
		void Start(Scene&) override { m_Trace->Record("Start"); }

	private:
		LifecycleTrace* m_Trace;
	};

	enum class AsyncScenario {
		Single,
		Additive,
		Restart,
		FileFailure,
		CallbackFailure,
		RejectStaged,
		Cancel,
		Unregister,
		Shutdown,
		WrongThread,
		Preload,
		Budget,
		CancelPartial,
		UnregisterPartial,
		UnloadPartial,
	};

	class AsyncSceneTestApplication final : public Application {
	public:
		AsyncSceneTestApplication(std::string path, AsyncScenario scenario)
			: m_Path(std::move(path)), m_Scenario(scenario) {}

		ApplicationConfig GetConfiguration() const override {
			ApplicationConfig config = ApplicationConfig::Headless();
			config.EnablePhysics2D = false;
			config.EnableAudio = false;
			config.EnableScripting = false;
			config.EnablePackageHost = false;
			config.JobSystemWorkerCount = 1;
			return config;
		}

		void ConfigureScenes() override {
			SceneManager::RegisterScene(k_StableName)
				.OnLoad([](Scene& scene) { scene.CreateEntity("Sentinel"); })
				.WithoutDefaultCamera2D()
				.SetAsStartupScene();
			auto& target = SceneManager::RegisterScene(k_TargetName);
			target
				.AddSystem<AsyncLifecycleSystem>(&Trace)
				.OnInitialize([this](Scene&) { Trace.Record("Initialize"); })
				.OnLoadFromFile(m_Path)
				.OnLoad([this](Scene& scene) {
					Trace.Record("Load");
					LoadedFileBeforeCallback = scene.GetEntityCount() == (SecondFile.empty() ? 2 : 1);
					if (m_Scenario == AsyncScenario::CallbackFailure)
						throw std::runtime_error("expected async load callback failure");
				})
				.OnUnload([this](Scene&) { ++UnloadCount; })
				.WithoutDefaultCamera2D();
			if (!SecondFile.empty()) target.OnLoadFromFile(SecondFile);
		}

		void Start() override {
			SceneManager::SetAsyncSceneLoadBudget(SecondFile.empty() ? 2.0 : 0.001, 1);
			m_Stable = SceneManager::GetLoadedScene(k_StableName).lock();
			InitialSceneReady = m_Stable && m_Stable->IsLoaded() && m_Stable->GetEntityCount() == 1;
			m_Previous = m_Stable;
			if (m_Scenario == AsyncScenario::Restart) {
				m_Previous = SceneManager::TryLoadSceneAdditive(k_TargetName).LoadedScene.lock();
				InitialSceneReady = InitialSceneReady && m_Previous && m_Previous->GetEntityCount() == 2;
				if (m_Previous) {
					m_Previous->CreateRuntimeEntity("Unsaved runtime entity");
					SceneManager::SetActiveScene(*m_Previous);
				}
				Trace.Stages.clear();
				LoadedFileBeforeCallback = false;
			}
			m_StartedAt = std::chrono::steady_clock::now();
		}

		void Update() override {
			++UpdateCount;
			if (UpdateCount == 1) {
				if (m_Scenario == AsyncScenario::WrongThread) {
					std::thread worker([this] {
						WorkerRequestId = SceneManager::LoadSceneAsync(k_TargetName, false,
							[this](uint64_t, const SceneLoadResult&) { ++WorkerCompletionCount; });
					});
					worker.join();
				}
				if (m_Scenario == AsyncScenario::Preload) {
					RequestId = SceneManager::PreloadSceneAsync(k_TargetName, [this](uint64_t, const SceneLoadResult& result) {
						PreloadReady = result.Succeeded() && result.LoadedScene.expired() && Trace.Stages.empty()
							&& SceneManager::GetLoadedSceneCount() == 1;
						AssetPrepared = ExpectedAsset != 0 && MeshLibrary::FindLoaded(ExpectedAsset)
							&& AssetLoader::IsAssetRetained(ExpectedAsset);
						std::error_code error;
						std::filesystem::remove(m_Path, error);
						m_ReadyAt = UpdateCount;
						SceneManager::LoadSceneAsync("Missing queued definition", false, [this](uint64_t, const SceneLoadResult& other) {
							ReadyPreloadDoesNotBlockQueue = !other;
						});
					});
				}
				else if (m_Scenario == AsyncScenario::RejectStaged) {
					RequestId = SceneManager::LoadSceneAsyncChecked(k_TargetName, false, [this](Scene& scene) {
						CheckedBeforeCommit = LoadedFileBeforeCallback && scene.GetEntityCount() == 2
							&& m_Previous->IsLoaded() && !scene.IsLoaded();
						throw std::runtime_error("expected staged scene validation failure");
					}, [this](uint64_t id, const SceneLoadResult& result) { OnCompleted(id, result); });
				}
				else RequestId = SceneManager::LoadSceneAsync(k_TargetName, m_Scenario == AsyncScenario::Additive,
					[this](uint64_t id, const SceneLoadResult& result) { OnCompleted(id, result); });
				Deferred = CompletionCount == 0 && Trace.Stages.empty()
					&& m_Previous && m_Previous->IsLoaded();
				if (m_Scenario == AsyncScenario::Cancel) {
					CancellationAccepted = SceneManager::CancelSceneLoad(RequestId);
				}
				else if (m_Scenario == AsyncScenario::Unregister) {
					SceneManager::UnregisterScene(k_TargetName);
				}
				else if (m_Scenario == AsyncScenario::Shutdown) {
					Application::Quit();
				}
			}
			if (auto progress = SceneManager::GetSceneLoadProgress(RequestId)) {
				if (progress->CompletedEntities == 1 && progress->TotalEntities == 2) {
					SawPartialProgress = true;
					LiveSceneDuringBuild = m_Stable->IsLoaded() && m_Stable->GetEntityCount() == 1
						&& !SceneManager::IsSceneLoaded(k_TargetName);
					if (m_Scenario == AsyncScenario::CancelPartial) CancellationAccepted = SceneManager::CancelSceneLoad(RequestId);
					if (m_Scenario == AsyncScenario::UnregisterPartial) SceneManager::UnregisterScene(k_TargetName);
					if (m_Scenario == AsyncScenario::UnloadPartial) {
						SceneManager::UnloadAllScenes(true);
						SynchronousCancelCleanup = UnloadCount == 1 && SceneManager::GetLoadedSceneCount() == 0;
					}
				}
			}
			if (PreloadReady && m_ReadyAt != 0 && UpdateCount >= m_ReadyAt + 3 && ReadyPreloadDoesNotBlockQueue) {
				const auto progress = SceneManager::GetSceneLoadProgress(RequestId);
				PreloadReady = PreloadReady && progress && progress->Phase == SceneLoadPhase::Ready && progress->Progress == 1.0f;
				ActivationAccepted = SceneManager::ActivatePreloadedScene(RequestId, false,
					[this](uint64_t id, const SceneLoadResult& result) { OnCompleted(id, result); });
				m_ReadyAt = 0;
			}
			if (CompletionCount != 0) {
				Application::Quit();
			}
			else if (std::chrono::steady_clock::now() - m_StartedAt > std::chrono::seconds(10)) {
				TimedOut = true;
				Application::Quit();
			}
		}

		LifecycleTrace Trace;
		bool InitialSceneReady = false;
		bool Deferred = false;
		bool TimedOut = false;
		bool LoadedFileBeforeCallback = false;
		bool CheckedBeforeCommit = false;
		bool CancellationAccepted = false;
		bool ResultHandleMatches = false;
		bool ResultCommitted = false;
		bool PreviousPreserved = false;
		bool PreviousReleased = false;
		bool ActiveSceneCorrect = false;
		bool StableScenePreserved = false;
		bool ErrorPresent = false;
		bool PreloadReady = false;
		bool ReadyPreloadDoesNotBlockQueue = false;
		bool ActivationAccepted = false;
		bool SawPartialProgress = false;
		bool LiveSceneDuringBuild = false;
		uint64_t ExpectedAsset = 0;
		bool AssetPrepared = false;
		std::string SecondFile;
		bool SynchronousCancelCleanup = false;
		int UnloadCount = 0;
		int UpdateCount = 0;
		int CompletionCount = 0;
		int WorkerCompletionCount = 0;
		uint64_t RequestId = 0;
		uint64_t WorkerRequestId = 1;
		size_t LoadedCount = 0;
		SceneLoadStatus Status = SceneLoadStatus::NotInitialized;

	private:
		void OnCompleted(uint64_t id, const SceneLoadResult& result) {
			++CompletionCount;
			Trace.Record("Complete");
			ResultHandleMatches = id != 0 && id == RequestId;
			Status = result.Status;
			ErrorPresent = !result.Message.empty();
			const auto loaded = result.LoadedScene.lock();
			ResultCommitted = result.Succeeded() && loaded && loaded->IsLoaded()
				&& loaded->GetEntityCount() == 2 && loaded != m_Previous;
			PreviousPreserved = m_Previous && m_Previous->IsLoaded()
				&& SceneManager::GetActiveScene() == m_Previous.get();
			PreviousReleased = m_Previous && !m_Previous->IsLoaded() && m_Previous->GetEntityCount() == 0;
			ActiveSceneCorrect = SceneManager::GetActiveScene()
				== (m_Scenario == AsyncScenario::Additive ? m_Stable.get() : loaded.get());
			StableScenePreserved = m_Stable && m_Stable->IsLoaded() && m_Stable->GetEntityCount() == 1;
			LoadedCount = SceneManager::GetLoadedSceneCount();
		}

		std::string m_Path;
		AsyncScenario m_Scenario;
		std::shared_ptr<Scene> m_Stable;
		std::shared_ptr<Scene> m_Previous;
		std::chrono::steady_clock::time_point m_StartedAt;
		int m_ReadyAt = 0;
	};

	void CheckCompleted(const AsyncSceneTestApplication& application) {
		CHECK(application.InitialSceneReady);
		CHECK(application.Deferred);
		CHECK_FALSE(application.TimedOut);
		CHECK(application.RequestId != 0);
		CHECK(application.CompletionCount == 1);
		CHECK(application.ResultHandleMatches);
		CHECK(application.Trace.MainThreadOnly);
		CHECK(application.UpdateCount >= 2);
	}

}

TEST_CASE("Scene readers pause inside one entity and publish its complete fields in order") {
	using Result = Json::IncrementalObjectReader::Result;
	SceneFileFixture file;
	const auto path = file.Path.string();
	std::string json = R"({"version":1,"entities":[{"name":"Player","data":{"value":0,"scripts":[)";
	for (int i = 0; i < 1800; ++i) {
		if (i) json += ',';
		json += R"({"fields":[null,true,{"clip":")" + std::to_string(1000 + i) + R"("}]})";
	}
	json += R"(],"value":{"nested":[]}}}],"after":42})";
	Json::Value expected;
	REQUIRE(Json::TryParse(json, expected));
	bool valid = true;
	SUBCASE("JSON replaces a duplicate key across batches") {
		std::ofstream(path, std::ios::binary) << json;
	}
	SUBCASE("Binary resumes through arrays and objects") {
		REQUIRE(SceneSerializerStorage::WriteRootToFile(path, expected, SceneSerializationFormat::Binary));
	}
	SUBCASE("JSON rejects a trailing comma in a suspended array") {
		valid = false;
		std::ofstream(path, std::ios::binary) << json.substr(0, json.find("],\"value\"")) << ",]}}]}";
	}
	SUBCASE("Binary rejects a truncated nested object") {
		valid = false;
		REQUIRE(SceneSerializerStorage::WriteRootToFile(path, expected, SceneSerializationFormat::Binary));
		std::filesystem::resize_file(file.Path, std::filesystem::file_size(file.Path) - 100);
	}
	SceneFileReader reader;
	std::string error;
	REQUIRE(reader.ReadBatch(path, error) == Result::Pending);
	REQUIRE(reader.Reader);
	CHECK_FALSE(reader.Reader->Root.FindMember("entities"));
	REQUIRE(reader.Reader->PendingMember().IsArray());
	CHECK(reader.Reader->PendingMember().GetArray().size() == 1);
	Result result = Result::Pending;
	for (int n = 0; n < 16 && result == Result::Pending; ++n) result = reader.ReadBatch(path, error);
	if (valid) {
		REQUIRE(result == Result::Complete);
		CHECK(Json::Stringify(reader.Reader->Root) == Json::Stringify(expected));
	}
	else {
		CHECK(result == Result::Failed);
		CHECK_FALSE(error.empty());
		CHECK_FALSE(reader.Reader->Root.FindMember("entities"));
	}
}

TEST_CASE("Scene file batches preserve array order and validate the complete root") {
	using Result = Json::IncrementalObjectReader::Result;
	SceneFileFixture file;
	std::string json = R"({"version":1,"name":"old","entities":[)";
	for (int i = 0; i < 97; ++i) {
		if (i) json += ',';
		json += R"({"name":"A\u0062","uuid":")" + std::to_string(1000 + i) + R"(","data":[[],{"active":true}]})";
	}
	json += R"(],"name":"New","systems":[],"after":[12,34],"sceneId":"800"})";
	Json::Value expected;
	REQUIRE(Json::TryParse(json, expected));
	SUBCASE("JSON with a BOM and repeated root keys") {
		std::ofstream(file.Path, std::ios::binary) << "\xEF\xBB\xBF" << json;
	}
	SUBCASE("Binary with members after the array") {
		REQUIRE(SceneSerializerStorage::WriteRootToFile(file.Path.string(), expected, SceneSerializationFormat::Binary));
	}
	std::string error;
	SceneFileReader reader;
	REQUIRE(reader.ReadBatch(file.Path.string(), error) == Result::Pending);
	REQUIRE(reader.Reader);
	CHECK_FALSE(reader.Reader->Root.FindMember("entities"));
	Result result = Result::Pending;
	for (int n = 0; n < 8 && result == Result::Pending; ++n) result = reader.ReadBatch(file.Path.string(), error);
	REQUIRE(result == Result::Complete);
	CHECK(Json::Stringify(reader.Reader->Root) == Json::Stringify(expected));
}

TEST_CASE("Prefab batches publish only a complete current snapshot and reuse the prefab cache") {
	using Result = Json::IncrementalObjectReader::Result;
	SceneFileFixture file;
	const auto path = file.Path.string();
	const uint64_t id = static_cast<uint64_t>(Funke::UUID());
	std::string json = R"({"Entities":[)";
	for (int i = 0; i < 96; ++i) json += R"({"name":"A","textureAsset":")" + std::to_string(1000 + i) + R"("},)";
	json += R"({"name":"Last"}],"version":1})";
	Json::Value expected;
	REQUIRE(Json::TryParse(json, expected));
	bool valid = true;
	bool replace = false;
	SUBCASE("Binary") {
		REQUIRE(SceneSerializerStorage::WriteRootToFile(path, expected, SceneSerializationFormat::Binary));
	}
	SUBCASE("JSON") { std::ofstream(path) << json; }
	SUBCASE("An unsupported version follows the array") {
		std::ofstream(path) << json.substr(0, json.size() - 2) << "999999}";
		valid = false;
	}
	SUBCASE("A save and synchronous reload during preparation win") {
		std::ofstream(path) << json;
		replace = true;
		valid = false;
	}

	SceneFileReader reader;
	std::shared_ptr<const Json::Value> root, replacement;
	std::string error;
	REQUIRE(reader.ReadPrefabBatch(id, path, root, error) == Result::Pending);
	CHECK_FALSE(root);
	if (replace) {
		std::ofstream(path) << R"({"Entity":{"name":"New"}})";
		REQUIRE(SceneSerializer::PreparePrefab(id, path, replacement));
	}
	Result result = Result::Pending;
	for (int i = 0; i < 8 && result == Result::Pending; ++i)
		result = reader.ReadPrefabBatch(id, path, root, error);
	CHECK(result == (valid ? Result::Complete : Result::Failed));
	if (valid) {
		REQUIRE(root);
		CHECK(Json::Stringify(*root) == Json::Stringify(expected));
	}
	else CHECK_FALSE(root);

	SceneFileReader cached;
	std::shared_ptr<const Json::Value> hit;
	if (valid || replace) {
		REQUIRE(cached.ReadPrefabBatch(id, path, hit, error) == Result::Complete);
		CHECK(hit == (valid ? root : replacement));
		CHECK_FALSE(cached.Reader);
		CHECK(cached.Bytes.empty());
	}
	else CHECK(cached.ReadPrefabBatch(id, path, hit, error) == Result::Pending);
	SceneSerializer::ForgetCachedPrefabRoot(path);
}

TEST_CASE("A partial scene never becomes ready after a late error") {
	using Result = Json::IncrementalObjectReader::Result;
	SceneFileFixture file;
	std::string start = R"({"version":1,"entities":[)";
	for (int i = 0; i < 65; ++i) start += "{},";
	const auto path = file.Path.string();
	SUBCASE("Invalid system after the entities") { std::ofstream(path) << start << R"({}],"systems":[123]})"; }
	SUBCASE("Trailing comma") { std::ofstream(path) << start << "]}"; }
	SUBCASE("Trailing bytes") { std::ofstream(path) << start << "{}]} x"; }
	SUBCASE("Nesting limit applies across batches") {
		std::ofstream(path) << start << std::string(255, '[') << "0" << std::string(255, ']') << "]}";
	}
	SUBCASE("Truncated binary payload") {
		Json::Value root;
		REQUIRE(Json::TryParse(start + "{}]}", root));
		REQUIRE(SceneSerializerStorage::WriteRootToFile(path, root, SceneSerializationFormat::Binary));
		std::filesystem::resize_file(file.Path, std::filesystem::file_size(file.Path) - 1);
	}
	SUBCASE("Trailing binary data") {
		Json::Value root;
		REQUIRE(Json::TryParse(start + "{}]}", root));
		REQUIRE(SceneSerializerStorage::WriteRootToFile(path, root, SceneSerializationFormat::Binary));
		std::ofstream(path, std::ios::binary | std::ios::app) << "x";
	}
	SceneFileReader reader;
	std::string error;
	REQUIRE(reader.ReadBatch(path, error) == Result::Pending);
	Result result = Result::Pending;
	for (int n = 0; n < 8 && result == Result::Pending; ++n) result = reader.ReadBatch(path, error);
	CHECK(result == Result::Failed);
	CHECK_FALSE(error.empty());
}

TEST_CASE("Chunked scene reads detect edits and can restart from a fresh stream") {
	using Result = Json::IncrementalObjectReader::Result;
	SceneFileFixture file;
	const auto path = file.Path.string();
	std::ofstream(path, std::ios::binary) << R"({"entities":[]})" << std::string(300000, ' ');
	std::string error;
	{
		SceneFileReader reader;
		REQUIRE(reader.ReadBatch(path, error) == Result::Pending);
		REQUIRE_FALSE(reader.Reader);
		std::filesystem::last_write_time(file.Path, std::filesystem::last_write_time(file.Path) + std::chrono::seconds(2));
		CHECK(KnownFileStamps::HasChangedOnDisk(path));
		CHECK(reader.ReadBatch(path, error) == Result::Failed);
		CHECK_FALSE(error.empty());
	}
	error.clear();
	SceneFileReader fresh;
	REQUIRE(fresh.ReadBatch(path, error) == Result::Pending);
	CHECK(fresh.ReadBatch(path, error) == Result::Complete);
	CHECK_FALSE(KnownFileStamps::HasChangedOnDisk(path));
	KnownFileStamps::Forget(path);
}

TEST_CASE("Async scene preparation preserves file slots and follows nested prefab references") {
	SceneFileFixture first, second, parent, leaf;
	const uint64_t parentId = static_cast<uint64_t>(Funke::UUID());
	const uint64_t leafId = static_cast<uint64_t>(Funke::UUID());
	std::ofstream(first.Path) << R"({"version":1,"entities":[{"name":"First","uuid":"100"}]})";
	// Each scene file replaces the previous content. The callback sees one entity, activation sees two.
	std::ofstream(second.Path) << R"({"version":1,"entities":[{"name":"A","uuid":"101"},{"name":"B","uuid":"102","testAsset":")"
		<< parentId << R"("}]})";
	std::ofstream(parent.Path) << R"({"Entity":{"name":"Parent","PrefabGUID":")" << leafId << R"("}})";
	AssetRegistry::RegisterBuiltInAsset(parent.Path.string(), parentId, AssetKind::Prefab);
	AssetRegistry::RegisterBuiltInAsset(leaf.Path.string(), leafId, AssetKind::Prefab);
	bool valid = true;
	SUBCASE("A cycle is visited once") {
		std::ofstream(leaf.Path) << R"({"Entity":{"name":"Leaf","PrefabGUID":")" << parentId << R"("}})";
	}
	SUBCASE("A malformed nested prefab fails before activation") {
		std::ofstream(leaf.Path) << "{";
		valid = false;
	}
	AsyncSceneTestApplication application(first.Path.string(), AsyncScenario::Single);
	application.SecondFile = second.Path.string();
	CHECK(application.Run() == 0);
	CheckCompleted(application);
	if (valid) {
		CHECK(application.LoadedFileBeforeCallback);
		CHECK(application.ResultCommitted);
	}
	else {
		CHECK(application.Status == SceneLoadStatus::LoadCallbackFailed);
		CHECK(application.PreviousPreserved);
		CHECK_FALSE(application.LoadedFileBeforeCallback);
	}
}

TEST_CASE("Scene preload has no lifecycle and activation reuses prepared files") {
	SceneFileFixture file;
	const uint64_t meshGuid = static_cast<uint64_t>(Funke::UUID());
	REQUIRE(file.Write(SceneSerializationFormat::Json, meshGuid));
	AsyncSceneTestApplication application(file.Path.string(), AsyncScenario::Preload);
	application.ExpectedAsset = meshGuid;
	CHECK(application.Run() == 0);
	CheckCompleted(application);
	CHECK(application.PreloadReady);
	CHECK(application.ReadyPreloadDoesNotBlockQueue);
	CHECK(application.ActivationAccepted);
	CHECK(application.ResultCommitted);
	CHECK(application.AssetPrepared);
	CHECK_FALSE(AssetLoader::IsAssetRetained(meshGuid));
	CHECK(application.Trace.Stages == std::vector<std::string>{ "Initialize", "Load", "Awake", "Start", "Complete" });
}

TEST_CASE("Async scene materialization yields between entity batches and can be cancelled") {
	AsyncScenario scenario = AsyncScenario::Budget;
	SUBCASE("Complete") {}
	SUBCASE("Cancel partial scene") { scenario = AsyncScenario::CancelPartial; }
	SUBCASE("Unregister partial scene") { scenario = AsyncScenario::UnregisterPartial; }
	SceneFileFixture file;
	REQUIRE(file.Write(SceneSerializationFormat::Binary));
	AsyncSceneTestApplication application(file.Path.string(), scenario);
	CHECK(application.Run() == 0);
	CheckCompleted(application);
	CHECK(application.SawPartialProgress);
	CHECK(application.LiveSceneDuringBuild);
	if (scenario == AsyncScenario::Budget) CHECK(application.ResultCommitted);
	else {
		CHECK(application.Status == SceneLoadStatus::Cancelled);
		CHECK(application.PreviousPreserved);
		CHECK(application.Trace.Stages == std::vector<std::string>{ "Initialize", "Complete" });
	}
}

TEST_CASE("Unloading all scenes tears down partial async content before returning") {
	SceneFileFixture file;
	REQUIRE(file.Write(SceneSerializationFormat::Json));
	AsyncSceneTestApplication application(file.Path.string(), AsyncScenario::UnloadPartial);
	CHECK(application.Run() == 0);
	CheckCompleted(application);
	CHECK(application.SynchronousCancelCleanup);
	CHECK(application.Status == SceneLoadStatus::Cancelled);
	CHECK(application.UnloadCount == 1);
	CHECK(application.Trace.Stages == std::vector<std::string>{ "Initialize", "Complete" });
}

TEST_CASE("Async scene loading defers file activation and runs lifecycle on the main thread") {
	SceneSerializationFormat format = SceneSerializationFormat::Json;
	SUBCASE("JSON") {}
	SUBCASE("Binary") { format = SceneSerializationFormat::Binary; }
	SceneFileFixture file;
	REQUIRE(file.Write(format));
	AsyncSceneTestApplication application(file.Path.string(), AsyncScenario::Single);
	CHECK(application.Run() == 0);
	CheckCompleted(application);
	CHECK(application.Status == SceneLoadStatus::Success);
	CHECK(application.LoadedFileBeforeCallback);
	CHECK(application.ResultCommitted);
	CHECK(application.PreviousReleased);
	CHECK(application.ActiveSceneCorrect);
	CHECK(application.LoadedCount == 1);
	CHECK(application.Trace.Stages == std::vector<std::string>{ "Initialize", "Load", "Awake", "Start", "Complete" });
}

TEST_CASE("Async scene loading preserves additive and restart semantics") {
	AsyncScenario scenario = AsyncScenario::Additive;
	SUBCASE("Additive keeps the active scene") {}
	SUBCASE("Single restarts the loaded scene from disk") { scenario = AsyncScenario::Restart; }
	SceneFileFixture file;
	REQUIRE(file.Write(SceneSerializationFormat::Json));
	AsyncSceneTestApplication application(file.Path.string(), scenario);
	CHECK(application.Run() == 0);
	CheckCompleted(application);
	CHECK(application.Status == SceneLoadStatus::Success);
	CHECK(application.ResultCommitted);
	CHECK(application.LoadedFileBeforeCallback);
	CHECK(application.StableScenePreserved);
	CHECK(application.ActiveSceneCorrect);
	CHECK(application.LoadedCount == 2);
	CHECK(application.PreviousReleased == (scenario == AsyncScenario::Restart));
}

TEST_CASE("Async scene loading failures preserve the running scene") {
	SceneFileFixture file;
	AsyncScenario scenario = AsyncScenario::FileFailure;
	SUBCASE("Missing file") {}
	SUBCASE("Malformed JSON") {
		std::ofstream stream(file.Path, std::ios::binary);
		stream << "{ invalid scene";
	}
	SUBCASE("Callback rejects prepared scene") {
		REQUIRE(file.Write(SceneSerializationFormat::Json));
		scenario = AsyncScenario::CallbackFailure;
	}
	AsyncSceneTestApplication application(file.Path.string(), scenario);
	CHECK(application.Run() == 0);
	CheckCompleted(application);
	CHECK_FALSE(application.Status == SceneLoadStatus::Success);
	CHECK(application.ErrorPresent);
	CHECK(application.PreviousPreserved);
	CHECK(application.StableScenePreserved);
	CHECK(application.LoadedCount == 1);
}

TEST_CASE("Async scene validation can reject the staged file before replacing live scenes") {
	SceneFileFixture file;
	REQUIRE(file.Write(SceneSerializationFormat::Json));
	AsyncSceneTestApplication application(file.Path.string(), AsyncScenario::RejectStaged);
	CHECK(application.Run() == 0);
	CheckCompleted(application);
	CHECK(application.CheckedBeforeCommit);
	CHECK(application.Status == SceneLoadStatus::LoadCallbackFailed);
	CHECK(application.PreviousPreserved);
	CHECK(application.StableScenePreserved);
	CHECK(application.LoadedCount == 1);
}

TEST_CASE("Async scene loading can be cancelled before activation") {
	AsyncScenario scenario = AsyncScenario::Cancel;
	SUBCASE("Explicit cancellation") {}
	SUBCASE("Unregister definition while pending") { scenario = AsyncScenario::Unregister; }
	SceneFileFixture file;
	REQUIRE(file.Write(SceneSerializationFormat::Json));
	AsyncSceneTestApplication application(file.Path.string(), scenario);
	CHECK(application.Run() == 0);
	CheckCompleted(application);
	if (scenario == AsyncScenario::Cancel) {
		CHECK(application.CancellationAccepted);
		CHECK(application.Status == SceneLoadStatus::Cancelled);
	}
	CHECK_FALSE(application.Status == SceneLoadStatus::Success);
	CHECK(application.PreviousPreserved);
	CHECK(application.StableScenePreserved);
	CHECK(application.LoadedCount == 1);
	CHECK(application.Trace.Stages == std::vector<std::string>{ "Complete" });
}

TEST_CASE("Async scene loading completes pending requests as cancelled during shutdown") {
	SceneFileFixture file;
	REQUIRE(file.Write(SceneSerializationFormat::Json));
	AsyncSceneTestApplication application(file.Path.string(), AsyncScenario::Shutdown);
	CHECK(application.Run() == 0);
	CHECK(application.InitialSceneReady);
	CHECK(application.Deferred);
	CHECK_FALSE(application.TimedOut);
	CHECK(application.RequestId != 0);
	CHECK(application.CompletionCount == 1);
	CHECK(application.ResultHandleMatches);
	CHECK(application.Trace.MainThreadOnly);
	CHECK(application.Status == SceneLoadStatus::Cancelled);
	CHECK(application.PreviousPreserved);
	CHECK(application.LoadedCount == 1);
	CHECK(application.Trace.Stages == std::vector<std::string>{ "Complete" });
}

TEST_CASE("Async scene loading rejects requests from a worker thread") {
	SceneFileFixture file;
	REQUIRE(file.Write(SceneSerializationFormat::Json));
	AsyncSceneTestApplication application(file.Path.string(), AsyncScenario::WrongThread);
	CHECK(application.Run() == 0);
	CheckCompleted(application);
	CHECK(application.WorkerRequestId == 0);
	CHECK(application.WorkerCompletionCount == 0);
	CHECK(application.Status == SceneLoadStatus::Success);
	CHECK(application.ResultCommitted);
}

namespace {
	class DeferredStartupApplication final : public Application {
	public:
		DeferredStartupApplication(std::string path, bool deferred) : m_Path(std::move(path)), m_Deferred(deferred) { SetEditorHost(true); }
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Headless();
			config.EnablePhysics2D = false;
			config.EnableAudio = false;
			config.EnableScripting = false;
			config.EnablePackageHost = false;
			config.JobSystemWorkerCount = 1;
			return config;
		}
		void ConfigureScenes() override {
			if (m_Deferred) Application::SignalSplashAttached();
			SceneManager::RegisterScene("Startup file").WithoutDefaultCamera2D()
				.OnLoadFromFile(m_Path, [this](Scene& scene) {
					++Fallbacks;
					scene.SetName("Untitled");
					scene.CreateEntity("Recovered camera placeholder");
					return true;
				}).SetAsStartupScene();
			SceneManager::RegisterScene("Startup overlay").WithoutDefaultCamera2D()
				.OnLoad([](Scene& scene) { scene.CreateEntity("Overlay"); }).SetAsStartupScene();
		}
		void Start() override {
			SceneManager::SetAsyncSceneLoadBudget(2.0, 1);
			InitiallyDeferred = !Application::IsStartupLoadComplete() && SceneManager::GetLoadedSceneCount() == 0;
			Application::RequestStartupLoad();
			m_Start = std::chrono::steady_clock::now();
		}
		void Update() override {
			++Frames;
			if (Application::IsStartupLoadComplete()) {
				Ready = true;
				LoadedScenes = SceneManager::GetLoadedSceneCount();
				if (const auto* scene = SceneManager::GetActiveScene()) { ActiveName = scene->GetName(); ActiveEntities = scene->GetEntityCount(); }
				Application::SignalSplashDetached();
				Application::Quit();
			}
			else if (std::chrono::steady_clock::now() - m_Start > std::chrono::seconds(5)) Application::Quit();
		}
		bool InitiallyDeferred = false, Ready = false;
		int Frames = 0, Fallbacks = 0;
		size_t LoadedScenes = 0, ActiveEntities = 0;
		std::string ActiveName;
	private:
		std::string m_Path;
		bool m_Deferred;
		std::chrono::steady_clock::time_point m_Start;
	};
}

TEST_CASE("Deferred editor startup yields and preserves scene order and failed-file recovery") {
	bool failed = false, deferred = true;
	SUBCASE("Valid file uses budgeted activation") {}
	SUBCASE("Invalid file recovers to an empty authoring scene") { failed = true; }
	SUBCASE("Synchronous startup retains the same recovery contract") { failed = true; deferred = false; }
	SceneFileFixture file;
	if (failed) { std::ofstream stream(file.Path); stream << "invalid scene"; }
	else REQUIRE(file.Write(SceneSerializationFormat::Json));
	DeferredStartupApplication app(file.Path.string(), deferred);
	CHECK(app.Run() == 0);
	CHECK(app.Ready);
	CHECK(app.InitiallyDeferred == deferred);
	CHECK(app.LoadedScenes == 2);
	CHECK(app.Fallbacks == (failed ? 1 : 0));
	CHECK(app.ActiveName == (failed ? "Untitled" : k_TargetName));
	CHECK(app.ActiveEntities == (failed ? 1 : 2));
	if (deferred) CHECK(app.Frames > 2);
}

TEST_CASE("Backlog collider state survives synchronous asynchronous and preload activation") {
	int mode = 0;
	SUBCASE("synchronous") {}
	SUBCASE("asynchronous") { mode = 1; }
	SUBCASE("preload") { mode = 2; }
	SceneFileFixture file;
	auto source = Scene::CreateDetachedScene("Collider hydration");
	ConfigureHydrationCollider<BoxCollider2DComponent>(*source, "Box", 0);
	ConfigureHydrationCollider<CircleCollider2DComponent>(*source, "Circle", 10);
	ConfigureHydrationCollider<PolygonCollider2DComponent>(*source, "Polygon", 20);
	REQUIRE(SceneSerializer::SaveToFile(*source, file.Path.string(), SceneSerializationFormat::Json));
	ColliderHydrationApplication app(file.Path.string(), mode);
	CHECK(app.Run() == 0);
	CHECK(app.Completed);
}
