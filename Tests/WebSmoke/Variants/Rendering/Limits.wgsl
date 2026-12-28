// @target Compute
// @property buffer item0 vec4<f32>
// @property buffer item1 vec4<f32>
// @property buffer item2 vec4<f32>
// @property buffer item3 vec4<f32>
// @property buffer item4 vec4<f32>
// @property buffer item5 vec4<f32>
// @property buffer item6 vec4<f32>
// @property buffer item7 vec4<f32>
// reserved space for the ninth binding
@compute @workgroup_size(256, 1, 1)
fn main(@builtin(global_invocation_id) id: vec3<u32>) {
    if (id.x > 0u) { return; }
    item0[0] = item1[0] + item2[0] + item3[0] + item4[0] + item5[0] + item6[0] + item7[0];
}
