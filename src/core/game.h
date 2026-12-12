#ifndef NTNU_GAME_H
#define NTNU_GAME_H

#include "raylib.h"

// 一單位約一公尺；X 向右、Y 向上，前進方向為 -Z。
#define LANE_COUNT 3
#define LANE_WIDTH 3.0f
#define RUN_SPEED 8.0f

typedef enum {
    GAME_MENU,
    GAME_RUNNING,
    GAME_PAUSED,
    GAME_OVER
} GameState;

typedef struct {
    int lane;           // 由左至右為 0、1、2
    Vector3 position;   // 雙腳底部中心
    Vector3 size;       // 碰撞盒的寬、高、深
} Player;

typedef struct {
    GameState state;
    Player player;
    float speed;        // 每秒前進的距離
    float distance;     // 累計前進距離，由 main 更新
} Game;

static inline float LaneX(int lane)
{
    return (lane - 1) * LANE_WIDTH;
}

#endif
