# blender --background --factory-startup --python build_face.py : writes face.blend, face.glb and face.fbx next to this file.
# A head on a neck bone with the shape keys "smile" and "blink"; "Talk" animates both while the bone nods.
import bpy, math, os

folder = os.path.dirname(os.path.abspath(__file__))
bpy.ops.object.select_all(action="SELECT")
bpy.ops.object.delete()
scene = bpy.context.scene
scene.render.fps = 24
scene.frame_start, scene.frame_end = 1, 25

bpy.ops.mesh.primitive_uv_sphere_add(segments=24, ring_count=16, radius=1.0, location=(0, 0, 1.5))
head = bpy.context.object
head.name = "Head"
bpy.ops.object.transform_apply(location=True)
bpy.ops.object.shade_smooth()
head.shape_key_add(name="Basis")
smile = head.shape_key_add(name="smile")
blink = head.shape_key_add(name="blink")
for i, v in enumerate(head.data.vertices):
    x, y, z = v.co
    front = max(0.0, -y)
    if z < 1.5:
        smile.data[i].co = (x * (1 + 0.6 * front), y - 0.4 * front, z)
    if z > 2.0:
        blink.data[i].co = (x, y, z + 0.5)
smile.value = 0.25

bpy.ops.object.armature_add(location=(0, 0, 0))
rig = bpy.context.object
rig.name = "Rig"
rig.data.bones[0].name = "Neck"
group = head.vertex_groups.new(name="Neck")
group.add([v.index for v in head.data.vertices], 1.0, "REPLACE")
head.modifiers.new("Rig", "ARMATURE").object = rig
head.parent = rig

keys = head.data.shape_keys
for frame, a, b in ((1, 0.0, 0.0), (13, 1.0, -0.5), (25, 0.0, 1.0)):
    smile.value, blink.value = a, b
    smile.slider_min = blink.slider_min = -1.0
    smile.value, blink.value = a, b
    smile.keyframe_insert("value", frame=frame)
    blink.keyframe_insert("value", frame=frame)
bone = rig.pose.bones[0]
bone.rotation_mode = "XYZ"
for frame, angle in ((1, 0.0), (25, 30.0)):
    bone.rotation_euler = (math.radians(angle), 0, 0)
    bone.keyframe_insert("rotation_euler", frame=frame)
rig.animation_data.action.name = "Talk"
keys.animation_data.action.name = "TalkFace"

bpy.ops.wm.save_as_mainfile(filepath=os.path.join(folder, "face.blend"), compress=True)
bpy.ops.export_scene.gltf(filepath=os.path.join(folder, "face.glb"), export_format="GLB", export_animation_mode="ACTIVE_ACTIONS", export_morph=True, export_morph_animation=True)
bpy.ops.export_scene.fbx(filepath=os.path.join(folder, "face.fbx"), add_leaf_bones=False, bake_anim=True, bake_anim_use_all_actions=False, bake_anim_use_nla_strips=False, use_mesh_modifiers=False)
