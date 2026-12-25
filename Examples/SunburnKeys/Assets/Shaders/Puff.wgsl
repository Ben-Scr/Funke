// @name Puff
// @target Mesh3D
// @cull None
// @property float texel = 0.075
// @property float night = 0 range(0, 1)
// Smoke, sparks, flames. The whole numbers of the texture coordinates hold the colour, the shape and how much is gone already (see Puffs.Pack).
// 2 on top of the blue tells PixelLook.wgsl to draw no dark edge around it.
fn part(v: f32, below: f32, count: f32) -> f32 { return floor(v / below) % count; }
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	let code = floor(in.uv * 0.5); let p = in.uv - code * 2.0 - 0.5; let q = p * 2.0 - 1.0;
	var c = vec3<f32>(part(code.x, 64.0, 32.0) / 31.0, code.x % 64.0 / 63.0, part(code.y, 256.0, 32.0) / 31.0);
	let gone = part(code.y, 16.0, 16.0) / 15.0; let shape = part(code.y, 4.0, 4.0); let kind = code.y % 4.0;
	var d = 0.0;
	if (shape == 1.0) {
		// A cloud of three round lumps, light at the top left and darker below.
		let s = select(-1.0, 1.0, kind >= 2.0); let k = select(0.0, 0.12, kind % 2.0 == 1.0);
		let u = (q - vec2<f32>(0.0, 0.18)) / 0.8; let v = (q - vec2<f32>(-0.38 * s, -0.24 - k)) / 0.6; let w = (q - vec2<f32>(0.42 * s, -0.3 + k)) / 0.54;
		// The lump in front decides the light: a bright cap towards the sun, a dark crescent away from it.
		var l = u; if (dot(w, w) < 1.0) { l = w; } if (dot(v, v) < 1.0) { l = v; } d = min(length(u), min(length(v), length(w)));
		if (length(l - vec2<f32>(-0.3, 0.4)) < 0.52) { c = min(c * 1.12 + 0.035, vec3<f32>(1.0)); } else if (length(l - vec2<f32>(-0.22, 0.3)) > 1.02) { c = c * vec3<f32>(0.82, 0.8, 0.88); }
	}
	else if (shape == 2.0) { d = length(q); }
	else if (shape == 3.0) { let w = 1.0 - max(0.0, q.y + 0.35) * 0.72; d = length(vec2<f32>(q.x / max(w, 0.05), min(q.y + 0.2, 0.0) * 1.25)); if (q.y > 0.96) { d = 2.0; } }
	if (d > 1.0) { discard; }
	// It falls apart from the edge inwards, texel by texel.
	let g = floor(in.uv * 0.0 + vec2<f32>(dot(in.worldPosition, vec3<f32>(0.70710678, 0.0, -0.70710678)), in.worldPosition.y * 1.25) / material.texel); let grid = fract(sin(dot(g, vec2<f32>(12.9898, 78.233))) * 43758.547);
	if (gone > 0.0 && grid * 0.65 + (1.0 - d) * 0.35 < gone) { discard; }
	out.baseColor = c; out.unlit = true; out.emissive = vec3<f32>(0.0, 0.0, 2.0);
	return out;
}
