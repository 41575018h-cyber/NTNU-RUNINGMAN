// 獨立測試程式：直接重用正式版靜態模型及繪製函式，不另連結 gameplay.c。
#include "../../gameplay.c"
#include "player/player.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../../render/quality.h"
#ifdef GALLERY_AUDIT
#include "../road/audit.h"
#endif

#define LAB "src/gameplay/render/"
#define OUT "assets/gameplay/experiments/student_id/quality/"
#define W 1080
#define H 800
#define HDR PIXELFORMAT_UNCOMPRESSED_R16G16B16A16
#define LDR PIXELFORMAT_UNCOMPRESSED_R8G8B8A8
extern void __stdcall glFinish(void);
extern unsigned int __stdcall glGetError(void);
extern void __stdcall glReadPixels(int,int,int,int,unsigned int,unsigned int,void *);

// OpenGL 3.3 計時查詢。延至整個批次完成後才讀回，避免逐幀同步。
static void (__stdcall *genQueries)(int,unsigned *);
static void (__stdcall *beginQuery)(unsigned,unsigned);
static void (__stdcall *endQuery)(unsigned);
static void (__stdcall *queryResult)(unsigned,unsigned,unsigned long long *);
static void (__stdcall *deleteQueries)(int,const unsigned *);
#define ELAPSED 0x88BFu
#define QUERY_RESULT 0x8866u
#define MAX_SAMPLES 2400

static Shader stage, pvc, energy, field, post, linear;
static RenderTexture2D scene, output, bright, blur[3][2];
static Quality level;
static bool timers, stress;
static int hdrCount;
typedef enum { NORMAL, FAIL_SHADER, FAIL_HDR, FAIL_FBO } Fault;
static Fault fault;
static Model sphere, rim;
static Game game;
static Camera3D camera;
static float timeSec, pickup, impact;
static bool acquired;
#ifdef SIX
static int cardStars;
#endif
#ifndef SIX
static const char *views[] = {"hero","front","side","shield","pickup","impact","back","stress"};
#endif

static void check(bool ok, const char *why)
{
    if (!ok) { fprintf(stderr,"FAIL: %s\n",why); exit(1); }
}

static bool shader(Shader *out,const char *vs,const char *fs)
{
    if((vs && !FileExists(vs)) || !FileExists(fs)) return false;
    *out=GameplayLoadShader(vs,fs);
    return IsShaderValid(*out) && out->id!=rlGetShaderIdDefault();
}

// 只有場景和讀回用輸出需要深度；各階模糊不配置深度附件。
static bool target(RenderTexture2D *rt,int w,int h,int format,bool depth)
{
    if(format==HDR && fault==FAIL_HDR) return false;
    rt->id=rlLoadFramebuffer();
    if(!rt->id) return false;
    rt->texture=(Texture2D){rlLoadTexture(NULL,w,h,format,1),w,h,1,format};
    if(!rt->texture.id) return false;
    if(format==HDR) hdrCount++;
    rlFramebufferAttach(rt->id,rt->texture.id,RL_ATTACHMENT_COLOR_CHANNEL0,RL_ATTACHMENT_TEXTURE2D,0);
    if(depth){
        rt->depth.id=rlLoadTextureDepth(w,h,true);
        if(!rt->depth.id) return false;
        rlFramebufferAttach(rt->id,rt->depth.id,RL_ATTACHMENT_DEPTH,RL_ATTACHMENT_RENDERBUFFER,0);
    }
    if((fault==FAIL_FBO && !depth) || !rlFramebufferComplete(rt->id)) return false;
    SetTextureFilter(rt->texture,TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(rt->texture,TEXTURE_WRAP_CLAMP);
    return glGetError()==0;
}

static void drop(RenderTexture2D *rt)
{
    if(rt->texture.id && rt->texture.format==HDR) hdrCount--;
    if(rt->texture.id) UnloadTexture(rt->texture);
    if(rt->id) rlUnloadFramebuffer(rt->id);
    *rt=(RenderTexture2D){0};
}

static void dropShader(Shader *s)
{
    if(s->id && s->id!=rlGetShaderIdDefault()) UnloadShader(*s);
    *s=(Shader){0};
}

static void number(Shader s,const char *key,float value)
{
    SetShaderValue(s,GetShaderLocation(s,key),&value,SHADER_UNIFORM_FLOAT);
}

static void integer(Shader s,const char *key,int value)
{
    SetShaderValue(s,GetShaderLocation(s,key),&value,SHADER_UNIFORM_INT);
}

static void vec3(Shader s,const char *key,Vector3 value)
{
    SetShaderValue(s,GetShaderLocation(s,key),&value,SHADER_UNIFORM_VEC3);
}

static bool initTimers(void)
{
    void *proc;
    #define LOAD(fn,name) do { proc=rlGetProcAddress(name); if(!proc) return false; \
                               memcpy(&fn,&proc,sizeof fn); } while(0)
    LOAD(genQueries,"glGenQueries");
    LOAD(beginQuery,"glBeginQuery");
    LOAD(endQuery,"glEndQuery");
    LOAD(queryResult,"glGetQueryObjectui64v");
    LOAD(deleteQueries,"glDeleteQueries");
    #undef LOAD
    return true;
}

