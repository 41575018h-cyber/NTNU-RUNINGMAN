import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).parent))
from workshop import *

red="e41636"
blue="344665"
edge=paint("Paper edges","ccd4ef",.84)
# 七段筆畫，座標由左上向右下。
segments=[(0,0,2,0),(2,0,2,3),(2,3,2,6),(2,6,0,6),(0,6,0,3),(0,3,0,0),(0,3,2,3)]
def surface(u,v,s):
    x,z=(u-.5)*.98,(v-.5)*1.34
    bend=.21*z*z+.038*sin(5*z)+.042*x*x+.083*x*z+.04*(u*v)**8
    return x,-bend-s*.012,z

for s,questions in [(1,["12+8=20","35-9=26","27+4=31"]),(-1,["21-7=14","18+6=24","42-5=37"])]:
    art=canvas(768,1050,"fbfbff")
    for y,w,t in [(88,179,22),(143,211,9),(187,142,8)]:
        art.line(blue,t,(70,y),(70+w,y))
    art.line(red,25,(341,154),(399,105),(377,285))
    for x,y in [(490,178),(634,156)]:
        for w,h,col in [(67,104,red),(42,79,"fbfbff")]:
            art.poly(col,*[(x+w*cos(i*TAU/64)-16*sin(i*TAU/64),y+h*sin(i*TAU/64)) for i in range(64)])
    art.line(red,14,(324,331),(712,285))
    art.line(red,9,(444,355),(653,328))
    for j,question in enumerate(questions):
        y=441+j*186
        art.line("98a7c1",6,(69,y+99),(699,y+99))
        art.line(red,20,(557,y+26),(603,y+66),(700,y-39))
        for i,ch in enumerate(question):
            x=82+i*63
            if ch in "+-=":
                for dy in ([22,44] if ch=="=" else [33]):
                    art.line(blue,8,(x,y+dy),(x+43,y+dy))
                if ch=="+": art.line(blue,8,(x+21,y+8),(x+21,y+58))
            else:
                mask=[63,6,91,79,102,109,125,7,127,111][int(ch)]
                for k,(a,b,c,d) in enumerate(segments):
                    if mask&(1<<k):
                        art.line(blue,8,(x+a*19,y+b*11),(x+c*19,y+d*11))
    name="Front" if s>0 else "Back"
    mat=paint(name,"ffffff",.81,0,art.pack(name))
    grid(name,10,32,lambda u,v:surface(u,v,s),mat,lambda i,p:(.5+s*p[0]/.98,.5+p[2]/1.34),s<0)
for i in range(4):
    def border(t,v):
        u,w=[(t,0),(1,t),(1-t,1),(0,1-t)][i]
        return surface(u,w,2*v-1)
    grid("Edge",10 if i%2==0 else 32,1,border,edge)
finish("perfect_exam",1.98,(1.8,-6,.75))
