import sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).parent))
from workshop import *

metal=paint("Aluminium","eeeeef",.25,.81)
dark=paint("Opening","191422",.4,.27)
orange=paint("Lacquer","ff6308",.28,.23)
lathe("Shoulders",[(.001,-.58),(.242,-.58),(.273,-.62),(.293,-.62),(.308,-.57),
                   (.33,-.53),(.33,.51),(.324,.545),(.299,.573),(.28,.60),(.28,.616)],orange)
for s in (-1,1):
    torus("Rolled rim",(0,0,.618*s),.279,.018,metal)
    torus("Fine line",(0,0,.507*s),.328,.004,metal)
lathe("Recessed lid",[(.28,.611),(.244,.595),(.221,.607),(.001,.607)],metal)
torus("Lip",(0,0,.608),.214,.004,metal)
cube("Aperture",(0,-.109,.609),(.156,.124,.01),dark,.004)
torus("Pull tab",(0,.068,.629),.067,.019,metal,scale=(.91,1.43,.44),sides=32)
cube("Bridge",(0,-.022,.623),(.101,.096,.02),metal,.009)
torus("Pin",(0,-.014,.636),.017,.006,metal,sides=20)
art=canvas(1024,960,"131320")
for x in range(0,1024,512):
    for offset,w,c in [(0,47,"ff6504"),(58,10,"ffdb2b")]:
        p=x+offset
        art.poly(c,(p,0),(p+w,0),(p+w-128,960),(p-128,960))
    art.poly("ffdf19",(x+239,140),(x+339,140),(x+272,378),(x+349,378),
             (x+177,663),(x+232,453),(x+146,453))
    art.words("NTNU",x+190,36,6,"ff8d20",.15)
    art.words("ENERGY",x+73,705,10,"ffffff",.17)
    art.line("ff6904",11,(x+121,841),(x+367,841))
for c,x in [("ff6504",1024),("ffdb2b",1082)]:
    w=47 if x==1024 else 10
    art.poly(c,(x,0),(x+w,0),(x+w-128,960),(x-128,960))
wrap=paint("NTNU ENERGY","ffffff",.28,.14,art.pack("energy"))
# 與拉環共用第一組 UV，讓只讀 TEXCOORD_0 的載入器也能看見印刷。
label=grid("Print",64,1,lambda u,v:(.332*sin(TAU*(u-.25)),-.332*cos(TAU*(u-.25)),.9*v-.45),
           wrap,lambda i,p:((i%65)/64,i//65))
label.data.uv_layers[0].name="UVMap"
finish("energy_drink",1.94,(1.05,-6,2.15))
