#pragma once
#include "Collections/AABB.hpp"
#include "Graphics/Instance44.hpp"

#include <webgpu/webgpu_cpp.h>

#include <cstdint>
#include <vector>

namespace Funke {
	class Scene;
}

// MeshRenderer2DComponent drawing for Renderer2D. Each visible mesh becomes one marker Instance44 (Mesh2DDraw != 0)
// that sorts with the sprites; the sprite pass draws the mesh in its place from one shared world-space buffer.
namespace Funke::Mesh2DRenderer {

	// Starts a new set of draws (once per Renderer2D::RenderScenesWithVP).
	void BeginCollect();
	void Collect(Scene& scene, const AABB& viewportAABB, std::vector<Instance44>& outInstances);
	bool HasDraws();

	// Writes the collected geometry (line indices for the wireframe view). False on a GPU failure.
	bool Upload(wgpu::Device device, wgpu::Queue queue, bool wireframe);
	wgpu::RenderPipeline GetPipeline(wgpu::TextureFormat colorFormat, bool hasDepth, bool wireframe);
	// The caller has set GetPipeline() and bind group 0 (the sprite layout: view-projection + texture).
	void Draw(wgpu::RenderPassEncoder& pass, uint32_t drawIndex);

	void Shutdown();

}
