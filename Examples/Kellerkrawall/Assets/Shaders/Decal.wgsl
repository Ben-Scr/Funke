// @name Keller Decal
// @target Mesh3D
// @blend Alpha
// @property float kind = 0 range(0, 3)

// Shapes on a flat quad. 0 soft contact shadow, 1 turning ring under whoever is on, 2 shock ring, 3 soft puddle glow.
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in);
	let q = in.uv * 2.0 - 1.0;
	let d = length(q);
	let a = atan2(q.y, q.x);
	var alpha = 0.0;
	if (material.kind < 0.5) { alpha = pow(clamp(1.0 - d, 0.0, 1.0), 1.35); }
	else if (material.kind < 1.5) {
		let dash = smoothstep(-0.25, 0.05, sin(a * 8.0 + globals.time * 2.2));
		let ring = smoothstep(0.74, 0.79, d) * (1.0 - smoothstep(0.90, 0.95, d)) * dash;
		alpha = ring + 0.30 * smoothstep(0.35, 0.9, d) * (1.0 - smoothstep(0.92, 0.98, d));
	}
	else if (material.kind < 2.5) { alpha = smoothstep(0.55, 0.93, d) * (1.0 - smoothstep(0.93, 0.99, d)) * (0.75 + 0.25 * sin(a * 13.0 + d * 9.0)); }
	else { alpha = pow(clamp(1.0 - d, 0.0, 1.0), 1.1) * (0.85 + 0.15 * sin(globals.time * 1.7)); }
	out.baseColor = in.color.rgb;
	out.alpha = alpha * in.color.a;
	out.unlit = true;
	return out;
}
