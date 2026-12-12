#pragma once
#include "Collections/Color.hpp"
#include "Core/Export.hpp"

#include <cstdint>

namespace Funke {
	// Draws a runtime 2D mesh (Mesh2DLibrary, built from C# with Mesh2D) in the entity's frame, sorted with sprites.
	// Plain data: the Funke.Native mirror (NativeMeshRenderer2D) covers the whole struct.
	struct FUNKE_API MeshRenderer2DComponent {
		// Mesh2DLibrary id; 0 or a destroyed mesh draws nothing. Runtime only, never saved.
		uint64_t Mesh = 0;
		// Texture asset GUID sampled with the vertex UVs; 0 = white.
		uint64_t Texture = 0;
		// Multiplies the vertex colors.
		Funke::Color Color{ 1.0f, 1.0f, 1.0f, 1.0f };
		short SortingOrder = 0;
		uint8_t SortingLayer = 0;
	};
}