static void releaseLevel(void)
{
    if(sphere.meshes) UnloadModel(sphere);
    if(rim.meshes) UnloadModel(rim);
    sphere=rim=(Model){0};
    dropShader(&pvc); dropShader(&field); dropShader(&energy);
    dropShader(&post); dropShader(&linear);
    drop(&scene); drop(&bright);
    for(int j=0;j<2;j++) for(int i=0;i<3;i++) drop(&blur[i][j]);
    level=LOW;
}

static bool allocateLevel(Quality q)
{
    if(q==LOW) return true;
    if(!stage.id || !studentCard.meshCount || !cardFinish.id || cardFinish.id==rlGetShaderIdDefault())
        return false;
    bool hdr=q>=HIGH;
    int format=hdr?HDR:LDR,scale=presets[q].scale;
    if(!shader(&energy,NULL,LAB "energy.fs") || fault==FAIL_SHADER ||
       !shader(&post,NULL,hdr?LAB "post.fs":LAB "medium.fs")) return false;
    if(hdr){
        if(!shader(&pvc,LAB "surface.vs",LAB "pvc.fs") ||
           !shader(&field,LAB "surface.vs",LAB "shield.fs") ||
           !shader(&linear,NULL,LAB "linear.fs")) return false;
        sphere=LoadModelFromMesh(GenMeshSphere(1,q==ULTRA?64:32,q==ULTRA?96:48));
        rim=LoadModelFromMesh(GenMeshTorus(.027f,1.56f,q==ULTRA?16:8,q==ULTRA?128:64));
        if(!IsModelValid(sphere) || !IsModelValid(rim)) return false;
        sphere.materials[0].shader=field;
        rim.materials[0].shader=pvc;
        rim.materials[0].maps[0].color=(Color){65,115,180,255};
        integer(post,"layers",presets[q].bloomLayers);
    }
    if(!target(&scene,W*scale,H*scale,format,true)) return false;
    int divisor=q==ULTRA?1:(hdr?2:4);
    if(!target(&bright,W/divisor,H/divisor,format,false)) return false;
    for(int i=0;i<presets[q].bloomLayers;i++){
        int d=hdr?(2<<i):4;
        for(int j=0;j<2;j++) if(!target(&blur[i][j],W/d,H/d,format,false)) return false;
    }
    return true;
}

static bool selectLevel(Quality requested)
{
    // 先卸載舊檔，切換當下也不會同時保有兩套 HDR。
    rlDrawRenderBatchActive();
    releaseLevel();
    if(!allocateLevel(requested)){
        fprintf(stderr,"%s unavailable, using Low\n",presets[requested].name);
        releaseLevel();
        for(int i=0;i<16 && glGetError()!=0;i++) {}
        return false;
    }
    level=requested;
    return true;
}

