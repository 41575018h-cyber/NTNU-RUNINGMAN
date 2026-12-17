#ifndef GAMEPLAY_FRAME_H
#define GAMEPLAY_FRAME_H
#include "../gameplay.h"

// 單幀只讀資料。所有位置均為世界座標，沒有核心亂數或可變指標。
enum { GP_ITEMS=24, GP_COINS=128 };
#define ITEM_HEIGHT 1.1f
typedef struct { GameplayItemType type; Vector3 position; } GPItem;
typedef struct {
    GPItem items[GP_ITEMS];
    Vector3 coins[GP_COINS], flights[GP_COINS];
    int count, coinCount, flightCount;
    Vector3 center;
    float groundY;  // 玩家腳下的路面，跳躍時仍用於地面特效
    float time, coinSpin, flash, prize, pickupAge, hitAge;
    bool active[ITEM_TYPE_COUNT];
    unsigned pickupMask;
    float release[ITEM_TYPE_COUNT]; // 只供繪圖，1 到 0 的收尾強度
    Vector3 trail[GP_COINS];
} GPFrame;
void GameplaySnapshot(const Game *game,GPFrame *out);
#endif
