// @name Stain
// @target Mesh3D
// @property color tint = #7A1E2C
// @property vec4 sun = (-0.299, 0.669, 0.68, 0)
// A flat blot with a ragged edge. The whole part of uv.x / 2 is its number, so each looks different.
fn hash2(p: vec2<f32>) -> f32 { var q = fract(vec3<f32>(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	let n = floor(in.uv.x * 0.5); let p = vec2<f32>(in.uv.x - n * 2.0, in.uv.y) * 2.0 - 1.0; let a = atan2(p.y, p.x); let k = hash2(vec2<f32>(n, 3.0)) * 6.28;
	let edge = 0.62 + 0.16 * sin(a * 3.0 + k) + 0.12 * sin(a * 5.0 - k * 2.0) + 0.08 * sin(a * 9.0 + k * 3.0); let drop = step(0.9, hash2(floor(p * 7.0) + n * 7.0)) * step(length(p), 0.95);
	if (length(p) > edge && drop < 0.5) { discard; }
	out.baseColor = material.tint.rgb * select(1.0, 1.16, length(p) > edge - 0.2); out.normal = normalize(material.sun.xyz); out.metallic = 0.0; out.roughness = 1.0;
	return out;
}
