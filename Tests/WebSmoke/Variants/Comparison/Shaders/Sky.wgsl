// @name Sky
// @target Skybox
fn surface(in: SurfaceInput) -> SurfaceOutput {
    var out: SurfaceOutput;
    out.color = abs(vec3<f32>(0.0,1.0,1.0));
    return out;
}
