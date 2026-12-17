"""Blender 5.3 共用建模工具。以 X 向右、Z 向上、-Y 面向觀察者。"""
from math import pi, sin, cos, radians, sqrt
from pathlib import Path
from tempfile import TemporaryDirectory
import bpy
import numpy as np
from mathutils import Vector

ROOT = Path(__file__).resolve().parent
ART = ROOT.parent
TAU = 2*pi
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.preferences.filepaths.save_version = 0
scene = bpy.context.scene


def rgb(hexcode):
    return tuple((v/255)**2.2 for v in bytes.fromhex(hexcode))


def paint(name, color, rough=.38, metal=0, image=None, alpha=1):
    m = bpy.data.materials.new(name)
    shader = m.node_tree.nodes.get("Principled BSDF")
    for key, value in (("Base Color", (*rgb(color),1)), ("Roughness", rough),
                       ("Metallic",metal), ("Alpha",alpha), ("IOR",1.48)):
        shader.inputs[key].default_value = value
    if image:
        node = m.node_tree.nodes.new('ShaderNodeTexImage')
        node.image = image
        node.location = (-540,300)
        m.node_tree.links.new(node.outputs[0], shader.inputs[0])
    return m


def canvas(w,h,bg):
    """小型向量印刷工具，像素採左上原點。"""
    class Print:
        pixels = np.full((h,w,3),list(bytes.fromhex(bg)),dtype=np.uint8)

        def poly(self,color,*pts):
            xs,ys = zip(*pts)
            x0,x1 = max(0,int(min(xs))),min(w,int(max(xs))+1)
            y0,y1 = max(0,int(min(ys))),min(h,int(max(ys))+1)
            y,x = np.ogrid[y0:y1,x0:x1]
            mask = np.zeros((y1-y0,x1-x0),bool)
            for (a,b),(c,d) in zip(pts,pts[1:]+pts[:1]):
                if b != d:
                    mask ^= ((b>y)!=(d>y)) & (x < (c-a)*(y-b)/(d-b)+a)
            self.pixels[y0:y1,x0:x1][mask] = list(bytes.fromhex(color))

        def line(self,color,width,*pts):
            for (a,b),(c,d) in zip(pts,pts[1:]):
                length = max(.001,2*((d-b)**2+(c-a)**2)**.5)
                dx,dy = width*(b-d)/length,width*(c-a)/length
                self.poly(color,(a+dx,b+dy),(c+dx,d+dy),(c-dx,d-dy),(a-dx,b-dy))

        def words(self,text,x,y,size,color,lean=0):
            letters = dict(N="06004640",T="0040 2026",U="000516364540",E="40000646 0333",
                           R="06003041423303 2346",G="41301001051636454323",Y="002340 2326")
            for letter in text:
                for stroke in letters[letter].split():
                    self.line(color,size*.91,*[(x+size*(int(u)+(6-int(v))*lean),y+size*int(v))
                                                 for u,v in zip(stroke[::2],stroke[1::2])])
                x+=size*6

        def pack(self,name):
            image = bpy.data.images.new(name,width=w,height=h,alpha=False)
            data = np.ones((h,w,4),dtype=np.float32)
            data[:,:,:3] = self.pixels[::-1]/255.
            image.pixels.foreach_set(data.flatten())
            with TemporaryDirectory() as tmp:
                file = str(Path(tmp)/(name+".png"))
                image.save(filepath=file)
                bpy.data.images.remove(image)
                image = bpy.data.images.load(file)
                image.pack()
                image.filepath_raw = "//"+name+".png"
            return image
    return Print()


def mesh(name,verts,faces,material,uv=None,smooth=True):
    data = bpy.data.meshes.new(name)
    data.from_pydata(verts,[],faces)
    data.update()
    obj = bpy.data.objects.new(name,data)
    scene.collection.objects.link(obj)
    data.materials.append(material)
    if uv:
        layer = data.uv_layers.new(name="Print")
    for p in data.polygons:
        p.use_smooth = smooth
        if uv:
            for idx in p.loop_indices:
                v=data.loops[idx].vertex_index
                layer.data[idx].uv=uv(v,verts[v])
    return obj


def grid(name,cols,rows,point,material,uv=None,flip=False,smooth=True):
    verts=[point(i/cols,j/rows) for j in range(rows+1) for i in range(cols+1)]
    faces=[]
    for j in range(rows):
        for i in range(cols):
            k=j*(cols+1)+i
            f=(k,k+1,k+cols+2,k+cols+1)
            faces.append(f[::-1] if flip else f)
    return mesh(name,verts,faces,material,uv,smooth)


def bevel(obj,width,segments=3):
    mod=obj.modifiers.new("圓弧倒角","BEVEL")
    mod.width=width
    mod.segments=segments
    mod.harden_normals=True
    obj.modifiers.new("加權法線","WEIGHTED_NORMAL")
    return obj


