#include "internal.h"

GPContext gp;

bool GPInit(int w,int h,Quality requested)
{
    if(!IsWindowReady() || gp.drawing || w<16 || h<16 || w>16384 || h>16384 ||
       (unsigned)requested>=LEVELS) return false;
    GPShutdown();
    gp=(GPContext){.width=w,.height=h,.ready=true};
    if(!GPModelsInit()){
        GPShutdown();
        return false;
    }
    GPSetQuality(requested);
    return true;
}

void GPShutdown(void)
{
    if(!gp.ready || gp.drawing) return;
    rlDrawRenderBatchActive();
    GPPostFree();
    GPModelsFree();
    gp=(GPContext){0};
}

Quality GPQuality(void) { return gp.quality; }

extern void __stdcall glFinish(void);

void GPAutoCalibrate(void (*drawSample)(float))
{
    if(!gp.ready || gp.drawing || !drawSample) return;
    for(Quality q=LOW;q<=ULTRA;q++){
        if(!GPSetQuality(q)) break;
        for(int i=0;i<4;i++) drawSample(i/60.f);
        rlDrawRenderBatchActive();
        glFinish();
        double start=GetTime();
        for(int i=0;i<16;i++) drawSample((i+4)/60.f);
        rlDrawRenderBatchActive();
        glFinish();
        double ms=(GetTime()-start)*1000/16;
        if(ms>12 && q>LOW) GPSetQuality((Quality)(q-1));
        if(ms>8) break;
    }
    gp.governor=(Governor){.cooldown=1};
}

bool GPSetQuality(Quality q)
{
    if(!gp.ready || gp.drawing || (unsigned)q>=LEVELS) return false;
    if(q==gp.quality) return true;
    rlDrawRenderBatchActive();
    GPPostFree();
    bool ok=GPPostInit(q);
    if(!ok){
        GPPostFree();
        q=LOW;
    }
    GPDetail(q>=HIGH);
    gp.quality=q;
    gp.governor=(Governor){.cooldown=5};
    return ok;
}

void GPAutoStep(float dt,bool running)
{
    if(running && gp.quality>LOW && overload(&gp.governor,dt))
        GPSetQuality((Quality)(gp.quality-1));
}

void GPBegin(Color color)
{
    if(!gp.ready || gp.drawing) return;
    gp.drawing=true;
    if(gp.quality!=LOW) BeginTextureMode(gp.scene);
    if(gp.quality>=HIGH){
        color.r=255*powf(color.r/255.f,2.2f);
        color.g=255*powf(color.g/255.f,2.2f);
        color.b=255*powf(color.b/255.f,2.2f);
        BeginShaderMode(gp.linear);
    }
    ClearBackground(color);
}

void GPEnd(void)
{
    if(!gp.drawing) return;
    if(gp.quality>=HIGH) EndShaderMode();
    if(gp.quality!=LOW){
        EndTextureMode();
        GPResolve();
    }
    gp.drawing=false;
}
