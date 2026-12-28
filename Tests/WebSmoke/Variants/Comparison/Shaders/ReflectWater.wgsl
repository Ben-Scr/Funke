// @name ReflectWater
// @target Mesh3D
// @blend Alpha
// @depthWrite false
// @cull None
// @sceneInputs
// @reflection
// @property color deepColor = (0.02, 0.16, 0.20, 1)

fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	let t = 0.0;
	let p = in.worldPosition.xz;
	let n = normalize(vec3<f32>(0.025 * sin(p.x * 1.7 + t * 1.3) + 0.015 * sin(p.y * 2.9 - t * 0.8), 1.0,
		0.025 * cos(p.y * 1.9 + t * 1.1)));
	let NoV = max(dot(n, in.viewDirection), 0.0);
	let F = clamp(0.3 + 0.7 * pow(1.0 - NoV, 5.0), 0.0, 1.0);
	var reflected = srgbToLinear(vec3<f32>(0.62, 0.76, 0.9));
	if (hasReflection()) {
		reflected = srgbToLinear(sampleReflection(in.screenUV + n.xz * 0.04));
	}
	let deep = srgbToLinear(material.deepColor.rgb);
	var behind = deep;
	if (hasSceneInputs()) {
		let d = sceneDepthDifference(in.screenUV, in.worldPosition);
		let T = exp(-vec3<f32>(0.9, 0.3, 0.25) * d);
		behind = srgbToLinear(sampleSceneColor(in.screenUV)) * T + deep * (vec3<f32>(1.0) - T);
	}
	out.baseColor = vec3<f32>(0.0);
	out.emissive = mix(behind, reflected, F);
	out.alpha = 1.0;
	out.unlit = true;
	return out;
}
