#pragma once
#include "Graphics/Renderer3D.hpp"

#include <webgpu/webgpu_cpp.h>
#include <glm/glm.hpp>

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace Funke {
	// Renderer3D::RequestSurfacePick: every candidate draw gets one texel of a one-row target whose only sample lies on
	// the picked pixel's centre. Depth and colour go to a staging buffer that is mapped without ever waiting.
	class SurfacePick3D {
	public:
		static constexpr uint32_t k_MaxDraws = 256;
		static constexpr wgpu::TextureFormat k_ColorFormat = wgpu::TextureFormat::RGBA8Unorm;
		static constexpr wgpu::TextureFormat k_DepthFormat = wgpu::TextureFormat::Depth32Float;

		void Arm(const Scene& scene, const glm::vec2& ndc);
		bool IsArmedFor(const Scene& scene) const { return IsArmed() && m_Scene == &scene; }
		bool IsBusy() const { return m_State != State::Idle; }
		const glm::vec2& GetNdc() const { return m_Ndc; }

		// Snaps the request to the centre of the target pixel under it (what the view itself rasterizes there) and
		// returns the clip-space matrix that maps that pixel onto a one-texel viewport.
		glm::mat4 PreparePixel(uint32_t targetWidth, uint32_t targetHeight);

		wgpu::RenderPassEncoder Begin(wgpu::Device device, wgpu::CommandEncoder encoder);
		// Texel i belongs to entities[i]. inverseViewProjection and origin turn a texel's depth back into a world point.
		// truncated: more meshes qualified than k_MaxDraws.
		void End(wgpu::Device device, wgpu::CommandEncoder encoder, wgpu::RenderPassEncoder pass, std::vector<EntityHandle> entities,
			bool truncated, const glm::mat4& inverseViewProjection, const glm::vec3& origin, uint64_t submitSerial);
		// The armed scene drew no mesh through fn vertex: every entity keeps bounds picking.
		void CompleteWithoutDraws();
		// Keep the request armed while WebGPU validates a candidate's pick pipeline.
		void AwaitPipeline() { m_State = State::WaitingForPipeline; }
		bool WaitingForPipeline() const { return m_State == State::WaitingForPipeline; }
		void Fail() { m_State = State::Failed; }
		// Issues the map once the encoder holding End's copy is submitted (submitSerial changed).
		void OnSubmitted(uint64_t submitSerial);

		SurfacePickStatus Poll(SurfacePickResult& outResult);
		void Cancel();
		void Release();

	private:
		enum class State : uint8_t { Idle, Armed, WaitingForPipeline, AwaitingSubmit, Mapping, Ready, Failed };
		bool IsArmed() const { return m_State == State::Armed || WaitingForPipeline(); }
		struct MapResult {
			std::atomic<bool> Done{ false };
			bool Ok = false;
		};

		bool EnsureTargets(wgpu::Device device);
		void Decode(const uint8_t* bytes);

		State m_State = State::Idle;
		const Scene* m_Scene = nullptr;
		glm::vec2 m_Ndc{ 0.0f };
		glm::mat4 m_InverseViewProjection{ 1.0f };
		glm::vec3 m_Origin{ 0.0f };
		uint64_t m_SubmitSerial = 0;
		std::vector<EntityHandle> m_Entities;
		SurfacePickResult m_Result;

		wgpu::Texture m_Color;
		wgpu::TextureView m_ColorView;
		wgpu::Texture m_Depth;
		wgpu::TextureView m_DepthView;
		wgpu::Buffer m_Staging;
		std::shared_ptr<MapResult> m_Map;
	};
}
