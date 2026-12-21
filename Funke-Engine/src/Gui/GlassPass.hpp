#pragma once
#include "Graphics/Backend/WebGPUBackend.hpp"
#include <glm/glm.hpp>
#include <array>
#include <span>

// Glass over the UI: a rounded box shows what is already drawn behind it, blurred and bent near its edges like a
// lens, with a tint and a rim light. Boxes that touch melt into one shape; shapes from a distance field (text) do too
// little to melt and are drawn on their own.
namespace Funke::GlassPass {
	// Target pixels, y down. Rotation is radians clockwise on screen.
	struct Shape {
		glm::vec2 Center{}, Half{};
		float Corner = 0, Rotation = 0, Blur = 0, Refraction = 0, Opacity = 1;
		glm::vec4 Tint{};
		// Melts into other merging shapes it touches; otherwise drawn alone, in order.
		bool Merge = true;
		// Corners of their own (top left, top right, bottom right, bottom left); a negative first value uses Corner.
		glm::vec4 Corners{ -1, -1, -1, -1 };
		// A filter instead of glass: what is drawn within the shape so far, through Matrix (4x5, RGBA rows with an
		// offset column) and blurred by Blur.
		bool Filter = false;
		std::array<float, 20> Matrix{ 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 1 };
		// A running border light instead of glass: SweepWidth thick, head Tint, tail SweepTail, at SweepPhase (0 to 1
		// clockwise from the top left).
		bool Sweep = false;
		float SweepPhase = 0, SweepWidth = 0;
		glm::vec4 SweepTail{};
		// A shape from a texture instead of a rounded box, such as text: its red channel is a signed distance field
		// over the quad, 0.5 at the edge, MaskRange target pixels per 0.5 step outwards or inwards. Never merges.
		wgpu::TextureView Mask;
		float MaskRange = 0;
		// The shape's own clip in target pixels (left, top, right, bottom): shapes of different containers still melt,
		// each cut to its own clip.
		glm::vec4 Clip{ -1e9f, -1e9f, 1e9f, 1e9f };
	};
	struct Scissor { uint32_t X = 0, Y = 0, Width = 0, Height = 0; };

	// Call between render passes. Reads the target through target.CopySource; without one only tint and light show.
	// Flushes the frame's commands only when more shapes than its uniform ring holds are drawn before a submit.
	void Draw(const WebGPUBackend::CurrentTargetInfo& target, std::span<const Shape> shapes, const Scissor& scissor);
	void Shutdown();
}
