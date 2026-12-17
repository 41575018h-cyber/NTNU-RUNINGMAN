"""以 Blender --background --factory-startup --python-exit-code 1 --python student_id.py 重建。"""
from pathlib import Path
from tempfile import TemporaryDirectory
from math import pi, sin, cos, radians
import bpy
import numpy as np
from mathutils import Vector

ROOT = Path(__file__).resolve().parent
GAME = ROOT.parent
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene
scene.name = "NTNU | Studio"
bpy.context.preferences.filepaths.save_version = 0


def material(name, color, roughness, coat):
    mat = bpy.data.materials.new(name)
    bsdf = mat.node_tree.nodes.get("Principled BSDF")
    for key, value in (("Base Color", (*color, 1)), ("Roughness", roughness),
                       ("IOR", 1.49), ("Coat Weight", coat), ("Coat Roughness", .19)):
        bsdf.inputs[key].default_value = value
    return mat


def print_layer(side, x, y):
    # 僅處理記憶體副本；與遊戲備援相同的裁切範圍及標示位置。
    original = bpy.data.images.load(str(GAME / "powerups" / f"student_id_{side}.png"))
    pixels = np.empty(original.size[0] * original.size[1] * 4, dtype=np.float32)
    original.pixels.foreach_get(pixels)
    face = pixels.reshape((-1, original.size[0], 4))[::-1][36:952, 22:1562].copy()
    bpy.data.images.remove(original)
    face[:, :, 3] = 1
    face[y:y+92, x:x+360, :3] = np.array([9, 43, 101]) / 255
    face[y:y+92, x:x+10, :3] = np.array([102, 191, 255]) / 255
    glyph = {"G": [14,17,16,23,17,17,14], "A": [14,17,17,31,17,17,17],
             "M": [17,27,21,21,17,17,17], "E": [31,16,16,30,16,16,31],
             "I": [31,4,4,4,4,4,31], "T": [31,4,4,4,4,4,4]}
    for i, letter in enumerate("GAME ITEM"):
        for j, bits in enumerate(glyph.get(letter, [])):
            for k in range(5):
                if bits & (16 >> k):
                    u, v = x+26+36*i+6*k, y+25+6*j
                    face[v:v+6, u:u+6, :3] = 1
    img = bpy.data.images.new(side, width=1540, height=916, alpha=False)
    img.pixels.foreach_set(face[::-1].flatten())
    img.scale(1024, 609)
    with TemporaryDirectory() as tmp:
        path = str(Path(tmp) / f"{side}.png")
        img.save(filepath=path)
        bpy.data.images.remove(img)
        img = bpy.data.images.load(path)
        img.pack()
        img.filepath_raw = f"//{side}.png"
    mat = material(side, (1, 1, 1), .32, .24)
    nodes = mat.node_tree.nodes
    tex = nodes.new("ShaderNodeTexImage")
    tex.image = img
    tex.location = (-560, 300)
    mat.node_tree.links.new(tex.outputs[0], nodes.get("Principled BSDF").inputs[0])
    return mat


# Blender 的 -Y 正面、+Z 向上，輸出 glTF 後分別為 +Z、+Y。
def outline(inset, depth):
    for corner in range(4):
        for i in range(13):
            a = (corner + i/12) * pi/2
            yield ((.69 if corner in (0, 3) else -.69) + (.08-inset)*cos(a),
                   -depth, (.378 if corner < 2 else -.378) + (.08-inset)*sin(a))


# 從背面圓弧倒角，經過側壁與壓合細槽，再鏡射到正面。
half = [(.014*(1-sin(i*pi/8)), -.012-.014*cos(i*pi/8)) for i in range(5)]
half.append((0, -.002))
profile = half + [(.0018, 0)] + [(d, -z) for d, z in reversed(half)]
verts = [v for d, z in profile for v in outline(d, z)]
n = 52
faces = [tuple(reversed(range(n))), tuple(range(len(verts)-n, len(verts)))]
for j in range(len(profile)-1):
    for i in range(n):
        a, b = j*n+i, j*n+(i+1)%n
        faces.append((a, b, b+n, a+n))
mesh = bpy.data.meshes.new("PVC | rounded laminate")
mesh.from_pydata(verts, [], faces)
mesh.update()
card = bpy.data.objects.new("NTNU Student ID", mesh)
scene.collection.objects.link(card)
mesh.materials.append(print_layer("back", 1110, 776))
mesh.materials.append(print_layer("front", 1140, 52))
mesh.materials.append(material("Pearl PVC", (.58, .74, .93), .24, .35))
uv = mesh.uv_layers.new(name="Print")
for p in mesh.polygons:
    p.material_index = min(p.index, 2)
    p.use_smooth = p.index >= 2
    for idx in p.loop_indices:
        x, _, z = verts[mesh.loops[idx].vertex_index]
        uv.data[idx].uv = (.5 + (x if p.index else -x)/1.512, .5 + z/.888)

card.select_set(True)
bpy.context.view_layer.objects.active = card
bpy.ops.export_scene.gltf(filepath=str(ROOT / "student_id.glb"), export_format="GLB",
                          use_selection=True, export_yup=True, export_image_format="AUTO",
                          export_animations=False, export_cameras=False, export_lights=False)


def aim(obj, position, target):
    obj.location = position
    obj.rotation_euler = (Vector(target)-Vector(position)).to_track_quat("-Z", "Y").to_euler()


# 原點保留可編輯原件；棚拍使用共用網格的分身，燈具與佈景不進 GLB。
card.hide_render = True
card.hide_set(True)
for side, pos, angles in [
        ("Front", (-.42, -.13, .55), (-3, -9, 24)),
        ("Back", (.44, -.12, -.48), (5, 8, 150))]:
    obj = bpy.data.objects.new(side, mesh)
    scene.collection.objects.link(obj)
    obj.location = pos
    obj.rotation_euler = tuple(map(radians, angles))

bpy.ops.object.camera_add()
cam = scene.camera = bpy.context.object
aim(cam, (0, -6, 1.45), (0, 0, 0))
cam.data.type = "ORTHO"
cam.data.ortho_scale = 2.95
bpy.ops.mesh.primitive_plane_add(size=30, location=(0, .68, 0), rotation=(pi/2, 0, 0))
bpy.context.object.data.materials.append(material("Midnight", (.012, .028, .07), .72, 0))
scene.world = bpy.data.worlds.new("Studio")
scene.world.color = (.16, .18, .23)
for name, pos, power, w, h, color in [
        ("Softbox", (-2, -3, 3.5), 295, 3, 2, (1, .95, .90)),
        ("Fill", (3, -3, 1.7), 215, 2, 3, (.78, .88, 1)),
        ("Strip", (1, .40, 2), 90, 2, .17, (.45, .78, 1))]:
    bpy.ops.object.light_add(type="AREA")
    light = bpy.context.object
    light.name = name
    aim(light, pos, (0, 0, 0))
    light.data.shape = "RECTANGLE"
    light.data.energy, light.data.size, light.data.size_y, light.data.color = power, w, h, color
scene.render.engine = "CYCLES"
scene.cycles.samples = 24
scene.cycles.use_denoising = True
scene.render.resolution_x, scene.render.resolution_y = 1652, 1344
scene.render.resolution_percentage = 100
scene.render.filepath = "//../student_id_blender.png"
bpy.ops.wm.save_as_mainfile(filepath=str(ROOT / "student_id.blend"))
bpy.ops.render.render(write_still=True)