// 只在試驗局安排道具及碰撞。取得與抵擋皆由既有事件判定。
#ifndef SIX
static void prepare(int view,float elapsed)
{
    game.state=GAME_RUNNING;
    game.distance=0;
    ResetGameplay(&game);
    gameplay.nextCoinDistance=gameplay.nextItemDistance=5000;
    gameplay.items[0]=(GameplayItem){1,ITEM_STUDENT_ID,1,0};
    gameplay.itemCount=1;
    const float times[]={.35f,0,1.12f,1.4f,.235f,2.26f,3,.235f};
    stress=view==7;
    if(stress){
        for(int k=1;k<ITEM_TYPE_COUNT;k++)
            gameplay.items[gameplay.itemCount++]=(GameplayItem){(unsigned)k+1,(GameplayItemType)k,1,0};
    }
    timeSec=times[view]+elapsed;
    pickup=impact=-1;
    acquired=(view>=3 && view<=5) || stress;
    if(acquired){
        BoundingBox box=PlayerBounds(&game.player);
        GameplayStep step={box,box,0};
        GameplayRunResult result=GameplayProcessRun(&game,&step,NULL,0,180);
        check(result.itemsCollected==(stress?6:1) && result.pickups[0]==ITEM_STUDENT_ID,"pickup");
        // 用相同的起始狀態重播到指定時間，第二秒在玩家前方接觸測試障礙物。
        double remain=timeSec;
        while(remain>0){
            step.dt=fmin(1,remain);
            result=GameplayProcessRun(&game,&step,NULL,0,180);
            check(result.processed && !result.fatalHit,"replay");
            remain-=step.dt;
            if(gameplay.runDistance==16){
                GameplayObstacle obstacle={7,{{-.4f,0,16},{.4f,1,17}}};
                GameplayStep contact={box,box,0};
                result=GameplayProcessRun(&game,&contact,&obstacle,1,180);
                check(result.shieldBlocks==1 && !result.fatalHit,"shield block");
                impact=(float)remain;
            }
        }
        check(gameplay.remaining[ITEM_STUDENT_ID]>0,"active shield");
        pickup=(float)gameplay.itemTime;
        if(timeSec>=2){
            check(impact>=0,"impact timing");
        }
    }else gameplay.itemTime=timeSec;
    camera=(Camera3D){{0,1.54f,3.5f},{0,.94f,0},{0,1,0},42,CAMERA_PERSPECTIVE};
    if(view==1 || view==6) camera=(Camera3D){{0,1.1f,3.5f},{0,1.1f,0},{0,1,0},29,CAMERA_PERSPECTIVE};
    if(acquired) camera=(Camera3D){{0,1.64f,4.6f},{0,.99f,0},{0,1,0},39,CAMERA_PERSPECTIVE};
    if(stress){
        // 測試快照：同一幀疊加六種效果，額外放兩排既有道具與兩張分級學生證。
        camera=(Camera3D){{0,3.35f,7.4f},{0,1,-1.2f},{0,1,0},43,CAMERA_PERSPECTIVE};
        gameplay.itemCount=0;
        for(int k=0;k<10;k++){
            GameplayItemType kind=(GameplayItemType)(1+k%5);
            gameplay.items[k]=(GameplayItem){(unsigned)k+10,kind,k%3,game.distance+3+2.5f*(float)(k/3)};
            gameplay.itemCount++;
        }
    }
}

#endif
static void backdrop(RenderTexture2D dst,bool ultra)
{
    Vector2 size={(float)dst.texture.width,(float)dst.texture.height};
    if(!stage.id){
        DrawRectangleGradientV(0,0,dst.texture.width,dst.texture.height,BLACK,DARKBLUE);
        return;
    }
    vec3(stage,"eye",camera.position);
    vec3(stage,"aim",camera.target);
    number(stage,"fov",camera.fovy);
    number(stage,"clockTime",timeSec);
    number(stage,"elevation",ITEM_HEIGHT+.1f*sinf(PI*timeSec));
    integer(stage,"player",acquired);
    integer(stage,"hdr",ultra);
    SetShaderValue(stage,GetShaderLocation(stage,"resolution"),&size,SHADER_UNIFORM_VEC2);
    BeginShaderMode(stage);
    DrawRectangle(0,0,dst.texture.width,dst.texture.height,WHITE);
    EndShaderMode();
}

// 有深度測試的漸細曲帶，前半圈低於卡面，後半圈由卡片遮擋。
static Vector3 orbit(float a,int layer)
{
    if(layer>=2){
        float r=.62f+.084f*(float)(layer-2);
        return (Vector3){r*cosf(a),.09f+.048f*(float)(layer-2)+.025f*sinf(3*a+timeSec),r*sinf(a)};
    }
    float y=ITEM_HEIGHT+.1f*sinf(PI*timeSec);
    float slope=layer==0?.27f:-.31f;
    return (Vector3){1.04f*cosf(a),y-.12f-.69f*sinf(a)+slope*cosf(a)+.054f*sinf(3*a+timeSec*2),
                     .83f*sinf(a)};
}

