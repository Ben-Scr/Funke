// @name ReflectPuddle
// @target Mesh3D
// @reflection
// @property color tint = (0.35, 0.3, 0.25, 1)

fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	out.baseColor = material.tint.rgb;
	out.roughness = 0.9;
	if (hasReflection()) {
		// Opaque path: the reflection as emitted light over a dark wet surface.
		out.baseColor = material.tint.rgb * 0.25;
		out.emissive = srgbToLinear(sampleReflection(in.screenUV)) * 0.8;
	}
	return out;
}
