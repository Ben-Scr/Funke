// @name Picture
// @target UI
// @blend Opaque
// Shows the small picture enlarged without smoothing: every screen pixel takes the middle of its texel.
fn surface(in: SurfaceInput) -> SurfaceOutput {
	let size = vec2<f32>(textureDimensions(mainTexture));
	var out: SurfaceOutput;
	out.color = vec4<f32>(textureSampleLevel(mainTexture, mainSampler, (floor(in.uv * size) + 0.5) / size, 0.0).rgb, 1.0);
	return out;
}
