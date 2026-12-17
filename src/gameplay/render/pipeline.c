#include "internal.h"
#include "legacy.h"

extern unsigned __stdcall glGetError(void);
static bool load(Shader *s,const char *vs,const char *fs)
{
    *s=GameplayLoadShader(vs,fs);
    return IsShaderValid(*s) && s->id!=rlGetShaderIdDefault();
}

static bool target(RenderTexture2D *rt,int w,int h,bool hdr,bool depth)
{
    int format=hdr?PIXELFORMAT_UNCOMPRESSED_R16G16B16A16:PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
    rt->id=rlLoadFramebuffer();
    if(!rt->id) return false;
#ifdef GP_TEST
    if(gpFault==2 && hdr) return false;
#endif
    rt->texture=(Texture2D){rlLoadTexture(NULL,w,h,format,1),w,h,1,format};
    if(!rt->texture.id) return false;
    rlFramebufferAttach(rt->id,rt->texture.id,RL_ATTACHMENT_COLOR_CHANNEL0,RL_ATTACHMENT_TEXTURE2D,0);
    if(depth){
        rt->depth.id=rlLoadTextureDepth(w,h,true);
        if(!rt->depth.id) return false;
        rlFramebufferAttach(rt->id,rt->depth.id,RL_ATTACHMENT_DEPTH,RL_ATTACHMENT_RENDERBUFFER,0);
    }
#ifdef GP_TEST
    if(gpFault==3 && !depth) return false;
#endif
    if(!rlFramebufferComplete(rt->id)) return false;
    SetTextureFilter(rt->texture,TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(rt->texture,TEXTURE_WRAP_CLAMP);
    return glGetError()==0;
}

static void release(RenderTexture2D *rt)
{
    // rlUnloadFramebuffer 同時釋放已掛載的深度 renderbuffer。
    if(rt->id) rlUnloadFramebuffer(rt->id);
    if(rt->texture.id) UnloadTexture(rt->texture);
    *rt=(RenderTexture2D){0};
}

void GPPostFree(void)
{
    release(&gp.scene);
    release(&gp.bright);
    for(int i=0;i<3;i++) for(int j=0;j<2;j++) release(&gp.blur[i][j]);
    if(gp.sphere.meshes) UnloadModel(gp.sphere);
    gp.sphere=(Model){0};
    Shader *shaders[]={&gp.surface,&gp.energy,&gp.post,&gp.field,&gp.linear};
    for(int i=0;i<5;i++){
        Shader *s=shaders[i];
        if(s->id && s->id!=rlGetShaderIdDefault()) UnloadShader(*s);
        *s=(Shader){0};
    }
}

bool GPPostInit(Quality q)
{
    if(q==LOW) return true;
    bool hdr=q>=HIGH;
    if(!load(&gp.energy,NULL,GP_PATH "energy.fs")) return false;
#ifdef GP_TEST
    if(gpFault==1) return false;
#endif
    if(!load(&gp.post,NULL,hdr?GP_PATH "post.fs":GP_PATH "medium.fs")) return false;
    GPFloat(gp.post,"reduction",hdr?.66f:.39f);
    if(hdr){
        if(!load(&gp.surface,GP_PATH "surface.vs",GP_PATH "pvc.fs") ||
           !load(&gp.field,GP_PATH "surface.vs",GP_PATH "shield.fs") ||
           !load(&gp.linear,NULL,GP_PATH "linear.fs")) return false;
        gp.sphere=LoadModelFromMesh(GenMeshSphere(1,q==ULTRA?64:32,q==ULTRA?96:48));
        if(!IsModelValid(gp.sphere)) return false;
        gp.sphere.materials[0].shader=gp.field;
        GPInt(gp.post,"layers",presets[q].bloomLayers);
    }
    int w=gp.width,h=gp.height,s=presets[q].scale,d=q==ULTRA?1:hdr?2:4;
    if(!target(&gp.scene,w*s,h*s,hdr,true) || !target(&gp.bright,w/d,h/d,hdr,false)) return false;
    for(int i=0;i<presets[q].bloomLayers;i++){
        d=hdr?(2<<i):4;
        for(int j=0;j<2;j++) if(!target(&gp.blur[i][j],w/d,h/d,hdr,false)) return false;
    }
    return true;
}

static void filter(RenderTexture2D dst,Texture2D source,int mode,Vector2 axis)
{
    if(dst.id) BeginTextureMode(dst);
    BeginShaderMode(gp.post);
    GPInt(gp.post,"mode",mode);
    SetShaderValue(gp.post,GetShaderLocation(gp.post,"axis"),&axis,SHADER_UNIFORM_VEC2);
    if(mode==2){
        const char *keys[]={"nearGlow","midGlow","farGlow"};
        for(int i=0;i<presets[gp.quality].bloomLayers;i++)
            SetShaderValueTexture(gp.post,GetShaderLocation(gp.post,keys[i]),gp.blur[i][1].texture);
    }
    int w=dst.id?dst.texture.width:gp.width,h=dst.id?dst.texture.height:gp.height;
    DrawTexturePro(source,(Rectangle){0,0,source.width,-source.height},(Rectangle){0,0,w,h},
                   Vector2Zero(),0,WHITE);
    EndShaderMode();
    if(dst.id) EndTextureMode();
}

void GPResolve(void)
{
    filter(gp.bright,gp.scene.texture,0,Vector2Zero());
    Texture2D prev=gp.bright.texture;
    for(int i=0;i<presets[gp.quality].bloomLayers;i++){
        filter(gp.blur[i][0],prev,1,(Vector2){prev.width==gp.blur[i][0].texture.width?1:2,0});
        filter(gp.blur[i][1],gp.blur[i][0].texture,1,(Vector2){0,1});
        prev=gp.blur[i][1].texture;
    }
    filter((RenderTexture2D){0},gp.scene.texture,2,Vector2Zero());
}
