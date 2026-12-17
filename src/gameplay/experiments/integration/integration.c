#include "gameplay/bridge.h"
#include "ui/ui.h"
#include "rlgl.h"
#include "meter.h"
#include "vfx.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static Game game;
static CampusSystem campus;
static Camera3D camera = {{0,4,7},{0,1,-5},{0,1,0},55,CAMERA_PERSPECTIVE};
static FILE *report, *events, *csv;
static int width, height;

static const char *quality(void)
{
    return GPSceneReady() ? presets[GPQuality()].name : "Legacy";
}

static void event(const char *name, const char *value)
{
    fprintf(report,"%s: %s\n",name,value);
    fprintf(events,"%s,%s\n",name,value);
    fflush(report);
    fflush(events);
}

// 不複製 raylib 原始訊息，避免記錄本機路徑及音效裝置名稱。
static void warning(int level, const char *format, va_list args)
{
    (void)args;
    if (level < LOG_WARNING) return;
    const char *area = strstr(format,"SHADER") ? "shader" :
        strstr(format,"MODEL") ? "model" : strstr(format,"TEXTURE") ? "texture" :
        strstr(format,"AUDIO") ? "audio" : "runtime";
    event(level >= LOG_ERROR ? "error" : "warning",area);
}

static void assets(void)
{
    if (!FileExists("assets/gameplay/models/student_id.vs") ||
        !FileExists("assets/gameplay/models/student_id.fs"))
        event("missing shader","student_id");
    const char *models[] = {"student_id","credit_magnet","energy_drink","perfect_exam",
        "campus_pass","scholarship","reward_coin","energy_drink_lod","scholarship_lod"};
    for (int i=0;i<9;i++)
        if (!FileExists(TextFormat("assets/gameplay/models/%s.glb",models[i])))
            event("missing GLB",models[i]);
    const char *shaders[] = {"surface.vs","pvc.fs","linear.fs","shield.fs","energy.fs","medium.fs","post.fs"};
    for (int i=0;i<7;i++)
        if (!FileExists(TextFormat("src/gameplay/render/%s",shaders[i])))
            event("missing shader",shaders[i]);
}

static void automatic(void)
{
    GPAutomatic(&game,&campus,camera);
    event("Auto selected",quality());
}

static void selectQuality(Quality q)
{
    GPSelect(q);
    event("requested",presets[q].name);
    event(GPSceneReady() && GPQuality()==q ? "active" : "fallback",quality());
}

// 壓力場景只覆蓋單幀快照；實際遊玩傳 NULL。
static void draw(bool stress)
{
    GPFrame f;
    if (stress) {
        GameplaySnapshot(&game,&f);
        f.count=0;
        for (int i=0;i<6;i++) {
            f.items[f.count++]=(GPItem){(GameplayItemType)i,{LaneX(i%3),1.1f,-3.8f-5*(i/3)}};
            f.active[i]=true;
        }
        f.prize=.45f;
        f.pickupAge=.15f;
    }
    GPScene(&game,&campus,camera,stress ? &f : NULL);
    DrawUI(&game);
}

static bool capture(const char *name, bool stress)
{
    BeginDrawing();
    draw(stress);
    rlDrawRenderBatchActive();
    Image image=LoadImageFromScreen();
    bool ok=ExportImage(image,name);
    UnloadImage(image);
    EndDrawing();
    return ok;
}