static void trail(Vector3 a,Vector3 b,Vector3 width,float start,float end,Color tint)
{
    for(int i=0;i<4;i++){
        float side=i<2?-1:1;
        bool last=i==1 || i==2;
        Vector3 p=Vector3Add(last?b:a,Vector3Scale(width,side));
        rlColor4ub(tint.r,tint.g,tint.b,(unsigned char)(255*Clamp(last?end:start,0,1)));
        rlTexCoord2f(0,side);
        rlVertex3f(p.x,p.y,p.z);
    }
}

static void sparkle(Vector3 p,float size,float strength)
{
    Color ice={101,213,255,255};
    for(int k=0;k<2;k++){
        Vector3 dir=k?(Vector3){0,size,0}:(Vector3){size*.78f,0,0};
        Vector3 w=k?(Vector3){size*.19f,0,0}:(Vector3){0,size*.19f,0};
        trail(Vector3Subtract(p,dir),p,w,0,strength,ice);
        trail(p,Vector3Add(p,dir),w,strength,0,ice);
    }
}

static void ribbons(void)
{
    int steps=level==ULTRA?128:64;
    float da=2*PI/(float)steps;
    for(int layer=0;layer<presets[level].bands;layer++){
        float spin=(layer%2? -1:1)*(1.9f*timeSec+1.63f*(float)layer);
        for(int i=0;i<steps;i++){
            float a=(float)i*da;
            Vector3 p=orbit(a,layer),q=orbit(a+da,layer);
            float glow=.10f+.81f*powf(.5f+.5f*cosf(a-spin),4);
            float w=(layer<2?.036f:.017f)*(.43f+glow);
            Color tint=layer%2?(Color){37,47,255,255}:(Color){6,158,255,255};
            trail(p,q,(Vector3){0,w,0},glow,glow,tint);
        }
        sparkle(orbit(spin,layer),.075f,1);
    }
}

static void particles(void)
{
    bool burst=pickup>=0 && pickup<.9f;
    for(int i=0;i<presets[level].stars;i++){
        float seed=(float)i*2.39996f,a=seed+timeSec*.64f;
        float u=fmodf(.49f*timeSec+.137f*(float)i,1);
        float r=(acquired?1.18f:.85f)+.31f*sinf(seed*5);
        Vector3 p={r*cosf(a),.045f+u*1.9f,r*sinf(a)};
        if(!acquired && p.z>0 && fabsf(p.x)<.78f && p.y>.54f) continue;
#ifdef SIX
        cardStars++;
#endif
        float k=sinf(PI*u)*(.6f+.38f*sinf(seed+timeSec*4));
        sparkle(p,(i%7?.021f:.056f)*(.4f+k),k);
        if(i%4==0) trail((Vector3){p.x-.035f*sinf(a),p.y-.14f,p.z},p,
                         (Vector3){.009f,0,0},0,k*.5f,(Color){13,108,255,255});
    }
    if(!burst) return;
    float u=pickup/.9f;
    for(int i=0;i<presets[level].rays;i++){
        float a=(float)i*2.4f,r=(1-powf(1-u,4))*(1.28f+.79f*fabsf(sinf(a*13)));
        Vector3 dir={cosf(a),sinf(a)*.86f,.5f*sinf(a*7)};
        Vector3 p=Vector3Add((Vector3){0,.96f,.28f},Vector3Scale(dir,r));
        Vector3 tail=Vector3Subtract(p,Vector3Scale(dir,(1-u)*.62f));
        trail(tail,p,(Vector3){-.032f*sinf(a),.032f*cosf(a),0},0,1-u,(Color){18,107,255,255});
        sparkle(p,.076f*(1-u),1-u);
    }
    for(int j=0;j<(level==ULTRA?2:1);j++){
        float radius=.6f+3.4f*u-.3f*(float)j;
        for(int i=0;i<128;i++){
            float a=PI*(float)i/64,b=a+PI/64;
            float y=.28f+.23f*(float)j;
            trail((Vector3){radius*cosf(a),y,radius*sinf(a)},(Vector3){radius*cosf(b),y,radius*sinf(b)},
                  (Vector3){0,.04f,0},1-u,1-u,(Color){19,174,255,255});
        }
    }
}

