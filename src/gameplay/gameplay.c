#include "gameplay.h"
#include <math.h>
#include <stddef.h>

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
#define COIN_RADIUS 0.30f
#define COIN_THICKNESS 0.08f
#define COIN_SPIN_PERIOD 2.0f
#define COIN_MARGIN 0.5f
#define COIN_MAX_SWEEP_DISTANCE 12.0f

typedef struct {
    bool active;
    int lane;
    float distance;  // 固定里程，不隨每幀移動
} Coin;

typedef struct {
    bool valid;
    float distance;
    BoundingBox playerBox;
} CoinMotion;

typedef struct {
    GameplayStats stats;
    int difficulty;
    bool initialized;
    bool finished;
    Coin coins[MAX_COINS];
    float nextCoinDistance;
    int lastCoinLane;
    unsigned int coinSeed;
    double coinSpinTime;  // 本圈已經過的秒數，重開時隨 GameplayState 歸零
    CoinMotion previousCoinMotion;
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
    if (game->state != GAME_RUNNING || gameplay.finished || !isfinite(game->distance)) {
        gameplay.previousCoinMotion.valid = false;
        return;
    }

    InitGameplay();
    // 距離由 main 更新；動畫只在遊戲進行時推進，每兩秒轉一圈。
    if (isfinite(dt) && dt > 0.0f) {
        gameplay.coinSpinTime = fmod(gameplay.coinSpinTime + dt, COIN_SPIN_PERIOD);
    }
    gameplay.stats.score = CalculateScore(game->distance, gameplay.stats.coins);
    UpdateDifficulty(game);
}

void GameplayGameOver(Game *game)
{
    if (game->state != GAME_RUNNING || gameplay.finished || !isfinite(game->distance)) return;

    InitGameplay();
    // 碰撞可能發生在本幀計分前，結算時使用最新距離。
    gameplay.stats.score = CalculateScore(game->distance, gameplay.stats.coins);
    gameplay.stats.newRecord = gameplay.stats.score > gameplay.stats.best;
    if (gameplay.stats.newRecord) {
        gameplay.stats.best = gameplay.stats.score;
    }
    gameplay.finished = true;
    gameplay.previousCoinMotion.valid = false;
    game->state = GAME_OVER;
}

GameplayStats GetGameplayStats(void)
{
    return gameplay.stats;
}

static bool ValidBox(BoundingBox box)
{
    return isfinite(box.min.x) && isfinite(box.max.x) && box.min.x <= box.max.x &&
           isfinite(box.min.y) && isfinite(box.max.y) && box.min.y <= box.max.y &&
           isfinite(box.min.z) && isfinite(box.max.z) && box.min.z <= box.max.z;
}

bool GameplayOverlaps(BoundingBox playerBox, BoundingBox objectBox)
{
    return ValidBox(playerBox) && ValidBox(objectBox) && CheckCollisionBoxes(playerBox, objectBox);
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
    if (!isfinite(distance) || !ValidBox(obstacleBox)) return false;
    BoundingBox worldBox = GameplayToWorldBounds(obstacleBox, distance);
    return GameplayOverlaps(playerBox, worldBox);
}

// gap >= 0 表示符合一個重疊條件。只有跨越邊界時才需計算交點。
static bool ClipOverlapInterval(double startGap, double endGap, double *enter, double *exit)
{
    if (startGap < 0 && endGap < 0) return false;
    if (startGap >= 0 && endGap >= 0) return true;

    double t = startGap / (startGap - endGap);
    if (startGap < 0) {
        if (t > *enter) *enter = t;
    } else {
        if (t < *exit) *exit = t;
    }
    return *enter <= *exit;
}

