#include "pch.hpp"
#include "Graphics/Renderer3D.hpp"
#include "Graphics/Renderer3DInternal.hpp"
#include "Scene/EditorVisibility.hpp"
#include "Diagnostics/DebugStats.hpp"
#include "Components/General/Transform3DComponent.hpp"
#include "Components/Tags.hpp"
#include "Core/Application.hpp"
#include "Core/Time.hpp"
#include "Graphics/GizmoRenderer.hpp"
#include "Graphics/RenderApi.hpp"
#include "Graphics/TextureManager.hpp"
#include "Jobs/ParallelFor.hpp"
#include "Profiling/Profiler.hpp"
#include "Profiling/GpuTimer.hpp"
#include "Scene/Scene.hpp"
#include "Systems/Transform3DHierarchySystem.hpp"
#include <glm/gtc/constants.hpp>
#include <glm/gtc/type_ptr.hpp>
#include <cstring>
#include <limits>
#include <span>

namespace Funke {
	using namespace Renderer3DDetail;

	namespace {
		uint32_t PackRgba(const Color& c) {
			auto u8 = [](float v) {
				v = v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
				return static_cast<uint32_t>(v * 255.0f + 0.5f);
			};
			return u8(c.r) | (u8(c.g) << 8) | (u8(c.b) << 16) | (u8(c.a) << 24);
		}
	}

