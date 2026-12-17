#include "vfx.h"
#include "ui/ui.h"
#include "player/player.h"
#include "rlgl.h"
#include "meter.h"
#include <stdio.h>
#include <math.h>

// 測試駕駛只給 Player 目標跑道，保留原本的加速、碰撞、生成和消耗。
static int steer(Game *g, CampusSystem *c, GameplayItemStats stats)
{
    GameplayItem items[GAMEPLAY_MAX_ITEMS];
    int n=GetGameplayItems(items), lane=g->player.lane;
    float row=1000;
    bool blocked[3]={0};
    for(int j=0;j<c->obstacleCount;j++){
        CampusObstacle o=c->obstacles[j];
        float d=o.z-g->distance;
        if(!o.active || d < -1.6f) continue;
        if(d<row) { row=d; blocked[0]=blocked[1]=blocked[2]=false; }
        if(d==row) blocked[o.lane+1]=true;
    }
    int target=lane;
    for(int i=0;i<n;i++) if(items[i].distance>g->distance-.5f){
        target=items[i].lane;
        if(items[i].distance-g->distance<row) return target;
        break;
    }
    bool hit=stats.passAvailable || stats.remaining[0]>1;
    if(hit && row<g->speed*.85f){
        for(int i=0;i<3;i++) if(blocked[i]) return i;
    }
    if(row<1.6f && blocked[lane]) return lane;
    if(!blocked[target]) return target;
    if(!blocked[lane]) return lane;
    for(int i=0;i<3;i++) if(!blocked[i]) return i;
    return lane;
}

static bool shot(Game *g,CampusSystem *campus,Camera3D camera,int type,const char *name,int tick,FILE *log)
{
    char phase[32];
    snprintf(phase,sizeof phase,"%s",name);
    BeginDrawing();
    GPScene(g,campus,camera,NULL);
    DrawUI(g);
    rlDrawRenderBatchActive();
    Image im=LoadImageFromScreen();
    if(phase[0]=='s') ImageResize(&im,640,360);
    bool ok=ExportImage(im,TextFormat("vfx/%d-%s.png",type,phase));
    UnloadImage(im);
    EndDrawing();
    fprintf(log,"%d,%s,%d,%.4f,%.4f,%.4f,%d,%d\n",type,phase,tick,g->distance,
        g->player.position.x,g->speed,GetGameplayStats().score,GetGameplayStats().coins);
    return ok;
}

bool VfxRun(Game *g,CampusSystem *campus,Camera3D camera,bool tour)
{
    GPResetRun(g,campus,GAME_RUNNING);
    if(tour){
        SetTargetFPS(60);
        for(int tick=0;tick<2614 && !WindowShouldClose();tick++){
            g->player.lane=steer(g,campus,GetGameplayItemStats());
            if(!GPUpdateGame(g,campus,1.f/60) || g->state!=GAME_RUNNING) return false;
            BeginDrawing();
            GPScene(g,campus,camera,NULL);
            DrawUI(g);
            EndDrawing();
        }
        return true;
    }
    if(!DirectoryExists("vfx")) MakeDirectory("vfx");
    FILE *log=fopen("vfx/route.csv","w");
    if(!log) return false;
    fprintf(log,"type,phase,tick,distance,x,speed,score,coins\n");
    int start[6]={0},end[6]={0},hit=0,done=0,timed=0,frames=0;
    double wall=0,gpu=0,cpu=0;
    TimerInit();
    bool ok=true;
    for(int tick=1;tick<=9000 && ok && done<6;tick++){
        GameplayItemStats prev=GetGameplayItemStats();
        g->player.lane=steer(g,campus,prev);
        double begin=GetTime();
        if(WindowShouldClose() || !GPUpdateGame(g,campus,1.f/60) || g->state!=GAME_RUNNING){
            printf("stopped at %.3fm, lane %d\n",g->distance,g->player.lane);
            ok=false;
            break;
        }
        // 每一步都繪製。額外回讀畫面及 PNG 壓縮不列入效能數字。
        BeginDrawing();
        TimerBegin();
        double submit=GetTime();
        GPScene(g,campus,camera,NULL);
        DrawUI(g);
        rlDrawRenderBatchActive();
        cpu+=GetTime()-submit;
        double ms=TimerEnd();
        if(ms>=0){ gpu+=ms; timed++; }
        EndDrawing();
        wall+=GetTime()-begin;
        frames++;
        GPFrame frame;
        GameplaySnapshot(g,&frame);
        for(int k=0;k<6;k++){
            bool active=k==5 ? frame.prize>0 : frame.active[k];
            if(active && !start[k]){
                start[k]=tick;
                printf("pickup %d at %.3fm\n",k,g->distance);
            }
            if(!start[k]) continue;
            int age=tick-start[k];
            if(!active && !end[k]) end[k]=tick;
            if(k==0 && active && !hit){
                for(int j=0;j<campus->obstacleCount;j++)
                    if(GameplayHitsObstacle(PlayerBounds(&g->player),CampusGetObstacleBounds(&campus->obstacles[j]),g->distance)) hit=tick;
            }
            if(age==6) ok &= shot(g,campus,camera,k,"pickup",tick,log);
            if(age==(k==5?31:45)) ok &= shot(g,campus,camera,k,"active",tick,log);
            if(k==0 && hit && tick==hit+10) ok &= shot(g,campus,camera,k,"hit",tick,log);
            if(end[k] && tick==end[k]+7) ok &= shot(g,campus,camera,k,"end",tick,log);
            if(end[k] && tick==end[k]+30) done++;
            if((age<=96 && age%6==0) || (end[k] && tick-end[k]<=30 && (tick-end[k])%6==0 && age>96))
                ok &= shot(g,campus,camera,k,TextFormat("seq%03d",age),tick,log);
        }
    }
    fclose(log);
    TimerFree();
    FILE *perf=fopen("vfx/timing.csv","w");
    if(!perf) return false;
    fprintf(perf,"quality,frames,ms,cpu_submit_ms,gpu_ms\n");
    if(done==6) fprintf(perf,"%s,%d,%.5f,%.5f,%.5f\n",presets[GPQuality()].name,frames,
        wall*1000/frames,cpu*1000/frames,timed?gpu/timed:-1.);
    fclose(perf);
    printf("completed %d, shield contact %d\n",done,hit);
    return ok && done==6 && hit;
}