bool GameplaySweepHit(BoundingBox previousPlayerBox, float previousDistance,
                      BoundingBox currentPlayerBox, float currentDistance,
                      BoundingBox objectBox, float *hitTime)
{
    if (!isfinite(previousDistance) || !isfinite(currentDistance) ||
        !ValidBox(previousPlayerBox) || !ValidBox(currentPlayerBox) || !ValidBox(objectBox)) {
        return false;
    }

    // 每軸都要同時滿足「玩家最大值 >= 物件最小值」及「玩家最小值 <= 物件最大值」。
    // 分別追蹤兩側邊界，滑行時不必假設角色高度固定。
    BoundingBox a = previousPlayerBox;
    BoundingBox b = currentPlayerBox;
    double enter = 0.0, exit = 1.0;
    double left = objectBox.min.x, right = objectBox.max.x;
    double bottom = objectBox.min.y, top = objectBox.max.y;
    if (!ClipOverlapInterval(a.max.x - left, b.max.x - left, &enter, &exit) ||
        !ClipOverlapInterval(right - a.min.x, right - b.min.x, &enter, &exit) ||
        !ClipOverlapInterval(a.max.y - bottom, b.max.y - bottom, &enter, &exit) ||
        !ClipOverlapInterval(top - a.min.y, top - b.min.y, &enter, &exit)) return false;

    // 玩家里程 = 跑步距離 - 世界 Z，反轉後 min.z 對應里程上界。
    double d0 = previousDistance, d1 = currentDistance;
    if (!ClipOverlapInterval(d0 - objectBox.min.z - a.min.z,
                             d1 - objectBox.min.z - b.min.z, &enter, &exit) ||
        !ClipOverlapInterval(objectBox.max.z - d0 + a.max.z,
                             objectBox.max.z - d1 + b.max.z, &enter, &exit)) return false;

    if (hitTime) *hitTime = (float)enter;
    return true;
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

void DrawGameplay(const Game *game)
{
    if (game->state == GAME_MENU || !isfinite(game->distance)) return;

    // 圓柱軸從 +Z 朝 +X 旋轉，兩端各距中心半個厚度。
    float angle = (float)(gameplay.coinSpinTime / COIN_SPIN_PERIOD) * 2.0f * PI;
    float dx = sinf(angle) * COIN_THICKNESS * 0.5f;
    float dz = cosf(angle) * COIN_THICKNESS * 0.5f;
    for (int i = 0; i < MAX_COINS; i++) {
        const Coin *coin = &gameplay.coins[i];
        if (!coin->active) continue;

        // 直接取世界碰撞盒中心，避免繪圖和拾取各算一套座標。
        BoundingBox box = GameplayToWorldBounds(CoinBounds(coin), game->distance);
        Vector3 center = {
            (box.min.x + box.max.x) * 0.5f,
            (box.min.y + box.max.y) * 0.5f,
            (box.min.z + box.max.z) * 0.5f
        };
        Vector3 back = {center.x - dx, center.y, center.z - dz};
        Vector3 front = {center.x + dx, center.y, center.z + dz};
        DrawCylinderEx(back, front, COIN_RADIUS, COIN_RADIUS, 32, GOLD);
    }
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
    // 無效的障礙物資料不能視為前方安全。
    for (int i = 0; i < count; i++) {
        if (!ValidBox(obstacles[i])) return;
    }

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
    CoinMotion *previous = &gameplay.previousCoinMotion;
    if (game->state != GAME_RUNNING || gameplay.finished ||
        !isfinite(game->distance) || !ValidBox(playerBox)) {
        previous->valid = false;
        return;
    }
    InitGameplay();
    // 首幀、倒退或疑似傳送只檢查目前位置。里程不變時仍可能換道或跳躍。
    float moved = game->distance - previous->distance;
    bool sweep = previous->valid && moved >= 0 && moved <= COIN_MAX_SWEEP_DISTANCE;
    for (int i = 0; i < MAX_COINS; i++) {
        Coin *coin = &gameplay.coins[i];
        if (!coin->active) continue;
        BoundingBox box = CoinBounds(coin);
        bool hit = sweep
            ? GameplaySweepHit(previous->playerBox, previous->distance,
                               playerBox, game->distance, box, NULL)
            : GameplayHitsObstacle(playerBox, box, game->distance);
        // 卡頓時可能一幀內穿過金幣及回收線，先收集再回收。
        if (hit) {
            coin->active = false;
            gameplay.stats.coins++;
        } else if (coin->distance <= game->distance - COIN_RECYCLE) {
            coin->active = false;
        }
    }
    // 新生成的金幣不參與剛才的移動；所有舊金幣共用同一份前幀資料。
    GenerateCoinsAhead(game->distance, obstacles, obstacleCount, knownThrough);
    gameplay.stats.score = CalculateScore(game->distance, gameplay.stats.coins);
    *previous = (CoinMotion){true, game->distance, playerBox};
}
