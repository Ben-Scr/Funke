#include <doctest/doctest.h>

#include "Assets/AssetRegistry.hpp"
#include "Components/General/Transform2DComponent.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/General/HierarchyComponent.hpp"
#include "Components/Graphics/DirectionalLightComponent.hpp"
#include "Components/Graphics/MeshRendererComponent.hpp"
#include "Components/Graphics/ParticleSystem2DComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Components/Graphics/SkinnedMeshRendererComponent.hpp"
#include "Components/Graphics/SpriteRendererComponent.hpp"
#include "Components/Graphics/TextRendererComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Application.hpp"
#include "Core/Engine.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Graphics/CustomShaderGpu.hpp"
#include "Graphics/CustomShaderLibrary.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/Material.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/Renderer2D.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/SkeletalAnimation.hpp"
#include "Graphics/TextureManager.hpp"
#include "Jobs/JobSystem.hpp"
#include "Math/Random.hpp"
#include "Profiling/Profiler.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/File.hpp"
#include "Serialization/Json.hpp"
#include "Serialization/Path.hpp"
#include "Systems/TransformHierarchySystem.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"

#ifdef FNK_PLATFORM_WINDOWS
#include <windows.h>
#include <psapi.h>
#include "Core/Platform/Win32FramePriority.hpp"
#endif

#include <glm/ext/matrix_clip_space.hpp>
#include <glm/gtc/matrix_transform.hpp>

#include <array>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <locale>
#include <optional>
#include <string>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace {

	using namespace Funke;
	using BenchmarkClock = std::chrono::steady_clock;

#ifdef FNK_PLATFORM_WINDOWS
	class DispatchTrace {
	public:
		DispatchTrace() {
			if (EnableThreadProfiling(GetCurrentThread(), THREAD_PROFILING_FLAG_DISPATCH, 0, &m_Handle) != ERROR_SUCCESS)
				m_Handle = nullptr;
		}
		~DispatchTrace() { if (m_Handle) DisableThreadProfiling(m_Handle); }
		DispatchTrace(const DispatchTrace&) = delete;
		DispatchTrace& operator=(const DispatchTrace&) = delete;

		bool Read(PERFORMANCE_DATA& data) const {
			data.Size = sizeof(data);
			data.Version = PERFORMANCE_DATA_VERSION;
			return m_Handle && ReadThreadProfilingData(m_Handle, READ_THREAD_PROFILING_FLAG_DISPATCHING, &data) == ERROR_SUCCESS;
		}

	private:
		HANDLE m_Handle = nullptr;
	};
#endif
	constexpr int k_Sprites = 10000;
	constexpr int k_Width = 1280;
	constexpr int k_Height = 720;
	constexpr uint64_t k_Shader = 0x7138000050000001ull;
	constexpr uint64_t k_FirstMaterial = k_Shader + 1;
	constexpr const char* k_ShaderSource = R"WGSL(// @name Material batching probe
