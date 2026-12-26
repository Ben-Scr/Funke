// @name Pixel Look
// @target PostProcess
// @property float depthRange = 149
// @property float outline = 1 range(0, 1)
// @property float ridge = 1 range(0, 1)
// @property color ink = #2B2446
// @property vec4 veils = (0, 0, 0, 0)
// @property vec4 air = (0, 0, 0, 0)
// @property vec4 place = (0, 0, 75, 0.075)
// @property vec4 tilt = (0.7454, 0.6667, 0, 0)
// Runs at the size of the small picture. Things that stand in front of something far behind them get a dark edge of one texel, inside their own shape;
// smaller steps, such as the edge of a roof over its wall, get a lighter one. The colours stay flat.
// Smoke, sparks and lights carry 2 on top of their linear blue (see Puff.wgsl): that is taken off again, and they get no edge.
// Things that hide the player carry 2 on top of their linear red and fill every other texel (see Swatch.wgsl). veils says how far each of the four has faded: the texels between them show what is behind,
// and both are mixed into one see-through thing.
// The weather lies on top: air holds rain, fog, clouds and lightning, each 0 to 1. place is the texel of the ground in the middle of the picture, the distance of the camera and the metres of a texel;
// tilt the cosine and the sine of its pitch, and how far the wind has come, in texels.
fn linear(v: f32) -> f32 { return pow((v + 0.055) / 1.055, 2.4); }
fn shown(v: f32) -> f32 { let b = max(v, 0.0); return select(1.055 * pow(b, 1.0 / 2.4) - 0.055, b * 12.92, b < 0.0031308); }
fn unmark(v: f32) -> f32 { return shown(linear(v) - 2.0); }
fn clampTo(p: vec2<i32>) -> vec2<i32> { return clamp(p, vec2<i32>(0), vec2<i32>(textureDimensions(screenTexture)) - 1); }
fn colorAt(p: vec2<i32>) -> vec3<f32> { return textureLoad(screenTexture, clampTo(p), 0).rgb; }
fn depthAt(p: vec2<i32>) -> f32 { return sampleSceneDepth((vec2<f32>(clampTo(p)) + 0.5) / vec2<f32>(textureDimensions(screenTexture))) * material.depthRange; }
fn hash(p: vec2<f32>) -> f32 { var q = fract(vec3<f32>(p.xyx) * 0.1031); q += dot(q, q.yzx + 33.33); return fract((q.x + q.y) * q.z); }
fn spots(p: vec2<f32>) -> f32 { let i = floor(p); let f = p - i; let u = f * f * (3.0 - 2.0 * f); return mix(mix(hash(i), hash(i + vec2<f32>(1.0, 0.0)), u.x), mix(hash(i + vec2<f32>(0.0, 1.0)), hash(i + 1.0), u.x), u.y); }
// The colour of a texel without its mark, and in w how far its thing has faded: -1 for everything that does not fade.
fn plain(raw: vec3<f32>) -> vec4<f32> {
	if (raw.r > 1.33) {
		let more = vec2<f32>(step(1.33, raw.g), step(1.33, raw.b)); let i = u32(more.x + 2.0 * more.y);
		return vec4<f32>(unmark(raw.r), select(raw.g, unmark(raw.g), more.x > 0.5), select(raw.b, unmark(raw.b), more.y > 0.5), material.veils[i]);
	}
	return vec4<f32>(raw.rg, select(raw.b, unmark(raw.b), raw.b > 1.2), -1.0);
}
fn edged(color: vec3<f32>, e: f32) -> vec3<f32> {
	if (e > 0.7) { return mix(color, mix(color * vec3<f32>(0.42, 0.38, 0.52), material.ink.rgb, 0.45), material.outline); }
	if (e > 0.24) { return mix(color, min(color * 1.14 + vec3<f32>(0.02, 0.016, 0.006), vec3<f32>(1.0)), material.ridge); }
	return color;
}
// Streaks that fall through the picture: one to a cell of w by h texels, in some of them. p sticks to the town.
fn drop(p: vec2<f32>, w: f32, h: f32, long: f32, pace: f32, seed: f32) -> f32 {
	let x = p.x + floor(p.y * 0.25); let column = floor(x / w); let y = p.y - floor(globals.time * pace) + floor(hash(vec2<f32>(column, seed)) * h * 5.0); let cell = vec2<f32>(column, floor(y / h) + seed * 57.0);
	let at = floor(hash(cell) * w); return step(hash(cell + 31.7), material.air.x * 0.8) * step(abs(x - column * w - at), 0.4) * step(y - floor(y / h) * h, long);
}
fn weather(color: vec3<f32>, pixel: vec2<f32>, depth: f32) -> vec3<f32> {
	var c = color; let size = vec2<f32>(textureDimensions(screenTexture)); let off = floor(pixel) - floor(size * 0.5); let texel = material.place.w; let ca = material.tilt.x; let sa = material.tilt.y;
	// Where on the ground this texel is, in texels, and how high above it.
	let far = material.place.z - depth - 1.0; let high = far * sa - off.y * texel * ca; let ground = floor(material.place.xy + vec2<f32>(off.x, (off.y * sa + far / texel * ca) * sa) + 0.5);
	if (material.air.z > 0.0) {
		// Shadows of clouds that drift over the town.
		let q = (ground * vec2<f32>(1.0, 1.5) + vec2<f32>(material.tilt.z, material.tilt.z * 0.6)) * texel; let k = spots(q * 0.036) * 0.72 + spots(q * 0.11 + 9.0) * 0.28;
		c *= 1.0 - material.air.z * (0.13 * step(0.5, k) + 0.07 * step(0.56, k));
	}
	if (material.air.x > 0.0) {
		// A drop that hits the ground: one light texel, then a small ring.
		if (high < 0.3) {
			let cell = floor(ground / vec2<f32>(13.0, 9.0)); let beat = globals.time * 3.4 + hash(cell) * 9.0; let turn = floor(beat); let age = beat - turn; let spot = floor(vec2<f32>(hash(cell + turn * 1.7) * 9.0 + 2.0, hash(cell + turn * 2.3 + 5.0) * 7.0 + 1.0));
			let d = abs(ground - cell * vec2<f32>(13.0, 9.0) - spot); if (hash(cell + turn * 3.1) < material.air.x * 0.75 && age < 0.45 && ((age < 0.18 && d.x + d.y < 0.5) || (age >= 0.18 && ((d.x == 2.0 && d.y == 0.0) || (d.x == 1.0 && d.y == 1.0))))) { c = mix(c, vec3<f32>(0.86, 0.92, 1.0), 0.55); }
		}
		let p = floor(material.place.xy) + off; let near = drop(p, 15.0, 58.0, 11.0, 430.0, 1.0); let back = max(drop(p, 9.0, 44.0, 6.0, 300.0, 2.0), drop(p + 4.0, 11.0, 37.0, 5.0, 260.0, 3.0));
		c = mix(c, vec3<f32>(0.82, 0.89, 1.0), max(near * 0.42, back * 0.24));
	}
	if (material.air.y > 0.0) {
		// Banks of fog in steps, thinner around whatever is high.
		let q = (ground * vec2<f32>(1.0, 1.5) + vec2<f32>(material.tilt.z * 0.5, 0.0)) * texel; let k = spots(q * 0.06 + 3.0) * 0.65 + spots(q * 0.17) * 0.35; let grain = (hash(ground) - 0.5) * 0.07;
		let thick = floor((0.3 + 0.62 * k + grain) * 9.0) / 9.0 * (1.0 - 0.45 * clamp(high / 14.0, 0.0, 1.0)); c = mix(c, vec3<f32>(0.83, 0.84, 0.87), clamp(thick * material.air.y, 0.0, 0.8));
	}
	return mix(c, vec3<f32>(0.93, 0.95, 1.0), material.air.w * 0.45);
}
fn surface(in: SurfaceInput) -> SurfaceOutput {
	let p = vec2<i32>(in.pixel); let raw = in.screenColor.rgb; let own = plain(raw); let d = depthAt(p); var c = own.rgb; var deep = d;
	if (any(material.veils > vec4<f32>(0.0))) {
		var side = array<vec2<i32>, 4>(vec2<i32>(1, 0), vec2<i32>(-1, 0), vec2<i32>(0, 1), vec2<i32>(0, -1)); var front = vec4<f32>(0.0); var behind = vec4<f32>(0.0); var faded = 0.0; var reach = 0.0;
		for (var i = 0; i < 4; i++) {
			let q = p + side[i]; let t = plain(colorAt(q)); let z = depthAt(q);
			if (t.w >= 0.0 && z < d - 0.05) { front += vec4<f32>(t.rgb, 1.0); faded += t.w; } else if (t.w < 0.0 && z > d + 0.05) { behind += vec4<f32>(t.rgb, 1.0); reach += z; }
		}
		// Next to a fading thing every other texel belongs to something else, so edges are looked for diagonally.
		if (own.w >= 0.0 || front.w > 0.5) {
			let e = max(depthAt(p + vec2<i32>(1, 1)) + depthAt(p - vec2<i32>(1, 1)), depthAt(p + vec2<i32>(1, -1)) + depthAt(p + vec2<i32>(-1, 1))) - 2.0 * d; if (raw.b <= 1.2 || own.w >= 0.0) { c = edged(c, e); }
			if (own.w >= 0.0) { if (behind.w > 0.5) { c = mix(c, behind.rgb / behind.w, own.w); deep = mix(d, reach / behind.w, step(0.5, own.w)); } }
			else if (front.w > 2.5) { c = mix(front.rgb / front.w, c, faded / front.w); }
			var out: SurfaceOutput; out.color = vec4<f32>(weather(c, in.pixel, deep), 1.0); return out;
		}
	}
	if (raw.b <= 1.2) {
		let sx = depthAt(p + vec2<i32>(1, 0)) + depthAt(p - vec2<i32>(1, 0)) - 2.0 * d; let sy = depthAt(p + vec2<i32>(0, 1)) + depthAt(p - vec2<i32>(0, 1)) - 2.0 * d; c = edged(c, max(sx, sy));
	}
	var out: SurfaceOutput; out.color = vec4<f32>(weather(c, in.pixel, deep), 1.0); return out;
}