static bool pictures(void)
{
    selectQuality(HIGH);
    if (!capture("menu.png",false)) return false;
    GPResetRun(&game,&campus,GAME_RUNNING);
    for (int i=0;i<180;i++) if (!GPUpdateGame(&game,&campus,1.f/60)) return false;
    if (game.distance<23 || game.state!=GAME_RUNNING || !capture("run.png",false)) return false;
    for (Quality q=LOW;q<=ULTRA;q++) {
        selectQuality(q);
        if (!capture(TextFormat("stress-%s.png",quality()),true)) return false;
    }
    float distance=game.distance;
    game.state=GAME_PAUSED;
    if (!GPUpdateGame(&game,&campus,.05f) || game.distance!=distance || !capture("pause.png",false)) return false;
    game.state=GAME_RUNNING;
    // 只提供目標跑道，實際移動由 Player 完成；驗證自然生成的第一件道具。
    while (game.distance<38 && game.state==GAME_RUNNING)
        if (!GPUpdateGame(&game,&campus,1.f/60)) return false;
    GameplayItem items[GAMEPLAY_MAX_ITEMS];
    if (!GetGameplayItems(items) || !capture("approach.png",false)) return false;
    game.player.lane=items[0].lane;
    while (game.distance<items[0].distance+.15f && game.state==GAME_RUNNING)
        if (!GPUpdateGame(&game,&campus,1.f/60)) return false;
    GameplayItem next[GAMEPLAY_MAX_ITEMS];
    if (game.state!=GAME_RUNNING || (GetGameplayItems(next) && next[0].id==items[0].id)) return false;
    event("first pickup",TextFormat("%d",items[0].type));
    if (!capture("pickup.png",false)) return false;
    game.player.lane=1;
    for (int i=0;i<3600 && game.state==GAME_RUNNING;i++)
        if (!GPUpdateGame(&game,&campus,1.f/60)) return false;
    if (game.state!=GAME_OVER) return false;
    for (int i=0;i<60;i++) if (!GPUpdateGame(&game,&campus,1.f/60)) return false;
    if (!capture("over.png",false)) return false;
    GPResetRun(&game,&campus,GAME_RUNNING);
    if (game.distance!=0 || GetGameplayStats().coins!=0) return false;
    SetWindowSize(960,540);
    for (int i=0;i<5;i++) {
        GPPrepare(&game,.016f);
        BeginDrawing();
        draw(false);
        EndDrawing();
    }
    if (GetScreenWidth()!=960 || !capture("restart.png",false)) return false;
    // 注入持續超時，驗證單次尖峰、冷卻及僅降不升。
    GPSelect(ULTRA);
    if (GPQuality()!=ULTRA) return false;
    GPAutoStep(.1f,true);
    for (int i=0;i<300;i++) GPAutoStep(.01f,true);
    if (GPQuality()!=ULTRA) return false;
    for (int i=0;i<3;i++) {
        for (int j=0;j<150;j++) GPAutoStep(.05f,true);
        event("simulated overload",quality());
        if ((int)GPQuality()!=2-i) return false;
    }
    for (int i=0;i<1000;i++) GPAutoStep(.01f,true);
    return GPQuality()==LOW;
}

static bool live(void)
{
    SetTargetFPS(60);
    bool stress=false, refresh=true;
    while (!WindowShouldClose()) {
        float dt=GetFrameTime();
        if (!GPUpdateGame(&game,&campus,fminf(dt,.05f))) break;
        Quality before=GPQuality();
        GPPrepare(&game,dt);
        if (GPQuality()!=before) event("quality after resize or Auto",quality());
        for (int i=0;i<4;i++) if (IsKeyPressed(KEY_F1+i)) {
            selectQuality((Quality)i);
            refresh=true;
        }
        if (IsKeyPressed(KEY_F7)) automatic();
        if (IsKeyPressed(KEY_F8)) stress=!stress;
        if (IsKeyPressed(KEY_F8) || IsKeyPressed(KEY_F7) || before!=GPQuality() || refresh)
            SetWindowTitle(TextFormat("NTNU | %s%s%s",GPUsesAuto()?"Auto ":"",quality(),stress?" | PREVIEW":""));
        refresh=false;
        BeginDrawing();
        draw(stress);
        EndDrawing();
    }
    return true;
}

static int compare(const void *a,const void *b)
{
    double x=*(const double *)a, y=*(const double *)b;
    return (x>y)-(x<y);
}

static double frames[131072];
static bool measure(const char *mode, double seconds, bool adaptive)
{
    double start=GetTime(), now=start, sum=0, cpu=0, gpu=0;
    int n=0, timed=0;
    Memory peak={0};
    const char *first=quality();
    do {
        if (WindowShouldClose()) { event("stopped","close requested"); return false; }
        if (width!=GetScreenWidth() || height!=GetScreenHeight()) {
            event("stopped","resolution changed");
            return false;
        }
        double t=GetTime();
        if (game.state==GAME_OVER) GPResetRun(&game,&campus,GAME_RUNNING);
        if (!GPUpdateGame(&game,&campus,1.f/60) || game.state==GAME_PAUSED || game.state==GAME_MENU) {
            event("stopped","UI action or rejected step");
            return false;
        }
        if (adaptive && n) {
            Quality old=GPQuality();
            GPAutoStep((float)(frames[n-1]/1000),true);
            if (old!=GPQuality()) event("Auto downgrade",quality());
        }
        BeginDrawing();
        TimerBegin();
        double submit=GetTime();
        draw(true);
        rlDrawRenderBatchActive();
        cpu+=(GetTime()-submit)*1000;
        double elapsed=TimerEnd();
        if (elapsed>=0) { gpu+=elapsed; timed++; }
        EndDrawing();
        if (n%60==0) {
            Memory m=ReadMemory();
            peak.ws=fmax(peak.ws,m.ws);
            peak.privateMB=fmax(peak.privateMB,m.privateMB);
        }
        now=GetTime();
        frames[n++]=(now-t)*1000;
        if (n==(int)(sizeof frames/sizeof frames[0])) {
            event("stopped","frame sample limit");
            return false;
        }
    } while (now-start<seconds);
    qsort(frames,n,sizeof frames[0],compare);
    int tail=(n+99)/100;
    for (int i=n-tail;i<n;i++) sum+=frames[i];
    double fps=n/(now-start), low=1000*tail/sum;
    double p95=frames[(95*n-1)/100], p99=frames[(99*n-1)/100];
    double gpuMs=timed ? gpu/timed : -1;
    fprintf(csv,"%s,%s,%s,%d,%d,%d,%.4f,%.2f,%.2f,%.4f,%.4f,%.4f,%.4f,%.2f,%.2f\n",
        mode,first,quality(),width,height,n,now-start,fps,low,p95,p99,cpu/n,gpuMs,peak.ws,peak.privateMB);
    fprintf(report,"%s %s -> %s | %.2fs / %d frames | %.2f FPS, 1%% low %.2f FPS\n"
        "  P95 %.3f / P99 %.3f ms | CPU submit %.3f / GPU %.3f ms | peak WS %.1f / private %.1f MiB\n",
        mode,first,quality(),now-start,n,fps,low,p95,p99,cpu/n,gpuMs,peak.ws,peak.privateMB);
    fflush(csv);
    fflush(report);
    return true;
}

