#include "gameplay.h"

#define POINTS_PER_METER 10
#define POINTS_PER_COIN 50
#define LEVEL_DISTANCE 100.0f
#define SPEED_STEP 1.0f
#define MAX_SPEED 16.0f

typedef struct {
    GameplayStats stats;
    int difficulty;
    bool initialized;
    bool finished;
} GameplayState;

static GameplayState gameplay;

static int CalculateScore(float distance, int coins)
{
    // 只計完整公尺，避免每幀重複加分。
    return (int)distance * POINTS_PER_METER + coins * POINTS_PER_COIN;
}

static void UpdateDifficulty(Game *game)
{
    int level = 1 + (int)(game->distance / LEVEL_DISTANCE);
    int maxLevel = 1 + (int)((MAX_SPEED - RUN_SPEED) / SPEED_STEP);
    gameplay.difficulty = (level < maxLevel) ? level : maxLevel;
    game->speed = RUN_SPEED + (gameplay.difficulty - 1) * SPEED_STEP;
}

void InitGameplay(void)
{
    if (gameplay.initialized) return;

    gameplay.difficulty = 1;
    gameplay.initialized = true;
}

void ResetGameplay(Game *game)
{
    int best = gameplay.stats.best;
    gameplay = (GameplayState){0};
    InitGameplay();
    gameplay.stats.best = best;
    game->speed = RUN_SPEED;
}

void UpdateGameplay(Game *game, float dt)
{
    // main 已用 dt 累加距離，這裡只讀取目前里程。
    (void)dt;
    if (game->state != GAME_RUNNING || gameplay.finished) return;

    InitGameplay();
    gameplay.stats.score = CalculateScore(game->distance, gameplay.stats.coins);
    UpdateDifficulty(game);
}

void GameplayGameOver(Game *game)
{
    if (game->state != GAME_RUNNING || gameplay.finished) return;

    InitGameplay();
    // 碰撞可能發生在本幀計分前，結算時使用最新距離。
    gameplay.stats.score = CalculateScore(game->distance, gameplay.stats.coins);
    gameplay.stats.newRecord = gameplay.stats.score > gameplay.stats.best;
    if (gameplay.stats.newRecord) {
        gameplay.stats.best = gameplay.stats.score;
    }
    gameplay.finished = true;
    game->state = GAME_OVER;
}

GameplayStats GetGameplayStats(void)
{
    return gameplay.stats;
}

bool GameplayOverlaps(BoundingBox playerBox, BoundingBox objectBox)
{
    return CheckCollisionBoxes(playerBox, objectBox);
}

static BoundingBox GameplayToWorldBounds(BoundingBox obstacleBox, float distance)
{
    // 世界 Z = 跑步距離 - 障礙物里程，方向反轉後要交換上下界。
    BoundingBox worldBox = obstacleBox;
    worldBox.min.z = distance - obstacleBox.max.z;
    worldBox.max.z = distance - obstacleBox.min.z;
    return worldBox;
}

bool GameplayHitsObstacle(BoundingBox playerBox, BoundingBox obstacleBox, float distance)
{
    BoundingBox worldBox = GameplayToWorldBounds(obstacleBox, distance);
    return GameplayOverlaps(playerBox, worldBox);
}