static void cardAt(float x)
{
    if(level>=HIGH){
        for(int i=0;i<studentCard.materialCount;i++) studentCard.materials[i].shader=pvc;
        Vector3 p={x,ITEM_HEIGHT+.1f*sinf(PI*timeSec),0};
        DrawModelEx(studentCard,p,(Vector3){0,1,0},timeSec*60,Vector3One(),WHITE);
        for(int i=0;i<studentCard.materialCount;i++) studentCard.materials[i].shader=cardFinish;
    }else DrawStudentId(x,0);
}

#ifdef SIX
#include "../six/gallery.inc"
#else
static void drawItems(void)
{
    if(level>=HIGH){
        vec3(pvc,"eye",camera.position);
        DrawModelEx(rim,(Vector3){0,.027f,0},(Vector3){1,0,0},90,Vector3One(),WHITE);
    }
    if(stress){
        cardAt(LaneX(0)); cardAt(LaneX(2));
        DrawGameplay(&game);
    }else if(!acquired) cardAt(0);
    if(acquired && level<HIGH) DrawStudentIdShield(&game,PlayerBounds(&game.player),camera.position);
    if(level==LOW) return;
    rlDrawRenderBatchActive();
    rlDisableDepthMask();
    BeginBlendMode(BLEND_ADDITIVE);
    if(acquired && level>=HIGH){
        BoundingBox box=PlayerBounds(&game.player);
        Vector3 center=Vector3Lerp(box.min,box.max,.5f);
        vec3(field,"eye",camera.position);
        number(field,"clockTime",timeSec);
        number(field,"hit",impact);
        DrawModel(sphere,center,Vector3Distance(center,box.max)+.09f,WHITE);
    }
    rlDisableBackfaceCulling();
    BeginShaderMode(energy);
    rlBegin(RL_QUADS);
    if(!acquired) ribbons();
    particles();
    rlEnd();
    EndShaderMode();
    EndBlendMode();
    rlEnableBackfaceCulling();
    rlEnableDepthMask();
    if(stress){
        rlDisableDepthMask();
        rlDisableBackfaceCulling();
        BeginBlendMode(BLEND_ADDITIVE);
        BeginShaderMode(energy);
        for(int lane=0;lane<=2;lane+=2){
            rlPushMatrix();
            rlTranslatef(LaneX(lane),0,0);
            rlBegin(RL_QUADS);
            ribbons();
            rlEnd();
            rlPopMatrix();
        }
        EndShaderMode();
        EndBlendMode();
        rlEnableBackfaceCulling();
        rlEnableDepthMask();
    }
}

#endif
static void pass(RenderTexture2D dst,Texture2D src,int mode,Vector2 axis)
{
    if(dst.id) BeginTextureMode(dst);
    BeginShaderMode(post);
    integer(post,"mode",mode);
    SetShaderValue(post,GetShaderLocation(post,"axis"),&axis,SHADER_UNIFORM_VEC2);
    if(mode==2){
        const char *samplers[]={"nearGlow","midGlow","farGlow"};
        for(int i=0;i<presets[level].bloomLayers;i++)
            SetShaderValueTexture(post,GetShaderLocation(post,samplers[i]),blur[i][1].texture);
    }
    DrawTexturePro(src,(Rectangle){0,0,(float)src.width,-(float)src.height},
                   (Rectangle){0,0,(float)dst.texture.width,(float)dst.texture.height},Vector2Zero(),0,WHITE);
    EndShaderMode();
    if(dst.id) EndTextureMode();
}

