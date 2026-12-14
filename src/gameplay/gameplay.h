#ifndef NTNU_GAMEPLAY_H
#define NTNU_GAMEPLAY_H

#include "core/game.h"

// 對應 UIStats，最高分與新紀錄在遊戲結束時結算。
typedef struct {
    int score;
    int coins;
    int best;
    bool newRecord;
} GameplayStats;

void InitGameplay(void);
// 開新局時保留最高分；距離歸零與切換遊戲狀態由主程式負責。
void ResetGameplay(Game *game);
void UpdateGameplay(Game *game, float dt);
// 在 BeginMode3D() 與 EndMode3D() 之間呼叫，只繪製目前有效的金幣。
void DrawGameplay(const Game *game);
void GameplayGameOver(Game *game);
GameplayStats GetGameplayStats(void);
bool GameplayOverlaps(BoundingBox playerBox, BoundingBox objectBox);
// 角色盒使用世界座標，障礙物盒的 Z 使用里程，distance 須與場景繪圖一致。
bool GameplayHitsObstacle(BoundingBox playerBox, BoundingBox obstacleBox, float distance);

// 玩家世界碰撞盒的六個邊界及里程在兩幀間線性變化，物件盒固定於里程座標。
// 接觸邊界也算命中。hitTime 可傳 NULL；命中才寫入首次接觸比例 [0, 1]。
// 未命中、數值非有限或碰撞盒上下界顛倒時回傳 false，不改寫 hitTime。
bool GameplaySweepHit(BoundingBox previousPlayerBox, float previousDistance,
                      BoundingBox currentPlayerBox, float currentDistance,
                      BoundingBox objectBox, float *hitTime);

// 僅在明確呼叫時更新。玩家盒用世界座標，障礙物盒的 Z 用里程。
// knownThrough 是從目前位置起已完整查明的最遠絕對里程（含跨界障礙物）。
// NULL、0 表示該段確定無障礙物；範圍未知時傳 game->distance，僅處理既有金幣。
// 每個遊戲幀呼叫一次。首幀、里程倒退或單次前進超過 12 公尺時僅檢查當前位置。
void GameplayUpdateCoins(const Game *game, BoundingBox playerBox,
                         const BoundingBox *obstacles, int obstacleCount, float knownThrough);

#endif
