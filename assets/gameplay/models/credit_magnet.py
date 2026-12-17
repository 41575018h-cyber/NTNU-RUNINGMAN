import sys
from math import atan2
from pathlib import Path
sys.path.insert(0,str(Path(__file__).parent))
from workshop import *

red=paint("Enamel","ed182b",.23,.13)
blue=paint("South","185bea",.24,.18)
silver=paint("Polished","e5efff",.23,.82)
gold=paint("Brass","ffc454",.27,.68)
ink=paint("Indigo","24164c")

# 一體 U 形烤漆，磁極保留紅藍辨識條。
pts=[(-.64,.32)]
for i in range(41):
    a=pi*i/40
    pts.append((-.64*cos(a),-.64*sin(a)))
pts.extend([(.64,.32),(.35,.32)])
for i in range(41):
    a=pi*i/40
    pts.append((.35*cos(a),-.35*sin(a)))
pts.append((-.35,.32))
n=len(pts)
verts=[(x,y,z) for y in (-.15,.15) for x,z in pts]
faces=[tuple(range(n)),tuple(reversed(range(n,n*2)))]
faces+=[(i,i+n,(i+1)%n+n,(i+1)%n) for i in range(n)]
bevel(mesh("Magnet",verts,faces,red,smooth=False),.038,4)
for s in [-1,1]:
    x=.495*s
    cube("Pole",(x,0,.462),(.305,.315,.303),silver,.028)
    cube("Band",(x,0,.341),(.312,.323,.064),red if s<0 else blue,.012)
    cube("Inlay",(x,-.16,.49),(.15,.012,.029),red if s<0 else blue,.005)
    if s<0: cube("Positive",(x,-.161,.49),(.029,.012,.15),red,.005)
cube("Badge",(0,0,-.152),(.725,.35,.347),gold,.03)
cube("Enamel insert",(0,0,-.152),(.679,.359,.301),ink,.018)
# 沿用原版「學分」筆畫。
strokes=[(5,1,2,2),(2,2,2,8),(2,5,5,5),(2,8,14,8),(6,1,10,4),(10,1,6,4),
 (6,5,9,7),(10,5,7,7),(11,2,14,2),(14,2,14,8),(11,5,14,5),(1,10,1,8),
 (1,8,15,8),(15,8,15,10),(5,10,11,10),(11,10,8,12),(8,12,8,15),(8,15,6,15),
 (2,12,14,12),(23,1,21,5),(21,5,18,8),(27,1,30,5),(30,5,33,7),(21,7,30,7),
 (30,7,29,15),(29,15,26,15),(24,7,23,12),(23,12,19,15)]
for a,b,c,d in strokes:
    p=Vector(((a-17)*.016,0,(8-b)*.016-.152))
    q=Vector(((c-17)*.016,0,(8-d)*.016-.152))
    bar=cube("Gold type",(p+q)/2,((q-p).length+.012,.369,.018),gold,.002)
    bar.modifiers[0].segments=1
    bar.rotation_euler.y=-atan2(q.z-p.z,q.x-p.x)
finish("credit_magnet",1.98)