// @target Sprite2D
// @blend Alpha
// @property vec4 tint = (0.25, 0.75, 0.5, 1)
fn surface(in: SurfaceInput) -> SurfaceOutput {
 var out: SurfaceOutput;
 out.color = material.tint * in.texColor * in.color;
 return out;
}
)WGSL";

	void Require(bool condition, const char* message) {
		if (!condition) throw std::runtime_error(message);
	}

	std::string Environment(const char* name, const char* fallback = "") {
		const char* value = std::getenv(name);
		return value ? value : fallback;
	}

	int Setting(const char* name, int fallback) {
		const int value = std::stoi(Environment(name, std::to_string(fallback).c_str()));
		Require(value > 0 && value <= 10000, "Invalid material benchmark sample setting");
		return value;
	}

	size_t SpriteWindowCount(size_t instances) {
		static const auto limit = std::strtoull(Environment("FUNKE_TEST_SPRITE_BUFFER_INSTANCES").c_str(), nullptr, 10);
		return instances == 0 ? 0 : limit ? 1 + (instances - 1) / limit : 1;
	}

	double Milliseconds(BenchmarkClock::time_point begin) {
		return std::chrono::duration<double, std::milli>(BenchmarkClock::now() - begin).count();
	}

	void SetTint(uint64_t id, glm::vec4 tint) {
		Material material;
		material.Shader = k_Shader;
		MaterialPropertyValue value;
		value.Type = ShaderPropertyType::Vec4;
		value.Value = tint;
		material.Properties.emplace("tint", value);
		MaterialLibrary::Set(id, material);
	}

	void ClearSamples(const char* name) {
		Profiler::SetModuleEnabled(name, false);
		Profiler::SetModuleEnabled(name, true);
	}

	class MaterialBenchmarkApplication final : public Application {
	public:
		explicit MaterialBenchmarkApplication(std::filesystem::path output) : m_Output(std::move(output)) {}

		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "Funke material benchmark", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			if (Environment("FUNKE_SPRITE_MATRIX") == "1" || Environment("FUNKE_PARALLEL_MATRIX") == "1") {
				config.JobSystemWorkerCount = std::stoi(Environment("FUNKE_SPRITE_WORKERS", "4"));
				config.EnableJobSystem = config.JobSystemWorkerCount > 0;
			}
			return config;
		}

		void Update() override {
			Application::Quit();
			try { Measure(); }
			catch (const std::exception& error) { Error = error.what(); }
		}

		bool Completed = false;
		std::string Error;

	private:
		struct Sample { double Cpu; double Gpu; size_t Draws; size_t Visible; };

		Sample Draw(Renderer2D& renderer, Scene& scene, Framebuffer& target, bool beginFrame = true, float cameraShift = 0) {
			ClearSamples("Renderer2D.Submit");
			ClearSamples("GPU");
			if (beginFrame) renderer.BeginFrame();
			RenderApi::BindFramebuffer(target);
			RenderApi::SetViewport(0, 0, target.GetWidth(), target.GetHeight());
			RenderApi::SetClearColor(Color::Black());
			RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
			renderer.RenderSceneWithVP(scene, glm::orthoRH_ZO(-1.0f + cameraShift, 1.0f + cameraShift, -1.0f, 1.0f, -1.0f, 1.0f),
				AABB({ -1, -1 }, { 1, 1 }));
			const auto* cpu = Profiler::Find("Renderer2D.Submit");
			// A forced tiny buffer splits the three-sprite transparency check into multiple passes.
			const size_t expected = SpriteWindowCount(renderer.GetRenderedInstancesCount());
			Require(cpu && cpu->Count == expected, "Expected one CPU submit sample per sprite window");
			const double cpuMs = cpu->RunningSum;
			RenderApi::BindDefaultFramebuffer();
			// Mapping is legal only after the sprite pass and its query resolve have been submitted.
			renderer.OnAfterPresent();
			double gpuMs = -1;
			if (GpuTimer::IsSupported()) {
				const auto deadline = BenchmarkClock::now() + std::chrono::seconds(10);
				while (true) {
					renderer.EndFrame();
					const auto* gpu = Profiler::Find("GPU");
					if (gpu && gpu->Count == expected) { gpuMs = gpu->RunningSum; break; }
					Require(BenchmarkClock::now() < deadline, "GPU timestamp readback timed out");
					std::this_thread::sleep_for(std::chrono::milliseconds(1));
				}
			}
			return { cpuMs, gpuMs, renderer.GetDrawCallsCount(), renderer.GetRenderedInstancesCount() };
		}

		std::vector<uint8_t> Pixels(Framebuffer& target) {
			std::vector<uint8_t> pixels;
			Require(target.ReadPixelsRGBA8(pixels) && pixels.size() == static_cast<size_t>(target.GetWidth()) * target.GetHeight() * 4,
				"Framebuffer readback failed");
			return pixels;
		}

		void CheckSpriteBundles(Renderer2D& renderer, Framebuffer& target, TextureHandle texture) {
			auto scene = Scene::CreateDetachedScene("Sprite command reuse regression");
			std::vector<Entity> entities;
			SetTint(k_FirstMaterial, { 1, 0, 0, 0.5f });
			SetTint(k_FirstMaterial + 1, { 0, 1, 0, 0.5f });
			for (int i = 0; i < 128; ++i) {
				auto entity = scene->CreateEmptyEntity();
				entity.AddComponent<Transform2DComponent>(Vec2(-0.9f + (i % 16) * 0.12f, -0.84f + (i / 16) * 0.24f), Vec2(0.2f));
				auto& sprite = entity.AddComponent<SpriteRendererComponent>();
				sprite.TextureHandle = texture;
				sprite.Material = k_FirstMaterial + i % 2;
				sprite.SortingOrder = static_cast<short>(i);
				entities.push_back(entity);
			}
			const bool reference = Environment("FUNKE_REFERENCE_SPRITE_SUBMIT") == "1";
			auto capture = [&](const char* name, bool reuse) {
				ClearSamples("Renderer2D.DrawBundle");
				const auto sample = Draw(renderer, *scene, target);
				Require(sample.Visible == 128, "Sprite bundle lost visible instances");
				if (!reference) {
					const auto* cached = Profiler::Find("Renderer2D.DrawBundle");
					if (!cached || cached->Count != 1 || (cached->CurrentValue != 0) != reuse)
						throw std::runtime_error(std::string("Sprite bundle reuse/invalidation mismatch: ") + name);
				}
				auto pixels = Pixels(target);
				SaveImage(pixels, std::string("bundle-") + name + ".ppm", target.GetWidth(), target.GetHeight());
				return pixels;
			};
			capture("cold", false);
			const auto initial = capture("warm", true);
			Require(capture("stable", true) == initial, "Stable sprite bundle changed the image");
			SetTint(k_FirstMaterial, { 0, 0, 1, 0.5f });
			Require(capture("material-edit", true) != initial, "Reused bundle kept stale material values");
			entities[0].GetComponent<Transform2DComponent>().SetPosition({ -0.86f, -0.84f });
			capture("movement", true);
			entities[0].GetComponent<SpriteRendererComponent>().SortingOrder = 127;
			capture("reorder", false);
			capture("reorder-warm", true);
			const uint8_t yellow[] = { 255, 255, 0, 255 };
			const auto otherId = TextureManager::CreateRuntimeTexture(1, 1, yellow, Filter::Point);
			const auto other = TextureManager::LoadTextureByUUID(otherId);
			entities[64].GetComponent<SpriteRendererComponent>().TextureHandle = other;
			capture("texture", false);
			capture("texture-warm", true);
			const auto shaderPath = Path::ToUtf8(m_Output / "probe.wgsl");
			std::string source = k_ShaderSource;
			source.replace(source.find("material.tint"), std::string("material.tint").size(), "vec4<f32>(1.0, 0.0, 1.0, 0.5)");
			Require(File::WriteAllText(shaderPath, source), "Cannot replace bundle shader");
			CustomShaderLibrary::Invalidate(k_Shader);
			capture("shader", false);
			capture("shader-warm", true);
			Require(File::WriteAllText(shaderPath, k_ShaderSource), "Cannot restore bundle shader");
			CustomShaderLibrary::Invalidate(k_Shader);
			capture("shader-restored", false);
			capture("shader-restored-warm", true);
			TextureManager::DestroyRuntimeTexture(otherId);
			capture("texture-destroyed", false);
			capture("texture-destroyed-warm", true);
			Require(target.Recreate(640, 360), "Cannot resize sprite bundle target");
			capture("resized", true);
			Require(target.Recreate(k_Width, k_Height), "Cannot restore sprite bundle target");
			capture("size-restored", true);
			RenderApi::SetPolygonMode(PolygonMode::Wireframe);
			capture("wireframe", false);
			RenderApi::SetPolygonMode(PolygonMode::Filled);
			capture("filled", false);
			capture("filled-warm", true);
			Renderer2D::ClearSceneCache(scene.get());
			capture("scene-reset", false);
			Framebuffer secondTarget(640, 360);
			for (int frame = 0; frame < 3; ++frame) {
				Draw(renderer, *scene, target);
				Draw(renderer, *scene, secondTarget, false, 0.15f);
			}
			if (!reference) {
				const auto* cached = Profiler::Find("Renderer2D.DrawBundle");
				Require(cached && cached->CurrentValue == 1, "Alternating views did not reuse sprite commands");
			}
			SaveImage(Pixels(target), "bundle-view-one.ppm");
			SaveImage(Pixels(secondTarget), "bundle-view-two.ppm", 640, 360);
		}

		void SaveImage(const std::vector<uint8_t>& pixels, const std::string& name, int width = k_Width, int height = k_Height) {
			std::ofstream image(m_Output / name, std::ios::binary);
			image << "P6\n" << width << " " << height << "\n255\n";
			for (size_t i = 0; i < pixels.size(); i += 4) image.write(reinterpret_cast<const char*>(pixels.data() + i), 3);
			Require(image.good(), "Cannot save benchmark image");
		}

		void CheckTransparency(Renderer2D& renderer, Framebuffer& target, TextureHandle texture) {
			auto scene = Scene::CreateDetachedScene("Material transparency regression");
			SetTint(k_FirstMaterial, { 1, 0, 0, 0.5f });
			SetTint(k_FirstMaterial + 1, { 0, 1, 0, 0.5f });
			for (int i = 0; i < 3; ++i) {
				Entity entity = scene->CreateEmptyEntity();
				entity.AddComponent<Transform2DComponent>();
				auto& sprite = entity.AddComponent<SpriteRendererComponent>();
				sprite.TextureHandle = texture;
				sprite.SortingLayer = i == 2 ? 1 : 0;
				sprite.SortingOrder = static_cast<short>(i == 2 ? -10 : i);
				sprite.Material = k_FirstMaterial + (i == 1 ? 1 : 0);
			}
			auto sample = Draw(renderer, *scene, target);
			Require(sample.Draws == 3 && sample.Visible == 3, "Transparent A/B/A material runs were merged or culled");
			auto pixels = Pixels(target);
			const size_t center = (k_Height / 2 * k_Width + k_Width / 2) * 4;
			Require(std::abs(int(pixels[center]) - 159) <= 2 && std::abs(int(pixels[center + 1]) - 64) <= 2,
				"Transparent sorting layer/order or distinct material properties were lost");
			SaveImage(pixels, "transparency.ppm");
			SetTint(k_FirstMaterial, { 0, 0, 1, 0.5f });
			Draw(renderer, *scene, target);
			pixels = Pixels(target);
			Require(pixels[center] <= 2 && std::abs(int(pixels[center + 2]) - 159) <= 2,
				"Material mutation did not reach both shared references");
			if (Environment("FUNKE_SPRITE_LIFECYCLE") == "1") {
				const auto shaderPath = Path::ToUtf8(m_Output / "probe.wgsl");
				std::string source = k_ShaderSource;
				const auto tint = source.find("material.tint");
				Require(tint != std::string::npos, "Missing shader edit location");
				source.replace(tint, std::string("material.tint").size(), "vec4<f32>(1.0, 1.0, 0.0, 0.5)");
				Require(File::WriteAllText(shaderPath, source), "Cannot edit test shader");
				CustomShaderLibrary::Invalidate(k_Shader);
				Draw(renderer, *scene, target);
				pixels = Pixels(target);
				Require(std::abs(int(pixels[center]) - 223) <= 3 && std::abs(int(pixels[center + 1]) - 223) <= 3,
					"Shader replacement kept stale material bindings");
				std::string invalid = source;
				for (int i = 0; i < 7; ++i) invalid += "\n// @property texture image" + std::to_string(i) + " = white\n";
				Require(File::WriteAllText(shaderPath, invalid), "Cannot write over-budget shader");
				CustomShaderLibrary::Invalidate(k_Shader);
				Draw(renderer, *scene, target);
				Require(Pixels(target) == pixels, "Over-budget hot reload discarded the last working shader");
				const auto diagnostics = CustomShaderLibrary::GetDiagnostics(k_Shader);
				Require(std::any_of(diagnostics.begin(), diagnostics.end(), [](const auto& diagnostic) {
					return diagnostic.IsError && diagnostic.Message.find("image6") != std::string::npos;
				}), "Seventh texture has no named diagnostic");
				Require(File::WriteAllText(shaderPath, k_ShaderSource), "Cannot restore test shader");
				CustomShaderLibrary::Invalidate(k_Shader);
				Draw(renderer, *scene, target);
				Require(std::abs(int(Pixels(target)[center + 2]) - 159) <= 2, "Restored shader did not reach shared materials");
			}
			Renderer2D::ClearSceneCache(scene.get());
		}

		void MeasureSpriteMatrix(Renderer2D& renderer, Framebuffer& target, TextureHandle texture) {
			Require(JobSystem::GetWorkerCount() == std::stoi(Environment("FUNKE_SPRITE_WORKERS", "4")),
				"Sprite matrix worker configuration was not applied");
			Framebuffer secondTarget(k_Width, k_Height);
			Require(secondTarget.IsValid(), "No second view framebuffer");
			constexpr std::array scopes{ "Renderer2D.Collect", "Renderer2D.Sort", "Renderer2D.Upload", "Renderer2D.Submit" };
			constexpr std::array uploadScopes{ "Renderer2D.UploadSetup", "Renderer2D.Encode",
				"Renderer2D.WriteBuffer", "Renderer2D.UploadBytes" };
			for (const auto* scope : scopes) Profiler::Register(scope);
			for (const auto* scope : uploadScopes) Profiler::Register(scope);
			Profiler::SetTrackingSpan(128);
			const int warmups = Setting("FUNKE_BATCH_WARMUPS", 20);
			const int samples = Setting("FUNKE_BATCH_SAMPLES", 60);
			const int repeats = Setting("FUNKE_BATCH_REPEATS", 3);
			struct Workload { int Entities; int VisiblePercent; int Order; bool Static; int Scenes; int Views; };
			std::vector<Workload> matrix;
			for (int count : { 100, 2048, 4095, 4096, 4097, 8192 })
				for (int visible : { 0, 10, 100 }) for (int order : { 0, 1, 2 }) for (bool isStatic : { false, true })
					matrix.push_back({ count, visible, order, isStatic, 1, 1 });
			for (int scenes : { 1, 4, 16 }) for (int views : { 1, 2 })
				matrix.push_back({ 8192, 100, 2, false, scenes, views });
			const auto requestedCase = Environment("FUNKE_SPRITE_CASE");
			Require(requestedCase.find_first_not_of("0123456789") == std::string::npos, "Invalid sprite matrix case");
			const size_t selected = requestedCase.empty() ? matrix.size() : std::stoul(requestedCase);
			Require(requestedCase.empty() || selected < matrix.size(), "Invalid sprite matrix case");
#ifdef FNK_PLATFORM_WINDOWS
			DispatchTrace dispatch;
			FramePriorityPacing pacing;
			const auto scheduling = Environment("FUNKE_SPRITE_FOREGROUND");
			Require(scheduling.empty() || scheduling == "0" || scheduling == "1" || scheduling == "paced" || scheduling == "alternate",
				"Invalid sprite scheduling mode");
#endif
			std::ofstream raw(m_Output / "sprite-matrix.csv");
			raw.imbue(std::locale::classic());
			raw << "case,repeat,sample,entities,visible,order,is_static,scenes,views,cpu_render_ms,collect_ms,sort_ms,upload_ms,submit_ms,collect_calls,sort_calls,upload_calls,submit_calls,draw_calls,setup_ms,encode_ms,write_ms,upload_bytes,render_thread_cycles,process_page_faults,render_thread_switches,render_wait_reason_mask,sample_wall_ms,thread_priority,sample_start_ns\n" << std::setprecision(10);
			SetTint(k_FirstMaterial, { 0.25f, 0.75f, 0.5f, 1 });
			for (int repeat = 0; repeat < repeats; ++repeat) for (size_t index = 0; index < matrix.size(); ++index) {
				const size_t caseIndex = (index + repeat * 43) % matrix.size();
				if (selected != matrix.size() && selected != caseIndex) continue;
				const auto& work = matrix[caseIndex];
				std::vector<std::unique_ptr<Scene>> scenes;
				for (int i = 0; i < work.Scenes; ++i) scenes.push_back(Scene::CreateDetachedScene("Sprite matrix " + std::to_string(i)));
				const int visible = work.Entities * work.VisiblePercent / 100;
				for (int i = 0; i < work.Entities; ++i) {
					Entity entity = scenes[i % work.Scenes]->CreateEmptyEntity();
					entity.AddComponent<Transform2DComponent>(Vec2(i < visible ? -0.9921875f + (i % 128) / 64.0f : 3.0f,
						-0.984375f + (i / 128) / 32.0f), Vec2(0.010f, 0.020f));
					auto& sprite = entity.AddComponent<SpriteRendererComponent>();
					sprite.TextureHandle = texture;
					sprite.Material = k_FirstMaterial;
					sprite.SortingOrder = static_cast<short>((work.Order == 0 ? i : work.Order == 1 ? work.Entities - i - 1
						: (i * 4051) % work.Entities) - work.Entities / 2);
					if (work.Static) entity.AddComponent<StaticTag>();
				}
				const auto draw = [&](int sample) {
					const auto sampleStart = BenchmarkClock::now();
#ifdef FNK_PLATFORM_WINDOWS
					// Match RunFrame's scope through presentation. Alternate ABBA within
					// one process so changing background load affects both settings.
					const bool foreground = scheduling == "1" || scheduling == "paced"
						|| (scheduling == "alternate" && (sample % 4 == 1 || sample % 4 == 2));
					const int initialPriority = GetThreadPriority(GetCurrentThread());
					std::optional<ScopedFramePriority> priority(std::in_place, foreground,
						scheduling == "paced" ? &pacing : nullptr);
					const int threadPriority = GetThreadPriority(GetCurrentThread());
#endif
					for (const auto* scope : scopes) ClearSamples(scope);
					for (const auto* scope : uploadScopes) ClearSamples(scope);
					renderer.BeginFrame();
					double cpu = 0;
#ifdef FNK_PLATFORM_WINDOWS
					uint64_t renderCycles = 0;
					DWORD faults = 0;
					bool cyclesValid = true, faultsValid = true, dispatchValid = true;
					DWORD switches = 0;
					DWORD64 reasons = 0;
#endif
					for (int view = 0; view < work.Views; ++view) {
						RenderApi::BindFramebuffer(view == 0 ? target : secondTarget);
						RenderApi::SetViewport(0, 0, k_Width, k_Height);
						RenderApi::SetClearColor(Color::Black());
						RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
						// Wall time includes descheduling. Compare it with cycles on the
						// calling thread only. Page faults cover the whole process.
#ifdef FNK_PLATFORM_WINDOWS
						PROCESS_MEMORY_COUNTERS before{}, after{};
						faultsValid &= K32GetProcessMemoryInfo(GetCurrentProcess(), &before, sizeof(before)) != FALSE;
						PERFORMANCE_DATA startDispatch{}, endDispatch{};
						dispatchValid &= dispatch.Read(startDispatch);
						ULONG64 firstCycle = 0, lastCycle = 0;
						cyclesValid &= QueryThreadCycleTime(GetCurrentThread(), &firstCycle) != FALSE;
#endif
						const auto begin = BenchmarkClock::now();
						renderer.RenderScenesWithVP([&](const auto& render) { for (const auto& scene : scenes) render(*scene); },
							glm::orthoRH_ZO(-1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f), AABB({ -1, -1 }, { 1, 1 }));
						cpu += Milliseconds(begin);
#ifdef FNK_PLATFORM_WINDOWS
						cyclesValid &= QueryThreadCycleTime(GetCurrentThread(), &lastCycle) != FALSE;
						dispatchValid &= dispatch.Read(endDispatch);
						// Switch counts accumulate, but reading the wait mask clears it.
						switches += endDispatch.ContextSwitchCount - startDispatch.ContextSwitchCount;
						reasons |= endDispatch.WaitReasonBitMap;
						faultsValid &= K32GetProcessMemoryInfo(GetCurrentProcess(), &after, sizeof(after)) != FALSE;
						renderCycles += lastCycle - firstCycle;
						faults += after.PageFaultCount - before.PageFaultCount;
#endif
						Require(renderer.GetRenderedInstancesCount() == static_cast<size_t>(visible), "Sprite matrix visible count changed");
					}
					RenderApi::BindDefaultFramebuffer();
					renderer.OnAfterPresent();
					const auto pixels = Pixels(target);
					if (work.Views == 2) Require(Pixels(secondTarget) == pixels, "Equal views disagree after target switching");
					renderer.EndFrame();
#ifdef FNK_PLATFORM_WINDOWS
					priority.reset();
					Require(GetThreadPriority(GetCurrentThread()) == initialPriority, "Frame priority was not restored");
#endif
					const double sampleWall = Milliseconds(sampleStart);
					const auto* collect = Profiler::Find(scopes[0]);
					Require(collect && collect->Count == static_cast<size_t>(work.Scenes * work.Views), "Missing scene/view collect samples");
					Require(renderer.GetDrawCallsCount() == static_cast<size_t>(visible == 0 ? 0 : work.Scenes * work.Views), "Missing sprite matrix draw calls");
					if (sample >= 0) {
						raw << caseIndex << ',' << repeat << ',' << sample << ',' << work.Entities << ',' << visible << ','
							<< work.Order << ',' << work.Static << ',' << work.Scenes << ',' << work.Views << ',' << cpu;
						for (const auto* scope : scopes) raw << ',' << Profiler::Find(scope)->RunningSum;
						for (const auto* scope : scopes) raw << ',' << Profiler::Find(scope)->Count;
						raw << ',' << renderer.GetDrawCallsCount();
						for (const auto* scope : uploadScopes) raw << ',' << Profiler::Find(scope)->RunningSum;
#ifdef FNK_PLATFORM_WINDOWS
						raw << ',';
						if (cyclesValid) raw << renderCycles;
						raw << ',';
						if (faultsValid) raw << faults;
						raw << ',';
						if (dispatchValid) raw << switches;
						raw << ',';
						if (dispatchValid) raw << reasons;
#else
						raw << ",,,,";
#endif
						raw << ',' << sampleWall << ',';
#ifdef FNK_PLATFORM_WINDOWS
						raw << threadPriority;
#endif
						raw << ',' << std::chrono::duration_cast<std::chrono::nanoseconds>(sampleStart.time_since_epoch()).count() << '\n';
					}
					if (sample == -1) {
						SaveImage(pixels, "sprite-" + std::to_string(caseIndex) + "-r" + std::to_string(repeat) + ".ppm");
						for (int i = 0; i < work.Entities; ++i) {
							const size_t offset = (static_cast<size_t>((63 - i / 128 + 0.5) * k_Height / 64) * k_Width
								+ static_cast<size_t>((i % 128 + 0.5) * k_Width / 128)) * 4;
							Require(i < visible ? pixels[offset + 1] >= 189 && pixels[offset + 1] <= 193 : pixels[offset + 1] == 0,
								"Sprite matrix image disagrees with visibility reference");
						}
					}
				};
				for (int i = 0; i < warmups; ++i) draw(-i - 2);
				draw(-1);
				for (int i = 0; i < samples; ++i) draw(i);
				for (const auto& scene : scenes) Renderer2D::ClearSceneCache(scene.get());
			}
			Require(raw.good(), "Cannot write sprite matrix samples");
			std::ofstream marker(m_Output / "sprite-matrix.complete.txt");
			marker << Engine::GetVersionLong() << '\n' << RenderApi::GetVersionString() << '\n' << RenderApi::GetRendererString() << '\n';
			marker << JobSystem::GetWorkerCount() << '\n';
#ifdef _MSC_FULL_VER
			marker << "MSVC " << _MSC_FULL_VER << '\n';
#elif defined(__VERSION__)
			marker << __VERSION__ << '\n';
#else
			marker << "unknown\n";
#endif
			Require(marker.good(), "Cannot write sprite matrix completion marker");
		}

		void CheckSpriteLifecycle(Renderer2D& renderer, Framebuffer& target, TextureHandle texture) {
			const auto render = [&](Scene& scene, size_t expected, float halfExtent = 1.0f) {
				renderer.BeginFrame();
				RenderApi::BindFramebuffer(target);
				RenderApi::SetViewport(0, 0, k_Width, k_Height);
				RenderApi::SetClearColor(Color::Black());
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.RenderSceneWithVP(scene, glm::orthoRH_ZO(-halfExtent, halfExtent, -halfExtent, halfExtent, -1.0f, 1.0f),
					AABB({ -halfExtent, -halfExtent }, { halfExtent, halfExtent }));
				Require(renderer.GetRenderedInstancesCount() == expected, "Sprite lifecycle changed the visible set");
				RenderApi::BindDefaultFramebuffer();
				renderer.OnAfterPresent();
				auto pixels = Pixels(target);
				renderer.EndFrame();
				return pixels;
			};
			SetTint(k_FirstMaterial, { 1, 1, 1, 1 });
			const size_t center = (k_Height / 2 * k_Width + k_Width / 2) * 4;
			{
				auto rear = Scene::CreateDetachedScene("Earlier sprite");
				auto empty = Scene::CreateDetachedScene("Empty scene");
				auto front = Scene::CreateDetachedScene("Later sprite");
				const auto addSprite = [&](Scene& scene, Color color, short order) {
					auto entity = scene.CreateEmptyEntity();
					entity.AddComponent<Transform2DComponent>();
					auto& sprite = entity.AddComponent<SpriteRendererComponent>();
					sprite.TextureHandle = texture;
					sprite.Color = color;
					sprite.SortingOrder = order;
				};
				addSprite(*rear, Color(1, 0, 0, 1), 100);
				addSprite(*front, Color(0, 1, 0, 1), -100);
				const auto checkPasses = [&](size_t expected) {
					ClearSamples("Renderer2D.Submit");
					renderer.BeginFrame();
					RenderApi::BindFramebuffer(target);
					RenderApi::SetViewport(0, 0, k_Width, k_Height);
					RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
					renderer.RenderScenesWithVP([&](const auto& draw) { draw(*rear); draw(*empty); draw(*front); },
						glm::orthoRH_ZO(-1.0f, 1.0f, -1.0f, 1.0f, -1.0f, 1.0f), AABB({ -1, -1 }, { 1, 1 }));
					RenderApi::BindDefaultFramebuffer();
					renderer.OnAfterPresent();
					const auto image = Pixels(target);
					renderer.EndFrame();
					Require(image[center] == 0 && image[center + 1] == 255, "Scene-local sort order crossed a scene boundary");
					Require(renderer.GetDrawCallsCount() == 2, "Scene draw ranges changed");
					Require(Profiler::Find("Renderer2D.Submit")->Count == expected, "Unexpected scene pass count");
				};
				checkPasses(SpriteWindowCount(2));
				auto text = empty->CreateEmptyEntity();
				text.AddComponent<Transform2DComponent>();
				text.AddComponent<TextRendererComponent>().Text.clear();
				checkPasses(2);
			}
			for (float halfExtent : { 1.0f, 10000.0f }) {
				auto scene = Scene::CreateDetachedScene("Oversized sprite and static grid viewport");
				auto entity = scene->CreateEmptyEntity();
				entity.AddComponent<Transform2DComponent>(Vec2(0), Vec2(100000));
				auto& sprite = entity.AddComponent<SpriteRendererComponent>();
				sprite.TextureHandle = texture;
				sprite.Material = k_FirstMaterial;
				const auto dynamicPixels = render(*scene, 1, halfExtent);
				Require(dynamicPixels[center] == 255, "Oversized sprite did not cover the viewport");
				entity.AddComponent<StaticTag>();
				Require(render(*scene, 1, halfExtent) == dynamicPixels, "Static grid fallback changed a large sprite or viewport");
			}
			for (int count : { 4095, 4097 }) {
				auto scene = Scene::CreateDetachedScene("Transparent sort boundary");
				struct Reference { int Layer; int Order; glm::vec4 Color; };
				std::vector<Reference> reference;
				std::vector<Entity> entities;
				for (int i = 0; i < count; ++i) {
					auto entity = scene->CreateEmptyEntity();
					entity.AddComponent<Transform2DComponent>(Vec2(0, 0), Vec2(0.05f, 0.05f));
					auto& sprite = entity.AddComponent<SpriteRendererComponent>();
					sprite.TextureHandle = texture;
					sprite.Material = k_FirstMaterial;
					sprite.SortingLayer = i % 3;
					sprite.SortingOrder = static_cast<short>((i * 4051) % count - count / 2);
					sprite.Color = Color((i % 5) / 4.0f, (i % 7) / 6.0f, (i % 11) / 10.0f, 0.5f);
					reference.push_back({ sprite.SortingLayer, sprite.SortingOrder,
						{ sprite.Color.r, sprite.Color.g, sprite.Color.b, sprite.Color.a } });
					entities.push_back(entity);
				}
				std::stable_sort(reference.begin(), reference.end(), [](const auto& a, const auto& b) {
					return a.Layer != b.Layer ? a.Layer < b.Layer : a.Order < b.Order;
				});
				glm::vec3 expected(0);
				for (const auto& item : reference) expected = glm::vec3(item.Color) * item.Color.a + expected * (1 - item.Color.a);
				const auto dynamicPixels = render(*scene, count);
				for (size_t channel = 0; channel < 3; ++channel)
					Require(std::abs(int(dynamicPixels[center + channel]) - int(std::round(expected[channel] * 255))) <= 3,
						"Transparent radix/std sort disagrees with independent painter reference");
				for (auto entity : entities) entity.AddComponent<StaticTag>();
				Require(render(*scene, count) == dynamicPixels, "Static tagging changed transparent ordering");
				SaveImage(dynamicPixels, "sort-boundary-" + std::to_string(count) + ".ppm");
			}
			for (int cycle = 0; cycle < 3; ++cycle) {
				auto scene = Scene::CreateDetachedScene("Sprite cache lifecycle");
				auto entity = scene->CreateEmptyEntity();
				entity.AddComponent<Transform2DComponent>();
				auto& sprite = entity.AddComponent<SpriteRendererComponent>();
				sprite.TextureHandle = texture;
				sprite.Material = k_FirstMaterial;
				const auto initial = render(*scene, 1);
				constexpr auto bytes = "Renderer2D.UploadBytes";
				ClearSamples(bytes);
				Require(render(*scene, 1) == initial, "An unchanged sprite lost its vertex data");
				Require(Profiler::Find(bytes)->Count == 1 && Profiler::Find(bytes)->CurrentValue == 0,
					"An identical sprite window was uploaded again");
				sprite.Color = Color(0, 1, 0, 1);
				const auto changed = render(*scene, 1);
				Require(changed[center] == 0 && changed[center + 1] == 255 && Profiler::Find(bytes)->CurrentValue > 0,
					"Changed vertex colors reused a stale upload");
				sprite.Color = Color(1, 1, 1, 1);
				Require(render(*scene, 1) == initial, "Restoring the original sprite reused the changed window");
				entity.AddComponent<StaticTag>();
				Require(render(*scene, 1) == initial, "Static tag changed sprite image");
				entity.GetComponent<Transform2DComponent>().SetPosition({ 4, 0 });
				TransformHierarchySystem::Propagate(*scene);
				Require(render(*scene, 0)[center] == 0, "Moved static sprite remained visible");
				entity.GetComponent<Transform2DComponent>().SetPosition({ 0, 0 });
				TransformHierarchySystem::Propagate(*scene);
				Require(render(*scene, 1) == initial, "Returning static sprite did not invalidate grid");
				entity.AddComponent<DisabledTag>();
				Require(render(*scene, 0)[center] == 0, "Disabled sprite remained visible");
				entity.RemoveComponent<DisabledTag>();
				entity.RemoveComponent<StaticTag>();
				Require(render(*scene, 1) == initial, "Removing tags lost a sprite");
				scene->DestroyEntity(entity);
				Require(render(*scene, 0)[center] == 0, "Destroyed sprite survived cache cleanup");
			}
			{
				const uint8_t strip[] = { 255, 0, 0, 255, 0, 0, 255, 255 };
				const auto id = TextureManager::CreateRuntimeTexture(2, 1, strip, Filter::Point);
				const auto handle = TextureManager::LoadTextureByUUID(id);
				auto scene = Scene::CreateDetachedScene("Sampler mutation");
				auto entity = scene->CreateEmptyEntity();
				entity.AddComponent<Transform2DComponent>();
				auto& sprite = entity.AddComponent<SpriteRendererComponent>();
				sprite.TextureHandle = handle;
				sprite.Material = k_FirstMaterial;
				const auto point = render(*scene, 1);
				TextureManager::GetTexture(handle)->SetFilter(Filter::Bilinear);
				const auto linear = render(*scene, 1);
				Require(point[center] < 3 && point[center + 2] > 252, "Point texture reference is incorrect");
				Require(linear[center] > 100 && linear[center + 2] > 100, "Changed sampler reused stale point bindings");
				sprite.TextureHandle = texture;
				Require(render(*scene, 1)[center] > 252, "Texture replacement reused stale bindings");
				TextureManager::DestroyRuntimeTexture(id);
			}
			std::ofstream marker(m_Output / "sprite-lifecycle.complete.txt");
			marker << "sort-boundaries=4095,4097; static-dynamic-images=equal; lifecycle-cycles=3; oversized-sprite=100000; viewport-half-extent=1,10000\n";
			Require(marker.good(), "Cannot write lifecycle evidence");
		}

		void MeasureSkinning() {
			constexpr uint64_t modelId = k_Shader + 2000;
			const auto modelPath = Environment("FUNKE_SKINNING_MODEL");
			Require(std::filesystem::is_regular_file(modelPath), "Missing skinning model fixture");
			AssetRegistry::RegisterBuiltInAsset(modelPath, modelId, AssetKind::Mesh);
			const auto* asset = MeshLibrary::Get(modelId);
			Require(asset && asset->Skin && !asset->Skin->Clips.empty(), "Model must have vertices, bones and animation");
			const auto& skin = *asset->Skin;
			Require(!skin.BindVertices.empty() && !skin.Joints.empty(), "Empty model workload");
			const glm::vec3 extent = asset->BoundsMax - asset->BoundsMin;
			const float scale = 0.8f / std::max({ extent.x, extent.y, extent.z });
			const glm::vec3 center = (asset->BoundsMin + asset->BoundsMax) * 0.5f;
			const bool cpu = Environment("FUNKE_REFERENCE_CPU_SKINNING") == "1";
			Profiler::SetBackgroundTracking(true);
			Profiler::SetSamplingHz(0);
			for (const char* scope : { "Renderer3D.SkinningPose", "Renderer3D.SkinningFallback" }) Profiler::Register(scope);
			Renderer3D renderer;
			Require(renderer.Initialize(), "Renderer3D initialization failed");
			struct Cleanup {
				Renderer3D& Renderer;
				~Cleanup() { RenderApi::BindDefaultFramebuffer(); Renderer.Shutdown(); }
			} cleanup{ renderer };
			renderer.SetSkipBeginFrameRender(true);
			GraphicsSettings settings;
			settings.ShadowQuality = ShadowQualityLevel::Off;
			settings.ToneMapping = ToneMappingMode::None;
			renderer.SetGraphicsSettings(settings);
			Framebuffer target(k_Width, k_Height);
			Require(target.IsValid(), "No skinning framebuffer");
			Camera3DView view;
			view.Position = { 0, 0, 30 };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0), glm::vec3(0, 1, 0));
			view.Projection = glm::orthoRH_ZO(-6.0f, 6.0f, -6.0f, 6.0f, 0.1f, 80.0f);
			std::ofstream raw(m_Output / "skinning.samples.csv");
			raw.imbue(std::locale::classic());
			raw << std::setprecision(10) << "entities,mode,repeat,sample,cpu_ms,draws,visible,pose_updates,cpu_fallbacks\n";
			const int samples = Setting("FUNKE_BATCH_SAMPLES", 30);
			for (int count : { 1, 10, 100 }) {
				for (int mode = 0; mode < 3; ++mode) {
					auto scene = Scene::CreateDetachedScene("Skinning comparison");
					for (int i = 0; i < count; ++i) {
						auto entity = scene->CreateEmptyEntity();
						auto& transform = entity.AddComponent<Transform3DComponent>();
						transform.Scale = glm::vec3(scale);
						transform.Position = glm::vec3(-4.5f + float(i % 10), -4.5f + float(i / 10), 0) - center * scale;
						if (mode == 0) {
							auto& mesh = entity.AddComponent<MeshRendererComponent>();
							mesh.CustomMesh = modelId;
							mesh.Lit = false;
							mesh.CastShadows = false;
						} else {
							auto& mesh = entity.AddComponent<SkinnedMeshRendererComponent>();
							mesh.Model = modelId;
							mesh.Lit = false;
							mesh.CastShadows = false;
							mesh.Time = 0.125f;
						}
					}
					for (int repeat = 0; repeat < 3; ++repeat) {
						std::vector<uint8_t> pixels;
						for (int sample = -5; sample < samples; ++sample) {
							if (mode == 1) for (auto entity : scene->GetRegistry().view<SkinnedMeshRendererComponent>())
								scene->GetRegistry().get<SkinnedMeshRendererComponent>(entity).Time = (float(sample + 5) + 1.0f) * 0.01f;
							renderer.BeginFrame();
							RenderApi::BindFramebuffer(target);
							RenderApi::SetViewport(0, 0, k_Width, k_Height);
							RenderApi::SetClearColor(Color::Black());
							RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
							ClearSamples("Renderer3D.SkinningPose");
							ClearSamples("Renderer3D.SkinningFallback");
							const auto begin = BenchmarkClock::now();
							renderer.RenderScene(*scene, view);
							const double milliseconds = Milliseconds(begin);
							RenderApi::BindDefaultFramebuffer();
							pixels = Pixels(target);
							Require(renderer.GetRenderedMeshCount() == uint32_t(count), "Missing visible model instance");
							const auto* poses = Profiler::Find("Renderer3D.SkinningPose");
							const auto* fallbacks = Profiler::Find("Renderer3D.SkinningFallback");
							Require(poses && fallbacks, "Skinning counters unavailable");
							if (sample >= 0) {
								Require(poses->Count == (mode == 1 ? count : 0), "Unchanged poses were recomputed or animated poses skipped");
								Require(fallbacks->Count == (mode == 1 && cpu ? count : 0), "Unexpected skinning backend or redundant fallback");
								raw << count << ',' << mode << ',' << repeat << ',' << sample << ',' << milliseconds << ','
									<< renderer.GetDrawCallsCount() << ',' << renderer.GetRenderedMeshCount() << ',' << poses->Count << ',' << fallbacks->Count << '\n';
							}
						}
						size_t litPixels = 0;
						for (size_t i = 0; i < pixels.size(); i += 4) if (pixels[i] > 8 || pixels[i + 1] > 8 || pixels[i + 2] > 8) ++litPixels;
						Require(litPixels >= size_t(count) * 4, "Rendered model workload is blank");
						SaveImage(pixels, "skinning-" + std::to_string(count) + "-" + std::to_string(mode) + "-" + std::to_string(repeat) + ".ppm");
					}
				}
			}
			Require(raw.good(), "Cannot write skinning samples");
			std::ofstream metadata(m_Output / "skinning.complete.txt");
			metadata << "vertices=" << skin.BindVertices.size() << "; bones=" << skin.Joints.size() << "; cpu=" << cpu
				<< "; samples=" << samples << "; modes=static,animated,unchanged; scope=RenderScene CPU only; readback excluded\n";
			Require(metadata.good(), "Cannot write skinning completion");
		}

		void MeasureParallelWork() {
			Profiler::SetBackgroundTracking(false);
			const bool extended = Environment("FUNKE_PARALLEL_EXTENDED") == "1";
			const int samples = Setting("FUNKE_BATCH_SAMPLES", 60);
			std::ofstream raw(m_Output / "parallel.samples.csv");
			raw << std::setprecision(12) << "case,count,sample,cpu_ms,workers\n";
			std::ofstream states(m_Output / "particles.state.txt");
			states << std::setprecision(17);
			auto measure = [&](const std::string& name, int count, auto&& run) {
				for (int sample = -10; sample < samples; ++sample) {
					const auto begin = BenchmarkClock::now();
					run();
					const double ms = Milliseconds(begin);
					if (sample >= 0) raw << name << ',' << count << ',' << sample << ',' << ms << ',' << JobSystem::GetWorkerCount() << '\n';
				}
			};
			for (int count : (extended ? std::vector<int>{} : std::vector<int>{ 1000, 10000, 100000 })) {
				for (bool modules : { false, true }) {
					Random::SetSeed(1234);
					ParticleSystem2DComponent p2;
					p2.RenderingSettings.MaxParticles = count;
					p2.ParticleSettings.LifeTime = 1000;
					p2.ParticleSettings.UseGravity = true;
					p2.ParticleSettings.ScaleOverLifetime.Enabled = modules;
					p2.ParticleSettings.ColorOverLifetime.Enabled = modules;
					p2.Play(); p2.Emit(count); p2.Stop();
					const auto suffix = modules ? "-curves" : "-simple";
					measure(std::string("particles2d") + suffix, count, [&] { p2.PreviewUpdate(1.0f / 120.0f); });
					Require(p2.GetParticles().size() == size_t(count), "2D particle count changed");
					for (const auto& p : p2.GetParticles()) states << p.Transform.Position.x << ',' << p.Transform.Position.y << ',' << p.LifeTime << ',' << p.Transform.Scale.x << ',' << p.Color.a << '\n';
					Random::SetSeed(1234);
					ParticleSystem3DComponent p3;
					p3.MaxParticles = count; p3.LifeTime = 1000; p3.UseGravity = true;
					p3.ScaleOverLifetimeEnabled = modules; p3.ColorOverLifetimeEnabled = modules;
					p3.Play(); p3.Emit(count); p3.Stop();
					measure(std::string("particles3d") + suffix, count, [&] { p3.Simulate(1.0f / 120.0f, glm::mat4(1), ParticleQualityLevel::High); });
					Require(p3.GetParticleCount() == size_t(count), "3D particle count changed");
					for (const auto& p : p3.GetParticles()) states << p.Position.x << ',' << p.Position.y << ',' << p.Position.z << ',' << p.LifeTime << ',' << p.Size << ',' << p.Color.a << '\n';
				}
			}
			constexpr uint64_t modelId = k_Shader + 2000;
			AssetRegistry::RegisterBuiltInAsset(Environment("FUNKE_SKINNING_MODEL"), modelId, AssetKind::Mesh);
			const auto* asset = MeshLibrary::Get(modelId);
			Require(asset && asset->Skin && !asset->Skin->Clips.empty(), "Missing animated model");
			const glm::vec3 extent = asset->BoundsMax - asset->BoundsMin;
			const float modelScale = 0.7f / std::max({ extent.x, extent.y, extent.z });
			const glm::vec3 center = (asset->BoundsMin + asset->BoundsMax) * 0.5f;
			Renderer3D renderer;
			Require(renderer.Initialize(), "No 3D renderer");
			struct Cleanup { Renderer3D& Renderer; ~Cleanup() { RenderApi::BindDefaultFramebuffer(); Renderer.Shutdown(); } } cleanup{ renderer };
			renderer.SetSkipBeginFrameRender(true);
			GraphicsSettings settings;
			settings.ShadowQuality = ShadowQualityLevel::Off;
			settings.ToneMapping = ToneMappingMode::None;
			renderer.SetGraphicsSettings(settings);
			Framebuffer target(k_Width, k_Height);
			Camera3DView view;
			view.Position = { 0, 0, 30 };
			view.View = glm::lookAtRH(view.Position, glm::vec3(0), glm::vec3(0, 1, 0));
			for (int mode : (extended ? std::vector<int>{ 3, 4 } : std::vector<int>{ 0, 1, 2 })) {
				const bool animated = mode == 1 || mode == 2;
				const auto counts = mode == 3 ? std::vector<int>{ 50000 } : mode == 4 ? std::vector<int>{ 10000 }
					: animated ? std::vector<int>{ 1, 32, 256 } : std::vector<int>{ 100, 1000, 10000 };
				for (int count : counts) {
					auto scene = Scene::CreateDetachedScene("Parallel render work");
					EntityHandle parent = entt::null;
					if (mode == 4) for (int depth = 0; depth < 8; ++depth) {
						auto node = scene->CreateEmptyEntity();
						node.AddComponent<Transform3DComponent>().Position = { 0.01f, 0.01f, 0.0f };
						node.AddComponent<HierarchyComponent>().Parent = parent;
						if (parent != entt::null) scene->GetRegistry().get<HierarchyComponent>(parent).Children.push_back(node.GetHandle());
						parent = node.GetHandle();
					}
					const int side = static_cast<int>(std::ceil(std::sqrt(float(count))));
					const float half = float(side) * 0.55f;
					view.Projection = glm::orthoRH_ZO(-half, half, -half, half, 0.1f, 80.0f);
					for (int i = 0; i < count; ++i) {
						auto entity = scene->CreateEmptyEntity();
						auto& transform = entity.AddComponent<Transform3DComponent>();
						transform.Scale = glm::vec3(animated ? modelScale : 0.7f);
						transform.Position = glm::vec3(float(i % side) - float(side - 1) * 0.5f, float(i / side) - float(side - 1) * 0.5f, 0) - (animated ? center * modelScale : glm::vec3(0));
						if (parent != entt::null) {
							entity.AddComponent<HierarchyComponent>().Parent = parent;
							scene->GetRegistry().get<HierarchyComponent>(parent).Children.push_back(entity.GetHandle());
						}
						if (animated) {
							auto& mesh = entity.AddComponent<SkinnedMeshRendererComponent>();
							mesh.Model = modelId; mesh.Lit = false; mesh.CastShadows = false;
						} else {
							auto& mesh = entity.AddComponent<MeshRendererComponent>();
							mesh.Lit = false; mesh.CastShadows = false;
						}
					}
					Transform3DHierarchySystem::Propagate(*scene);
					std::vector<uint8_t> pixels;
					const std::string name = mode == 3 ? "render-flat-large" : mode == 4 ? "render-hierarchy"
						: mode == 0 ? "render-static" : mode == 1 ? "render-animated" : "render-held";
					for (int sample = -10; sample < samples; ++sample) {
						if (mode == 1) for (auto [entity, mesh] : scene->GetRegistry().view<SkinnedMeshRendererComponent>().each()) mesh.Time = float(sample + 11) * 0.01f;
						renderer.BeginFrame();
						RenderApi::BindFramebuffer(target);
						RenderApi::SetViewport(0, 0, k_Width, k_Height);
						RenderApi::SetClearColor(Color::Black());
						RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
						const auto begin = BenchmarkClock::now();
						renderer.RenderScene(*scene, view);
						const double ms = Milliseconds(begin);
						RenderApi::BindDefaultFramebuffer();
						pixels = Pixels(target);
						Require(renderer.GetRenderedMeshCount() == uint32_t(count), "Visible render count changed");
						if (sample >= 0) raw << name << ',' << count << ',' << sample << ',' << ms << ',' << JobSystem::GetWorkerCount() << '\n';
					}
					SaveImage(pixels, name + '-' + std::to_string(count) + ".ppm");
				}
			}
			for (bool animated : { false, true }) {
				auto scene = Scene::CreateDetachedScene("Parallel render equivalence");
				auto parent = scene->CreateEmptyEntity();
				parent.AddComponent<Transform3DComponent>().Position = { 0.2f, 0.1f, 0.0f };
				parent.AddComponent<HierarchyComponent>();
				auto light = scene->CreateEmptyEntity();
				light.AddComponent<Transform3DComponent>();
				light.AddComponent<DirectionalLightComponent>();
				Material transparent;
				transparent.Surface = MaterialSurface::Transparent;
				transparent.BaseColor = Color(0.8f, 0.2f, 0.1f, 0.45f);
				const uint64_t materialId = k_FirstMaterial + 900;
				MaterialLibrary::Set(materialId, transparent);
				const int count = animated ? 257 : 10001;
				for (int i = 0; i < count; ++i) {
					auto entity = scene->CreateEmptyEntity();
					auto& transform = entity.AddComponent<Transform3DComponent>();
					transform.Position = { float(i % 32) * 0.3f - 4.5f, float((i / 32) % 32) * 0.3f - 4.5f, float(i % 7) * -0.1f };
					if (i % 5 == 0) transform.Position.x += 100;
					transform.Scale = animated ? glm::vec3(modelScale * 0.25f) : glm::vec3(i % 3 ? 0.25f : -0.25f, 0.2f, 0.3f);
					entity.AddComponent<HierarchyComponent>().Parent = parent.GetHandle();
					parent.GetComponent<HierarchyComponent>().Children.push_back(entity.GetHandle());
					if (i % 13 == 0) entity.AddComponent<DisabledTag>();
					if (animated) {
						auto& mesh = entity.AddComponent<SkinnedMeshRendererComponent>();
						mesh.Model = modelId;
						mesh.Time = float(i % 23) * 0.03f;
						mesh.PreviousClip = 0; mesh.PreviousTime = 0.8f; mesh.Fade = 0.3f;
					} else {
						auto& mesh = entity.AddComponent<MeshRendererComponent>();
						mesh.Material = i % 3 ? 0 : materialId;
					}
				}
				Transform3DHierarchySystem::Propagate(*scene);
				settings.ShadowQuality = ShadowQualityLevel::Low;
				renderer.SetGraphicsSettings(settings);
				view.Projection = glm::orthoRH_ZO(-6.0f, 6.0f, -6.0f, 6.0f, 0.1f, 80.0f);
				for (int pass = 0; pass < 2; ++pass) {
					std::vector<uint8_t> reference;
					uint32_t visible = 0, draws = 0;
					for (int workers : { 0, 1, 4, 16 }) {
						JobSystem::Shutdown();
						if (workers) JobSystem::Initialize({ workers });
						// A fresh renderer exercises pose evaluation in both runs.
						Renderer3D checkedRenderer;
						Require(checkedRenderer.Initialize(), "No equivalence renderer");
						checkedRenderer.SetSkipBeginFrameRender(true);
						checkedRenderer.SetGraphicsSettings(settings);
						checkedRenderer.BeginFrame();
						RenderApi::BindFramebuffer(target);
						RenderApi::SetViewport(0, 0, k_Width, k_Height);
						RenderApi::SetClearColor(Color::Black());
						RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
						checkedRenderer.RenderScene(*scene, view);
						RenderApi::BindDefaultFramebuffer();
						auto pixels = Pixels(target);
						if (!workers) { reference = pixels; visible = checkedRenderer.GetRenderedMeshCount(); draws = checkedRenderer.GetDrawCallsCount(); }
						else {
							Require(reference == pixels, "Parallel render pixels differ");
							Require(visible == checkedRenderer.GetRenderedMeshCount() && draws == checkedRenderer.GetDrawCallsCount(), "Parallel render counts differ");
						}
						checkedRenderer.Shutdown();
					}
					parent.GetComponent<Transform3DComponent>().Position.x += 0.4f;
					Transform3DHierarchySystem::Propagate(*scene);
				}
			}
			Require(raw.good() && states.good(), "Could not write parallel benchmark");
			std::ofstream(m_Output / "parallel.complete.txt") << "complete\n";
		}

		void Measure() {
			Require(RenderApi::IsInitialized(), "No render backend");
			if (Environment("FUNKE_PARALLEL_MATRIX") == "1") {
				MeasureParallelWork();
				Completed = true;
				return;
			}
			if (Environment("FUNKE_SHADER_BUDGET") == "1") {
				for (const auto target : { ShaderTarget::Mesh3D, ShaderTarget::Sprite2D, ShaderTarget::UI,
					ShaderTarget::PostProcess, ShaderTarget::Skybox }) {
					for (int count : { 0, 6, 7, 16 }) {
						std::string source = std::string("// @target ") + ShaderTargetToString(target) + "\n";
						for (int i = 0; i < count; ++i) source += "// @property texture image" + std::to_string(i) + " = white\n";
						source += target == ShaderTarget::Skybox
							? "fn surface(in: SurfaceInput) -> SurfaceOutput { var out: SurfaceOutput; out.color = vec3<f32>(1.0); return out; }\n"
							: "fn surface(in: SurfaceInput) -> SurfaceOutput { return defaultSurface(in); }\n";
						const auto path = Path::ToUtf8(m_Output / (std::string(ShaderTargetToString(target)) + std::to_string(count) + ".wgsl"));
						Require(File::WriteAllText(path, source), "Cannot write texture budget fixture");
						std::vector<ShaderDiagnostic> diagnostics;
						const bool valid = CustomShaderLibrary::ValidateFile(path, diagnostics);
						if (valid != (count <= 6)) {
							std::string message = "Unexpected GPU texture budget validation result: " + path;
							for (const auto& diagnostic : diagnostics) message += "\n" + CustomShaderLibrary::FormatDiagnostic(path, diagnostic);
							throw std::runtime_error(message);
						}
					}
				}
				Completed = true;
				return;
			}
			if (Environment("FUNKE_SKINNING_MATRIX") == "1") {
				MeasureSkinning();
				Completed = true;
				return;
			}
			Require(TextureManager::IsValid(TextureManager::GetDefaultTexture(DefaultTexture::Square)),
				"Missing default mask texture; stage Funke-Runtime/FunkeAssets next to the test executable");
			const auto* program = CustomShaderGpu::GetProgram(k_Shader, ShaderTarget::Sprite2D);
			Require(program && !program->IsFallback, "Benchmark custom shader failed to compile");
			Profiler::SetBackgroundTracking(true);
			Profiler::SetSamplingHz(0);
			Profiler::SetTrackingSpan(4);
			Profiler::Register("Renderer2D.Submit");
			Renderer2D renderer;
			renderer.Initialize();
			struct Cleanup {
				Renderer2D& Renderer;
				~Cleanup() { RenderApi::BindDefaultFramebuffer(); Renderer.Shutdown(); }
			} cleanup{ renderer };
			renderer.SetSkipBeginFrameRender(true);
			renderer.SetPostProcessingEnabled(false);
			Framebuffer target(k_Width, k_Height);
			Require(target.IsValid(), "No benchmark framebuffer");
			const uint8_t white[] = { 255, 255, 255, 255 };
			const auto textureId = TextureManager::CreateRuntimeTexture(1, 1, white, Filter::Point);
			const auto texture = TextureManager::LoadTextureByUUID(textureId);
			Require(TextureManager::IsValid(texture), "No explicit benchmark texture");
			CheckTransparency(renderer, target, texture);
			if (Environment("FUNKE_SPRITE_BUNDLES") == "1") {
				CheckSpriteBundles(renderer, target, texture);
				TextureManager::DestroyRuntimeTexture(textureId);
				Completed = true;
				return;
			}
			if (Environment("FUNKE_SPRITE_LIFECYCLE") == "1") {
				CheckSpriteLifecycle(renderer, target, texture);
				TextureManager::DestroyRuntimeTexture(textureId);
				Completed = true;
				return;
			}
			if (Environment("FUNKE_SPRITE_MATRIX") == "1") {
				MeasureSpriteMatrix(renderer, target, texture);
				TextureManager::DestroyRuntimeTexture(textureId);
				Completed = true;
				return;
			}
			const int warmups = Setting("FUNKE_BATCH_WARMUPS", 20);
			const int samples = Setting("FUNKE_BATCH_SAMPLES", 60);
			const int repeats = Setting("FUNKE_BATCH_REPEATS", 3);
			Json::Value result = Json::Value::MakeObject();
			result.AddMember("engineVersion", std::string(Engine::GetVersionLong()));
			result.AddMember("graphicsBackend", RenderApi::GetVersionString());
			result.AddMember("gpu", RenderApi::GetRendererString());
			result.AddMember("cpu", std::string(Engine::GetCpuName()));
			result.AddMember("timestampQueries", GpuTimer::IsSupported());
#ifdef FNK_DEBUG
			result.AddMember("nativeConfiguration", "Debug");
#else
			result.AddMember("nativeConfiguration", "Release");
#endif
#ifdef _MSC_FULL_VER
			result.AddMember("compiler", "MSVC " + std::to_string(_MSC_FULL_VER));
#elif defined(__VERSION__)
			result.AddMember("compiler", __VERSION__);
#else
			result.AddMember("compiler", nullptr);
#endif
			result.AddMember("transparencyAndMutationPassed", true);
			Json::Value runs = Json::Value::MakeArray();
			std::vector<uint8_t> reference;
			const std::array<const char*, 4> modes{ "duplicates-grouped", "shared", "distinct-grouped", "duplicates-interleaved" };
			for (int repeat = 0; repeat < repeats; ++repeat) {
				for (int caseIndex = 0; caseIndex < 16; ++caseIndex) {
					const int rotated = (caseIndex + repeat * 5) % 16;
					const int materials = std::array{ 1, 10, 100, 1000 }[rotated / 4];
					const std::string mode = modes[rotated % 4];
					const bool shared = mode == "shared", distinct = mode == "distinct-grouped";
					const bool interleaved = mode == "duplicates-interleaved";
					const int activeMaterials = shared ? 1 : materials;
					const auto begin = BenchmarkClock::now();
					const auto epoch = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
					for (int i = 0; i < activeMaterials; ++i) {
						SetTint(k_FirstMaterial + i, { distinct ? 0.25f + 0.5f * i / materials : 0.25f, 0.75f, 0.5f, 1 });
					}
					auto scene = Scene::CreateDetachedScene("Material batching grid 100x100");
					for (int i = 0; i < k_Sprites; ++i) {
						Entity entity = scene->CreateEmptyEntity();
						entity.AddComponent<Transform2DComponent>(Vec2(-0.99f + (i % 100) * 0.02f, -0.99f + (i / 100) * 0.02f), Vec2(0.016f));
						auto& sprite = entity.AddComponent<SpriteRendererComponent>();
						sprite.TextureHandle = texture;
						sprite.SortingOrder = static_cast<short>(i);
						sprite.Material = k_FirstMaterial + (shared ? 0 : interleaved ? i % materials : i * materials / k_Sprites);
					}
					const double setupMs = Milliseconds(begin);
					const auto warmupBegin = BenchmarkClock::now();
					for (int i = 0; i < warmups; ++i) Draw(renderer, *scene, target);
					const double warmupSeconds = Milliseconds(warmupBegin) / 1000;
					auto pixels = Pixels(target);
					for (int y = 0; y < 100; ++y) for (int x = 0; x < 100; ++x) {
						const size_t offset = (static_cast<size_t>((y + 0.5) * k_Height / 100) * k_Width
							+ static_cast<size_t>((x + 0.5) * k_Width / 100)) * 4;
						Require(pixels[offset + 1] >= 189 && pixels[offset + 1] <= 193, "A grid sprite is missing or uses a fallback shader");
					}
					if (!distinct) {
						if (reference.empty()) reference = pixels;
						Require(pixels == reference, "Equivalent-material reuse changed visible output");
					}
					const std::string id = mode + "-" + std::to_string(materials) + "-r" + std::to_string(repeat);
					SaveImage(pixels, id + ".ppm");
					std::ofstream raw(m_Output / (id + ".samples.csv"));
					raw.imbue(std::locale::classic());
					raw << "sample,cpu_submit_ms,gpu_ms,draw_calls,visible_sprites\n" << std::setprecision(10);
					for (int i = 0; i < samples; ++i) {
						const auto sample = Draw(renderer, *scene, target);
						const size_t expected = shared ? 1 : interleaved && materials > 1 ? k_Sprites : materials;
						Require(sample.Draws == expected && sample.Visible == k_Sprites, "Unexpected actual draw count or visible sprite count");
						raw << i << ',' << sample.Cpu << ',';
						if (sample.Gpu >= 0) raw << sample.Gpu;
						raw << ',' << sample.Draws << ',' << sample.Visible << '\n';
					}
					Require(raw.good(), "Cannot write benchmark samples");
					Json::Value run = Json::Value::MakeObject();
					run.AddMember("runId", id);
					run.AddMember("mode", mode);
					run.AddMember("repeat", repeat);
					run.AddMember("requestedMaterials", materials);
					run.AddMember("materials", activeMaterials);
					run.AddMember("samples", samples);
					run.AddMember("warmupIterations", warmups);
					run.AddMember("warmupSeconds", warmupSeconds);
					run.AddMember("setupMs", setupMs);
					run.AddMember("startedAtEpoch", epoch);
					run.AddMember("wallDurationSeconds", Milliseconds(begin) / 1000);
					runs.Append(std::move(run));
					Renderer2D::ClearSceneCache(scene.get());
				}
			}
			result.AddMember("runs", std::move(runs));
			Require(File::WriteAllText(Path::ToUtf8(m_Output / "capture.json"), Json::Stringify(result, true)), "Cannot write capture metadata");
			TextureManager::DestroyRuntimeTexture(textureId);
			Completed = true;
		}

		std::filesystem::path m_Output;
	};
}

