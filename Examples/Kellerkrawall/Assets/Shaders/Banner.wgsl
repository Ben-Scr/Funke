// @name Keller Banner
// @target Mesh3D
// @cull None
// @displacement 0.2

// Cloth that hangs from its rod and moves more the further down it is. A star on a two-coloured field.
fn vertex(v: VertexData) -> VertexData {
	var o = v;
	let low = clamp(v.uv.y, 0.0, 1.0);
	let t = globals.time * 1.3 + v.worldPosition.x * 1.4;
	o.worldPosition.z += (0.07 * sin(t + v.uv.x * 2.4) + 0.03 * sin(t * 2.3 + v.uv.y * 5.0)) * low;
	o.worldPosition.x += 0.03 * sin(t * 0.8) * low;
	return o;
}
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	let gold = vec3<f32>(0.90, 0.66, 0.24);
	let q = (in.uv - vec2<f32>(0.5, 0.40)) * vec2<f32>(1.0, 1.4);
	// Five-pointed star: fold the plane into one spike and measure against its edge.
	let slice = 1.2566371;
	let a = abs(fract(atan2(q.x, -q.y) / slice + 0.5) - 0.5) * slice;
	let p = length(q) * vec2<f32>(cos(a), sin(a));
	let tip = vec2<f32>(0.33, 0.0); let dent = 0.145 * vec2<f32>(cos(slice * 0.5), sin(slice * 0.5));
	let side = dent - tip;
	let star = step(0.0, (side.x * (p.y - tip.y) - side.y * (p.x - tip.x)) * (side.y * tip.x - side.x * tip.y));
	let trim = max(step(0.42, abs(in.uv.x - 0.5)), step(in.uv.y, 0.06));
	out.baseColor = mix(in.color.rgb, gold, max(star, trim)) * (0.93 + 0.07 * sin(in.uv.y * 220.0));
	out.roughness = 0.9;
	return out;
}
