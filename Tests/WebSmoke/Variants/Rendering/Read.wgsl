// @target Mesh3D
// @property storageTexture outputTex rgba16float
// @property buffer values vec4<f32> read
fn surface(in: SurfaceInput) -> SurfaceOutput {
    var out = defaultSurface(in);
    out.unlit = true;
    out.baseColor = select(textureLoad(outputTex, vec2<i32>(0), 0).rgb, values[0].rgb, in.worldPosition.x > 0.0);
    return out;
}
