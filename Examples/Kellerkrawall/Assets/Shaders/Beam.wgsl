// @name Keller Beam
// @target Mesh3D
// @blend Additive
// @cull None
// @property float dust = 0.5 range(0, 1)

// A shaft of light on a tube: strongest at the top of the UV, soft at its silhouette, with dust drifting through it.
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	let h = clamp(in.localPosition.y + 0.5, 0.0, 1.0);
	let facing = abs(dot(normalize(in.worldNormal), in.viewDirection));
	let t = globals.time * 0.25;
	let motes = 0.75 + 0.25 * sin(in.worldPosition.x * 5.0 + t * 3.0) * sin(in.worldPosition.y * 4.0 - t * 5.0);
	out.baseColor = in.color.rgb;
	out.alpha = in.color.a * pow(facing, 1.8) * h * h * mix(1.0, motes, material.dust);
	out.unlit = true;
	return out;
}
