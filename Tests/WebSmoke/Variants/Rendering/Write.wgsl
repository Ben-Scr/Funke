// @target Compute
// @property storageTexture outputTex rgba16float
// @property buffer values vec4<f32>
@compute @workgroup_size(1)
fn main() {
    textureStore(outputTex, vec2<i32>(0), vec4<f32>(1.0, 0.0, 0.0, 1.0));
    values[0] = vec4<f32>(0.0, 1.0, 0.0, 1.0);
}
