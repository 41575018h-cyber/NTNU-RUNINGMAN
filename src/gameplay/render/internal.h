#ifndef GAMEPLAY_RENDER_INTERNAL_H
#define GAMEPLAY_RENDER_INTERNAL_H
#include "renderer.h"
#include "raymath.h"
#include "rlgl.h"
#define GP_PATH "src/gameplay/render/"
typedef struct {
    int width,height;
    Quality quality;
    bool ready,drawing;
    Shader surface,field,energy,linear,post;
    Model sphere;
    RenderTexture2D scene,bright,blur[3][2];
    Governor governor;
} GPContext;
extern GPContext gp;
bool GPModelsInit(void);
void GPModelsFree(void);
void GPDetail(bool high);
void GPModel(GPItem item,bool distant,float angle);
void GPCoin(Vector3 p,float radius,float degrees);
void GPParticlesBegin(void);
void GPParticlesEnd(void);
void GPGlow(Vector3 p,float radius,Color color,float power);
void GPSpark(Vector3 p,Color color,float size);
void GPStreak(Vector3 a,Vector3 b,Color color,float width,float power);
void GPRibbon(Vector3 a,Vector3 b,Color color,float start,float end,float power);
void GPSkills(const GPFrame *f,Camera3D camera);
bool GPPostInit(Quality q);
void GPPostFree(void);
void GPResolve(void);
static inline void GPFloat(Shader s,const char *key,float v)
{
    SetShaderValue(s,GetShaderLocation(s,key),&v,SHADER_UNIFORM_FLOAT);
}
static inline void GPVector(Shader s,const char *key,Vector3 v)
{
    SetShaderValue(s,GetShaderLocation(s,key),&v,SHADER_UNIFORM_VEC3);
}
static inline void GPInt(Shader s,const char *key,int v)
{
    SetShaderValue(s,GetShaderLocation(s,key),&v,SHADER_UNIFORM_INT);
}
#ifdef GP_TEST
extern int gpFault;
extern bool gpReference;
#endif
#endif
