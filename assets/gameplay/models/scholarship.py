import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).parent))
from workshop import *

gold=paint("Silk","ffbc12",.54,.04)
wine=paint("Satin","b7113c",.31,.04)
thread=paint("Embroidery","833804",.53)
metal=paint("Coin","ffc02b",.24,.74)
profile=[(.001,-.60),(.31,-.60),(.44,-.582),(.525,-.54),(.58,-.475),(.60,-.39),
         (.605,-.31),(.594,-.22),(.57,-.137),(.54,-.061),(.49,.015),(.43,.094),
         (.36,.16),(.296,.22),(.237,.274),(.194,.32),(.17,.36),(.16,.404),
         (.204,.457),(.254,.51),(.30,.57),(.336,.639),(.33,.657),(.304,.655),
         (.278,.611),(.19,.49),(.132,.42),(.001,.38)]


def cloth(a,row):
    r,z=profile[row]
    t=a+.17*z+.067*sin(a*3+5*z)
    fold=.009+.043*max(0,1-abs(z-.238)*4)+.019*max(0,-z*6-2.5)+.05*max(0,(z-.39)*4)
    if r>.01: r+=fold*(.73*cos(9*t)+.27*sin(16*t))
    z+=max(0,z-.415)*(.16*sin(6*t)+.085*cos(3*t))
    return (r*sin(a),-.88*r*cos(a),z)


grid("Drawstring purse",88,len(profile)-1,lambda u,v:cloth(TAU*u,round(v*(len(profile)-1))),gold)


def patch(row,h,left,right,topL,topR):
    def point(u,v):
        a=(left*(1-u)+right*u)*(1-v)+(topL*(1-u)+topR*u)*v
        j=row+v*h
        p=Vector(cloth(a,int(j))).lerp(Vector(cloth(a,int(j)+1)),j-int(j))
        return (p.x*1.015,p.y*1.015,p.z)
    grid("Cap",max(2,int(max(right-left,topR-topL)*16)),4,point,thread)


patch(7.6,1.36,0,0,-.63,.63)
patch(8.96,1.75,-.63,.63,0,0)
patch(6,1.32,-.31,.31,-.33,.33)
patch(7.32,.74,-.33,0,-.33,-.33)
patch(7.32,.74,0,.33,.33,.33)
patch(5.54,.46,0,0,-.31,.31)
patch(6.84,2.03,.48,.511,.48,.511)
patch(6.05,.81,.431,.565,.48,.511)
for z in (.336,.375,.405): torus("Cord",(0,0,z),.207,.026,wine)
for s in (-1,1):
    for tail in (False,True):
        def bow(t,v):
            w=v*2-1
            arc=sin(pi*t)
            if tail:
                return (s*(.066+.29*t+.064*arc+w*.069),-.26-.15*t-.058*arc+.052*w-.018*sin(pi*w),
                        .37-.345*t+.035*sin(TAU*t)+.054*(1-abs(w))*t**3)
            return (s*(.045+.378*arc+.021*w*arc),-.245-.11*sin(TAU*t)-.022*cos(pi*w)+.022*arc,
                    .37+.112*arc+w*(.05+.093*arc))
        ob=grid("Bow",24,6,bow,wine)
        ob.modifiers.new("Cloth","SOLIDIFY").thickness=.011
bpy.ops.mesh.primitive_uv_sphere_add(segments=24,ring_count=14,radius=.11,location=(0,-.321,.371))
o=bpy.context.object
o.data.materials.append(wine)
o.scale=(1,.87,1.14)
for f in o.data.polygons: f.use_smooth=True

# 獨立浮雕幣網格，場上公轉與拾取回收共用。
def coin(u,v):
    r,y=[(0,-.019),(.115,-.019),(.123,-.026),(.142,-.026),(.15,-.017),
         (.15,.017),(.142,.026),(.123,.026),(.115,.019),(0,.019)][round(v*9)]
    return (r*cos(TAU*u),y,r*sin(TAU*u))


coins=[grid("Medal",32,9,coin,metal,flip=True,smooth=False)]
for s in [-1,1]:
    verts=[(0,-s*.038,0)]
    for j in range(10):
        a=pi/2+j*pi/5
        r=.098 if j%2==0 else .044
        verts.append((r*cos(a),-s*.0195,r*sin(a)))
    coins.append(mesh("Star",verts,[(0,i+1,(i+1)%10+1)[::s] for i in range(10)],metal,smooth=False))
finish("scholarship",2.36,(1.04,-6,1.05),0,coins)