TEST_CASE("GPU material batching benchmark preserves visible work and transparent order") {
	if (Environment("FUNKE_BATCH_BENCH") != "1") {
		MESSAGE("Set FUNKE_BATCH_BENCH=1 and FUNKE_BATCH_OUTPUT for the opt-in material benchmark.");
		return;
	}
	const auto output = Path::FromUtf8(Environment("FUNKE_BATCH_OUTPUT"));
	REQUIRE(!output.empty());
	std::filesystem::create_directories(output);
	const auto shader = Path::ToUtf8(output / "probe.wgsl");
	REQUIRE(File::WriteAllText(shader, k_ShaderSource));
	AssetRegistry::RegisterBuiltInAsset(shader, k_Shader, AssetKind::Shader);
	struct Cleanup {
		~Cleanup() {
			Application::SetCommandLineArgs(0, nullptr);
			RunAutomation::Reset();
			for (int i = 0; i < 1000; ++i) MaterialLibrary::Invalidate(k_FirstMaterial + i);
		}
	} cleanup;
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	char executable[] = "Funke-Material-Benchmark", background[] = "--background";
	char* arguments[] = { executable, background };
	Application::SetCommandLineArgs(2, arguments);
	MaterialBenchmarkApplication application(output);
	CHECK(application.Run() == 0);
	INFO(application.Error);
	CHECK(application.Completed);
}

