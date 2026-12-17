"""由原 GLB 產生低階與遠景用網格，不改動可編輯原稿。"""
from pathlib import Path
import bpy

root = Path(__file__).resolve().parent
for name, ratio in [('energy_drink', .31), ('scholarship', .27)]:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    bpy.ops.import_scene.gltf(filepath=str(root / (name + '.glb')))
    for obj in bpy.context.scene.objects:
        if obj.type != 'MESH':
            continue
        # 分離印刷材質，不讓簡化器破壞細字或飲料罐標籤。
        bpy.context.view_layer.objects.active = obj
        bpy.ops.object.mode_set(mode='EDIT')
        bpy.ops.mesh.select_all(action='SELECT')
        bpy.ops.mesh.separate(type='MATERIAL')
        bpy.ops.object.mode_set(mode='OBJECT')
        break
    parts = [o for o in bpy.context.scene.objects if o.type == 'MESH']
    for part in parts:
        part.select_set(True)
        bpy.context.view_layer.objects.active = part
        if len(part.data.polygons) < 350:
            continue
        mod = part.modifiers.new('LOD', 'DECIMATE')
        mod.ratio = ratio
        bpy.ops.object.modifier_apply(modifier=mod.name)
    bpy.context.view_layer.objects.active = parts[0]
    bpy.ops.object.join()
    bpy.ops.export_scene.gltf(filepath=str(root / (name + '_lod.glb')),
                              export_format='GLB', export_animations=False)
