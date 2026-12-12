#pragma once
#include "Collections/Color.hpp"
#include "Collections/Vec2.hpp"
#include "Core/Export.hpp"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Funke {

	struct Mesh2DVertex {
		Vec2 Position{ 0.0f, 0.0f };
		// Top-left texture origin, like sprites.
		Vec2 UV{ 0.0f, 0.0f };
		Funke::Color Color{ 1.0f, 1.0f, 1.0f, 1.0f };
	};

	struct Mesh2DData {
		std::vector<Mesh2DVertex> Vertices;
		// Triangle list; both windings are drawn.
		std::vector<uint32_t> Indices;
		Vec2 BoundsMin{ 0.0f, 0.0f };
		Vec2 BoundsMax{ 0.0f, 0.0f };
		// Bumped by every SetData, so cached geometry can tell a change apart.
		uint32_t Revision = 0;
	};

	inline constexpr uint64_t k_RuntimeMesh2DIdBase = 0xF2D0000000000000ULL;

	// In-memory 2D meshes owned by code (MeshRenderer2DComponent::Mesh), keyed by id. Main thread.
	class FUNKE_API Mesh2DLibrary {
	public:
		Mesh2DLibrary() = delete;

		// New empty mesh; ids are never reused within a process.
		static uint64_t Create();
		// False for ids that are not live, or indices pointing past the vertices. A trailing partial triangle is dropped.
		static bool SetData(uint64_t id, std::vector<Mesh2DVertex>&& vertices, std::vector<uint32_t>&& indices);
		// nullptr for unknown ids. Borrowed until the next SetData/Destroy of that mesh.
		static const Mesh2DData* Get(uint64_t id);
		static bool IsLive(uint64_t id);
		static bool Destroy(uint64_t id);
		// End of Play mode: meshes scripts built must not outlive the session.
		static void DestroyAll();
		static size_t Count();
	};

}
