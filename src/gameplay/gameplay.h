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
void GameplayGameOver(Game *game);
GameplayStats GetGameplayStats(void);
bool GameplayOverlaps(BoundingBox playerBox, BoundingBox objectBox);
// 角色盒使用世界座標，障礙物盒的 Z 使用里程，distance 須與場景繪圖一致。
bool GameplayHitsObstacle(BoundingBox playerBox, BoundingBox obstacleBox, float distance);

// 僅在明確呼叫時更新。玩家盒用世界座標，障礙物盒的 Z 用里程。
// knownThrough 是從目前位置起已完整查明的最遠絕對里程（含跨界障礙物）。
// NULL、0 表示該段確定無障礙物；範圍未知時傳 game->distance，僅處理既有金幣。
void GameplayUpdateCoins(const Game *game, BoundingBox playerBox,
                         const BoundingBox *obstacles, int obstacleCount, float knownThrough);

#endif