static void render(void)
{
    bool hdr=level>=HIGH;
    RenderTexture2D dst=level==LOW?output:scene;
    if(dst.id) BeginTextureMode(dst);
    ClearBackground(BLACK);
    backdrop(dst,hdr);
    BeginMode3D(camera);
    if(acquired){
        if(hdr) BeginShaderMode(linear);
        DrawPlayer(&game.player);
        if(hdr) EndShaderMode();
    }
    drawItems();
    EndMode3D();
    if(dst.id) EndTextureMode();
    if(level==LOW) return;
    pass(bright,scene.texture,0,Vector2Zero());
    Texture2D prev=bright.texture;
    for(int i=0;i<presets[level].bloomLayers;i++){
        pass(blur[i][0],prev,1,(Vector2){prev.width==blur[i][0].texture.width?1:2,0});
        pass(blur[i][1],blur[i][0].texture,1,(Vector2){0,1});
        prev=blur[i][1].texture;
    }
    pass(output,scene.texture,2,Vector2Zero());
}

// 直接讀回浮點色彩，避免以 PNG 猜測 HDR 是否被截到 1。只在截圖時執行。
static float peak(RenderTexture2D rt)
{
    int w=rt.texture.width,h=rt.texture.height;
    float *pixels=malloc((size_t)w*(size_t)h*4*sizeof(float));
    check(pixels!=NULL,"readback allocation");
    rlEnableFramebuffer(rt.id);
    glReadPixels(0,0,w,h,0x1908,0x1406,pixels); // GL_RGBA, GL_FLOAT
    rlDisableFramebuffer();
    float value=0;
    for(int i=0;i<w*h*4;i++) if(i%4!=3){
        check(isfinite(pixels[i]),"nonfinite HDR");
        value=fmaxf(value,pixels[i]);
    }
    free(pixels);
    return value;
}

// Windows 計時和記憶體探針獨立編譯，避免 windows.h 與 raylib 型別衝突。
extern double processMs(void);
extern double workingMiB(void);

#ifndef SIX
static void bench(int view)
{
    // 短場景增加樣本，減少 Windows 行程時間量化誤差。
    int frames=view==7?480:MAX_SAMPLES;
    unsigned queries[MAX_SAMPLES];
    if(timers) genQueries(frames,queries);
    double start=0,cpu=0,submit=0;
    for(int i=-40;i<frames;i++){
        prepare(view,(float)((i+40)%520)*.001f);
        if(i==0){glFinish();cpu=processMs();start=GetTime();}
        if(timers && i>=0) beginQuery(ELAPSED,queries[i]);
        double before=GetTime();
        render();
        if(i>=0) submit+=GetTime()-before;
        if(timers && i>=0) endQuery(ELAPSED);
    }
    glFinish();
    double ms=(GetTime()-start)*1000/frames;
    double end=processMs();
    cpu=cpu>=0 && end>cpu?(end-cpu)/frames:NAN;
    unsigned long long sum=0;
    if(timers){
        for(int i=0;i<frames;i++){
            unsigned long long ns=0;
            queryResult(queries[i],QUERY_RESULT,&ns);
            sum+=ns;
        }
        deleteQueries(frames,queries);
    }
    printf("%s %s CPU submit %.4f process ",presets[level].name,views[view],submit*1000/frames);
    if(isfinite(cpu)) printf("%.4f",cpu);
    else printf("N/A");
    if(sum) printf(" GPU %.4f",(double)sum/(frames*1e6));
    else printf(" GPU N/A");
    printf(" frame %.4f fps %.1f\n",ms,1000/ms);
    check(!glGetError(),"benchmark");
}

#endif
static double calibration(void)
{
    double start=0;
    for(int i=-4;i<16;i++){
        if(!i){glFinish();start=GetTime();}
        prepare(7,(float)(i+4)*.01f);
        render();
        rlDrawRenderBatchActive();
    }
    glFinish();
    return (GetTime()-start)*1000/16;
}

static void autoSelect(void)
{
    // 由低到高試跑，慢機不必先分配 Ultra。保留至少約 4.7 ms 的幀預算。
    for(Quality q=LOW;q<LEVELS;q++){
        if(!selectLevel(q)) break;
        double cost=calibration();
        printf("probe %s %.3f ms\n",presets[q].name,cost);
        if(cost>12 && q>LOW){
            selectLevel((Quality)(q-1));
            break;
        }
        if(cost>8) break;
    }
    printf("auto: %s\n",presets[level].name);
}

