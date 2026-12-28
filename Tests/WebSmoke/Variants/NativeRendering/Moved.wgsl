// @target Mesh3D
// @displacement 2.0
fn vertex(v: VertexData) -> VertexData {
    var moved = v;
    moved.worldPosition.y += 2.0;
    return moved;
}
fn surface(in: SurfaceInput) -> SurfaceOutput {
    return defaultSurface(in);
}
