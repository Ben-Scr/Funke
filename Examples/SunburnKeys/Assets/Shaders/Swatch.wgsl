// @name Swatch
// @target Mesh3D
// @property texture swatches = white
// @property float night = 0 range(0, 1)
// @property vec4 sun = (-0.299, 0.669, 0.68, 0)
// @property instance vec4 own = (0, 0, 0, 0)
// @displacement 0.4
// @property vec4 openAt = (0, 0, 0, 0)
// @property vec4 openTo = (0, 1, 0, 2)
// One material for every model. The cell of Swatches.png decides colour and behaviour (see Tools/palette.py):
// rows 8 and 9 are leaves with four tones, 12 takes a colour of the renderer (its own, then the second one, then the skin), 13 are windows that light up at night,
// 14 are lamps switched by bits (1 head, 2 brake, 4 red siren, 8 blue siren, 16 left and 32 right indicator, 64 broken glass, 128 burnt; on traffic lights 1 red, 2 yellow, 4 green; bulbs follow the night), 15 always glows.
// own.x holds the bits of the lamps, own.y the skin and own.z the second colour, each packed as 0xRRGGBB (see Tint.Pack).
// Light falls in four steps instead of a gradient, so a wall has one colour. sun points towards the light.
fn hash3(p: vec3<f32>) -> f32 { var q = fract(p * 0.1031); q += dot(q, q.zyx + 31.32); return fract((q.x + q.y) * q.z); }
fn bit(value: f32, b: f32) -> f32 { return step(0.5, fract(floor(value / b + 0.001) * 0.5) * 2.0); }
fn unpack(v: f32) -> vec3<f32> { let i = u32(v + 0.5); return vec3<f32>(f32((i >> 16u) & 255u), f32((i >> 8u) & 255u), f32(i & 255u)) / 255.0; }
// own.w: how far the front, the rear, the left and the right side of a car are pushed in, 0 to 31 each, five bits after five bits. Every corner of the model gives way by its own amount.
fn vertex(v: VertexData) -> VertexData {
	var out = v; let w = instance.own.w; let d = floor(vec4<f32>(w, w / 32.0, w / 1024.0, w / 32768.0)) % 32.0 / 31.0; let p = v.localPosition;
	if (w > 0.0) {
		let r = vec3<f32>(hash3(floor(p * 7.0 + 0.5) + 3.0), hash3(floor(p * 7.0 + 0.5) + 11.0), hash3(floor(p * 7.0 + 0.5) + 23.0)) ;
		let front = smoothstep(0.7, 2.2, -p.z) * d.x; let rear = smoothstep(0.7, 2.2, p.z) * d.y; let left = smoothstep(0.45, 0.95, -p.x) * d.z; let right = smoothstep(0.45, 0.95, p.x) * d.w;
		let pushed = vec3<f32>((left - right) * (0.08 + 0.2 * r.x) + (r.z - 0.5) * 0.14 * (front + rear), -(front + rear) * 0.12 * r.y * step(0.6, p.y), (front - rear) * (0.1 + 0.3 * r.y) + (r.x - 0.5) * 0.1 * (left + right));
		out.localPosition = p + pushed; out.worldPosition = v.worldPosition + (v.model * vec4<f32>(pushed, 0.0)).xyz;
	}
	return out;
}
fn surface(in: SurfaceInput) -> SurfaceOutput {
	// Whatever stands between the camera and the player gets a round opening. Only things higher than openTo.w above the ground do.
	let away = in.worldPosition - material.openAt.xyz; let near = dot(away, material.openTo.xyz);
	if (near > 1.6 && in.worldPosition.y > material.openAt.y + material.openTo.w && length(away - material.openTo.xyz * near) < material.openAt.w) { discard; }
	var out = defaultSurface(in);
	var cell = floor(in.uv * 16.0);
	let n = normalize(in.worldNormal); let lit = dot(n, material.sun.xyz);
	var level = select(select(select(0.0, 0.45, lit > 0.15), 0.72, lit > 0.4), 1.0, lit > 0.6);
	if (n.y > 0.93) { level = 1.0; } else if (abs(n.y) < 0.3) { level = level * 0.92; }
	if (cell.y == 8.0 || cell.y == 9.0) {
		let spot = hash3(floor(in.worldPosition * vec3<f32>(3.1, 4.2, 3.1)) + 5.0) * 0.5 - 0.25; let t = lit + spot;
		cell.x = floor(cell.x / 4.0) * 4.0 + select(select(select(3.0, 2.0, t > -0.12), 1.0, t > 0.32), 0.0, t > 0.8);
		level = 1.0;
	}
	let c = textureSampleLevel(swatches, swatchesSampler, (cell + 0.5) / 16.0, 0.0).rgb;
	out.baseColor = c; out.metallic = 0.0; out.roughness = 1.0; out.emissive = vec3<f32>(0.0);
	let s = floor(instance.own.x + 0.5);
	if (cell.y == 12.0) { out.baseColor = c * select(select(unpack(instance.own.y), unpack(instance.own.z), cell.x < 8.0), in.color.rgb, cell.x < 4.0); }
	// The windows of a car: the plain cells glass, glass_l and glass_d, number 78 to 80. Broken ones are holes with a few bright splinters left at the edges.
	else if (bit(s, 64.0) > 0.5 && abs(cell.y * 16.0 + cell.x - 79.0) < 1.5) { let crack = hash3(floor(in.localPosition * 6.0) + 2.0); out.baseColor = select(vec3<f32>(0.075, 0.07, 0.13), vec3<f32>(0.72, 0.84, 0.9), crack > 0.86); }
	else if (cell.y == 13.0) {
		let part = vec3<f32>(floor(cell.x / 4.0), floor(in.localPosition.y / 2.1 + 0.2), floor(in.localPosition.x / 4.4));
		let on = step(hash3(part * vec3<f32>(1.0, 4.0, 9.0) + floor(in.objectPosition.xzx) * 0.37 + 7.0) * 1.5 + 0.12, material.night) * step(abs(n.y), 0.5);
		out.emissive = srgbToLinear(vec3<f32>(1.0, 0.82, 0.46)) * on * 0.95;
		out.baseColor = c * (1.0 - on * 0.6);
	}
	else if (cell.y == 14.0) {
		var on = 0.0; var off = 0.72;
		if (cell.x == 0.0) { on = bit(s, 2.0) + bit(s, 1.0) * 0.25; }
		else if (cell.x == 1.0) { on = bit(s, 1.0); }
		else if (cell.x == 2.0) { on = bit(s, 4.0); }
		else if (cell.x == 3.0) { on = bit(s, 8.0); }
		else if (cell.x == 5.0) { on = bit(s, 16.0); off = 0.5; }
		else if (cell.x == 6.0) { on = bit(s, 32.0); off = 0.5; }
		else if (cell.x == 7.0) { on = bit(s, 1.0); off = 0.24; }
		else if (cell.x == 8.0) { on = bit(s, 2.0); off = 0.24; }
		else if (cell.x == 9.0) { on = bit(s, 4.0); off = 0.24; }
		else { on = step(0.35, material.night); }
		out.emissive = srgbToLinear(c) * on * 0.8;
		out.baseColor = c * mix(off, 1.0, on);
	}
	else if (cell.y == 15.0) { out.emissive = srgbToLinear(c) * mix(0.35, 1.0, material.night); out.baseColor = c * 0.65; }
	if (bit(s, 128.0) > 0.5) { let ash = hash3(floor(in.localPosition * 6.0) + 9.0); out.baseColor = mix(vec3<f32>(0.1, 0.09, 0.12), out.baseColor * 0.3, 0.35) + select(0.0, 0.07, ash > 0.72); out.emissive = vec3<f32>(0.0); }
	// A normal that meets the sun at exactly the angle whose light is wanted.
	let l = material.sun.xyz; let side = normalize(cross(l, vec3<f32>(0.31, 0.9, 0.17)));
	out.normal = normalize(l * level + side * sqrt(max(0.0, 1.0 - level * level)));
	return out;
}
