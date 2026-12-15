#include "gameplay.h"
#include <limits.h>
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

static bool ValidDistance(float distance)
{
    return isfinite(distance) && distance >= 0.0f;
}

static int CalculateScore(float distance, int coins)
{
    // 先以 double 計算完整公尺及金幣分數，限制範圍後才轉整數。
    double score = floor((double)distance) * POINTS_PER_METER + (double)coins * POINTS_PER_COIN;
    return score >= INT_MAX ? INT_MAX : (int)score;
}

static void UpdateDifficulty(Game *game)
{
    int maxLevel = 1 + (int)((MAX_SPEED - RUN_SPEED) / SPEED_STEP);
    gameplay.difficulty = 1 + (int)fminf(game->distance / LEVEL_DISTANCE, maxLevel - 1);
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
    if (!game) return;
    int best = gameplay.stats.best;
    gameplay = (GameplayState){0};
    InitGameplay();
    gameplay.stats.best = best;
    game->speed = RUN_SPEED;
}

void UpdateGameplay(Game *game, float dt)
{
    if (!game || game->state != GAME_RUNNING || gameplay.finished ||
        !ValidDistance(game->distance) || !isfinite(dt) || dt < 0.0f) {
        gameplay.previousCoinMotion.valid = false;
        return;
    }

    InitGameplay();
    // 距離由 main 更新；動畫只在遊戲進行時推進，每兩秒轉一圈。
    if (dt > 0.0f) {
        gameplay.coinSpinTime = fmod(gameplay.coinSpinTime + dt, COIN_SPIN_PERIOD);
    }
    gameplay.stats.score = CalculateScore(game->distance, gameplay.stats.coins);
    UpdateDifficulty(game);
}

