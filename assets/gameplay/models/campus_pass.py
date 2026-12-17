import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).parent))
from workshop import *

img=bpy.data.images.load(str(ART/"powerups/campus_pass.png"))
img.pack()
printmat=paint("Campus Pass","ffffff",.41,0,img)
ice=paint("Clear PVC","91d9ff",.18,0,None,.14)
edge=paint("Blue rim","97d6fc",.21,.12)
silver=paint("Nickel","edf4ff",.22,.88)
strap=canvas(640,176,"89102f")
strap.words("NTNU",119,40,16,"ffffff")
for y in (7,168): strap.line("d84567",4,(0,y),(640,y))
ribbon=paint("Woven","ffffff",.7,0,strap.pack("NTNU"))
seam=paint("Seam","640826",.7)

def contour(w,h,r,y):
    for k in range(4):
        for i in range(11):
            a=(k+i/10)*pi/2
            yield ((w-r)*(1 if k in (0,3) else -1)+r*cos(a),y,
                   -.241+(h-r)*(1 if k<2 else -1)+r*sin(a))

for s in (-1,1):
    face=list(contour(.64,.381,.064,-.026*s))
    mesh("Print",face,[tuple(range(44))[::s]],printmat,
         lambda i,p:(.5+s*p[0]/1.28,.5+(p[2]+.241)/.762),False)
    window=list(contour(.689,.428,.081,-.047*s))
    mesh("Cover",window,[tuple(range(44))[::s]],ice,smooth=False)
    vertices=window+list(contour(.652,.393,.066,-.047*s))
    mesh("Transparent rim",vertices,[(i,(i+1)%44,(i+1)%44+44,i+44)[::s] for i in range(44)],edge)
wall=list(contour(.689,.428,.081,-.047))+list(contour(.689,.428,.081,.047))
mesh("Sleeve",wall,[(i,44+i,44+(i+1)%44,(i+1)%44) for i in range(44)],ice)

# 掛繩兩股共用印字，切線的垂直方向決定帶寬。
def path(t):
    a=t*pi
    return Vector((.341*sin(a)*(.58+.45*t),-.066*sin(2*a)+.082*t,.397+.739*sin(a/2)))

for s in (-1,1):
    def band(u,v):
        p=path(u)
        d=path(u+.001)-path(u-.001)
        p+=Vector((d.z,.00038*sin(4*u),-d.x)).normalized()*(v-.5)*.153
        p.x*=s
        return p
    for j in (-1,1):
        grid("Strap",48,4,lambda u,v:band(u,v)+Vector((0,-.015*j,0)),ribbon,
             lambda i,p:((i%49)/24, i//49/4 if s*j<0 else 1-i//49/4),s*j>0)
    for j in (0,1):
        grid("Stitch",48,1,lambda u,v:band(u,j)+Vector((0,.03*(v-.5),0)),seam,flip=(s>0)==bool(j))
cube("Clamp",(0,0,.412),(.217,.116,.098),silver)
cube("Swivel",(0,0,.352),(.085,.074,.075),silver)
torus("Loop",(0,0,.283),.077,.021,silver,True,sides=32)
cube("Clip",(0,0,.175),(.15,.118,.11),silver)
for s in (-1,1): torus("Pin",(0,s*.06,.17),.015,.006,silver,True,sides=16)
finish("campus_pass",2.52,(1.2,-6,.85),.258)