static bool benchmark(bool soak)
{
    TimerInit();
    for (Quality q=LOW;q<=ULTRA;q++) {
        selectQuality(q);
        GPResetRun(&game,&campus,GAME_RUNNING);
        for (int i=0;i<30;i++) {
            if (!GPUpdateGame(&game,&campus,1.f/60)) return false;
            BeginDrawing();
            draw(true);
            EndDrawing();
        }
        if (!measure(presets[q].name,5,false)) return false;
    }
    GPResetRun(&game,&campus,GAME_RUNNING);
    automatic();
    if (!soak) return measure("Auto",5,true);
    for (int i=0;i<30;i++) if (!measure("Auto",30,true)) return false;
    return true;
}

int main(int argc,char **argv)
{
    const char *mode=argc>1 ? argv[1] : "live";
    bool full=argc>2 && !strcmp(argv[2],"1080");
    if ((argc>2 && !full && strcmp(argv[2],"720")) ||
        (strcmp(mode,"live") && strcmp(mode,"pictures") && strcmp(mode,"quick") && strcmp(mode,"soak") &&
         strcmp(mode,"vfx") && strcmp(mode,"tour")) ||
        (argc>3 && (strlen(argv[3])!=1 || argv[3][0]<'0' || argv[3][0]>'3'))) {
        puts("integration [live|pictures|quick|soak|vfx|tour] [720|1080] [0..3]");
        return 2;
    }
    report=fopen("report.txt","w");
    events=fopen("events.csv","w");
    csv=fopen("results.csv","w");
    if (!report || !events || !csv) return 2;
    fprintf(events,"event,value\n");
    fprintf(csv,"request,start,end,width,height,frames,seconds,fps,low1_fps,p95_ms,p99_ms,cpu_submit_ms,gpu_ms,peak_ws_MiB,peak_private_MiB\n");
    SetTraceLogCallback(warning);
    SetTraceLogLevel(LOG_WARNING);
    event("mode",mode);
    event("resolution",full?"1920x1080":"1280x720");
    width=full?1920:1280;
    height=full?1080:720;
    fprintf(report,"GPU -1 = timer unavailable\n");
    if (!strcmp(mode,"live") || !strcmp(mode,"pictures")) SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    else if (strcmp(mode,"tour")) SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(width,height,"NTNU Gameplay integration");
    if (!IsWindowReady()) { event("failed","window"); return 1; }
    Hardware(report,events);
    InitUI();
    assets();
    GPResetRun(&game,&campus,GAME_MENU);
    event("init",GPOpenScene(LOW) ? "Low" : "Legacy");
    bool ok;
    if (!strcmp(mode,"live")) { automatic(); ok=live(); }
    else if (!strcmp(mode,"vfx") || !strcmp(mode,"tour")) {
        Quality q=argc>3 ? (Quality)atoi(argv[3]) : HIGH;
        selectQuality(q);
        ok=GPQuality()==q && VfxRun(&game,&campus,camera,!strcmp(mode,"tour"));
    }
    else if (!strcmp(mode,"pictures")) ok=pictures();
    else ok=benchmark(!strcmp(mode,"soak"));
    TimerFree();
    GPCloseScene();
    UnloadUI();
    UnloadCampus();
    CloseWindow();
    event("status",ok?"completed":"incomplete");
    fclose(csv);
    fclose(events);
    fclose(report);
    return ok ? 0 : 1;
}
