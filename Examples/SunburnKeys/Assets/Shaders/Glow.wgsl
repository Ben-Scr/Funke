// @name Glow
// @target Mesh3D
// @cull None
// @property color tint = #FFF0B4
// @property float ring = 0 range(0, 1)
// One bright colour, whatever the light, and without a dark edge (see Puff.wgsl). ring: only a dashed circle that turns in steps is left of a square. For the lines of bullets and for things to pick up.
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	out.baseColor = material.tint.rgb; out.unlit = true; out.emissive = vec3<f32>(0.0, 0.0, 2.0);
	if (material.ring > 0.5) {
		let p = in.uv * 2.0 - 1.0; let r = length(p); let turn = fract(atan2(p.y, p.x) / 6.2831853 * 4.0 + floor(globals.time * 6.0) / 12.0);
		if (r > 0.96 || r < 0.74 || turn > 0.62) { discard; }
	}
	return out;
}
