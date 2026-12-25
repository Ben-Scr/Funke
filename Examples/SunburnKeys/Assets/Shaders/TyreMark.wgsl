// @name Tyre mark
// @target Mesh3D
// @property vec4 sun = (-0.299, 0.669, 0.68, 0)
// @property color road = #4B4552
// @property color walk = #AD9F81
// @property color grass = #6B7B39
// @property color sand = #CBB27A
// @property color lot = #95866D
// A darker tone of what lies below. The whole part of uv.x is the number of the ground, see Soil.
fn surface(in: SurfaceInput) -> SurfaceOutput {
	var out = defaultSurface(in); let n = floor(in.uv.x + 0.5);
	out.baseColor = select(select(select(select(material.road.rgb, material.walk.rgb, n == 1.0), material.grass.rgb, n == 2.0), material.sand.rgb, n == 3.0), material.lot.rgb, n == 5.0);
	out.normal = normalize(material.sun.xyz); out.metallic = 0.0; out.roughness = 1.0;
	return out;
}
