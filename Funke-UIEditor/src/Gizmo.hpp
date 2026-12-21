#pragma once
// Transform gizmo math for the Editor View: handle shapes in canvas units (drawn as Funke.UI Path widgets over the
// view's image), picking a handle under the pointer, and the drag math of moving, rotating and scaling. Pure glm, so
// the editor tests check it without a window.
#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace Funke::UIEditor::Gizmo {
	enum class Tool : uint8_t { Translate, Rotate, Scale, Rect };
	enum class Handle : uint8_t { None, X, Y, Z, XY, XZ, YZ, Uniform, BottomLeft, Bottom, BottomRight, Right, TopRight, Top, TopLeft, Left };
	inline constexpr std::array<glm::ivec2, 8> Edges{{
		{ -1,-1 }, { 0,-1 }, { 1,-1 }, { 1,0 }, { 1,1 }, { 0,1 }, { -1,1 }, { -1,0 }
	}};
	inline glm::ivec2 Edge(Handle h) { return Edges[size_t(h) - size_t(Handle::BottomLeft)]; }

	struct Ray {
		glm::vec3 Origin{ 0 }, Direction{ 0, 0, -1 };
	};

	// A camera picture shown in a rectangle of the canvas.
	struct View {
		glm::mat4 ViewMatrix{ 1 }, Projection{ 1 };
		// Canvas rectangle of the picture: x, y, width, height.
		glm::vec4 Rect{ 0, 0, 1, 1 };
		bool Orthographic = false;
		// Constrain editing to XY (X/Y handles and Z rotation) with either camera projection.
		bool Flat = false;
		glm::vec3 CameraPosition{ 0 };
	};

	// Where the gizmo sits: the selection's pivot and the axes it moves along (world, or the entity's own).
	struct Frame {
		glm::vec3 Origin{ 0 };
		std::array<glm::vec3, 3> Axes{ glm::vec3(1, 0, 0), glm::vec3(0, 1, 0), glm::vec3(0, 0, 1) };
		// World length of an axis handle, so it covers the same pixels at any distance.
		float Length = 1;
		glm::vec2 Min{ -.5f }, Max{ .5f };
	};

	// A world point in canvas units; false behind the camera.
	bool Project(const View& view, const glm::vec3& world, glm::vec2& out);
	// The ray under a canvas point.
	Ray PointRay(const View& view, const glm::vec2& point);
	// The world length that spans `pixels` canvas units at the origin's distance.
	float LengthFor(const View& view, const glm::vec3& origin, float pixels);

	// The handle under the point within `tolerance` canvas units, nearest first.
	Handle Pick(Tool tool, const View& view, const Frame& frame, const glm::vec2& point, float tolerance = 8);

	// Closest point of the axis line through origin to the ray, as the distance along the axis; false when the ray
	// runs along the axis.
	bool AxisParameter(const Ray& ray, const glm::vec3& origin, const glm::vec3& axis, float& t);
	bool PlaneHit(const Ray& ray, const glm::vec3& origin, const glm::vec3& normal, glm::vec3& hit);
	// The signed angle (radians) from `from` to `to` around axis, both seen from origin.
	float AngleAround(const glm::vec3& axis, const glm::vec3& from, const glm::vec3& to);
	// Rounds to multiples of step (no change for step <= 0).
	float Snap(float value, float step);

	// One drawn part of the gizmo: SVG path data in canvas units relative to the view's rectangle.
	struct Shape {
		Handle Part = Handle::None;
		std::string Path;
		bool Filled = false;
		// Axis 0..2 for its color, 3 for the uniform/center part.
		int Axis = 0;
	};
	std::vector<Shape> Shapes(Tool tool, const View& view, const Frame& frame);
	// Lines of the y = 0 plane every `step` units within `extent` of center, clipped at the near plane.
	std::string GridPath(const View& view, const glm::vec3& center, float extent, float step, float nearClip);
	// Cell edges straddle snap points. Limit iteration even at extreme zoom or large world coordinates.
	template<class Draw>
	void GridLines2D(glm::vec2 lo, glm::vec2 hi, glm::vec2 step, Draw draw) {
		if (step.x <= 0 || step.y <= 0 || hi.x <= lo.x || hi.y <= lo.y) return;
		const glm::vec2 start = (glm::ceil(lo / step - .5f) + .5f) * step;
		for (int i = 0; i < 400; ++i) {
			const auto p = start + float(i) * step;
			if (p.x > hi.x && p.y > hi.y) break;
			if (p.x <= hi.x) draw(glm::vec2(p.x, lo.y), glm::vec2(p.x, hi.y));
			if (p.y <= hi.y) draw(glm::vec2(lo.x, p.y), glm::vec2(hi.x, p.y));
		}
	}

	template<class Draw>
	void GridLines2D(glm::vec2 lo, glm::vec2 hi, float step, Draw draw) {
		GridLines2D(lo, hi, glm::vec2(step), draw);
	}

	// The axis (0..2) a handle moves along, -1 for planes and uniform.
	int AxisOf(Handle handle);
	// The normal axis of a plane handle (XY -> 2), -1 for others.
	int PlaneNormalOf(Handle handle);
}
