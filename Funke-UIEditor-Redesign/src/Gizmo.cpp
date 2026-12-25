#include "Gizmo.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace Funke::UIEditor::Gizmo {
	namespace {
		constexpr float k_Pi = 3.14159265358979f;
		constexpr int k_CircleSegments = 64;

		float SegmentDistance(const glm::vec2& p, const glm::vec2& a, const glm::vec2& b) {
			const glm::vec2 ab = b - a;
			const float lengthSquared = glm::dot(ab, ab);
			const float t = lengthSquared > 1e-8f ? std::clamp(glm::dot(p - a, ab) / lengthSquared, 0.f, 1.f) : 0.f;
			return glm::length(p - (a + ab * t));
		}

		bool InsidePolygon(const glm::vec2& p, const std::vector<glm::vec2>& polygon) {
			bool inside = false;
			for (size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
				const glm::vec2& a = polygon[i];
				const glm::vec2& b = polygon[j];
				if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) inside = !inside;
			}
			return inside;
		}

		void Append(std::string& path, char command, const glm::vec2& p, const glm::vec4& rect) {
			char text[48];
			std::snprintf(text, sizeof text, "%c%.1f %.1f", command, p.x - rect.x, p.y - rect.y);
			path += text;
		}

		std::string Polyline(const std::vector<glm::vec2>& points, const glm::vec4& rect, bool closed) {
			std::string path;
			for (size_t i = 0; i < points.size(); ++i) Append(path, i == 0 ? 'M' : 'L', points[i], rect);
			if (closed && !path.empty()) path += 'Z';
			return path;
		}

		// The two axes spanning the plane a handle (or a rotation circle) lies in.
		void PlaneAxes(int normal, int& u, int& v) {
			u = normal == 0 ? 1 : 0;
			v = normal == 2 ? 1 : 2;
		}

		Handle AxisHandle(int axis) { return axis == 0 ? Handle::X : axis == 1 ? Handle::Y : Handle::Z; }
		Handle PlaneHandle(int normal) { return normal == 2 ? Handle::XY : normal == 1 ? Handle::XZ : Handle::YZ; }

		std::vector<glm::vec2> Circle(const View& view, const Frame& frame, int axis, bool& visible) {
			int u = 0, v = 0;
			PlaneAxes(axis, u, v);
			std::vector<glm::vec2> points;
			visible = true;
			for (int i = 0; i <= k_CircleSegments; ++i) {
				const float t = float(i) / k_CircleSegments * 2 * k_Pi;
				const glm::vec3 world = frame.Origin + (std::cos(t) * frame.Axes[size_t(u)] + std::sin(t) * frame.Axes[size_t(v)]) * frame.Length;
				glm::vec2 p;
				if (!Project(view, world, p)) { visible = false; return {}; }
				points.push_back(p);
			}
			return points;
		}

		std::vector<glm::vec2> PlaneQuad(const View& view, const Frame& frame, int normal, bool& visible) {
			int u = 0, v = 0;
			PlaneAxes(normal, u, v);
			const float a = frame.Length * .22f, b = frame.Length * .42f;
			const glm::vec3 du = frame.Axes[size_t(u)], dv = frame.Axes[size_t(v)];
			const glm::vec3 corners[] = { frame.Origin + du * a + dv * a, frame.Origin + du * b + dv * a, frame.Origin + du * b + dv * b, frame.Origin + du * a + dv * b };
			std::vector<glm::vec2> points;
			visible = true;
			for (const glm::vec3& corner : corners) {
				glm::vec2 p;
				if (!Project(view, corner, p)) { visible = false; return {}; }
				points.push_back(p);
			}
			return points;
		}

		// In a flat (2D) view the Z axis points at the camera: no Z handle, only the XY plane and the ring around Z.
		bool HasAxis(const View& view, Tool tool, int axis) { return !view.Flat || (tool == Tool::Rotate ? axis == 2 : axis < 2); }
		bool HasPlane(const View& view, int normal) { return !view.Flat || normal == 2; }

		// A square of half-size `half` canvas units around p.
		std::vector<glm::vec2> Square(const glm::vec2& p, float half) {
			return { p + glm::vec2(-half, -half), p + glm::vec2(half, -half), p + glm::vec2(half, half), p + glm::vec2(-half, half) };
		}
	}

	bool Project(const View& view, const glm::vec3& world, glm::vec2& out) {
		const glm::vec4 eye = view.ViewMatrix * glm::vec4(world, 1);
		if (!view.Orthographic && eye.z > -1e-4f) return false;
		const glm::vec4 clip = view.Projection * eye;
		if (std::abs(clip.w) < 1e-6f) return false;
		const glm::vec2 ndc = glm::vec2(clip) / clip.w;
		out = { view.Rect.x + (ndc.x + 1) * .5f * view.Rect.z, view.Rect.y + (1 - ndc.y) * .5f * view.Rect.w };
		return true;
	}

	Ray PointRay(const View& view, const glm::vec2& point) {
		const glm::vec2 ndc((point.x - view.Rect.x) / view.Rect.z * 2 - 1, 1 - (point.y - view.Rect.y) / view.Rect.w * 2);
		const glm::mat4 inverse = glm::inverse(view.Projection * view.ViewMatrix);
		glm::vec4 nearPoint = inverse * glm::vec4(ndc, 0, 1), farPoint = inverse * glm::vec4(ndc, 1, 1);
		nearPoint /= nearPoint.w;
		farPoint /= farPoint.w;
		Ray ray;
		ray.Origin = glm::vec3(nearPoint);
		const glm::vec3 direction = glm::vec3(farPoint) - glm::vec3(nearPoint);
		ray.Direction = glm::length(direction) > 1e-8f ? glm::normalize(direction) : glm::vec3(0, 0, -1);
		return ray;
	}

	float LengthFor(const View& view, const glm::vec3& origin, float pixels) {
		// The world size of one canvas unit at the origin: project a point one unit to the camera's right.
		const glm::vec3 right = glm::vec3(glm::inverse(view.ViewMatrix)[0]);
		glm::vec2 a, b;
		if (!Project(view, origin, a) || !Project(view, origin + glm::normalize(right), b)) return 1;
		const float perUnit = glm::length(b - a);
		return perUnit > 1e-5f ? pixels / perUnit : 1.f;
	}

	int AxisOf(Handle handle) {
		switch (handle) {
		case Handle::X: return 0;
		case Handle::Y: return 1;
		case Handle::Z: return 2;
		default: return -1;
		}
	}

	int PlaneNormalOf(Handle handle) {
		switch (handle) {
		case Handle::XY: return 2;
		case Handle::XZ: return 1;
		case Handle::YZ: return 0;
		default: return -1;
		}
	}

	static bool RectPoints(const View& view, const Frame& frame, std::array<glm::vec2, 8>& points) {
		if (!view.Flat) return false;
		for (size_t i = 0; i < Edges.size(); ++i) {
			const auto uv = (glm::vec2(Edges[i]) + 1.f) * .5f;
			const auto p = glm::mix(frame.Min, frame.Max, uv);
			if (!Project(view, frame.Origin + frame.Axes[0] * p.x + frame.Axes[1] * p.y, points[i])) return false;
		}
		return true;
	}

	Handle Pick(Tool tool, const View& view, const Frame& frame, const glm::vec2& point, float tolerance) {
		if (tool == Tool::Rect) {
			std::array<glm::vec2, 8> points;
			if (!RectPoints(view, frame, points)) return Handle::None;
			Handle nearest = Handle::None;
			for (size_t i = 0; i < points.size(); ++i) {
				float distance = glm::length(point - points[i]);
				if (distance <= tolerance) {
					tolerance = distance;
					nearest = Handle(size_t(Handle::BottomLeft) + i);
				}
			}
			return nearest;
		}
		glm::vec2 origin;
		if (!Project(view, frame.Origin, origin)) return Handle::None;
		Handle best = Handle::None;
		float bestDistance = std::numeric_limits<float>::max();
		const auto consider = [&](Handle handle, float distance) {
			if (distance <= tolerance && distance < bestDistance) { best = handle; bestDistance = distance; }
		};
		if (tool == Tool::Scale && glm::length(point - origin) <= 7 + tolerance * .5f) return Handle::Uniform;
		for (int axis = 0; axis < 3; ++axis) {
			if (!HasAxis(view, tool, axis)) continue;
			if (tool == Tool::Rotate) {
				bool visible = false;
				const std::vector<glm::vec2> circle = Circle(view, frame, axis, visible);
				if (!visible) continue;
				float distance = std::numeric_limits<float>::max();
				for (size_t i = 1; i < circle.size(); ++i) distance = std::min(distance, SegmentDistance(point, circle[i - 1], circle[i]));
				consider(AxisHandle(axis), distance);
				continue;
			}
			glm::vec2 tip;
			if (!Project(view, frame.Origin + frame.Axes[size_t(axis)] * frame.Length, tip)) continue;
			consider(AxisHandle(axis), SegmentDistance(point, origin, tip));
		}
		if (tool == Tool::Translate && best == Handle::None) {
			for (int normal = 0; normal < 3; ++normal) {
				if (!HasPlane(view, normal)) continue;
				bool visible = false;
				const std::vector<glm::vec2> quad = PlaneQuad(view, frame, normal, visible);
				if (visible && InsidePolygon(point, quad)) return PlaneHandle(normal);
			}
		}
		return best;
	}

	bool AxisParameter(const Ray& ray, const glm::vec3& origin, const glm::vec3& axis, float& t) {
		// Closest points of two lines: origin + axis * t and ray.Origin + ray.Direction * s.
		const glm::vec3 w = origin - ray.Origin;
		const float a = glm::dot(axis, axis), b = glm::dot(axis, ray.Direction), c = glm::dot(ray.Direction, ray.Direction);
		const float d = glm::dot(axis, w), e = glm::dot(ray.Direction, w);
		const float denominator = a * c - b * b;
		if (std::abs(denominator) < 1e-6f) return false;
		t = (b * e - c * d) / denominator;
		return std::isfinite(t);
	}

	bool PlaneHit(const Ray& ray, const glm::vec3& origin, const glm::vec3& normal, glm::vec3& hit) {
		const float facing = glm::dot(normal, ray.Direction);
		if (std::abs(facing) < 1e-5f) return false;
		const float distance = glm::dot(origin - ray.Origin, normal) / facing;
		if (!std::isfinite(distance)) return false;
		hit = ray.Origin + ray.Direction * distance;
		return true;
	}

	float AngleAround(const glm::vec3& axis, const glm::vec3& from, const glm::vec3& to) {
		const glm::vec3 n = glm::normalize(axis);
		const glm::vec3 a = from - n * glm::dot(from, n), b = to - n * glm::dot(to, n);
		if (glm::length(a) < 1e-6f || glm::length(b) < 1e-6f) return 0;
		return std::atan2(glm::dot(glm::cross(a, b), n), glm::dot(a, b));
	}

	float Snap(float value, float step) { return step > 0 ? std::round(value / step) * step : value; }

	std::vector<Shape> Shapes(Tool tool, const View& view, const Frame& frame) {
		std::vector<Shape> shapes;
		if (tool == Tool::Rect) {
			std::array<glm::vec2, 8> points;
			if (!RectPoints(view, frame, points)) return shapes;
			shapes.push_back({ Handle::Uniform, Polyline({ points[0], points[2], points[4], points[6] }, view.Rect, true), false, 3 });
			const float shortest = std::min(glm::length(points[0] - points[2]), glm::length(points[2] - points[4]));
			const float radius = std::clamp(shortest * .105f, 1.f, 4.f);
			const glm::vec2 dx(radius, 0), dy(0, radius);
			for (size_t i = 0; i < points.size(); ++i) {
				const auto p = points[i];
				shapes.push_back({ Handle(size_t(Handle::BottomLeft) + i),
					Polyline({ p - dx - dy, p + dx - dy, p + dx + dy, p - dx + dy }, view.Rect, true), true, 3 });
			}
			return shapes;
		}
		glm::vec2 origin;
		if (!Project(view, frame.Origin, origin)) return shapes;
		const glm::vec4& rect = view.Rect;
		if (tool == Tool::Translate) {
			for (int normal = 0; normal < 3; ++normal) {
				if (!HasPlane(view, normal)) continue;
				bool visible = false;
				const std::vector<glm::vec2> quad = PlaneQuad(view, frame, normal, visible);
				if (visible) shapes.push_back({ PlaneHandle(normal), Polyline(quad, rect, true), true, normal });
			}
		}
		for (int axis = 0; axis < 3; ++axis) {
			if (!HasAxis(view, tool, axis)) continue;
			if (tool == Tool::Rotate) {
				bool visible = false;
				const std::vector<glm::vec2> circle = Circle(view, frame, axis, visible);
				if (visible) shapes.push_back({ AxisHandle(axis), Polyline(circle, rect, false), false, axis });
				continue;
			}
			glm::vec2 tip;
			if (!Project(view, frame.Origin + frame.Axes[size_t(axis)] * frame.Length, tip)) continue;
			std::string path;
			Append(path, 'M', origin, rect);
			Append(path, 'L', tip, rect);
			const glm::vec2 direction = glm::length(tip - origin) > 1e-3f ? glm::normalize(tip - origin) : glm::vec2(1, 0);
			if (tool == Tool::Translate) {
				// An arrow head: a triangle pointing along the axis on screen.
				const glm::vec2 side(-direction.y, direction.x);
				const glm::vec2 base = tip - direction * 14.f;
				path += Polyline({ tip + direction * 2.f, base + side * 6.f, base - side * 6.f }, rect, true);
			} else {
				path += Polyline(Square(tip, 5), rect, true);
			}
			shapes.push_back({ AxisHandle(axis), path, true, axis });
		}
		if (tool == Tool::Scale) shapes.push_back({ Handle::Uniform, Polyline(Square(origin, 6), rect, true), true, 3 });
		return shapes;
	}

	std::string GridPath(const View& view, const glm::vec3& center, float extent, float step, float nearClip) {
		std::string path;
		if (step <= 0 || extent <= 0) return path;
		const float x0 = std::floor((center.x - extent) / step) * step, z0 = std::floor((center.z - extent) / step) * step;
		const int lines = std::min(int(2 * extent / step) + 1, 400);
		// A segment clipped against the near plane in eye space, then projected.
		const auto segment = [&](glm::vec3 a, glm::vec3 b) {
			glm::vec4 ea = view.ViewMatrix * glm::vec4(a, 1), eb = view.ViewMatrix * glm::vec4(b, 1);
			const float limit = -std::max(nearClip, 1e-3f);
			if (!view.Orthographic) {
				if (ea.z > limit && eb.z > limit) return;
				if (ea.z > limit) ea = eb + (ea - eb) * ((limit - eb.z) / (ea.z - eb.z));
				else if (eb.z > limit) eb = ea + (eb - ea) * ((limit - ea.z) / (eb.z - ea.z));
			}
			const auto screen = [&](const glm::vec4& eye, glm::vec2& out) {
				const glm::vec4 clip = view.Projection * eye;
				if (std::abs(clip.w) < 1e-6f) return false;
				const glm::vec2 ndc = glm::vec2(clip) / clip.w;
				out = { view.Rect.x + (ndc.x + 1) * .5f * view.Rect.z, view.Rect.y + (1 - ndc.y) * .5f * view.Rect.w };
				return true;
			};
			glm::vec2 pa, pb;
			if (!screen(ea, pa) || !screen(eb, pb)) return;
			Append(path, 'M', pa, view.Rect);
			Append(path, 'L', pb, view.Rect);
		};
		for (int i = 0; i < lines; ++i) {
			const float x = x0 + float(i) * step, z = z0 + float(i) * step;
			segment({ x, 0, z0 }, { x, 0, z0 + float(lines - 1) * step });
			segment({ x0, 0, z }, { x0 + float(lines - 1) * step, 0, z });
		}
		return path;
	}

}
