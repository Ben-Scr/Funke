// @name Keller Rug
// @target Mesh3D
// @blend Alpha

// A round, worn carpet: rings, a zigzag border and tassels, all from the distance to its middle.
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	let q = in.uv * 2.0 - 1.0;
	let d = length(q);
	let a = atan2(q.y, q.x) / 6.2831853 + 0.5;
	let red = vec3<f32>(0.50, 0.15, 0.17); let gold = vec3<f32>(0.80, 0.55, 0.22); let night = vec3<f32>(0.17, 0.12, 0.29); let cream = vec3<f32>(0.80, 0.71, 0.57);
	let px = max(fwidth(d), 0.0015);
	let petal = abs(fract(a * 10.0) - 0.5) * 2.0;
	let zig = abs(fract(a * 28.0) - 0.5) * 2.0;
	// Every border is as soft as one pixel, or the far side of the carpet would crawl.
	var c = mix(red, gold, 1.0 - smoothstep(-px, px, d - (0.30 - 0.12 * petal)));
	c = mix(c, night, 1.0 - smoothstep(-px, px, d - 0.10));
	let band = smoothstep(-px, px, d - 0.46) * (1.0 - smoothstep(-px, px, d - 0.68));
	c = mix(c, mix(night, cream, smoothstep(-px, px, d - (0.52 + 0.10 * zig))), band);
	for (var i = 0; i < 3; i++) { let at = array<f32, 3>(0.45, 0.69, 0.87)[i]; c = mix(c, gold, 1.0 - smoothstep(0.010 - px, 0.010 + px, abs(d - at))); }
	let weave = 0.90 + 0.10 * sin(in.worldPosition.x * 95.0) * sin(in.worldPosition.z * 95.0);
	let worn = 0.84 + 0.16 * sin(in.worldPosition.x * 2.3 + 1.0) * sin(in.worldPosition.z * 3.1);
	let tassel = step(0.5, fract(a * 90.0));
	out.baseColor = select(c * weave * worn, cream * 0.8, d > 0.93);
	out.alpha = select(1.0 - smoothstep(0.93, 0.935, d), tassel * (1.0 - smoothstep(0.985, 1.0, d)), d > 0.93);
	out.roughness = 0.95;
	return out;
}
