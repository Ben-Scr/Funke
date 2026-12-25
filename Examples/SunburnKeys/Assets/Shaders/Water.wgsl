// @name Water
// @target Mesh3D
// @property float texel = 0.075
// @property color sea = #2B9FA0
// @property color light = #55BFB4
// @property color foam = #F2F2DF
// @property vec4 sun = (-0.299, 0.669, 0.68, 0)
// @property float shore = 0 range(0, 1)
// Flat sea on the pixel grid of the picture, eight steps a second. With shore on, u says how far out the water is (0 = 0.6 m up the beach, 1 = 9 m out) and foam runs along it.
fn hash(p: vec2<f32>) -> f32 { var q = fract(vec3<f32>(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	let r = 0.70710678; let w = in.worldPosition.xz; let g = floor(vec2<f32>((w.x - w.y) * r / material.texel, (w.x + w.y) * r / (material.texel * 1.5))); let q = g * vec2<f32>(material.texel, material.texel * 1.5);
	let t = floor(globals.time * 8.0) / 8.0;
	var c = material.sea.rgb;
	// Short light strokes in rows, every row with its own pace.
	let row = floor(g.y / 9.0); let line = g.y - row * 9.0; let drift = q.x + sin(row * 12.7) * 40.0 + t * (0.25 + 0.4 * hash(vec2<f32>(row, 3.0)));
	let place = floor(drift / 6.5); let along = drift - place * 6.5; let which = hash(vec2<f32>(place, row)); let long = 0.5 + 1.5 * hash(vec2<f32>(row, place + 9.0));
	if (which > 0.72 && line == 3.0 && along < long) { c = material.light.rgb; }
	if (which > 0.72 && line == 4.0 && along > long * 0.45 && along < long * 1.5) { c = material.light.rgb; }
	if (which > 0.965 && line == 3.0 && along > long * 0.2 && along < long * 0.5) { c = material.foam.rgb; }
	if (material.shore > 0.5) {
		let d = in.uv.x * 9.6 - 0.6; let beat = 0.5 + 0.5 * sin(t * 0.9 + w.x * 0.05 - w.y * 0.04);
		let edge = 0.1 + 0.75 * beat + 0.16 * sin(w.x * 1.1 + w.y * 1.3 + t) + 0.12 * sin(w.x * 0.43 - w.y * 0.57);
		if (d < edge) { c = mix(material.light.rgb, material.foam.rgb, step(edge - 0.42, d)); }
		else if (d < 2.6 + 0.5 * sin(w.x * 0.31 + w.y * 0.23) + 0.2 * sin(w.x * 1.3 - w.y * 1.1 + t)) { c = material.light.rgb; }
		if (d < edge - 1.15) { discard; }
	}
	out.baseColor = c; out.metallic = 0.0; out.roughness = 1.0; out.normal = material.sun.xyz;
	return out;
}
