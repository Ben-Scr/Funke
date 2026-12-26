// @name Keller Toy
// @target Mesh3D
// @property float rough = 0.8 range(0, 1)
// @property float metal = 0 range(0, 1)
// @property float rim = 0.5 range(0, 2)
// @property float shine = 0 range(0, 1)
// @property float grain = 0 range(0, 1)
// @property float glow = 0 range(0, 4)

// Painted-toy look: a soft light edge that lifts figures off the dark cellar, darker feet, a painted studio
// reflection for glazed and metal parts, and a hint of weave on cloth. A colour above 2 means "flash white" (hits).
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	let flash = step(1.9, in.color.r);
	let base = in.color.rgb - vec3<f32>(2.0 * flash);
	let n = normalize(in.worldNormal);
	let facing = clamp(dot(n, in.viewDirection), 0.0, 1.0);
	let p = in.localPosition * 46.0;
	let weave = 1.0 + material.grain * 0.09 * (sin(p.x + sin(p.y * 0.5)) * sin(p.y + sin(p.z * 0.5)) * sin(p.z + p.x * 0.3));
	let ground = mix(0.62, 1.0, smoothstep(-0.05, 0.55, in.worldPosition.y));
	let up = 0.5 + 0.5 * n.y;
	out.baseColor = mix(base * weave * ground, vec3<f32>(1.0, 0.97, 0.9), flash);
	out.metallic = material.metal;
	out.roughness = material.rough;
	let edge = pow(1.0 - facing, 3.0);
	let rimColor = mix(vec3<f32>(0.30, 0.16, 0.42), vec3<f32>(1.0, 0.78, 0.52), up);
	let r = reflect(-in.viewDirection, n);
	let window = smoothstep(0.25, 0.55, r.y) * (1.0 - smoothstep(0.80, 0.95, r.y)) * (0.55 + 0.45 * smoothstep(-0.2, 0.2, sin(r.x * 5.0)));
	let linearBase = srgbToLinear(clamp(base, vec3<f32>(0.0), vec3<f32>(1.0)));
	out.emissive = rimColor * edge * material.rim * (0.12 + 0.5 * linearBase) * ground
		+ mix(vec3<f32>(0.35), linearBase * 1.4, material.metal) * window * material.shine * 0.55
		+ linearBase * material.glow + vec3<f32>(1.6 * flash);
	return out;
}
