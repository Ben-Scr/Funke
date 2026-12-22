#include <doctest/doctest.h>
#include "GpuTestEvidence.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Core/Application.hpp"
#include "DevTools/RunAutomation.hpp"
#include "Graphics/Framebuffer.hpp"
#include "Graphics/MeshAsset.hpp"
#include "Graphics/PrimitiveMesh.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Scene/BuiltInComponentRegistration.hpp"
#include "Scene/ComponentRegistry.hpp"
#include "Scene/Entity.hpp"
#include "Scene/Scene.hpp"
#include "Serialization/Json.hpp"

#include <glm/gtc/matrix_transform.hpp>
#include <chrono>
#include <vector>

using namespace Funke;

namespace {
	using PS = ParticleSystem3DComponent;
	const glm::mat4 k_Identity(1.0f);

	struct SlotLimit {
		uint32_t Before = PS::GetGpuSlotLimit();
		explicit SlotLimit(uint32_t slots) { PS::SetGpuSlotLimit(slots); }
		~SlotLimit() { PS::SetGpuSlotLimit(Before); }
	};
}

TEST_CASE("GPU particle bookkeeping counts like the CPU without touching particles") {
	SlotLimit limit(1u << 14);
	PS cpu, gpu;
	for (PS* ps : { &cpu, &gpu }) {
		ps->LifeTime = 1.0f;
		ps->EmitOverTime = 100.0f;
		ps->MaxParticles = 60;
		ps->AddBurst({ 20, 0.5f });
		ps->Play();
	}
	gpu.Simulation = ParticleSimulation3D::Gpu;
	for (int i = 0; i < 90; ++i) {
		cpu.Simulate(1.0f / 30.0f, k_Identity);
		gpu.Simulate(1.0f / 30.0f, k_Identity);
		CHECK(std::abs(int(cpu.GetParticleCount()) - int(gpu.GetParticleCount())) <= 1);
		CHECK(gpu.GetParticles().empty());
	}
	CHECK(gpu.GetGpuSteps().size() <= 64);   // nobody draws it: updates are folded, not piled up
	uint32_t end = gpu.GetGpuSteps().front().Range.x;
	for (const auto& step : gpu.GetGpuSteps()) {
		CHECK(step.Range.x + step.Range.y >= end);
		if (step.Range.w) CHECK(step.Range.z + step.Range.w <= step.Range.x + step.Range.y);
		end = step.Range.x + step.Range.y;
	}
	CHECK(end == gpu.GetGpuFirst() + gpu.GetGpuSpan());

	const PS copy = gpu;
	CHECK(copy.GetGpuToken() == nullptr);   // two systems never share a pool
	gpu.MaxParticles = 10;
	gpu.Simulate(0.0f, k_Identity);
	CHECK(gpu.GetParticleCount() <= 11);
	gpu.Stop();
	for (int i = 0; i < 40; ++i) gpu.Simulate(1.0f / 30.0f, k_Identity);
	CHECK(gpu.GetParticleCount() == 0);
	CHECK(gpu.GetGpuSpan() == 0);
}

TEST_CASE("GPU particles respect the device limit and fall back to the CPU") {
	PS ps;
	ps.Simulation = ParticleSimulation3D::Gpu;
	ps.MaxParticles = 100000;
	{
		SlotLimit limit(1024);
		ps.Emit(5000);
		CHECK(ps.RunsOnGpu());
		CHECK(ps.GetGpuSpan() == 1024);
	}
	SlotLimit none(0);
	ps.Emit(50);
	CHECK_FALSE(ps.RunsOnGpu());
	CHECK(ps.GetParticles().size() == 50);
}

TEST_CASE("ParticleSystem3D saves its simulation mode") {
	ComponentRegistry registry;
	RegisterBuiltInComponents(registry);
	const ComponentInfo* info = registry.FindBySerializedName("ParticleSystem3D");
	REQUIRE(info);
	auto scene = Scene::CreateDetachedScene("Particle mode");
	Entity a = scene->CreateEmptyEntity(), b = scene->CreateEmptyEntity();
	a.AddComponent<PS>();
	b.AddComponent<PS>();
	CHECK_FALSE(info->serialize(a).FindMember("simulation"));
	a.GetComponent<PS>().Simulation = ParticleSimulation3D::Gpu;
	info->deserialize(b, Json::Parse(Json::Stringify(info->serialize(a))));
	CHECK(b.GetComponent<PS>().Simulation == ParticleSimulation3D::Gpu);
}

