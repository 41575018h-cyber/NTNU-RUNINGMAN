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

#endif
