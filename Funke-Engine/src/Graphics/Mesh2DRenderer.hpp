#pragma once
#include "Collections/AABB.hpp"
#include "Graphics/Instance44.hpp"

#include "Graphics/SceneSurface2D.hpp"

#include <webgpu/webgpu_cpp.h>

#include <cstdint>
#include <span>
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

	// Writes the collected geometry in the order of drawList (line indices for the wireframe view), or keeps the
	// buffers when nothing changed. False on a GPU failure.
	bool Upload(wgpu::Device device, wgpu::Queue queue, bool wireframe, std::span<const Instance44* const> drawList);
	// surface: the scene pass also writes the SceneSurface2D targets.
	wgpu::RenderPipeline GetPipeline(wgpu::TextureFormat colorFormat, bool hasDepth, bool wireframe,
		SceneSurface2D::Targets targets = SceneSurface2D::Targets::None);
	// Draws the meshes from drawIndex to lastDrawIndex, which follow each other in the drawList given to Upload.
	// The caller has set GetPipeline() and bind group 0 (the sprite layout: view-projection + texture). Surface
	// pipelines read the marker's encoded instance at markerInstance from vertex buffer 1 (the sprite instances).
	void Draw(wgpu::RenderPassEncoder& pass, uint32_t drawIndex, uint32_t lastDrawIndex, uint32_t markerInstance = 0);

	void Shutdown();

}
