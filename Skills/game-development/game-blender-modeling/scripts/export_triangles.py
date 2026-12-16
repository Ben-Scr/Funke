"""Write the world-space triangles of every evaluated mesh in a .blend as JSON.

    blender -b model.blend --python export_triangles.py -- triangles.json

Modifiers and instances are evaluated. The scene is not changed.
"""
import json
import sys

import bpy

triangles = []
depsgraph = bpy.context.evaluated_depsgraph_get()
for instance in depsgraph.object_instances:
    obj = instance.object
    if obj.type != 'MESH':
        continue
    matrix = instance.matrix_world.copy()
    mesh = obj.to_mesh()
    try:
        mesh.calc_loop_triangles()
        for tri in mesh.loop_triangles:
            triangles.append([list(matrix @ mesh.vertices[i].co) for i in tri.vertices])
    finally:
        obj.to_mesh_clear()

output = sys.argv[sys.argv.index('--') + 1]
with open(output, 'w') as f:
    json.dump(triangles, f)
print(f'{len(triangles)} triangles -> {output}')
