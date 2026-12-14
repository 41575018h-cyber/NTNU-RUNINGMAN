#include "gameplay.h"
#include <math.h>

#define POINTS_PER_METER 10
#define POINTS_PER_COIN 50
#define LEVEL_DISTANCE 100.0f
#define SPEED_STEP 1.0f
#define MAX_SPEED 16.0f

#define MAX_COINS 128
#define COIN_START 12.0f
#define COIN_SPACING 3.0f
#define COIN_LOOKAHEAD 120.0f
#define COIN_RECYCLE 6.0f
#define COIN_HEIGHT 1.0f
#define COIN_HALF_SIZE 0.35f
#define COIN_MARGIN 0.5f

typedef struct {
    bool active;
    int lane;
    float distance;  // 固定里程，不隨每幀移動
} Coin;

typedef struct {
    GameplayStats stats;
    int difficulty;
    bool initialized;
    bool finished;
    Coin coins[MAX_COINS];
    float nextCoinDistance;
    int lastCoinLane;
    unsigned int coinSeed;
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
    gameplay.nextCoinDistance = COIN_START;
    gameplay.lastCoinLane = 1;
    gameplay.coinSeed = 20261213u;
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

static BoundingBox CoinBounds(const Coin *coin)
{
    float x = LaneX(coin->lane);
    float z = coin->distance;
    float r = COIN_HALF_SIZE;
    return (BoundingBox){
        {x - r, COIN_HEIGHT - r, z - r},
        {x + r, COIN_HEIGHT + r, z + r}
    };
}

// 使用獨立的亂數序列，重開時可重現相同排列。
static unsigned int NextCoinRandom(unsigned int *seed)
{
    *seed = *seed * 1664525u + 1013904223u;
    return *seed >> 16;
}

static bool CoinPathClear(int lane, float first, float last,
                          const BoundingBox *obstacles, int count)
{
    // 以站立角色（寬 0.8、高 1.8）保留整串通道，包含金幣間的空隙。
    float x = LaneX(lane);
    float width = 0.4f + COIN_MARGIN;
    float depth = COIN_HALF_SIZE + COIN_MARGIN;
    BoundingBox path = {
        {x - width, 0.0f, first - depth},
        {x + width, 1.8f, last + depth}
    };
    for (int i = 0; i < count; i++) {
        // 兩個盒子都使用里程，不再轉換 Z。
        if (GameplayOverlaps(path, obstacles[i])) return false;
    }
    return true;
}

static int ChooseCoinLane(float first, float last, const BoundingBox *obstacles,
                          int count, unsigned int *seed)
{
    int lanes[LANE_COUNT];
    int available = 0;
    for (int lane = 0; lane < LANE_COUNT; lane++) {
        if (first == COIN_START && lane != 1) continue;
        int change = lane - gameplay.lastCoinLane;
        if (change < -1 || change > 1) continue;
        if (CoinPathClear(lane, first, last, obstacles, count)) {
            lanes[available++] = lane;
        }
    }
    if (available == 0) return -1;
    return lanes[NextCoinRandom(seed) % available];
}

static void GenerateCoinsAhead(float distance, const BoundingBox *obstacles,
                               int count, float knownThrough)
{
    if (count < 0 || (count > 0 && !obstacles) || !isfinite(knownThrough)) return;
    float limit = fminf(distance + COIN_LOOKAHEAD, knownThrough);
    if (limit <= distance) return;

    // 距離突增或資料延遲時，不補生已錯過或緊貼玩家的金幣。
    if (gameplay.nextCoinDistance < distance + COIN_HALF_SIZE + COIN_MARGIN) {
        gameplay.nextCoinDistance = distance + COIN_START;
    }
    while (gameplay.nextCoinDistance < limit) {
        // 整串能放下才提交亂數狀態，等待更多資料或空位不會改變排列。
        unsigned int seed = gameplay.coinSeed;
        int length = 3 + NextCoinRandom(&seed) % 3;
        float first = gameplay.nextCoinDistance;
        float last = first + (length - 1) * COIN_SPACING;
        if (last + COIN_HALF_SIZE + COIN_MARGIN > limit) break;

        int slots[5];
        int found = 0;
        for (int i = 0; i < MAX_COINS && found < length; i++) {
            if (!gameplay.coins[i].active) slots[found++] = i;
        }
        if (found < length) break;

        int lane = ChooseCoinLane(first, last, obstacles, count, &seed);
        if (lane >= 0) {
            for (int i = 0; i < length; i++) {
                gameplay.coins[slots[i]] = (Coin){true, lane, first + i * COIN_SPACING};
            }
            gameplay.lastCoinLane = lane;
        }
        // 全部跑道受阻也跳過這組，避免一直嘗試同一里程。
        float next = last + 9 + NextCoinRandom(&seed) % 7;
        if (next <= first) break;
        gameplay.nextCoinDistance = next;
        gameplay.coinSeed = seed;
    }
}

void GameplayUpdateCoins(const Game *game, BoundingBox playerBox,
                         const BoundingBox *obstacles, int obstacleCount, float knownThrough)
{
    if (game->state != GAME_RUNNING || gameplay.finished) return;
    InitGameplay();
    for (int i = 0; i < MAX_COINS; i++) {
        Coin *coin = &gameplay.coins[i];
        if (!coin->active) continue;
        if (coin->distance <= game->distance - COIN_RECYCLE) {
            coin->active = false;
        } else if (GameplayHitsObstacle(playerBox, CoinBounds(coin), game->distance)) {
            coin->active = false;
            gameplay.stats.coins++;
        }
    }
    GenerateCoinsAhead(game->distance, obstacles, obstacleCount, knownThrough);
    gameplay.stats.score = CalculateScore(game->distance, gameplay.stats.coins);
}
