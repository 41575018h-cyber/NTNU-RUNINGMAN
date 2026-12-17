#include "road.h"
#include "../../render/internal.h"
#include "player/player.h"
#include "campus/campus.h"
#include "audit.h"
#include <stdlib.h>
#include <string.h>

int gpFault;
bool gpReference;
static Game game;
void Check(bool ok,const char *message)
{
    if(!ok){fprintf(stderr,"FAIL: %s\n",message);exit(1);}
}

static void barricade(int lane,float z)
{
    float x=LaneX(lane);
    for(int j=-1;j<=1;j+=2)
        DrawCube((Vector3){x+j*.86f,.56f,z},.12f,1.12f,.25f,DARKGRAY);
    DrawCube((Vector3){x,.78f,z},2.35f,.8f,.28f,MAROON);
    for(int j=-2;j<=2;j++){
        rlPushMatrix();
        rlTranslatef(x+j*.45f,.78f,z+.15f);
        rlRotatef(-24,0,0,1);
        DrawCube(Vector3Zero(),.23f,.76f,.02f,RAYWHITE);
        rlPopMatrix();
    }
}

// 以固定里程循環重播；不呼叫正式世界生成器，不回寫任何玩法物件。
void RoadDraw(float clock,int lane,bool mixed,bool effects)
{
    float distance=20.8f*clock;
    float offset=fmodf(distance,24);
    game.player.position.x=LaneX(lane);
    float x=game.player.position.x;
    Camera3D camera={{x*.55f,4,7},{x*.4f,1,-5},{0,1,0},55,CAMERA_PERSPECTIVE};
    GPFrame f={.center={x,.9f,0},.time=fmodf(clock,6),.coinSpin=clock*180,
               .pickupAge=-1,.hitAge=-1};
    float phase=fmodf(clock+.19f,1.15f);
    if(effects){
        for(int i=0;i<6;i++) f.active[i]=true;
        f.pickupAge=phase;
        f.prize=1-phase/1.15f;
        f.flightCount=3;
        for(int j=0;j<3;j++){
            float u=fmodf(clock*2+j/3.f,1);
            f.flights[j]=(Vector3){x-1.6f*u,.7f+.42f*sinf(PI*u),-2*u};
        }
    }
    GPBegin(SKYBLUE);
    BeginMode3D(camera);
    DrawCampus(distance);
    for(int row=0;row<(mixed?10:7);row++){
        float z=-4-row*8+offset;
        if(z>2 || (!mixed && z< -28)) continue;
        int index=(row+12)%3;
        int safe=(index+1)%3;
        barricade(index,z);
        for(int j=0;j<3;j++)
            f.coins[f.coinCount++]=(Vector3){LaneX(safe),.78f,z-j*1.65f};
        int copies=mixed?3:2;
        for(int j=0;j<copies && f.count<GP_ITEMS;j++){
            if(mixed && (row+j+(int)(clock*3))%7==0) continue;
            int kind=((row+12)*2+j)%6;
            int col=(index+2+j)%3;
            f.items[f.count++]=(GPItem){(GameplayItemType)kind,{LaneX(col),1.1f,z-(j==0?0:3.6f)}};
        }
    }
    DrawPlayer(&game.player);
    GPDraw(&f,camera);
    EndMode3D();
    GPEnd();
}

static void calibration(float t) { RoadDraw(t,1,true,true); }

void RoadLive(void)
{
    bool paused=false,automatic=true,mixed=false,effects=true;
    int lane=1;
    float age=0;
    GPAutoCalibrate(calibration);
    SetTargetFPS(60);
    while(!WindowShouldClose()){
        if(IsKeyPressed(KEY_LEFT) && lane>0) lane--;
        if(IsKeyPressed(KEY_RIGHT) && lane<2) lane++;
        if(IsKeyPressed(KEY_SPACE)) paused=!paused;
        if(IsKeyPressed(KEY_M)) mixed=!mixed;
        if(IsKeyPressed(KEY_E)) effects=!effects;
        if(IsKeyPressed(KEY_R)) age=0;
        if(IsKeyPressed(KEY_A)){automatic=true;GPAutoCalibrate(calibration);}
        for(int j=0;j<4;j++) if(IsKeyPressed(KEY_F1+j)){
            automatic=false;
            GPSetQuality((Quality)j);
        }
        float dt=GetFrameTime();
        if(!paused && IsWindowFocused()) age+=dt;
        if(automatic) GPAutoStep(dt,!paused && IsWindowFocused());
        BeginDrawing();
        RoadDraw(age,lane,mixed,effects);
        DrawText(TextFormat("%s %s  %d FPS   20.8 m/s",automatic?"Auto":"Fixed",
                 presets[GPQuality()].name,GetFPS()),18,18,23,DARKBLUE);
        DrawText("F1-4 quality   A auto   arrows lane   E effects   M stress   Space pause   R reset",18,HEIGHT-30,18,BLACK);
        EndDrawing();
    }
}

int main(int argc,char **argv)
{
    const char *mode=argc>1?argv[1]:"live";
    bool live=!strcmp(mode,"live");
    if(!live) SetConfigFlags(FLAG_WINDOW_HIDDEN);
    SetTraceLogLevel(!strcmp(mode,"wgl")?LOG_INFO:LOG_WARNING);
    InitWindow(WIDTH,HEIGHT,"NTNU | Gameplay road");
    Check(IsWindowReady(),"WGL");
    if(!strcmp(mode,"wgl")){CloseWindow();return 0;}
    InitPlayer(&game.player);
    game.state=GAME_RUNNING;
    AuditInit();
    if(live){
        Check(GPInit(WIDTH,HEIGHT,LOW),"init");
        RoadLive();
    }else RoadTests(mode);
    GPShutdown();
    if(IsWindowReady()) CloseWindow();
    return 0;
}