namespace {
	class GpuParticleApplication final : public Application {
	public:
		bool Completed = false;
		ApplicationConfig GetConfiguration() const override {
			auto config = ApplicationConfig::Minimal();
			config.WindowSpecification = WindowSpecification(160, 120, "GPU particles", false, true, false);
			config.EnableShaderManager = true;
			config.SetWindowIcon = false;
			config.RunInBackground = true;
			config.Vsync = false;
			return config;
		}

		struct Summary {
			size_t Count = 0;
			glm::dvec3 Position{ 0 }, Velocity{ 0 }, Spread{ 0 };
			double Size = 0, Alpha = 0, Life = 0;
		};
		static Summary Summarize(std::span<const PS::Particle> particles) {
			Summary s;
			s.Count = particles.size();
			const double n = double(std::max<size_t>(s.Count, 1));
			for (const auto& p : particles) {
				s.Position += glm::dvec3(p.Position) / n;
				s.Velocity += glm::dvec3(p.Velocity) / n;
				s.Size += p.Size / n;
				s.Alpha += p.Color.a / n;
				s.Life += p.LifeTime / n;
			}
			for (const auto& p : particles) s.Spread += glm::abs(glm::dvec3(p.Position) - s.Position) / n;
			return s;
		}

		void Update() override {
			Application::Quit();
			if (!GpuTestEvidence::Adapter("gpu-particles")) return;
			Renderer3D renderer;
			REQUIRE(renderer.Initialize());
			REQUIRE(PS::GetGpuSlotLimit() >= 65536);
			Framebuffer frame(128, 128);
			Camera3DView view;
			view.Projection = glm::perspectiveRH_ZO(glm::radians(60.0f), 1.0f, 0.1f, 200.0f);
			auto look = [&](glm::vec3 from) {
				view.Position = from;
				view.View = glm::lookAtRH(from, glm::vec3(0), glm::vec3(0, 1, 0));
			};
			look({ 0, 0, 8 });
			auto draw = [&](Scene& scene, bool read = true) {
				RenderApi::BindFramebuffer(frame);
				RenderApi::SetViewport(0, 0, 128, 128);
				RenderApi::SetClearColor(Color::Black());
				RenderApi::Clear(ClearFlags::Color | ClearFlags::Depth);
				renderer.RenderScene(scene, view);
				std::vector<uint8_t> pixels;
				if (read) frame.ReadPixelsRGBA8(pixels);
				return pixels;
			};
			auto energy = [](const std::vector<uint8_t>& pixels) {
				double sum = 0;
				for (size_t i = 0; i < pixels.size(); i += 4) sum += pixels[i] + pixels[i + 1] + pixels[i + 2];
				return sum;
			};
			auto make = [](Scene& scene) -> PS& {
				Entity e = scene.CreateEmptyEntity();
				e.AddComponent<Transform3DComponent>();
				return e.AddComponent<PS>();
			};

			// Every shape, space and module: the two paths agree in count, motion, size, colour and picture.
			for (int variant = 0; variant < 8; ++variant) {
				CAPTURE(variant);
				Summary results[2];
				double light[2]{};
				for (int mode = 0; mode < 2; ++mode) {
					auto scene = Scene::CreateDetachedScene("Particles");
					PS& ps = make(*scene);
					ps.Simulation = ParticleSimulation3D(mode);
					ps.Shape = ParticleShape3D(variant % 4);
					ps.EmitFromSurface = variant >= 4;
					ps.SimulationSpace = variant % 2 ? ParticleSpace3D::Local : ParticleSpace3D::World;
					ps.RenderMode = variant >= 6 ? ParticleRenderMode3D::StretchedBillboard : ParticleRenderMode3D::Billboard;
					ps.BlendMode = variant % 3 ? ParticleBlendMode3D::Additive : ParticleBlendMode3D::Alpha;
					ps.Color = Color(0.5f, 0.4f, 0.3f, 0.2f);
					ps.LifeTime = 1.0f;
					ps.LifeTimeVariation = 0.5f;
					ps.SpeedVariation = 0.3f;
					ps.SizeVariation = 0.5f;
					ps.RandomRotation = true;
					ps.UseGravity = true;
					ps.Gravity = { 0.5f, -3.0f, 0 };
					ps.Drag = 0.4f;
					ps.Size = 0.1f;
					ps.EmitOverTime = 32000;
					ps.MaxParticles = 20000;     // reached: emission throttles; many, so random spread stays far below the limits
					ps.ScaleOverLifetimeEnabled = ps.ColorOverLifetimeEnabled = true;
					ps.ScaleOverLifetime.Keys[1].Pos.y = 0.2f;
					ps.ColorOverLifetime.AlphaKeys[1].Alpha = 0.0f;
					ps.Play();
					const glm::mat4 emitter = glm::rotate(glm::mat4(1.0f), 0.6f, glm::vec3(0, 0, 1));
					for (auto [e, t] : scene->GetRegistry().view<Transform3DComponent>().each()) t.Rotation.z = glm::degrees(0.6f);
					for (int i = 0; i < 90; ++i) {
						ps.Simulate(1.0f / 60.0f, emitter);
						if (mode && i % 7 == 0) draw(*scene, false);   // several updates per drawn frame
					}
					light[mode] = energy(draw(*scene));
					if (mode) {
						std::vector<PS::Particle> particles;
						REQUIRE(renderer.ReadGpuParticles(ps, particles));
						results[1] = Summarize(particles);
						CHECK(std::abs(double(particles.size()) - double(ps.GetParticleCount())) < 600);
					} else results[0] = Summarize(ps.GetParticles());
				}
				const Summary& c = results[0];
				const Summary& g = results[1];
				INFO("[diff] position ", glm::length(g.Position - c.Position), " velocity ", glm::length(g.Velocity - c.Velocity), " spread ", glm::length(g.Spread - c.Spread), " light ", light[1] / light[0]);
				CHECK(g.Count == doctest::Approx(double(c.Count)).epsilon(0.04));
				CHECK(glm::length(g.Position - c.Position) < 0.05);
				CHECK(glm::length(g.Velocity - c.Velocity) < 0.08);
				CHECK(glm::length(g.Spread - c.Spread) < 0.04);
				CHECK(g.Size == doctest::Approx(c.Size).epsilon(0.05));
				CHECK(g.Alpha == doctest::Approx(c.Alpha).epsilon(0.05));
				CHECK(g.Life == doctest::Approx(c.Life).epsilon(0.05));
				CHECK(light[0] > 0);
				CHECK(light[1] == doctest::Approx(light[0]).epsilon(0.06));
			}

			// Alpha blending needs back to front inside one pool, from both sides.
			{
				auto scene = Scene::CreateDetachedScene("Order");
				PS& ps = make(*scene);
				ps.Simulation = ParticleSimulation3D::Gpu;
				ps.Shape = ParticleShape3D::Box;
				ps.BoxSize = Vec3(0.0f);
				ps.Speed = 0;
				ps.Size = 3;
				ps.LifeTime = 100;
				const uint32_t layers = 600;   // more than one sort block
				for (uint32_t i = 0; i < layers; ++i) {
					const float z = -1.0f + 2.0f * float((i * 7919u) % layers) / float(layers - 1);
					ps.Color = z > 0 ? Color(0, 0, 1, 0.05f) : Color(1, 0, 0, 0.05f);
					ps.SetEmitterWorld(glm::translate(glm::mat4(1.0f), glm::vec3(0, 0, z)));
					ps.Emit(1);
				}
				CHECK(ps.GetParticleCount() == layers);
				const size_t center = (64 * 128 + 64) * 4;
				auto front = draw(*scene);
				CHECK(front[center + 2] > 200);
				CHECK(front[center] < 30);
				look({ 0, 0, -8 });
				auto back = draw(*scene);
				CHECK(back[center] > 200);
				CHECK(back[center + 2] < 30);
				look({ 0, 0, 8 });

				// Growing the pool keeps what is alive.
				ps.MaxParticles = 100000;
				ps.Emit(20000);
				draw(*scene, false);
				std::vector<PS::Particle> particles;
				REQUIRE(renderer.ReadGpuParticles(ps, particles));
				CHECK(particles.size() == layers + 20000);
				CHECK(particles.front().LifeTime == doctest::Approx(100.0f));
				ps.StopAndReset();
				CHECK(energy(draw(*scene)) == 0);
			}

			// Mesh particles, lit and soft.
			{
				const uint64_t cube = MeshLibrary::CreateRuntime();
				REQUIRE(MeshLibrary::SetRuntimeData(cube, BuildPrimitiveMesh(PrimitiveMeshType::Cube)));
				auto scene = Scene::CreateDetachedScene("Mesh");
				double light[2]{};
				for (int mode = 0; mode < 2; ++mode) {
					PS& ps = make(*scene);
					ps.Simulation = ParticleSimulation3D(mode);
					ps.RenderMode = ParticleRenderMode3D::Mesh;
					ps.ParticleMesh = cube;
					ps.Speed = 0;
					ps.Radius = 0;
					ps.Size = 2;
					ps.LifeTime = 100;
					ps.Emit(1);
					light[mode] = energy(draw(*scene));
					ps.Lit = true;
					ps.SoftFadeDistance = 0.5f;
					draw(*scene);
					ps.StopAndReset();
				}
				CHECK(light[0] > 0);
				CHECK(light[1] == doctest::Approx(light[0]).epsilon(0.001));
				MeshLibrary::DestroyRuntime(cube);
			}

			// Cost of a frame on a fixed load: main-thread time, and the wall time until the GPU is done.
			for (const uint32_t count : { 100000u, 500000u }) {
				double main[2]{}, wall[2]{};
				for (int mode = 0; mode < 2; ++mode) {
					auto scene = Scene::CreateDetachedScene("Load");
					PS& ps = make(*scene);
					ps.Simulation = ParticleSimulation3D(mode);
					ps.BlendMode = ParticleBlendMode3D::Additive;
					ps.MaxParticles = count;
					ps.LifeTime = 1000;
					ps.Size = 0.01f;
					ps.Speed = 0.1f;
					ps.UseGravity = true;
					ps.Gravity = { 0, -0.01f, 0 };
					ps.Emit(count);
					draw(*scene);
					main[mode] = wall[mode] = 1e9;
					for (int i = 0; i < 15; ++i) {
						const auto start = std::chrono::steady_clock::now();
						ps.Simulate(1.0f / 60.0f, k_Identity);
						draw(*scene, false);
						const auto recorded = std::chrono::steady_clock::now();
						std::vector<uint8_t> pixels;
						frame.ReadPixelsRGBA8(pixels);
						const auto done = std::chrono::steady_clock::now();
						main[mode] = std::min(main[mode], std::chrono::duration<double, std::milli>(recorded - start).count());
						wall[mode] = std::min(wall[mode], std::chrono::duration<double, std::milli>(done - start).count());
					}
				}
				MESSAGE(count << " particles: main thread CPU " << main[0] << " ms, GPU " << main[1] << " ms; until finished CPU " << wall[0] << " ms, GPU " << wall[1] << " ms");
				CHECK(main[1] < main[0]);
			}
			RenderApi::BindDefaultFramebuffer();
			renderer.Shutdown();
			CHECK(PS::GetGpuSlotLimit() == 0);
			Completed = true;
		}
	};
}

TEST_CASE("GPU particles match the CPU simulation" * doctest::skip(!GpuTestEvidence::Requested())) {
	struct Cleanup { ~Cleanup() { Application::SetCommandLineArgs(0, nullptr); RunAutomation::Reset(); } } cleanup;
	RunAutomation::Options options;
	options.Background = true;
	RunAutomation::Configure(options);
	char name[] = "Funke-GPU-Particles", background[] = "--background";
	char* arguments[] = { name, background };
	Application::SetCommandLineArgs(2, arguments);
	GpuParticleApplication application;
	CHECK(application.Run() == 0);
	CHECK(application.Completed);
}