	void Renderer3D::RenderParticles(std::span<Scene* const> scenes, const Camera3DView& view) {
		GpuState& gpu = *m_Gpu;
		if (!gpu.ParticleModule) return;
		const auto systemsOf = [](Scene& scene) {
			return std::as_const(scene.GetRegistry()).view<const ParticleSystem3DComponent>(entt::exclude<DisabledTag>);
		};
		if (std::none_of(scenes.begin(), scenes.end(), [&](Scene* scene) {
			const auto systems = systemsOf(*scene);
			return systems.begin() != systems.end();
		})) return;
		if (gpu.ParticleSubmitSerial == WebGPUBackend::GetFrameSubmitSerial()) WebGPUBackend::FlushCommands();
		FUNKE_PROFILE_SCOPE("Renderer3D.Particles");

		const glm::vec3 origin = view.RenderOrigin();
        const glm::vec3 cameraPosition = view.RelativePosition(origin);
        const glm::mat4 viewProjection = view.Projection * view.RelativeView(origin);
		const FrustumPlanes frustum = ExtractFrustum(viewProjection);
		const glm::vec3 cameraRight(view.View[0][0], view.View[1][0], view.View[2][0]);
		const glm::vec3 cameraUp(view.View[0][1], view.View[1][1], view.View[2][1]);
		const glm::vec3 unitExtent = BillboardBoundsExtent(cameraRight, cameraUp);
		const auto device = WebGPUBackend::GetDevice();
		if (!device) return;
		gpu.ParticleBatches.clear();
		const auto resolveLook = [&](const ParticleSystem3DComponent& system, ParticleBatch& batch) {
			batch.Texture = system.Texture != 0 ? gpu.ResolveMaterialTexture(system.Texture) : TextureHandle{};
			// The editor's unlit view shows lit particles unlit, like meshes.
			batch.Lit = system.Lit && m_ViewOptions.Lighting && gpu.ParticleFxPipelineLayout;
			batch.Soft = gpu.ParticleFxPipelineLayout && system.SoftFadeDistance > 0.0f;
			batch.Fx = batch.Lit || batch.Soft;
		};
		size_t jobCount = 0, cpuParticles = 0;
		if (gpu.ParticleCompute) gpu.ParticleCompute->Begin();
		const auto collect = [&](const entt::registry& registry, EntityHandle entity, const ParticleSystem3DComponent& system) {
			const bool simulatedOnGpu = system.GetGpuSpan() != 0 && gpu.ParticleCompute;
			// Hidden systems keep moving.
			if (gpu.ParticleCompute && !system.GetGpuSteps().empty() && !gpu.ParticleCompute->Advance(system)) return;
			if (EditorVisibility::IsHidden(registry, entity)) return;
			const auto particles = system.GetParticles();
			if (particles.empty() && !simulatedOnGpu) return;

			const auto* transform = registry.try_get<Transform3DComponent>(entity);
			glm::dmat4 preciseEmitter = transform ? Transform3DHierarchySystem::ComputeWorldMatrixPrecise(registry, entity) : glm::dmat4(1.0);
            preciseEmitter[3] -= glm::dvec4(origin, 0.0);
            const glm::mat4 emitterWorld(preciseEmitter);
			const bool local = system.SimulationSpace == ParticleSpace3D::Local;
			const bool stretch = system.RenderMode == ParticleRenderMode3D::StretchedBillboard;
			const GpuState::MeshBuffers* mesh = nullptr;
			float meshRadius = 0;
			if (system.RenderMode == ParticleRenderMode3D::Mesh) {
				const auto* asset = MeshLibrary::Get(system.ParticleMesh);
				if (!asset) return;
				mesh = gpu.ResolveCustomMesh(device, system.ParticleMesh, *asset, false);
				if (!mesh) return;
				meshRadius = glm::length(glm::max(glm::abs(asset->BoundsMin), glm::abs(asset->BoundsMax)));
			}
			ParticleBatch batch{ 0, 0, {}, system.BlendMode, 0.0f };
			if (mesh) {
				batch.Vertices = mesh->Vertices;
				batch.Indices = mesh->Indices;
				batch.IndexCount = mesh->IndexCount;
				batch.VertexCount = mesh->VertexCount;
			}
			if (simulatedOnGpu) {
				resolveLook(system, batch);
				GpuParticles::View gpuView;
				gpuView.Emitter = emitterWorld;
				gpuView.Origin = glm::vec4(origin, std::clamp(system.StretchSeconds, 0.0f, 10.0f));
				gpuView.Camera = glm::vec4(cameraPosition, 0.0f);
				gpuView.Right = glm::vec4(cameraRight, 0.0f);
				gpuView.Up = glm::vec4(cameraUp, 0.0f);
				gpuView.Extent = glm::vec4(mesh ? glm::vec3(meshRadius) : unitExtent, 0.0f);
				std::copy(std::begin(frustum.Planes), std::end(frustum.Planes), gpuView.Planes.begin());
				gpuView.Look = { mesh || TextureManager::IsValid(batch.Texture) ? 0.0f : 1.0f, batch.Soft ? system.SoftFadeDistance : 0.0f, batch.Lit ? 1.0f : 0.0f, 0.0f };
				gpuView.Flags.x = (local ? GpuParticles::View::Local : 0u) | (stretch ? GpuParticles::View::Stretch : 0u);
				if (!gpu.ParticleCompute->Show(system, gpuView, batch.IndexCount, batch.Gpu)) return;
				batch.Count = static_cast<uint32_t>(system.GetParticleCount());
				// The particles' own distances stay on the GPU; the emitter stands in for them against other systems.
				const glm::vec3 toCamera = glm::vec3(emitterWorld[3]) - cameraPosition;
				batch.ViewDistanceSq = glm::dot(toCamera, toCamera);
				gpu.ParticleBatches.push_back(batch);
				return;
			}
			if (jobCount == gpu.ParticleJobs.size()) gpu.ParticleJobs.emplace_back();
			GpuState::ParticleJob& job = gpu.ParticleJobs[jobCount++];
			job.System = &system;
			job.EmitterWorld = emitterWorld;
			job.MeshRadius = meshRadius;
			job.Batch = gpu.ParticleBatches.size();
			gpu.ParticleBatches.push_back(batch);
			cpuParticles += particles.size();
		};
		for (Scene* scene : scenes) {
			const auto systems = systemsOf(*scene);
			for (EntityHandle entity : systems) collect(scene->GetRegistry(), entity, systems.get<const ParticleSystem3DComponent>(entity));
		}

		const std::span<GpuState::ParticleJob> jobs(gpu.ParticleJobs.data(), jobCount);
		constexpr size_t k_ParallelParticles = 2048;
		const bool parallel = jobCount > 1 && cpuParticles >= k_ParallelParticles && JobSystem::CanParallelize(ParallelWorkload::Particles);
		const auto forEachJob = [&](const auto& body) {
			if (parallel) ParallelFor(0, jobCount, [&](size_t i) { body(jobs[i]); }, std::max<size_t>(1, jobCount / 64));
			else for (GpuState::ParticleJob& job : jobs) body(job);
		};
		const auto projectedVelocity = [&](const GpuState::ParticleJob& job, glm::vec3 velocity) {
			if (job.System->SimulationSpace == ParticleSpace3D::Local) velocity = glm::mat3(job.EmitterWorld) * velocity;
			return glm::vec2(glm::dot(velocity, cameraRight), glm::dot(velocity, cameraUp));
		};
		const auto worldPosition = [&](const GpuState::ParticleJob& job, const ParticleSystem3DComponent::Particle& particle) {
			return job.System->SimulationSpace == ParticleSpace3D::Local
				? glm::vec3(job.EmitterWorld * glm::vec4(particle.Position, 1.0f)) : particle.Position - origin;
		};

		forEachJob([&](GpuState::ParticleJob& job) {
			const auto particles = job.System->GetParticles();
			const bool stretch = job.System->RenderMode == ParticleRenderMode3D::StretchedBillboard;
			const float seconds = std::clamp(job.System->StretchSeconds, 0.0f, 10.0f);
			job.Order.clear();
			for (uint32_t i = 0; i < particles.size(); ++i) {
				const auto& particle = particles[i];
				if (particle.Size <= 0.0f || particle.Color.a <= 0.0f) continue;
				const glm::vec3 position = worldPosition(job, particle);
				glm::vec3 extent = job.MeshRadius > 0.0f ? glm::vec3(job.MeshRadius * particle.Size) : unitExtent * particle.Size;
				if (stretch) extent += glm::vec3(0.5f * seconds * glm::length(projectedVelocity(job, particle.Velocity)));
				if (!IntersectsFrustum(frustum, position, extent)) continue;
				const glm::vec3 toCamera = position - cameraPosition;
				job.Order.emplace_back(glm::dot(toCamera, toCamera), i);
			}
			// Alpha blending needs back-to-front order inside the system; additive output is order independent.
			if (job.System->BlendMode == ParticleBlendMode3D::Alpha) {
				std::sort(job.Order.begin(), job.Order.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
			}
		});

		uint32_t instanceCount = 0;
		for (const GpuState::ParticleJob& job : jobs) {
			ParticleBatch& batch = gpu.ParticleBatches[job.Batch];
			batch.First = instanceCount;
			batch.Count = static_cast<uint32_t>(job.Order.size());
			instanceCount += batch.Count;
			if (batch.Count == 0) continue;
			resolveLook(*job.System, batch);
		}
		gpu.ParticleInstances.resize(instanceCount);

		forEachJob([&](GpuState::ParticleJob& job) {
			ParticleBatch& batch = gpu.ParticleBatches[job.Batch];
			if (batch.Count == 0) return;
			const auto particles = job.System->GetParticles();
			const bool stretch = job.System->RenderMode == ParticleRenderMode3D::StretchedBillboard;
			const float seconds = std::clamp(job.System->StretchSeconds, 0.0f, 10.0f);
			const float softDot = batch.IndexCount || TextureManager::IsValid(batch.Texture) ? 0.0f : 1.0f;
			const float softFade = batch.Soft ? job.System->SoftFadeDistance : 0.0f;
			ParticleInstance* out = gpu.ParticleInstances.data() + batch.First;
			for (const auto& [distanceSq, index] : job.Order) {
				const ParticleSystem3DComponent::Particle& particle = particles[index];
				float angle = glm::radians(particle.Rotation);
				float length = particle.Size;
				if (stretch) {
					const auto velocity = projectedVelocity(job, particle.Velocity);
					const float speed = glm::length(velocity);
					if (speed > 1e-5f && seconds > 0) {
						angle = std::atan2(-velocity.x, velocity.y);
						length += seconds * speed;
					}
				}
				*out++ = { glm::vec4(worldPosition(job, particle), particle.Size), ToVec4(particle.Color),
					glm::vec4(angle, softDot, softFade, batch.Lit ? 1.0f : 0.0f), length };
				batch.ViewDistanceSq = std::max(batch.ViewDistanceSq, distanceSq);
			}
		});
		std::erase_if(gpu.ParticleBatches, [](const ParticleBatch& batch) { return batch.Count == 0 && !batch.Gpu.Instances; });
		if (gpu.ParticleCompute) {
			if (const wgpu::CommandEncoder compute = WebGPUBackend::GetFrameEncoder()) gpu.ParticleCompute->Execute(compute);
		}
		if (gpu.ParticleBatches.empty()) return;

		// Systems composite farthest first; overlapping systems can still interleave wrongly, as in most engines.
		std::stable_sort(gpu.ParticleBatches.begin(), gpu.ParticleBatches.end(),
			[](const ParticleBatch& a, const ParticleBatch& b) { return a.ViewDistanceSq > b.ViewDistanceSq; });

		const auto target = WebGPUBackend::BeginRenderToCurrentTarget(true);
		wgpu::Queue queue = WebGPUBackend::GetQueue();
		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		if (!target.Valid || !device || !queue || !encoder) return;

		wgpu::TextureView depthView = target.HasDepth ? target.DepthView : gpu.EnsureOwnDepth(device, target.Width, target.Height);
		if (!depthView) return;
		const uint64_t instanceBytes = gpu.ParticleInstances.size() * sizeof(ParticleInstance);
		if (instanceBytes > 0 && !EnsureBuffer(device, gpu.ParticleInstanceBuffer, gpu.ParticleInstanceCapacity, instanceBytes, wgpu::BufferUsage::Vertex, "renderer3d-particles")) {
			FNK_CORE_WARN_TAG("Renderer3D", "Particle buffer too large ({} bytes); particles skipped", instanceBytes);
			return;
		}

		ParticleFrameUniforms frame{};
		frame.ViewProjection = viewProjection;
		// Rows of the view matrix are the camera's world axes.
		frame.CameraRight = glm::vec4(cameraRight, 0.0f);
		frame.CameraUp = glm::vec4(cameraUp, 0.0f);
		frame.Params = glm::vec4(IsSrgbFormat(target.ColorFormat) ? 1.0f : 0.0f, 0.0f, 0.0f, 0.0f);
		queue.WriteBuffer(gpu.ParticleUniformBuffer, 0, &frame, sizeof(frame));
		if (instanceBytes > 0) queue.WriteBuffer(gpu.ParticleInstanceBuffer, 0, gpu.ParticleInstances.data(), instanceBytes);

		const bool clearOwnDepth = !target.HasDepth && m_OwnDepthNeedsClear;
		wgpu::BindGroup fxGroup;
		bool readOnlyDepth = false;
		const auto hasFx = [](const ParticleBatch& batch) { return batch.Fx; };
		if (std::any_of(gpu.ParticleBatches.begin(), gpu.ParticleBatches.end(), hasFx)) {
			FUNKE_PROFILE_SCOPE("Renderer3D.ParticleFx");
			const bool anySoft = std::any_of(gpu.ParticleBatches.begin(), gpu.ParticleBatches.end(),
				[](const ParticleBatch& batch) { return batch.Soft; });
			const bool anyLit = std::any_of(gpu.ParticleBatches.begin(), gpu.ParticleBatches.end(),
				[](const ParticleBatch& batch) { return batch.Lit; });
			// A freshly cleared own depth holds nothing to fade against.
			wgpu::TextureView sceneDepth;
			if (anySoft && !clearOwnDepth) {
				sceneDepth = target.HasDepth ? WebGPUBackend::LookupFramebufferDepthSampleViewForAttachment(target.DepthView)
					: gpu.GetOwnDepthSampleView();
			}
			const bool multisampled = sceneDepth && target.HasDepth && target.SampleCount > 1;

			ParticleFxUniforms fx{};
			uint32_t lightCount = 0;
			if (anyLit) {
				const SceneLighting lighting = CollectLights(GetLightScenes(*scenes.front()), cameraPosition, frustum, m_Settings.MaxLights, origin);
				lightCount = static_cast<uint32_t>(std::min<size_t>(lighting.Selected.size(), Lighting3D::k_MaxLights));
				for (uint32_t i = 0; i < lightCount; ++i) {
					const Lighting3D::LightCandidate& light = lighting.Selected[i];
					GpuLight& out = gpu.ParticleLightUpload[i];
					out.PositionRange = glm::vec4(light.Position, light.Range);
					out.DirectionType = glm::vec4(light.Direction, static_cast<float>(light.Type));
					out.Radiance = glm::vec4(light.Radiance, 0.0f);
					out.Spot = glm::vec4(light.CosInner, light.CosOuter, 0.0f, 0.0f);
				}
				if (lightCount > 0) queue.WriteBuffer(gpu.ParticleLightBuffer, 0, gpu.ParticleLightUpload.data(), lightCount * sizeof(GpuLight));
				m_LightCount = std::max(m_LightCount, lightCount);
				// Lit meshes take the sky ambient along their normal; a billboard faces the camera, which mostly looks at the horizon.
				const Camera3DEnvironment& environment = view.Environment;
				const bool skyAmbient = environment.Background == CameraBackground::Skybox && environment.SkyAmbient > 0.0f;
				fx.Ambient = glm::vec4(lighting.FlatAmbient
					+ (skyAmbient ? Lighting3D::SrgbToLinear(environment.SkyHorizon) * environment.SkyAmbient : glm::vec3(0.0f)), 0.0f);
			}
			const glm::mat4& projection = view.Projection;
			fx.DepthParams = glm::vec4(projection[2][2], projection[3][2], projection[2][3], projection[3][3]);
			const float toneMapping = m_PostProcess && m_PostProcess->Active && m_PostProcess->SceneInputs.HdrToneMapping > 0.0f
				&& target.ColorFormat == wgpu::TextureFormat::RGBA16Float ? m_PostProcess->SceneInputs.HdrToneMapping : static_cast<float>(m_Settings.ToneMapping);
			fx.Params = glm::vec4(static_cast<float>(lightCount), m_Settings.Exposure, toneMapping,
				sceneDepth ? (multisampled ? 2.0f : 1.0f) : 0.0f);
			queue.WriteBuffer(gpu.ParticleFxUniformBuffer, 0, &fx, sizeof(fx));
			fxGroup = gpu.GetParticleFxBindGroup(device, sceneDepth, multisampled);
			// Sampling the depth it tests against needs a read-only attachment; particles never write depth anyway.
			readOnlyDepth = fxGroup && sceneDepth;
		}

		const auto drawParticles = [this, &gpu, device, target, fxGroup](const wgpu::RenderPassEncoder& pass) {
			pass.SetBindGroup(0, gpu.ParticleBindGroup);
			if (fxGroup) pass.SetBindGroup(2, fxGroup);
			wgpu::RenderPipeline boundPipeline;
			static const Material k_ParticleMaterial{};
			for (const ParticleBatch& batch : gpu.ParticleBatches) {
				wgpu::RenderPipeline pipeline = gpu.GetParticlePipeline(device, target.ColorFormat, target.SampleCount, batch.Blend,
					batch.Fx && fxGroup, batch.IndexCount != 0);
				std::array<uint64_t, 5> textures{};
				if (const auto* texture = TextureManager::GetTexture(batch.Texture); texture && texture->IsValid())
					textures[0] = texture->GetHandle();
				wgpu::BindGroup textureGroup = gpu.GetMaterialBindGroup(device, textures, k_ParticleMaterial);
				if (!pipeline || !textureGroup) continue;
				if (pipeline.Get() != boundPipeline.Get()) {
					pass.SetPipeline(pipeline);
					boundPipeline = pipeline;
				}
				pass.SetBindGroup(1, textureGroup);
				pass.SetVertexBuffer(0, batch.Gpu.Instances ? batch.Gpu.Instances : gpu.ParticleInstanceBuffer);
				if (batch.IndexCount) {
					pass.SetVertexBuffer(1, batch.Vertices);
					pass.SetIndexBuffer(batch.Indices, wgpu::IndexFormat::Uint32);
					if (batch.Gpu.Arguments) pass.DrawIndexedIndirect(batch.Gpu.Arguments, 0);
					else pass.DrawIndexed(batch.IndexCount, batch.Count, 0, 0, batch.First);
					m_GeometryTotals.AddMesh(batch.IndexCount, batch.VertexCount, batch.Count);
				} else {
					if (batch.Gpu.Arguments) pass.DrawIndirect(batch.Gpu.Arguments, 0);
					else pass.Draw(6, batch.Count, 0, batch.First);
					m_GeometryTotals.AddQuads(batch.Count);
				}
				++m_DrawCalls;
				m_RenderedParticles += batch.Count;
			}
		};
		MultisampledScenePass* const queued = QueuedScenePass(target);
		if (queued) {
			using Reads = MultisampledScenePass::Reads;
			queued->Add("renderer3d-particles", drawParticles, readOnlyDepth ? Reads::Depth : Reads::None);
			gpu.ParticleSubmitSerial = WebGPUBackend::GetFrameSubmitSerial();
			return;
		}

		wgpu::RenderPassColorAttachment colorAttachment{};
		colorAttachment.view = target.ColorView;
		colorAttachment.loadOp = wgpu::LoadOp::Load;
		colorAttachment.storeOp = wgpu::StoreOp::Store;
		colorAttachment.depthSlice = wgpu::kDepthSliceUndefined;

		wgpu::RenderPassDepthStencilAttachment depthAttachment{};
		depthAttachment.view = depthView;
		depthAttachment.depthClearValue = 1.0f;
		if (readOnlyDepth) {
			depthAttachment.depthReadOnly = true;
			depthAttachment.stencilReadOnly = true;
		}
		else {
			depthAttachment.depthLoadOp = clearOwnDepth ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
			depthAttachment.depthStoreOp = wgpu::StoreOp::Store;
			depthAttachment.stencilLoadOp = clearOwnDepth ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
			depthAttachment.stencilStoreOp = wgpu::StoreOp::Store;
		}

		wgpu::RenderPassDescriptor passDesc{};
		passDesc.label = "renderer3d-particles";
		passDesc.colorAttachmentCount = 1;
		passDesc.colorAttachments = &colorAttachment;
		passDesc.depthStencilAttachment = &depthAttachment;

		GpuPassTrace passTrace(encoder, passDesc);
		wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
		WebGPUBackend::ApplyCachedViewportToPass(pass);
		drawParticles(pass);
		pass.End();
		passTrace.Resolve();
		if (!target.HasDepth) m_OwnDepthNeedsClear = false;

		gpu.ParticleSubmitSerial = WebGPUBackend::GetFrameSubmitSerial();
		if (target.IsSwapChain) {
			WebGPUBackend::MarkSwapChainRendered();
		}
	}

	bool Renderer3D::ReadGpuParticles(const ParticleSystem3DComponent& system, std::vector<ParticleSystem3DComponent::Particle>& out) {
		out.clear();
		return m_Gpu && m_Gpu->ParticleCompute && m_Gpu->ParticleCompute->Read(system, out);
	}

	void Renderer3D::QueueGizmos(const Camera3DView& view, GizmoLayerMask layerMask) {
		const Vec3 origin = view.RenderOrigin();
		const bool seeThrough = m_LinesSeeThrough;
		m_LinesSeeThrough = false;
		for (const Line3D& line : GizmoRenderer2D::BuildLines3D(
			view.Projection * view.RelativeView(origin), layerMask, origin))
			DrawLine(line.Start, line.End, line.Color);
		m_LinesSeeThrough = seeThrough;
	}

	void Renderer3D::DrawLine(const glm::vec3& a, const glm::vec3& b, const Color& color) {
		const uint32_t rgba = PackRgba(color);
		auto& lines = m_LinesSeeThrough ? m_SeeThroughLines : m_Lines;
		lines.push_back(PosColorVertex{ a.x, a.y, a.z, rgba });
		lines.push_back(PosColorVertex{ b.x, b.y, b.z, rgba });
	}

	void Renderer3D::DrawWireBox(const glm::mat4& transform, const glm::vec3& halfExtents, const Color& color) {
		glm::vec3 corners[8];
		for (int i = 0; i < 8; ++i) {
			const glm::vec3 local(
				(i & 1) ? halfExtents.x : -halfExtents.x,
				(i & 2) ? halfExtents.y : -halfExtents.y,
				(i & 4) ? halfExtents.z : -halfExtents.z);
			corners[i] = glm::vec3(transform * glm::vec4(local, 1.0f));
		}
		constexpr int edges[12][2] = {
			{ 0, 1 }, { 2, 3 }, { 4, 5 }, { 6, 7 },
			{ 0, 2 }, { 1, 3 }, { 4, 6 }, { 5, 7 },
			{ 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 },
		};
		for (const auto& edge : edges) {
			DrawLine(corners[edge[0]], corners[edge[1]], color);
		}
	}

	void Renderer3D::DrawWireCircle(const glm::vec3& center, const glm::vec3& axisA, const glm::vec3& axisB, float radius, const Color& color, int segments) {
		segments = std::max(segments, 3);
		// Editor views draw several circles per light every frame, nearly always with the same segment count.
		thread_local std::vector<glm::vec2> unit;
		if (unit.size() != static_cast<size_t>(segments)) {
			unit.resize(static_cast<size_t>(segments));
			for (int i = 0; i < segments; ++i) {
				const float angle = static_cast<float>(i + 1) / static_cast<float>(segments) * glm::two_pi<float>();
				unit[static_cast<size_t>(i)] = { std::cos(angle), std::sin(angle) };
			}
		}
		const uint32_t rgba = PackRgba(color);
		auto& lines = m_LinesSeeThrough ? m_SeeThroughLines : m_Lines;
		const size_t first = lines.size();
		lines.resize(first + unit.size() * 2);
		PosColorVertex* out = lines.data() + first;
		const glm::vec3 a = axisA * radius, b = axisB * radius;
		glm::vec3 previous = center + a;
		for (const glm::vec2& direction : unit) {
			const glm::vec3 point = center + a * direction.x + b * direction.y;
			*out++ = { previous.x, previous.y, previous.z, rgba };
			*out++ = { point.x, point.y, point.z, rgba };
			previous = point;
		}
	}

	void Renderer3D::DrawGrid(const glm::vec3& center, int halfLineCount, float spacing, const Color& color) {
		if (!m_IsInitialized || !m_Gpu || halfLineCount <= 0 || !std::isfinite(spacing) || spacing <= 0.0f) return;
		GpuState& gpu = *m_Gpu;
		if (!gpu.GridShader) {
			gpu.GridShader = std::make_unique<Shader>(std::string("grid3d"), std::string("grid3d"));
			if (gpu.GridShader->IsValid()) gpu.GridModule = WebGPUBackend::LookupShader(gpu.GridShader->GetHandle()).Module;
		}
		if (!gpu.GridModule) return;
		const float extent = static_cast<float>(halfLineCount) * spacing;
		gpu.Grids.push_back({ { center.x, 0.0f, center.z, spacing }, { color.r, color.g, color.b, color.a }, { 0.0f, 0.0f, 0.0f, extent } });
	}

	void Renderer3D::FlushLines(const Camera3DView& view, bool depthTested) {
		if (m_Lines.empty() && m_SeeThroughLines.empty() && (!m_Gpu || m_Gpu->Grids.empty())) return;
		auto clearQueues = [this]() {
			m_Lines.clear();
			m_SeeThroughLines.clear();
			if (m_Gpu) m_Gpu->Grids.clear();
		};
		if (!m_IsInitialized || !m_Gpu) {
			clearQueues();
			return;
		}
		GpuState& gpu = *m_Gpu;
		if (gpu.LineSubmitSerial == WebGPUBackend::GetFrameSubmitSerial()) WebGPUBackend::FlushCommands();

		const auto target = WebGPUBackend::BeginRenderToCurrentTarget();
		wgpu::Device device = WebGPUBackend::GetDevice();
		wgpu::Queue queue = WebGPUBackend::GetQueue();
		wgpu::CommandEncoder encoder = WebGPUBackend::GetFrameEncoder();
		if (!target.Valid || !device || !queue || !encoder) {
			clearQueues();
			return;
		}

		// One upload: regular lines, then the see-through ones faded (drawn ignoring depth), then at full color (depth tested).
		m_LineUpload.clear();
		m_LineUpload.insert(m_LineUpload.end(), m_Lines.begin(), m_Lines.end());
		for (PosColorVertex vertex : m_SeeThroughLines) {
			const uint32_t alpha = (vertex.color >> 24) & 0xFFu;
			vertex.color = (vertex.color & 0x00FFFFFFu) | ((alpha * 3u / 10u) << 24);
			m_LineUpload.push_back(vertex);
		}
		m_LineUpload.insert(m_LineUpload.end(), m_SeeThroughLines.begin(), m_SeeThroughLines.end());
		const uint32_t regularCount = static_cast<uint32_t>(m_Lines.size());
		const uint32_t seeThroughCount = static_cast<uint32_t>(m_SeeThroughLines.size());

		wgpu::TextureView depthView = target.HasDepth ? target.DepthView : gpu.EnsureOwnDepth(device, target.Width, target.Height);
		const uint32_t samples = target.SampleCount;
		wgpu::RenderPipeline pipeline = gpu.GetLinePipeline(device, target.ColorFormat, samples, depthTested);
		wgpu::RenderPipeline hiddenPipeline = seeThroughCount > 0 ? gpu.GetLinePipeline(device, target.ColorFormat, samples, false) : nullptr;
		wgpu::RenderPipeline visiblePipeline = seeThroughCount > 0 ? gpu.GetLinePipeline(device, target.ColorFormat, samples, true) : nullptr;
		wgpu::RenderPipeline gridPipeline = !gpu.Grids.empty() ? gpu.GetLinePipeline(device, target.ColorFormat, samples, depthTested, true) : nullptr;
		const uint64_t bytes = m_LineUpload.size() * sizeof(PosColorVertex);
		const uint64_t gridBytes = gpu.Grids.size() * sizeof(GpuState::GridInstance);
		if (!depthView || !pipeline || (seeThroughCount > 0 && (!hiddenPipeline || !visiblePipeline))
			|| (bytes > 0 && !EnsureBuffer(device, gpu.LineVertexBuffer, gpu.LineVertexCapacity, bytes, wgpu::BufferUsage::Vertex, "renderer3d-lines"))
			|| (gridBytes > 0 && (!gridPipeline || !EnsureBuffer(device, gpu.GridInstanceBuffer, gpu.GridInstanceCapacity, gridBytes,
				wgpu::BufferUsage::Vertex, "renderer3d-grids")))) {
			clearQueues();
			return;
		}

		const glm::vec3 origin = view.RenderOrigin();
        for (auto& vertex : m_LineUpload) { vertex.x -= origin.x; vertex.y -= origin.y; vertex.z -= origin.z; }
        const glm::mat4 viewProjection = view.Projection * view.RelativeView(origin);
		queue.WriteBuffer(gpu.LineUniformBuffer, 0, glm::value_ptr(viewProjection), sizeof(glm::mat4));
		if (bytes > 0) queue.WriteBuffer(gpu.LineVertexBuffer, 0, m_LineUpload.data(), bytes);
		if (gridBytes > 0) {
			for (auto& grid : gpu.Grids) grid.OriginExtent = glm::vec4(origin, grid.OriginExtent.w);
			queue.WriteBuffer(gpu.GridInstanceBuffer, 0, gpu.Grids.data(), gridBytes);
		}

		const bool clearOwnDepth = !target.HasDepth && m_OwnDepthNeedsClear;
		wgpu::RenderPassColorAttachment colorAttachment{};
		colorAttachment.view = target.ColorView;
		colorAttachment.loadOp = wgpu::LoadOp::Load;
		colorAttachment.storeOp = wgpu::StoreOp::Store;
		colorAttachment.depthSlice = wgpu::kDepthSliceUndefined;

		wgpu::RenderPassDepthStencilAttachment depthAttachment{};
		depthAttachment.view = depthView;
		depthAttachment.depthLoadOp = clearOwnDepth ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
		depthAttachment.depthClearValue = 1.0f;
		depthAttachment.depthStoreOp = wgpu::StoreOp::Store;
		depthAttachment.stencilLoadOp = clearOwnDepth ? wgpu::LoadOp::Clear : wgpu::LoadOp::Load;
		depthAttachment.stencilStoreOp = wgpu::StoreOp::Store;

		wgpu::RenderPassDescriptor passDesc{};
		passDesc.label = "renderer3d-lines";
		passDesc.colorAttachmentCount = 1;
		passDesc.colorAttachments = &colorAttachment;
		passDesc.depthStencilAttachment = &depthAttachment;
		GpuPassTrace passTrace(encoder, passDesc);

		wgpu::RenderPassEncoder pass = encoder.BeginRenderPass(&passDesc);
		WebGPUBackend::ApplyCachedViewportToPass(pass);
		pass.SetBindGroup(0, gpu.LineBindGroup);
		if (gridBytes > 0) {
			pass.SetPipeline(gridPipeline);
			pass.SetVertexBuffer(0, gpu.GridInstanceBuffer, 0, gridBytes);
			pass.Draw(6, static_cast<uint32_t>(gpu.Grids.size()));
		}
		if (bytes > 0) pass.SetVertexBuffer(0, gpu.LineVertexBuffer, 0, bytes);
		if (regularCount > 0) {
			pass.SetPipeline(pipeline);
			pass.Draw(regularCount);
		}
		if (seeThroughCount > 0) {
			pass.SetPipeline(hiddenPipeline);
			pass.Draw(seeThroughCount, 1, regularCount);
			pass.SetPipeline(visiblePipeline);
			pass.Draw(seeThroughCount, 1, regularCount + seeThroughCount);
		}
		pass.End();
		passTrace.Resolve();
		clearQueues();
		if (!target.HasDepth) m_OwnDepthNeedsClear = false;

		gpu.LineSubmitSerial = WebGPUBackend::GetFrameSubmitSerial();
		if (target.IsSwapChain) {
			WebGPUBackend::MarkSwapChainRendered();
		}
	}
} // namespace Funke
