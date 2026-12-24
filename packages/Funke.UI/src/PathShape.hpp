#pragma once
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

// Vector shapes for Kind::Path: SVG path data flattened to polylines and rasterized on the CPU into anti-aliased
// RGBA, which hosts upload as one texture per shape.
namespace Funke::UI::PathShape {
	struct Point { float X = 0, Y = 0; };
	// A subpath's points in Outline::Points; closed subpaths stroke back to their first point.
	struct Contour { uint32_t First = 0, Count = 0; bool Closed = false; };
	struct Outline {
		std::vector<Point> Points;
		std::vector<Contour> Contours;
		// Every point the data names, moves included, so "M0 0 M24 24" frames an icon like an SVG viewBox.
		float MinX = 0, MinY = 0, MaxX = 0, MaxY = 0;
		bool HasBounds = false;
	};
	// SVG path data: M L H V C S Q T A Z, absolute and relative. Curves become segments that stay within `tolerance`
	// path units of the true curve. Returns false on malformed data, keeping what parsed before the error.
	bool Parse(std::string_view data, Outline& out, float tolerance = .25f);

	// A path that is nothing but one circular arc ("M x y A r r ..."), or a whole circle, with moves before it allowed:
	// dials, gauges and progress rings. Hosts draw its stroke directly instead of rasterizing it for every value.
	// Degrees run clockwise from Start (0 points right); Sweep is 0 to 360. Centered: the bounds' center, which conic
	// gradients turn around, is the arc's own.
	struct ArcLine { float X = 0, Y = 0, Radius = 0, Start = 0, Sweep = 0; bool Centered = false; };
	bool ParseArc(std::string_view data, ArcLine& arc);

	struct Style {
		// 0xRRGGBBAA; zero draws no fill or no stroke.
		uint32_t Fill = 0, FillEnd = 0;
		// Gradient from Fill to FillEnd across the shape's bounds: degrees for linear (0 left to right), or radial
		// from the center outwards.
		float Angle = 0;
		bool Radial = false, EvenOdd = false;
		// Conic: around the center of the shape's bounds from Angle clockwise over Span degrees.
		bool Conic = false;
		float Span = 360;
		uint32_t Stroke = 0;
		// A gradient outline: Stroke runs to StrokeEnd the way the fill's gradient runs (Angle, Radial, Conic).
		uint32_t StrokeEnd = 0;
		// In output pixels. Dash > 0 alternates dashes and gaps of that length, shifted by DashOffset.
		float StrokeWidth = 0, Dash = 0, DashOffset = 0;
		// Extra gradient colors between Fill (at 0) and FillEnd (at 1), by position.
		std::vector<std::pair<float, uint32_t>> Stops;
	};
	// Gradient stops as text: "position color" pairs, positions 0 to 1 and colors #RRGGBB or #RRGGBBAA, separated by
	// spaces or commas ("0.4 #ff8800, 0.7 #ffd34f"). False on malformed text.
	bool ParseStops(std::string_view text, std::vector<std::pair<float, uint32_t>>& stops);
	// The shadow cast inside a shape by its own edge, from a coverage mask: as if light came through a hole the shape's
	// size, moved by (dx, dy) and blurred over `blur` pixels. White RGBA with the shadow in alpha.
	void InnerShadow(const std::vector<uint8_t>& coverage, int width, int height, float dx, float dy, float blur, std::vector<uint8_t>& rgba);
	// Pixel = point * Scale + Offset. Writes width * height straight-alpha RGBA texels, top row first.
	void Rasterize(const Outline& outline, const Style& style, float scaleX, float scaleY, float offsetX, float offsetY,
		int width, int height, std::vector<uint8_t>& rgba);
	// The same pixels, but only the square tiles of the shape that hold any, packed into a sheet: a few sparks spread
	// over the screen, or a thin ring, are nearly all empty.
	constexpr int k_TileSize = 32;
	// `Span` tiles in a row from column X, row Y. Solid: one color throughout, so the span shares a single cell.
	struct Tile { uint16_t X = 0, Y = 0, Span = 1; bool Solid = false; uint32_t Cell = 0; };
	struct Tiles {
		int Width = 0, Height = 0;
		std::vector<uint8_t> Rgba;
		// Cell i starts at (i % Columns, i / Columns) * (k_TileSize + 2) in the sheet
		// and repeats one pixel of its surroundings on every side, so filtering shows no seams.
		int Columns = 0;
		std::vector<Tile> Cells;
	};
	// False once the sheet would hold more than `share` of the shape's pixels; `out` is then incomplete.
	bool RasterizeTiles(const Outline& outline, const Style& style, float scaleX, float scaleY, float offsetX, float offsetY,
		int width, int height, float share, Tiles& out);
	// A signed distance field of a coverage mask (one byte per pixel) as RGBA: red is 0.5 at the edge, rising inside and
	// falling outside by 0.5 per `range` pixels. Used for glass text, whose edges bend like a lens.
	// `grow` moves the edge outwards by that many pixels (synthetic bold).
	void DistanceField(const std::vector<uint8_t>& alpha, int width, int height, float range, std::vector<uint8_t>& rgba, float grow = 0);
	// Gaussian-like blur of the alpha channel (three box passes), for soft shadows of a shape. Color becomes white.
	void BlurAlpha(std::vector<uint8_t>& rgba, int width, int height, float radius);
}
