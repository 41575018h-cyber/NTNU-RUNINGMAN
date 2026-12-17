#include "internal.h"

typedef struct { Vector3 p; Color color; float size; } Spark;
static Spark pool[96];
static int used;

void GPParticlesBegin(void)
{
    used=0;
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    rlDisableBackfaceCulling();
    if(gp.quality!=LOW) BeginShaderMode(gp.energy);
    rlBegin(RL_QUADS);
}

void GPSpark(Vector3 p,Color color,float size)
{
    const int limit[]={0,16,48,96};
    if(used<limit[gp.quality]) pool[used++]=(Spark){p,color,size};
}

void GPRibbon(Vector3 a,Vector3 b,Color color,float start,float end,float power)
{
    Vector3 d=Vector3Subtract(b,a);
    // 在相機平面取垂線，縱深方向的拖尾也能保有寬度。
    Vector3 n=Vector3Normalize((Vector3){-d.y+.4f*d.z,d.x,0});
    bool tapered=end<.001f;
    if(gp.quality==LOW) power*=2.4f;
    else{
        start*=1.33f;
        end=tapered?start*.21f:end*1.33f;
    }
    for(int j=0;j<4;j++){
        int side=j<2?-1:1;
        bool tip=j==1 || j==2;
        Vector3 p=Vector3Add(tip?b:a,Vector3Scale(n,side*(tip?end:start)));
        rlTexCoord2f(tip && tapered?1:0,side);
        rlColor4ub(color.r,color.g,color.b,255*Clamp(power,0,1));
        rlVertex3f(p.x,p.y,p.z);
    }
}

void GPStreak(Vector3 a,Vector3 b,Color color,float width,float power)
{
    GPRibbon(a,b,color,width,width,power);
}

void GPGlow(Vector3 p,float radius,Color color,float power)
{
    int n=gp.quality==ULTRA?48:24;
    Vector3 a=Vector3Add(p,(Vector3){radius,0,0});
    for(int j=1;j<=n;j++){
        float angle=j*2*PI/n;
        Vector3 b=Vector3Add(p,(Vector3){radius*cosf(angle),0,radius*sinf(angle)});
        GPStreak(a,b,color,.033f,power);
        a=b;
    }
}

void GPParticlesEnd(void)
{
    for(int i=0;i<used;i++){
        Spark s=pool[i];
        for(int j=0;j<2;j++){
            Vector3 d=j?(Vector3){s.size,0,0}:(Vector3){0,s.size,0};
            float w=s.size*.36f;
            GPRibbon(s.p,Vector3Add(s.p,d),s.color,w,0,.45f);
            GPRibbon(s.p,Vector3Subtract(s.p,d),s.color,w,0,.45f);
        }
    }
    rlEnd();
    if(gp.quality!=LOW) EndShaderMode();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}