#ifdef FNK_PLATFORM_WINDOWS
TEST_CASE("Foreground scheduling lets busy frames run normally until a gap or retry") {
	using namespace std::chrono_literals;
	Funke::FramePriorityPacing pacing;
	const Funke::FramePriorityPacing::Clock::time_point start{};
	CHECK(pacing.Begin(start));
	pacing.Finish(start + 4ms, true);
	CHECK(pacing.Begin(start + 5ms));
	pacing.Finish(start + 10ms, true);
	CHECK_FALSE(pacing.Begin(start + 11ms));
	pacing.Finish(start + 57ms, false);
	CHECK_FALSE(pacing.Begin(start + 57ms));
	CHECK(pacing.Begin(start + 58ms));
	pacing.Finish(start + 70ms, true);
	CHECK(pacing.Begin(start + 72ms));
}

TEST_CASE("Foreground scheduling leaves idle frames and host priorities unchanged") {
	using Funke::ScopedFramePriority;
	const auto thread = GetCurrentThread();
	const int initial = GetThreadPriority(thread);
	REQUIRE(initial != THREAD_PRIORITY_ERROR_RETURN);
	{
		ScopedFramePriority idle(false);
		CHECK(GetThreadPriority(thread) == initial);
	}
	{
		ScopedFramePriority active(true);
		const int expected = initial == THREAD_PRIORITY_NORMAL ? THREAD_PRIORITY_ABOVE_NORMAL : initial;
		CHECK(GetThreadPriority(thread) == expected);
		ScopedFramePriority nested(true);
		CHECK(GetThreadPriority(thread) == expected);
	}
	CHECK(GetThreadPriority(thread) == initial);
}
#endif