def cube(name,xyz,dimensions,mat,width=.012):
    bpy.ops.mesh.primitive_cube_add(size=1,location=xyz)
    o=bpy.context.object
    o.name=name
    o.dimensions=dimensions
    bpy.ops.object.transform_apply(location=False,rotation=False,scale=True)
    o.data.materials.append(mat)
    return bevel(o,width)


def torus(name,xyz,r,t,mat,front=False,scale=(1,1,1),sides=48):
    bpy.ops.mesh.primitive_torus_add(major_radius=r,minor_radius=t,major_segments=sides,
                                    minor_segments=8,location=xyz)
    o=bpy.context.object
    o.name=name
    o.scale=scale
    if front: o.rotation_euler.x=pi/2
    o.data.materials.append(mat)
    for f in o.data.polygons: f.use_smooth=True
    return o


def lathe(name,profile,mat,sides=64,uv=None):
    def point(u,v):
        r,z=profile[round(v*(len(profile)-1))]
        return (r*sin(TAU*u),-r*cos(TAU*u),z)
    return grid(name,sides,len(profile)-1,point,mat,uv)


def aim(obj,xyz,at):
    obj.location=xyz
    obj.rotation_euler=(Vector(at)-Vector(xyz)).to_track_quat("-Z","Y").to_euler()


def export(name,objects):
    # 輸出副本套用修改器並合併材質相同的零件，原始物件保持可編輯。
    bpy.ops.object.select_all(action='DESELECT')
    deps=bpy.context.evaluated_depsgraph_get()
    copies=[]
    for o in objects:
        evaluated=o.evaluated_get(deps)
        data=bpy.data.meshes.new_from_object(evaluated)
        data.transform(o.matrix_world)
        obj=bpy.data.objects.new("part",data)
        scene.collection.objects.link(obj)
        obj.select_set(True)
        copies.append(obj)
    bpy.context.view_layer.objects.active=copies[0]
    if len(copies)>1: bpy.ops.object.join()
    obj=copies[0]
    obj.name=name
    if obj.data.uv_layers:
        obj.data.uv_layers.active_index=0
        obj.data.uv_layers[0].active_render=True
    bpy.ops.export_scene.gltf(filepath=str(ROOT/(name+".glb")),export_format="GLB",
                              use_selection=True,export_yup=True,export_animations=False,
                              export_cameras=False,export_lights=False)
    bpy.data.objects.remove(obj,do_unlink=True)
    for data in list(bpy.data.meshes):
        if data.users==0: bpy.data.meshes.remove(data)


def finish(name,scale,eye=(1.35,-6,1.55),center=0,coins=None):
    parts=[o for o in scene.objects if o.type=="MESH" and o not in (coins or [])]
    export(name,parts)
    if coins:
        export("reward_coin",coins)
        for i,(x,y,z) in enumerate([(-.86,.04,.31),(.81,-.04,.14),(-.67,-.31,-.41),(.76,-.22,-.53)]):
            for o in coins:
                copy=o.copy()
                copy.location=(x,y,z)
                copy.rotation_euler=(.07*i,.24*(1-i),.33*(-1)**i)
                scene.collection.objects.link(copy)
        for o in coins: o.hide_render=True; o.hide_set(True)
    bpy.ops.object.camera_add()
    cam=scene.camera=bpy.context.object
    aim(cam,eye,(0,0,center))
    cam.data.type='ORTHO'
    cam.data.ortho_scale=scale
    bpy.ops.mesh.primitive_plane_add(size=30,location=(0,1.05,0),rotation=(pi/2,0,0))
    bpy.context.object.data.materials.append(paint("Studio","172948",.76))
    scene.world=bpy.data.worlds.new("Studio")
    scene.world.color=(.22,.25,.35)
    for label,pos,w,power,col in [
            ("Key",(-3,-3.8,3.6),3.3,440,(1,.94,.87)),
            ("Fill",(3,-3,1),2.3,190,(.68,.83,1)),
            ("Edge",(-1,.68,2.5),2,135,(.64,.85,1)),
            ("Rim",(2,.5,-.6),1,70,(.48,.63,1))]:
        bpy.ops.object.light_add(type="AREA")
        o=bpy.context.object
        o.name=label
        aim(o,pos,(0,0,0))
        o.data.shape='RECTANGLE'
        o.data.energy,o.data.size,o.data.size_y,o.data.color=power,w,w*.62,col
    scene.render.engine='CYCLES'
    scene.cycles.samples=20
    scene.cycles.use_denoising=True
    scene.render.resolution_x=1280
    scene.render.resolution_y=1080
    scene.render.resolution_percentage=100
    scene.render.filepath="//../"+name+"_blender.png"
    bpy.ops.wm.save_as_mainfile(filepath=str(ROOT/(name+".blend")))
    bpy.ops.render.render(write_still=True)
