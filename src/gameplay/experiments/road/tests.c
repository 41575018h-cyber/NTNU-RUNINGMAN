#include "road.h"
#include "audit.h"
#include "../../render/internal.h"
#include <string.h>
extern void __stdcall glFinish(void);
extern unsigned __stdcall glGetError(void);

static void frame(float t,bool mixed,bool effects)
{
    AuditStartFrame();
    AuditPhase("begin");
    BeginDrawing();
    AuditPhase("render");
    RoadDraw(t,1,mixed,effects);
    rlDrawRenderBatchActive();
    AuditPhase("swap/events");
    EndDrawing();
    AuditPhase("outside");
    glFinish();
    Check(!glGetError(),"OpenGL error");
}

static void start(Quality q)
{
    Check(GPInit(WIDTH,HEIGHT,q) && GPQuality()==q,"start");
    frame(0,true,true);
}

static void stop(FILE *log)
{
    GPShutdown();
    glFinish();
    AuditSample(log,"shutdown",0,0,0);
    AuditClean();
}

static void switches(FILE *log,int n)
{
    start(LOW);
    AuditSample(log,"Low",0,0,0);
    AuditBaseline();
    double begin=GetTime();
    for(int i=1;i<=n;i++){
        Quality q=(Quality)(i%4);
        Check(GPSetQuality(q) && GPQuality()==q,"switch");
        frame(i/60.f,true,true);
        if(q==LOW) AuditStable();
        if(i<=4 || i%100==0) AuditSample(log,presets[q].name,i,GetTime()-begin,0);
    }
    stop(log);
}

static void soak(FILE *log,double seconds)
{
    start(HIGH);
    AuditBaseline();
    long long initial=AuditAllocations();
    double begin=GetTime(),last=begin;
    int n=0,first=0;
    AuditSample(log,"High",0,0,0);
    do{
        frame((n%7200)/60.f,true,n%600<540);
        n++;
        double now=GetTime();
        if(now-last>=30 || now-begin>=seconds){
            AuditSample(log,"High",n,now-begin,1000*(now-last)/(n-first));
            AuditChanges();
            first=n;
            last=now;
        }
        if(now-begin>=seconds) break;
    }while(true);
    printf("High frames=%d seconds=%.3f new allocations=%lld\n",n,last-begin,AuditAllocations()-initial);
    GPShutdown();
    glFinish();
    AuditSample(log,"shutdown",0,0,0);
}

static void bench(FILE *log)
{
    for(int q=0;q<4;q++) for(int before=1;before>=0;before--){
        gpReference=before;
        start((Quality)q);
        for(int i=0;i<60;i++) frame(i/60.f,true,true);
        double begin=GetTime(),draws=0,tris=0;
        for(int i=0;i<1200;i++){
            frame(i/60.f,true,true);
            draws+=AuditDraws();
            tris+=AuditTriangles();
        }
        double dt=GetTime()-begin;
        printf("%s %s %.4f ms calls %.2f tris %.2f\n",presets[q].name,before?"full":"lod",dt/1.2,draws/1200,tris/1200);
        AuditSample(log,before?"full":"lod",1200,dt,dt/1.2);
        stop(log);
    }
}

static void pictures(void)
{
    int index=1;
    while(DirectoryExists(TextFormat("build/road-%d",index))) index++;
    printf("build/road-%d\n",index);
    MakeDirectory(TextFormat("build/road-%d",index));
    for(Quality q=LOW;q<=ULTRA;q++){
        start(q);
        for(int i=0;i<3;i++){
            BeginDrawing();
            RoadDraw(i==1?.29f:0,1,false,i!=2);
            rlDrawRenderBatchActive();
            Image im=LoadImageFromScreen();
            Check(ExportImage(im,TextFormat("build/road-%d/%s-%d.png",index,presets[q].name,i)),"png");
            UnloadImage(im);
            EndDrawing();
        }
        GPShutdown();
    }
}

void RoadTests(const char *mode)
{
    if(!strcmp(mode,"pictures")){pictures();return;}
    Check(!strcmp(mode,"fallback") || !strcmp(mode,"check") || !strcmp(mode,"soak") || !strcmp(mode,"switch") ||
          !strcmp(mode,"bench"),"mode");
    int index=1;
    while(FileExists(TextFormat("build/road-%s-%d.csv",mode,index))) index++;
    const char *path=TextFormat("build/road-%s-%d.csv",mode,index);
    printf("%s\n",path);
    FILE *log=fopen(path,"w");
    Check(log!=NULL,"csv");
    AuditSample(log,"initial",0,0,0);
    if(!strcmp(mode,"fallback")){
        start(LOW);
        AuditBaseline();
        for(int i=0;i<8;i++){
            Check(!GPSetQuality(HIGH) && GPQuality()==LOW,"expected unavailable shader");
            frame(.1f,true,true);
            AuditSample(log,"fallback",i+1,0,0);
            AuditStable();
        }
        stop(log);
    }
    else if(!strcmp(mode,"soak")) soak(log,1800);
    else if(!strcmp(mode,"switch")) switches(log,1000);
    else if(!strcmp(mode,"bench")) bench(log);
    else if(!strcmp(mode,"check")){
        switches(log,8);
        for(int i=0;i<24;i++){
            start(LOW);
            Quality q=(Quality)(1+i/8);
            gpFault=1+i%3;
            if(q==MEDIUM && gpFault==2) gpFault=3;
            Check(!GPSetQuality(q) && GPQuality()==LOW,"fault");
            frame(.4f,true,true);
            gpFault=0;
            start(q);
            frame(.1f,false,true);
            stop(log);
        }
        soak(log,3);
    }else Check(false,"mode");
    CloseWindow();
    AuditSample(log,"context-closed",0,0,0);
    fclose(log);
    AuditClean();
}
