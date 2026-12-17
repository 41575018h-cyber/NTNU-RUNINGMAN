#include "internal.h"
#include "legacy.h"

static void shield(const GPFrame *f,Camera3D camera)
{
    bool blue=f->active[ITEM_STUDENT_ID],jade=f->active[ITEM_CAMPUS_PASS];
    if(!blue && !jade) return;
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ADDITIVE);
    if(gp.quality>=HIGH){
        GPVector(gp.field,"eye",camera.position);
        GPFloat(gp.field,"clockTime",f->time);
        GPFloat(gp.field,"hit",f->hitAge);
        GPFloat(gp.field,"reduction",blue && jade?.83f:.71f);
        for(int j=0;j<2;j++){
            if(j?!jade:!blue) continue;
            GPInt(gp.field,"jade",j);
            DrawModel(gp.sphere,f->center,j?.94f:1.06f,WHITE);
        }
    }else{
        if(blue) DrawCircle3D(f->center,1.04f,(Vector3){1,0,0},-16,SKYBLUE);
        if(jade) DrawCircle3D(f->center,.96f,(Vector3){1,0,0},-16,GREEN);
    }
    EndBlendMode();
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
}

void GPSkills(const GPFrame *f,Camera3D camera)
{
    Vector3 c=f->center,foot={c.x,.13f,c.z};
    GameplayLabels((Vector3){c.x,c.y-.48f,c.z},f->active[ITEM_PERFECT_EXAM],f->prize);
    for(int i=0;i<f->flightCount && i<GP_COINS;i++) GPCoin(f->flights[i],.12f,f->time*170);
    if(f->prize>0){
        for(int j=0;j<(gp.quality>=HIGH?6:2);j++){
            float a=j*2.4f,r=1.11f*sinf(PI*f->prize);
            GPCoin((Vector3){c.x+cosf(a)*r,c.y+.55f*r*sinf(a),c.z+.48f},.12f,540*f->prize+35*j);
        }
    }
    shield(f,camera);
    if(gp.quality==LOW){
        if(f->active[1]) DrawCircle3D(foot,.83f,(Vector3){1,0,0},90,PURPLE);
        if(f->active[2]) for(int i=-1;i<=1;i+=2)
            DrawLine3D(foot,(Vector3){c.x+.61f*i,.12f,1.25f},ORANGE);
        if(f->flash>0) DrawCircle3D(foot,1.4f-f->flash*.4f,(Vector3){1,0,0},90,GREEN);
        return;
    }
    GPParticlesBegin();
    if(f->active[1]){
        GPGlow(foot,.8f,RED,.27f);
        GPGlow(foot,.92f,BLUE,.26f);
        for(int j=0;j<f->flightCount && j<4;j++)
            GPStreak(f->flights[j],Vector3Lerp(f->flights[j],foot,.24f),GOLD,.021f,.22f);
    }
    if(f->active[2]){
        for(int i=-1;i<=1;i+=2){
            Vector3 p={c.x+i*.44f,.25f,0},b={c.x+i*.7f,.1f,1.42f};
            GPStreak(p,b,ORANGE,.052f,.36f);
            GPSpark(Vector3Lerp(p,b,fmodf(f->time*4,1)),GOLD,.054f);
        }
    }
    if(f->pickupAge>=0 && f->pickupAge<.55f)
        GPGlow(foot,.65f+f->pickupAge*1.5f,GOLD,.36f*(1-f->pickupAge/.55f));
    for(int i=0;i<12;i++){
        float a=i*2.4f+f->time;
        if(f->active[3] || f->prize>0)
            GPSpark((Vector3){c.x+.9f*cosf(a),.45f+.33f*sinf(3*a),c.z+.4f*sinf(a)},GOLD,.046f);
        if(f->flash>0){
            Vector3 d={cosf(a),.36f*sinf(3*a),sinf(a)};
            Vector3 p=Vector3Add(c,Vector3Scale(d,1.52f-.63f*f->flash));
            GPStreak(p,Vector3Add(p,Vector3Scale(d,.2f)),GREEN,.068f,.45f*f->flash);
        }
    }
    GPParticlesEnd();
}