static void testGovernor(void)
{
    Governor g={0};
    for(int i=0;i<360;i++) check(!overload(&g,i==90?.12:1./60),"spike");
    g=(Governor){0};
    int transitions=0;
    for(int i=0;i<400;i++) if(overload(&g,.025)){
        check(i>=79 && (transitions==0 || i>=355),"cooldown");
        transitions++;
    }
    check(transitions==2,"persistent slowdown");
    printf("PASS: 60 fps, single spike, 40 fps, cooldown\n");
}

static void testFallback(void)
{
    if(!stage.id || !cardFinish.id || cardFinish.id==rlGetShaderIdDefault()) return;
    for(Fault f=FAIL_SHADER;f<=FAIL_FBO;f++){
        fault=f;
        check(!selectLevel(HIGH) && level==LOW && !hdrCount && !scene.id && !energy.id,"fallback");
        prepare(0,0);
        render();
        glFinish();
        check(glGetError()==0,"fallback render");
    }
    fault=NORMAL;
    printf("PASS: simulated shader/HDR/incomplete FBO fallback to Low\n");
}

static size_t colorBytes(RenderTexture2D rt)
{
    if(!rt.texture.id) return 0;
    return (size_t)GetPixelDataSize(rt.texture.width,rt.texture.height,rt.texture.format);
}

static void memory(void)
{
    size_t color=colorBytes(scene)+colorBytes(bright);
    for(int i=0;i<3;i++) for(int j=0;j<2;j++) color+=colorBytes(blur[i][j]);
    int depthBits=0;
    if(scene.id){
        void *address=rlGetProcAddress("glGetFramebufferAttachmentParameteriv");
        if(address){
            void (__stdcall *attachment)(unsigned,unsigned,unsigned,int *);
            memcpy(&attachment,&address,sizeof attachment);
            rlEnableFramebuffer(scene.id);
            attachment(0x8D40,0x8D00,0x8216,&depthBits); // GL_FRAMEBUFFER_ATTACHMENT_DEPTH_SIZE
            rlDisableFramebuffer();
        }else depthBits=-1;
    }
    printf("%s: %d HDR, color %.3f MiB, depth %d bits x %d pixels\n",presets[level].name,hdrCount,
           (double)color/1048576,depthBits,scene.texture.width*scene.texture.height);
}

// 單獨啟動一個行程，只載入該檔，直接畫入視窗，不持有截圖或其他檔位的資源。
static void probe(Quality requested)
{
    selectLevel(requested);
    memory();
    for(int i=0;i<60;i++){
        prepare(i%2?7:0,(float)i*.004f);
        BeginDrawing();
        render();
        EndDrawing();
    }
    glFinish();
    check(!glGetError(),"direct rendering");
    printf("direct %s process working set %.2f MiB\n",presets[level].name,workingMiB());
    while(level>LOW){
        selectLevel((Quality)(level-1));
        prepare(4,0);
        BeginDrawing(); render(); EndDrawing();
    }
    check(!hdrCount && !scene.id && !glGetError(),"release after downgrade");
}

#ifdef SIX
#include "../six/measure.inc"
#else
static void capture(Image *sheet,int view)
{
    prepare(view,0);
    GameplayState before=gameplay;
    Game beforeGame=game;
    render();
    check(!memcmp(&before,&gameplay,sizeof before) && !memcmp(&beforeGame,&game,sizeof game),"render changed game");
    Image im=LoadImageFromTexture(output.texture);
    check(IsImageValid(im),"readback");
    ImageFlipVertical(&im);
    int x=((int)level%2)*W,y=((int)level/2)*H;
    ImageDrawImage(sheet,im,x,y,WHITE);
    ImageDrawText(sheet,presets[level].name,x+24,y+18,28,SKYBLUE);
    UnloadImage(im);
    if(view==0 && level>=HIGH){
        float raw=peak(scene),light=peak(bright),soft=peak(blur[presets[level].bloomLayers-1][1]);
        printf("peak: HDR %.3f bright %.3f blur %.3f\n",raw,light,soft);
        check(raw>1 && light>1 && soft>0 && soft<light,"HDR bloom");
    }
    check(!glGetError(),"capture");
}

