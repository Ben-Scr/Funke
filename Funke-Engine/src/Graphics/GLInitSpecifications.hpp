#pragma once

#include "Collections/Color.hpp"
#include "Graphics/GLCullingMode.hpp"

namespace Funke {

	struct GLInitSpecifications {
		Color ClearColor;
		GLCullingMode CullingMode;
		// No surface and Dawn's Null device: every call is valid and no GPU is touched.
		bool Headless = false;

		GLInitSpecifications(const Color& clearColor, GLCullingMode cullMode)
			: ClearColor{ clearColor }, CullingMode{ cullMode } {
		}
	};

} // namespace Funke