void GameplayGameOver(Game *game)
{
    if (!game || game->state != GAME_RUNNING || gameplay.finished || !ValidDistance(game->distance)) return;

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

static bool ValidObstacles(const BoundingBox *obstacles, int count)
{
    if (count < 0 || (count > 0 && !obstacles)) return false;
    for (int i = 0; i < count; i++) {
        if (!ValidBox(obstacles[i])) return false;
    }
    return true;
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

static bool SweepContact(BoundingBox previousPlayerBox, float previousDistance,
                         BoundingBox currentPlayerBox, float currentDistance,
                         BoundingBox objectBox, double *hitTime)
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

    *hitTime = enter;
    return true;
}

bool GameplaySweepHit(BoundingBox previousPlayerBox, float previousDistance,
                      BoundingBox currentPlayerBox, float currentDistance,
                      BoundingBox objectBox, float *hitTime)
{
    double time;
    if (!SweepContact(previousPlayerBox, previousDistance, currentPlayerBox, currentDistance,
                      objectBox, &time)) return false;
    if (hitTime) *hitTime = (float)time;
    return true;
}

static bool ContinuousMotion(const GameplayMotion *motion)
{
    return motion->hasPrevious && motion->previousDistance <= motion->currentDistance;
}

// 金幣和障礙物共用時間基準。非連續移動只能確認終點是否重疊。
static bool MotionHit(const GameplayMotion *motion, BoundingBox box, double *time)
{
    if (ContinuousMotion(motion)) {
        return SweepContact(motion->previousPlayerBox, motion->previousDistance,
                            motion->currentPlayerBox, motion->currentDistance, box, time);
    }
    *time = 1.0f;
    return GameplayHitsObstacle(motion->currentPlayerBox, box, motion->currentDistance);
}

// 公開結果的 float 時間僅供回報，金幣截止時間仍使用原始 double。
static GameplayObstacleHit FindFirstObstacleHit(const GameplayMotion *motion,
                                              const BoundingBox *obstacles, int obstacleCount,
                                              double *exactTime)
{
    GameplayObstacleHit first = {.obstacleIndex = -1};
    if (!motion || !ValidDistance(motion->currentDistance) || !ValidBox(motion->currentPlayerBox) ||
        (motion->hasPrevious && (!ValidDistance(motion->previousDistance) ||
                                 !ValidBox(motion->previousPlayerBox))) ||
        !ValidObstacles(obstacles, obstacleCount)) return first;

    first.valid = true;
    double firstTime = 0.0;
    for (int i = 0; i < obstacleCount; i++) {
        double time;
        if (!MotionHit(motion, obstacles[i], &time)) continue;
        if (first.hit && time >= firstTime) continue;
        first.hit = true;
        first.obstacleIndex = i;
        firstTime = time;
    }
    if (first.hit) {
        double end = motion->currentDistance;
        double start = ContinuousMotion(motion) ? motion->previousDistance : end;
        if (exactTime) *exactTime = firstTime;
        first.hitTime = (float)firstTime;
        // 避免先把時間取成 float，導致剛好整公尺的碰撞少算一公尺。
        first.hitDistance = (float)(start + (end - start) * firstTime);
    }
    return first;
}

GameplayObstacleHit GameplayFindFirstObstacleHit(const GameplayMotion *motion,
                                               const BoundingBox *obstacles, int obstacleCount)
{
    return FindFirstObstacleHit(motion, obstacles, obstacleCount, NULL);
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
    if (!game || game->state == GAME_MENU || !ValidDistance(game->distance)) return;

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
            box.min.z * 0.5f + box.max.z * 0.5f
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

// 只處理步驟開始時已存在的金幣。即使本幀會死亡，也用原終點算時間，
// 不可用縮短後的死亡里程搭配完整幀的玩家盒。
static int ProcessCoinEvents(const GameplayMotion *motion, const double *deathTime)
{
    int collected = 0;
    for (int i = 0; i < MAX_COINS; i++) {
        Coin *coin = &gameplay.coins[i];
        if (!coin->active) continue;
        double time;
        if (MotionHit(motion, CoinBounds(coin), &time) && (!deathTime || time < *deathTime)) {
            coin->active = false;
            collected++;
            if (gameplay.stats.coins < INT_MAX) gameplay.stats.coins++;
        } else if (!deathTime && coin->distance <= motion->currentDistance - COIN_RECYCLE) {
            coin->active = false;
        }
    }
    return collected;
}

void GameplayUpdateCoins(const Game *game, BoundingBox playerBox,
                         const BoundingBox *obstacles, int obstacleCount, float knownThrough)
{
    CoinMotion *previous = &gameplay.previousCoinMotion;
    if (!game || game->state != GAME_RUNNING || gameplay.finished ||
        !ValidDistance(game->distance) || !ValidBox(playerBox) ||
        !ValidDistance(knownThrough) || !ValidObstacles(obstacles, obstacleCount)) {
        previous->valid = false;
        return;
    }
    InitGameplay();
    // 舊入口自行推測連續性，保留 12 公尺保護。倒退由 ContinuousMotion 排除。
    GameplayMotion motion = {
        .hasPrevious = previous->valid && game->distance - previous->distance <= COIN_MAX_SWEEP_DISTANCE,
        .previousPlayerBox = previous->playerBox,
        .previousDistance = previous->distance,
        .currentPlayerBox = playerBox,
        .currentDistance = game->distance
    };
    ProcessCoinEvents(&motion, NULL);
    GenerateCoinsAhead(game->distance, obstacles, obstacleCount, knownThrough);
    gameplay.stats.score = CalculateScore(game->distance, gameplay.stats.coins);
    *previous = (CoinMotion){true, game->distance, playerBox};
}

GameplayFrameResult GameplayProcessFrame(Game *game, float dt, const GameplayMotion *motion,
                                         const BoundingBox *obstacles, int obstacleCount,
                                         float knownThrough)
{
    GameplayFrameResult result = {.obstacle.obstacleIndex = -1};
    if (!game || game->state != GAME_RUNNING || gameplay.finished || !motion ||
        !isfinite(dt) || dt < 0.0f || !ValidDistance(game->speed) ||
        game->distance != motion->currentDistance || !ValidDistance(knownThrough)) return result;

    double deathTime = 0.0;
    GameplayObstacleHit first = FindFirstObstacleHit(motion, obstacles, obstacleCount, &deathTime);
    if (!first.valid) return result;

    // 玩家最前端里程為 distance - min.z。線性移動只需檢查兩端的最大值。
    double through = (double)motion->currentDistance - motion->currentPlayerBox.min.z;
    if (ContinuousMotion(motion)) {
        through = fmax(through, (double)motion->previousDistance - motion->previousPlayerBox.min.z);
    }
    if (knownThrough < game->distance || knownThrough < through) return result;

    // 全部驗證完成才提交事件。新入口不讀取或延續舊入口的跨幀歷史。
    InitGameplay();
    gameplay.previousCoinMotion.valid = false;
    result.processed = true;
    result.obstacle = first;
    result.coinsCollected = ProcessCoinEvents(motion, first.hit ? &deathTime : NULL);
    if (first.hit) {
        game->distance = first.hitDistance;
        UpdateGameplay(game, (float)(dt * deathTime));
        GameplayGameOver(game);
        result.gameOverTriggered = true;
    } else {
        GenerateCoinsAhead(game->distance, obstacles, obstacleCount, knownThrough);
        UpdateGameplay(game, dt);
    }
    return result;
}
