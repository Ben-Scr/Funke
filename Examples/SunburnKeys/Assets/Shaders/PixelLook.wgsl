// @name Pixel Look
// @target PostProcess
// @property float depthRange = 149
// @property float outline = 1 range(0, 1)
// @property float ridge = 1 range(0, 1)
// @property color ink = #2B2446
// Runs at the size of the small picture. Things that stand in front of something far behind them get a dark edge of one texel, inside their own shape;
// smaller steps, such as the edge of a roof over its wall, get a lighter one. The colours stay flat.
// Smoke, sparks and lights carry 2 on top of their linear blue (see Puff.wgsl): that is taken off again, and they get no edge.
fn linear(v: f32) -> f32 { return pow((v + 0.055) / 1.055, 2.4); }
fn depthAt(uv: vec2<f32>) -> f32 { return sampleSceneDepth(uv) * material.depthRange; }
fn surface(in: SurfaceInput) -> SurfaceOutput {
	let px = 1.0 / vec2<f32>(textureDimensions(screenTexture));
	var c = in.screenColor.rgb;
	if (c.b > 1.2) { let b = max(linear(c.b) - 2.0, 0.0); c.b = select(1.055 * pow(b, 1.0 / 2.4) - 0.055, b * 12.92, b < 0.0031308); var plain: SurfaceOutput; plain.color = vec4<f32>(c, 1.0); return plain; }
	let d = depthAt(in.uv);
	let sx = depthAt(in.uv + vec2<f32>(px.x, 0.0)) + depthAt(in.uv - vec2<f32>(px.x, 0.0)) - 2.0 * d;
	let sy = depthAt(in.uv + vec2<f32>(0.0, px.y)) + depthAt(in.uv - vec2<f32>(0.0, px.y)) - 2.0 * d;
	let e = max(sx, sy);
	if (e > 0.7) { c = mix(c, mix(c * vec3<f32>(0.42, 0.38, 0.52), material.ink.rgb, 0.45), material.outline); }
	else if (e > 0.24) { c = mix(c, min(c * 1.14 + vec3<f32>(0.02, 0.016, 0.006), vec3<f32>(1.0)), material.ridge); }
	var out: SurfaceOutput;
	out.color = vec4<f32>(c, 1.0);
	return out;
}