static void report(void)
{
    const int shots[]={0,3,4,7};
    Image sheets[4];
    MakeDirectory(OUT);
    for(int i=0;i<4;i++) sheets[i]=GenImageColor(2*W,2*H,BLACK);
    testGovernor();
    testFallback();
    for(Quality q=LOW;q<LEVELS;q++){
        if(!selectLevel(q)){
            fprintf(stderr,"Skipped unsupported %s\n",presets[q].name);
            for(int i=0;i<4;i++) ImageDrawText(&sheets[i],TextFormat("%s unavailable",presets[q].name),
                ((int)q%2)*W+24,((int)q/2)*H+18,28,ORANGE);
            continue;
        }
        if(q<=MEDIUM) check(!hdrCount,"unexpected HDR");
        memory();
        for(int i=0;i<4;i++) capture(&sheets[i],shots[i]);
        bench(0);bench(4);bench(7);
    }
    for(int i=0;i<4;i++){
        check(ExportImage(sheets[i],TextFormat(OUT "%s.png",views[shots[i]])),"export");
        UnloadImage(sheets[i]);
    }
    autoSelect();
}

static void runLive(int fixed)
{
    int view=0;
    float age=0;
    bool paused=false,automatic=fixed<0;
    Governor governor={.cooldown=1};
    if(automatic) autoSelect();
    else selectLevel((Quality)fixed);
    SetTargetFPS(60);
    while(!WindowShouldClose()){
        for(int i=0;i<8;i++) if(IsKeyPressed(KEY_ONE+i)){view=i;age=0;}
        if(IsKeyPressed(KEY_SPACE)) paused=!paused;
        if(IsKeyPressed(KEY_A)){
            autoSelect();
            automatic=true;
            governor=(Governor){.cooldown=1};
        }
        for(int i=0;i<LEVELS;i++) if(IsKeyPressed(KEY_F1+i)){
            automatic=false;
            selectLevel((Quality)i);
        }
        float dt=GetFrameTime();
        if(!paused && IsWindowFocused()){
            age+=dt;
            if(automatic && level>LOW && overload(&governor,dt)) selectLevel((Quality)(level-1));
        }
        prepare(view,fmodf(age,view==4 || view==5 || view==7?1.25f:(view==3?3.5f:6)));
        BeginDrawing();
        render();
        DrawText(TextFormat("%s %s   %d FPS",automatic?"Auto":"Fixed",presets[level].name,GetFPS()),
                 16,14,20,SKYBLUE);
        EndDrawing();
    }
}

#endif
int main(int argc,char **argv)
{
    bool live=argc>1 && strcmp(argv[1],"live")==0;
    bool isolate=argc>1 && strcmp(argv[1],"probe")==0;
    int fixed=-1;
    if(argc>2) for(int i=0;i<LEVELS;i++) if(strcmp(argv[2],presets[i].name)==0) fixed=i;
    if((isolate || argc>2) && fixed<0){
        fprintf(stderr,"Choose Low, Medium, High or Ultra\n");
        return 1;
    }
    SetTraceLogLevel(LOG_WARNING);
    if(!live) SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(W,H,"NTNU | F1-F4 quality | A auto | 1-8 views | Space pause");
#ifdef GALLERY_AUDIT
    AuditInit();
#endif
    check(IsWindowReady() && LoadStudentIdTextures(),"window or card");
    InitPlayer(&game.player);
#ifdef SIX
    loadGallery();
#endif
    if(!shader(&stage,NULL,"src/gameplay/experiments/student_id/stage.fs")) dropShader(&stage);
    // 即時模式直接畫到視窗；共用 RGBA8 讀回目標僅存在於測試模式。
    output.texture.width=W;
    output.texture.height=H;
    if(isolate) probe((Quality)fixed);
    else if(!live && !target(&output,W,H,LDR,true)){
        drop(&output);
        fprintf(stderr,"Readback unavailable, testing direct Low only\n");
        output.texture.width=W; output.texture.height=H;
        prepare(0,0); BeginDrawing(); render(); EndDrawing();
    }else if(live) runLive(fixed);
    else{
        timers=initTimers();
#ifdef SIX
        report(argc>1?argv[1]:"bench");
#else
        report();
#endif
    }
    releaseLevel();
    drop(&output);
    dropShader(&stage);
#ifdef SIX
    freeGallery();
#endif
    UnloadStudentIdTextures();
#ifdef GALLERY_AUDIT
    AuditClean();
#endif
    CloseWindow();
    return 0;
}
