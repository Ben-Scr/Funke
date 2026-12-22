#pragma once
#include "Components/Graphics/ParticleSystem3DComponent.hpp"
#include "Collections/Curve.hpp"
#include "Collections/Gradient.hpp"
#include <glm/glm.hpp>
#include <webgpu/webgpu_cpp.h>
#include <array>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace Funke::Renderer3DDetail {
	// Simulates ParticleSystem3D pools in compute shaders and writes the visible particles as ParticleInstance rows with
	// an indirect draw. Shared by every live renderer, so a pool advances once no matter how many views show it.
	class GpuParticles {
	public:
		// The "View" uniform.
		struct View {
			glm::mat4 Emitter{ 1.0f };           // relative to the render origin
			glm::vec4 Origin{ 0.0f };            // w = stretch seconds
			glm::vec4 Camera{ 0.0f };
			glm::vec4 Right{ 0.0f };
			glm::vec4 Up{ 0.0f };
			glm::vec4 Extent{ 0.0f };            // half extent of a unit particle
			std::array<glm::vec4, 6> Planes{};
			glm::vec4 Look{ 0.0f };              // soft dot, soft fade distance, lit
			glm::uvec4 Range{ 0u };              // first, count, slot mask, sorted count (0 = unsorted)
			glm::uvec4 Flags{ 0u };
			enum Bits : uint32_t { Local = 1, Stretch = 2, Scale = 4, Color = 8 };
		};
		struct Draw {
			wgpu::Buffer Instances;
			wgpu::Buffer Arguments;
		};

		// Null when the device cannot run it. Also publishes the slot limit the components check.
		static std::shared_ptr<GpuParticles> Acquire(wgpu::Device device);
		~GpuParticles();

		// Call before the frame encoder is taken: uploads of an earlier call in the same submit must go out first.
		void Begin();
		// Queues the updates the system has waiting.
		bool Advance(const ParticleSystem3DComponent& system);
		// Queues the instances for one view. indexCount 0 draws billboards.
		bool Show(const ParticleSystem3DComponent& system, View view, uint32_t indexCount, Draw& out);
		void Execute(wgpu::CommandEncoder encoder);

		// Waits for the GPU. For tests and diagnostics.
		bool Read(const ParticleSystem3DComponent& system, std::vector<ParticleSystem3DComponent::Particle>& out);

	private:
		struct Pool {
			std::weak_ptr<uint32_t> Owner;
			wgpu::Buffer Particles, Keys, Instances, Arguments, Lookup;
			wgpu::BindGroup StepGroup, ViewGroup, SortGroup;
			wgpu::Buffer GroupUpload;
			uint32_t Slots = 0;
			bool LookupValid = false;
			Curve Scale;
			Gradient Color;
		};
		struct Copy { wgpu::Buffer From, To; uint64_t FromOffset, ToOffset, Bytes; };
		struct Job { Pool* Target; uint32_t Offset; uint32_t Count; uint32_t Sorted; bool Step; };

		Pool* Find(const ParticleSystem3DComponent& system);
		bool Reserve(Pool& pool, uint32_t first, uint32_t count, uint32_t slots);
		bool EnsurePipelines();
		bool EnsureGroups(Pool& pool);
		void UpdateLookup(Pool& pool, const ParticleSystem3DComponent& system);
		uint32_t Push(const void* data, size_t bytes);
		void Disable(const char* reason);

		wgpu::Device m_Device;
		std::unordered_map<const uint32_t*, Pool> m_Pools;
		std::vector<Copy> m_Copies;
		std::vector<Job> m_Jobs;
		std::vector<uint8_t> m_UploadBytes;
		wgpu::Buffer m_Upload, m_SortLevels;
		uint64_t m_UploadCapacity = 0;
		uint64_t m_SubmitSerial = UINT64_MAX;
		wgpu::BindGroupLayout m_StepLayout, m_ViewLayout, m_SortLayout;
		wgpu::ComputePipeline m_Simulate, m_Cull, m_Build, m_SortLocal, m_SortFlip, m_SortDisperse, m_SortMerge;
		bool m_PipelinesTried = false;
		bool m_Ready = false;
	};
}
