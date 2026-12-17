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
    BeginBlendMode(BLEND_ADDITIVE);
    BeginShaderMode(gp.energy);
    rlBegin(RL_QUADS);
}

void GPSpark(Vector3 p,Color color,float size)
{
    const int limit[]={0,16,48,96};
    if(used<limit[gp.quality]) pool[used++]=(Spark){p,color,size};
}

void GPStreak(Vector3 a,Vector3 b,Color color,float width,float power)
{
    Vector3 d=Vector3Subtract(b,a);
    Vector3 n=Vector3Normalize((Vector3){-d.y+.3f*d.z,d.x,0});
    for(int j=0;j<4;j++){
        int side=j<2?-1:1;
        Vector3 p=Vector3Add(j==1 || j==2?b:a,Vector3Scale(n,side*width));
        rlTexCoord2f(0,side);
        rlColor4ub(color.r,color.g,color.b,255*Clamp(power,0,.45f));
        rlVertex3f(p.x,p.y,p.z);
    }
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
            GPStreak(Vector3Subtract(s.p,d),Vector3Add(s.p,d),s.color,.013f,.24f);
        }
    }
    rlEnd();
    EndShaderMode();
    EndBlendMode();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
}
