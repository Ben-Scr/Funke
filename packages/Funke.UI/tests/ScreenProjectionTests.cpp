#include "../src/ScreenProjection.hpp"
#include <cassert>
#include <cstdio>
#include <limits>

using namespace Funke;
using namespace Funke::UI;

int main() {
	OverlayPresentation view{ nullptr, glm::mat4(1), 0, 100, 25, 800, 400 };
	Platform::AccessibleShape shape;
	Rect result;
	auto project = [&](Rect bounds) { return ProjectWidget(view, 2, 2, bounds, result, shape); };
	assert(project({ .25f, .5f, .75f, .5f }));
	assert((result == Rect{ 200, 125, 300, 100 }));
	assert(shape.Contains(350, 150));
	assert(!project({ 2, 0, 1, 1 }));
	assert(!project({ 0, 0, 0, 1 }));
	assert(project({ -5, -5, 10, 10 }));
	assert((result == Rect{ 100, 25, 800, 400 }));

	auto& m = view.CanvasToClip;
	m[0] = { .5f, .5f, 0, 0 };
	m[1] = { -.5f, .5f, 0, 0 };
	assert(project({ 0, 0, 2, 2 }));
	assert(shape.Contains(500, 225) && !shape.Contains(120, 45));
	m[1] = m[0];
	assert(!project({ 0, 0, 2, 2 }));
	m = glm::mat4(1);
	m[3].w = -1;
	assert(!project({ 0, 0, 2, 2 }));
	m[3].w = 1;
	m[3].z = 2;
	assert(!project({ 0, 0, 2, 2 }));
	m[3].z = -.5f;
	assert(!project({ 0, 0, 2, 2 }));

	// The panel straddles the near plane. The visible half narrows with depth.
	m[3].z = 0;
	m[0].z = 1;
	m[0].w = 1;
	assert(project({ 0, 0, 2, 2 }));
	assert((result == Rect{ 500, 25, 200, 400 }));
	assert(shape.Contains(600, 225) && !shape.Contains(690, 45));
	m[0].x = std::numeric_limits<float>::quiet_NaN();
	assert(!project({ 0, 0, 2, 2 }));
	std::puts("Screen projection tests passed");
}
