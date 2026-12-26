// @name Keller Gloom
// @target Mesh3D

// What lies behind a door: slow violet fog that thins towards the top. The renderer's colour tints it.
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	let p = in.worldPosition.xy;
	let t = globals.time * 0.35;
	let a = sin(p.x * 2.1 + t + 1.7 * sin(p.y * 1.3 - t * 0.7)) * 0.5 + 0.5;
	let b = sin(p.x * 3.7 - t * 1.3 + 2.1 * sin(p.y * 2.3 + t * 0.9)) * 0.5 + 0.5;
	let low = 1.0 - smoothstep(0.2, 3.3, p.y);
	out.baseColor = vec3<f32>(0.03, 0.018, 0.055) + in.color.rgb * (0.16 + 0.85 * a * b) * low + in.color.rgb * 0.05;
	out.unlit = true;
	return out;
}
