// 以相同輸入重新編譯兩版核心；輸出欄位逐行比較，不依賴結構體填補位元。
#ifdef BASELINE
#include "gameplay-baseline.c"
#else
#include "../../gameplay.c"
#endif
#include <stdio.h>
#ifdef GPU_REPLAY
#include "../../render/renderer.h"
#include <string.h>
static int renderCheck(Game *g,int i)
{
    Game saved=*g;
    GameplayState before=gameplay;
    GPFrame f;
    GameplaySnapshot(g,&f);
    if(!GPSetQuality((Quality)((i/257)%4))) return 1;
    BeginDrawing();
    GPBegin(SKYBLUE);
    Camera3D camera={{0,4,7},{0,1,-5},{0,1,0},55,CAMERA_PERSPECTIVE};
    BeginMode3D(camera);
    GPDraw(&f,camera);
    EndMode3D();
    GPEnd();
    EndDrawing();
    return memcmp(&saved,g,sizeof saved) || memcmp(&before,&gameplay,sizeof before);
}
#endif

int main(void)
{
    Game g={.state=GAME_RUNNING};
#ifdef GPU_REPLAY
    SetTraceLogLevel(LOG_ERROR);
    SetConfigFlags(FLAG_WINDOW_HIDDEN);
    InitWindow(640,360,"Replay");
    if(!GPInit(640,360,LOW)) return 1;
#endif
    ResetGameplay(&g);
    int hits[ITEM_TYPE_COUNT]={0},dead=0,blocked=0,used=0;
    for(int i=0;i<52637;i++){
        if(gameplay.finished){
            g=(Game){.state=GAME_RUNNING};
            ResetGameplay(&g);
        }
        float x=LaneX((i/97)%3);
        BoundingBox box={{x-.36f,0,-.35f},{x+.36f,1.8f,.35f}};
        GameplayStep step={box,box,1./60};
        if(i%601==0){
            gameplay.items[0]=(GameplayItem){1,(GameplayItemType)(i/601%6),(i/97)%3,g.distance};
            if(!gameplay.itemCount) gameplay.itemCount=1;
        }
        GameplayObstacle ob={i+1,{{x-.6f,0,g.distance},{x+.6f,1,g.distance+1}}};
        GameplayRunResult r=GameplayProcessRun(&g,&step,&ob,i%601==29,g.distance+180);
        if(!r.processed) return 1;
#ifdef GPU_REPLAY
        if(i%257==0 || r.itemsCollected || r.fatalHit){
            if(renderCheck(&g,i)) return 2;
            if(!r.fatalHit){
                g.state=GAME_PAUSED;
                GameplayState paused=gameplay;
                if(GameplayProcessRun(&g,&step,NULL,0,g.distance+180).processed ||
                   renderCheck(&g,i+257) || memcmp(&paused,&gameplay,sizeof paused)) return 3;
                g.state=GAME_RUNNING;
            }
        }
#endif
        for(int j=0;j<r.itemsCollected;j++) hits[r.pickups[j]]++;
        dead+=r.fatalHit;blocked+=r.shieldBlocks;used+=r.passConsumed;
        printf("%a %a %a %d %d %d %d %d %d %d %d %u %u",g.distance,g.speed,r.elapsed,
               r.fatalObstacleId,r.shieldBlocks,r.passConsumed,r.coinsCollected,r.itemsCollected,
               gameplay.stats.score,gameplay.stats.coins,gameplay.bonusScore,gameplay.coinSeed,gameplay.itemSeed);
        for(int j=0;j<ITEM_TYPE_COUNT;j++) printf(" %a",gameplay.remaining[j]);
        for(int j=0;j<gameplay.itemCount;j++){
            GameplayItem p=gameplay.items[j];
            printf(" I%u/%d/%d/%a",p.id,p.type,p.lane,p.distance);
        }
        for(int j=0;j<MAX_COINS;j++) if(gameplay.coins[j].active)
            printf(" C%d/%a",gameplay.coins[j].lane,gameplay.coins[j].distance);
        puts("");
    }
    for(int j=0;j<ITEM_TYPE_COUNT;j++) fprintf(stderr,"item %d: %d\n",j,hits[j]);
    fprintf(stderr,"fatal %d shield %d pass %d\n",dead,blocked,used);
#ifdef GPU_REPLAY
    GPShutdown();
    CloseWindow();
#endif
    return 0;
}
