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
#define ITEM_START 45.0f
#define ITEM_LOOKAHEAD 120.0f
#define ITEM_RECYCLE 6.0f
#define ITEM_HEIGHT 1.1f
#define MAGNET_RADIUS 5.0
#define DRINK_FACTOR 1.3
#define RUN_MAX_SPEED (MAX_SPEED * DRINK_FACTOR)
// 僅消除逐幀倒數的累積尾差，不用於兩次碰撞的先後比較。
#define TIMER_RESIDUE 1e-12

static const double itemDuration[ITEM_TYPE_COUNT] = {
    [ITEM_STUDENT_ID] = 5, [ITEM_CREDIT_MAGNET] = 8, [ITEM_ENERGY_DRINK] = 5,
    [ITEM_PERFECT_EXAM] = 10, [ITEM_CAMPUS_PASS] = 10, [ITEM_SCHOLARSHIP] = 0
};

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
    GameplayItem items[GAMEPLAY_MAX_ITEMS];
    int itemCount;
    unsigned int itemSeed;
    unsigned int nextItemId;
    float nextItemDistance;
    GameplayItemType bag[ITEM_TYPE_COUNT];
    int bagLeft;
    double remaining[ITEM_TYPE_COUNT];
    int bonusScore;
    int contacts[GAMEPLAY_MAX_OBSTACLES];  // 已免除且尚未分離的障礙物 ID
    int contactCount;
    double runDistance;  // 保留分段推進後的精度，避免小數公尺反覆捨入
} GameplayState;

static GameplayState gameplay;

static bool ValidDistance(float distance)
{
    return isfinite(distance) && distance >= 0.0f;
}

static int CalculateScore(double distance, int coins)
{
    // 先以 double 計算完整公尺及金幣分數，限制範圍後才轉整數。
    double score = floor(distance) * POINTS_PER_METER + (double)coins * POINTS_PER_COIN
                   + gameplay.bonusScore;
    return score >= INT_MAX ? INT_MAX : (int)score;
}

static int DifficultyAt(double distance)
{
    int maxLevel = 1 + (int)((MAX_SPEED - RUN_SPEED) / SPEED_STEP);
    return 1 + (int)fmin(distance / LEVEL_DISTANCE, maxLevel - 1);
}

static double RunSpeed(int difficulty)
{
    double base = RUN_SPEED + (difficulty - 1) * (double)SPEED_STEP;
    return gameplay.remaining[ITEM_ENERGY_DRINK] > 0 ? base * DRINK_FACTOR : base;
}

static void UpdateDifficulty(Game *game)
{
    gameplay.difficulty = DifficultyAt(game->distance);
    game->speed = (float)RunSpeed(gameplay.difficulty);
}

void InitGameplay(void)
{
    if (gameplay.initialized) return;

    gameplay.difficulty = 1;
    gameplay.nextCoinDistance = COIN_START;
    gameplay.lastCoinLane = 1;
    gameplay.coinSeed = 20261213u;
    gameplay.itemSeed = 20261216u;
    gameplay.nextItemDistance = ITEM_START;
    gameplay.nextItemId = 1;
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

// 道具版保留精確里程；主程式另給里程時則沿用舊入口的值。
static double CurrentDistance(const Game *game)
{
    return game->distance == (float)gameplay.runDistance ? gameplay.runDistance : game->distance;
}

static void FinishRun(Game *game, double distance)
{
    gameplay.stats.score = CalculateScore(distance, gameplay.stats.coins);
    gameplay.stats.newRecord = gameplay.stats.score > gameplay.stats.best;
    if (gameplay.stats.newRecord) {
        gameplay.stats.best = gameplay.stats.score;
    }
    gameplay.finished = true;
    gameplay.contactCount = 0;
    for (int i = 0; i < ITEM_TYPE_COUNT; i++) gameplay.remaining[i] = 0;
    gameplay.difficulty = DifficultyAt(distance);
    game->speed = (float)RunSpeed(gameplay.difficulty);
    gameplay.previousCoinMotion.valid = false;
    game->state = GAME_OVER;
}

void GameplayGameOver(Game *game)
{
    if (!game || game->state != GAME_RUNNING || gameplay.finished || !ValidDistance(game->distance)) return;
    InitGameplay();
    FinishRun(game, CurrentDistance(game));
}

GameplayStats GetGameplayStats(void)
{
    return gameplay.stats;
}

GameplayItemStats GetGameplayItemStats(void)
{
    GameplayItemStats stats = {0};
    for (int i = 0; i < ITEM_TYPE_COUNT; i++) {
        stats.duration[i] = itemDuration[i];
        stats.remaining[i] = gameplay.remaining[i];
    }
    stats.bonusScore = gameplay.bonusScore;
    stats.passAvailable = gameplay.remaining[ITEM_CAMPUS_PASS] > 0;
    stats.speedMultiplier = gameplay.remaining[ITEM_ENERGY_DRINK] > 0 ? (float)DRINK_FACTOR : 1.0f;
    return stats;
}

int GetGameplayItems(GameplayItem items[GAMEPLAY_MAX_ITEMS])
{
    if (!items) return 0;
    for (int i = 0; i < gameplay.itemCount; i++) items[i] = gameplay.items[i];
    return gameplay.itemCount;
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

// 先將角色轉成里程盒，再對每個等速區段求首次接觸。分段點不捨入成 float。
typedef struct {
    double min[3], max[3];
} MileageBox;

static MileageBox AtDistance(BoundingBox box, double distance)
{
    return (MileageBox){{box.min.x, box.min.y, distance - box.max.z},
                        {box.max.x, box.max.y, distance - box.min.z}};
}

static bool BoxContact(MileageBox a, MileageBox b, BoundingBox objectBox, double *hitTime)
{
    const double low[] = {objectBox.min.x, objectBox.min.y, objectBox.min.z};
    const double high[] = {objectBox.max.x, objectBox.max.y, objectBox.max.z};
    double enter = 0.0, exit = 1.0;
    for (int i = 0; i < 3; i++) {
        if (!ClipOverlapInterval(a.max[i] - low[i], b.max[i] - low[i], &enter, &exit) ||
            !ClipOverlapInterval(high[i] - a.min[i], high[i] - b.min[i], &enter, &exit)) return false;
    }
    *hitTime = enter;
    return true;
}

static bool SweepContact(BoundingBox previousPlayerBox, float previousDistance,
                         BoundingBox currentPlayerBox, float currentDistance,
                         BoundingBox objectBox, double *hitTime)
{
    if (!isfinite(previousDistance) || !isfinite(currentDistance) ||
        !ValidBox(previousPlayerBox) || !ValidBox(currentPlayerBox) || !ValidBox(objectBox)) return false;
    return BoxContact(AtDistance(previousPlayerBox, previousDistance),
                      AtDistance(currentPlayerBox, currentDistance), objectBox, hitTime);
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
static unsigned int NextRandom(unsigned int *seed)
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
    return lanes[NextRandom(seed) % (unsigned int)available];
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
        int length = 3 + (int)(NextRandom(&seed) % 3);
        float first = gameplay.nextCoinDistance;
        float last = first + (float)(length - 1) * COIN_SPACING;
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
                gameplay.coins[slots[i]] = (Coin){true, lane, first + (float)i * COIN_SPACING};
            }
            gameplay.lastCoinLane = lane;
        }
        // 全部跑道受阻也跳過這組，避免一直嘗試同一里程。
        float next = last + 9 + (float)(NextRandom(&seed) % 7);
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

// 道具使用獨立洗牌袋，只有確定能放置時才消耗種類。
static GameplayItemType DrawItemType(void)
{
    if (gameplay.bagLeft == 0) {
        for (int i = 0; i < ITEM_TYPE_COUNT; i++) gameplay.bag[i] = (GameplayItemType)i;
        for (int i = ITEM_TYPE_COUNT - 1; i > 0; i--) {
            int j = (int)(NextRandom(&gameplay.itemSeed) % (unsigned int)(i + 1));
            GameplayItemType temp = gameplay.bag[i];
            gameplay.bag[i] = gameplay.bag[j];
            gameplay.bag[j] = temp;
        }
        gameplay.bagLeft = ITEM_TYPE_COUNT;
    }
    return gameplay.bag[--gameplay.bagLeft];
}

static BoundingBox ItemBounds(GameplayItem item)
{
    float x = LaneX(item.lane);
    return (BoundingBox){{x - 0.55f, ITEM_HEIGHT - 0.55f, item.distance - 0.45f},
                         {x + 0.55f, ITEM_HEIGHT + 0.55f, item.distance + 0.45f}};
}

// 保守驗證站立路徑：每段可原道或換相鄰道。以 12 m/s 橫移、
// 20.8 m/s 前進計算，換一條道需 5.2 m，預留至 6 m。
static bool ClearRoute(float x0, float x1, float from, float to,
                       const BoundingBox *boxes, int count)
{
    if (fabsf(x1 - x0) * RUN_MAX_SPEED > (to - from) * 12.0) return false;
    BoundingBox route = {
        {fminf(x0, x1) - 0.5f, 0, from - 0.4f},
        {fmaxf(x0, x1) + 0.5f, 1.9f, to + 0.4f}
    };
    for (int i = 0; i < count; i++) {
        if (CheckCollisionBoxes(route, boxes[i])) return false;
    }
    return true;
}

// 位元集合記錄可到達的跑道；保留道具前後各 3 m 直道及後續 18 m 出口。
static int ReachableLanes(float from, float to, int lanes, float startX,
                          const BoundingBox *boxes, int count)
{
    if (to < from) return 0;
    int steps = (int)((to - from) / 6.0f);
    // 短段也要從真實 X 檢查剩餘換道距離與障礙物，不能直接回傳起點遮罩。
    if (steps == 0) steps = 1;
    float z = from;
    for (int step = 0; step < steps; step++) {
        float next = to - (float)(steps - step - 1) * 6.0f;
        int reachable = 0;
        for (int a = 0; a < LANE_COUNT; a++) {
            if (!(lanes & (1 << a))) continue;
            float x = step == 0 ? startX : LaneX(a);
            for (int b = 0; b < LANE_COUNT; b++) {
                if (ClearRoute(x, LaneX(b), z, next, boxes, count)) reachable |= 1 << b;
            }
        }
        if (!reachable) return 0;
        lanes = reachable;
        z = next;
    }
    return lanes;
}

static int ChooseItemLane(float distance, float playerX, float z,
                          const BoundingBox *boxes, int count)
{
    int reachable = ReachableLanes(distance, z - 3, 1, playerX, boxes, count);
    int lanes[LANE_COUNT], available = 0;
    for (int lane = 0; lane < LANE_COUNT; lane++) {
        if (!(reachable & (1 << lane))) continue;
        float x = LaneX(lane);
        if (!CoinPathClear(lane, z - 3, z + 3, boxes, count)) continue;
        if (!ReachableLanes(z + 3, z + 21, 1 << lane, x, boxes, count)) continue;
        bool clear = true;
        for (int i = 0; i < MAX_COINS; i++) {
            const Coin *coin = &gameplay.coins[i];
            if (coin->active && coin->lane == lane && fabsf(coin->distance - z) < 1.5f) {
                clear = false;
                break;
            }
        }
        if (clear) lanes[available++] = lane;
    }
    return available ? lanes[NextRandom(&gameplay.itemSeed) % (unsigned int)available] : -1;
}

static void GenerateItems(float distance, BoundingBox player, const BoundingBox *boxes,
                          int count, float knownThrough)
{
    float limit = fminf(distance + ITEM_LOOKAHEAD, knownThrough - 22.0f);
    float playerX = player.min.x * 0.5f + player.max.x * 0.5f;
    if (gameplay.nextItemDistance < distance + 15) gameplay.nextItemDistance = distance + 15;
    while (gameplay.itemCount < GAMEPLAY_MAX_ITEMS && gameplay.nextItemDistance <= limit) {
        float z = gameplay.nextItemDistance;
        // 讓金幣先確定此路段的排列，未來的金幣串才不會與道具重疊。
        if (gameplay.nextCoinDistance < z + 1.5f) break;
        int lane = ChooseItemLane(distance, playerX, z, boxes, count);
        if (lane < 0) {
            gameplay.nextItemDistance += 3;
        } else {
            GameplayItem item = {gameplay.nextItemId++, DrawItemType(), lane, z};
            gameplay.items[gameplay.itemCount++] = item;
            gameplay.nextItemDistance += 45 + (float)(NextRandom(&gameplay.itemSeed) % 26);
        }
        if (gameplay.nextItemDistance <= z) break;
    }
}

// 玩家橫移、跳躍及尺寸沿整步插值；前進距離則依各段實際速度決定。
static MileageBox PlayerAt(const GameplayStep *step, double elapsed, double distance)
{
    MileageBox a = AtDistance(step->previousPlayerBox, 0);
    MileageBox b = AtDistance(step->currentPlayerBox, 0);
    if (step->dt > 0 && elapsed < step->dt) {
        double t = elapsed / step->dt;
        for (int i = 0; i < 3; i++) {
            b.min[i] = a.min[i] + (b.min[i] - a.min[i]) * t;
            b.max[i] = a.max[i] + (b.max[i] - a.max[i]) * t;
        }
    }
    b.min[2] += distance;
    b.max[2] += distance;
    return b;
}

// 玩家中心相對金幣做線段與球的首次相交，避免高速穿越磁力範圍。
static double MagnetTime(MileageBox a, MileageBox b, const Coin *coin)
{
    double center[] = {LaneX(coin->lane), COIN_HEIGHT, coin->distance};
    double vv = 0, pv = 0, outside = -MAGNET_RADIUS * MAGNET_RADIUS;
    double endOutside = outside, endSlope = 0;
    for (int i = 0; i < 3; i++) {
        double start = (a.min[i] + a.max[i]) * 0.5;
        double end = (b.min[i] + b.max[i]) * 0.5;
        double p = start - center[i];
        double v = end - start;
        vv += v * v;
        pv += p * v;
        outside += p * p;
        endOutside += (end - center[i]) * (end - center[i]);
        endSlope += (end - center[i]) * v;
    }
    if (outside <= 0) return 0;
    // 終點仍在靠近或恰好相切時，直接判斷球面，避免求根把到期瞬間算成略早。
    if (endSlope <= 0 && endOutside >= 0) return endOutside == 0 ? 1 : INFINITY;
    double disc = pv * pv - vv * outside;
    if (pv >= 0 || disc < 0) return INFINITY;
    double t = outside / (-pv + sqrt(disc));
    return t <= 1 ? t : INFINITY;
}

static void AddBonus(double points)
{
    if (points >= INT_MAX - gameplay.bonusScore) gameplay.bonusScore = INT_MAX;
    else gameplay.bonusScore += (int)points;
}

static void AwardCoins(GameplayRunResult *result, int amount)
{
    if (amount > INT_MAX - gameplay.stats.coins) amount = INT_MAX - gameplay.stats.coins;
    gameplay.stats.coins += amount;
    result->coinsCollected += amount;
    if (gameplay.remaining[ITEM_PERFECT_EXAM] > 0) AddBonus(amount * POINTS_PER_COIN);
}

static bool AlreadyBlocked(int id)
{
    for (int i = 0; i < gameplay.contactCount; i++) {
        if (gameplay.contacts[i] == id) return true;
    }
    return false;
}

typedef struct {
    double item[GAMEPLAY_MAX_ITEMS];
    double obstacle[GAMEPLAY_MAX_OBSTACLES];
    double coin[MAX_COINS];
} EventTimes;

// 每次只取最近的一批事件。時間皆為本段比例，沒有事件時取終點。
static double NextEvents(MileageBox a, MileageBox b, const GameplayObstacle *obstacles,
                         int count, const bool *blocked, double seconds, EventTimes *events)
{
    double first = 1;
    for (int i = 0; i < gameplay.itemCount; i++) {
        events->item[i] = INFINITY;
        GameplayItem item = gameplay.items[i];
        if (item.id && BoxContact(a, b, ItemBounds(item), &events->item[i]))
            first = fmin(first, events->item[i]);
    }
    for (int i = 0; i < count; i++) {
        events->obstacle[i] = INFINITY;
        if (!blocked[i] && BoxContact(a, b, obstacles[i].bounds, &events->obstacle[i]))
            first = fmin(first, events->obstacle[i]);
    }
    double magnet = gameplay.remaining[ITEM_CREDIT_MAGNET];
    for (int i = 0; i < MAX_COINS; i++) {
        events->coin[i] = INFINITY;
        if (!gameplay.coins[i].active) continue;
        BoxContact(a, b, CoinBounds(&gameplay.coins[i]), &events->coin[i]);
        if (magnet > 0) {
            double t = MagnetTime(a, b, &gameplay.coins[i]);
            // 磁力在到期瞬間已失效，直接接觸仍可收集。
            if (t < 1 || magnet - seconds > TIMER_RESIDUE)
                events->coin[i] = fmin(events->coin[i], t);
        }
        first = fmin(first, events->coin[i]);
    }
    return first;
}

static void ResolveEvents(const EventTimes *events, double t, MileageBox player,
                          const GameplayObstacle *obstacles, int count, bool *blocked,
                          GameplayRunResult *result)
{
    // 同時取得的持續效果先啟用，重複取得只刷新倒數。
    for (int i = 0; i < gameplay.itemCount; i++) {
        GameplayItem *item = &gameplay.items[i];
        if (events->item[i] != t || item->type == ITEM_SCHOLARSHIP) continue;
        gameplay.remaining[item->type] = itemDuration[item->type];
        result->pickups[result->itemsCollected++] = item->type;
        item->id = 0;
    }
    for (int i = 0; i < count; i++) {
        if (events->obstacle[i] != t) continue;
        if (gameplay.remaining[ITEM_STUDENT_ID] > 0) {
            result->shieldBlocks++;
        } else if (gameplay.remaining[ITEM_CAMPUS_PASS] > 0) {
            gameplay.remaining[ITEM_CAMPUS_PASS] = 0;
            result->passConsumed = true;
        } else {
            result->fatalHit = true;
            result->fatalObstacleId = obstacles[i].id;
            return;
        }
        blocked[i] = true;
    }
    for (int i = 0; i < gameplay.itemCount; i++) {
        GameplayItem *item = &gameplay.items[i];
        if (events->item[i] != t || item->type != ITEM_SCHOLARSHIP) continue;
        AwardCoins(result, 10);
        result->pickups[result->itemsCollected++] = item->type;
        item->id = 0;
    }
    for (int i = 0; i < MAX_COINS; i++) {
        Coin *coin = &gameplay.coins[i];
        if (!coin->active) continue;
        if (events->coin[i] == t || (gameplay.remaining[ITEM_CREDIT_MAGNET] > 0 &&
                                     MagnetTime(player, player, coin) == 0)) {
            coin->active = false;
            AwardCoins(result, 1);
        }
    }
}

// 分段至效果到期、難度門檻或下一批接觸。每次零時間事件也必定消耗物件或抵擋碰撞。
static void AdvanceRun(const GameplayStep *step, const GameplayObstacle *obstacles, int count,
                       bool *blocked, GameplayRunResult *result)
{
    double left = step->dt;
    do {
        double start = gameplay.runDistance;
        int level = DifficultyAt(start);
        double speed = RunSpeed(level);
        double seconds = left;
        for (int i = 0; i < ITEM_TYPE_COUNT; i++) {
            if (gameplay.remaining[i] > 0) seconds = fmin(seconds, gameplay.remaining[i]);
        }
        double end = start + seconds * speed;
        // 例如 60 FPS 行進五秒可能累加為 39.9999999999999 公尺。
        if (end > start && fabs(end - round(end)) < 1e-10 && round(end) > start) end = round(end);
        double threshold = level * (double)LEVEL_DISTANCE;
        if (level < DifficultyAt(end)) {
            end = threshold;
            seconds = fmin(seconds, (end - start) / speed);
        }

        MileageBox a = PlayerAt(step, result->elapsed, start);
        MileageBox b = PlayerAt(step, result->elapsed + seconds, end);
        EventTimes events;
        double t = NextEvents(a, b, obstacles, count, blocked, seconds, &events);
        double used = seconds * t;
        double distance = t == 1 ? end : start + (end - start) * t;
        // (start, distance) 內的整公尺按原效果計算；終點整公尺在到期與拾取後判斷。
        bool meter = distance > start && distance == floor(distance);
        if (gameplay.remaining[ITEM_PERFECT_EXAM] > 0) {
            double meters = floor(distance) - floor(start) - (meter ? 1 : 0);
            AddBonus(meters * POINTS_PER_METER);
        }
        for (int i = 0; i < ITEM_TYPE_COUNT; i++) {
            // 零時間事件不扣秒；段內事件仍須保留到期前極短的有效區間。
            double remaining = gameplay.remaining[i] - used;
            if (used > 0 && t == 1 && remaining <= TIMER_RESIDUE) remaining = 0;
            gameplay.remaining[i] = fmax(0, remaining);
        }
        gameplay.runDistance = distance;
        left = fmax(0, left - used);
        result->elapsed = step->dt - left;
        MileageBox player = PlayerAt(step, result->elapsed, distance);
        // 等速段內的重疊區間連續。跨段速度改變前，先解除已分離的舊接觸。
        for (int i = 0; i < count; i++) {
            double ignored;
            if (used > 0 && blocked[i] && !BoxContact(player, player, obstacles[i].bounds, &ignored))
                blocked[i] = false;
        }
        ResolveEvents(&events, t, player, obstacles, count, blocked, result);
        if (meter && gameplay.remaining[ITEM_PERFECT_EXAM] > 0) AddBonus(POINTS_PER_METER);
    } while (left > 0 && !result->fatalHit);
}

static void RecycleObjects(double distance)
{
    int kept = 0;
    for (int i = 0; i < gameplay.itemCount; i++) {
        GameplayItem item = gameplay.items[i];
        if (item.id && item.distance > distance - ITEM_RECYCLE) gameplay.items[kept++] = item;
    }
    gameplay.itemCount = kept;
    for (int i = 0; i < MAX_COINS; i++) {
        if (gameplay.coins[i].distance <= distance - COIN_RECYCLE) gameplay.coins[i].active = false;
    }
}

GameplayRunResult GameplayProcessRun(Game *game, const GameplayStep *step,
                                     const GameplayObstacle *obstacles, int count,
                                     float knownThrough)
{
    GameplayRunResult result = {0};
    if (!game || game->state != GAME_RUNNING || gameplay.finished || !step ||
        !ValidDistance(game->distance) || !ValidDistance(game->speed) || !ValidDistance(knownThrough) ||
        !isfinite(step->dt) || step->dt < 0 || step->dt > 1 ||
        !ValidBox(step->previousPlayerBox) || !ValidBox(step->currentPlayerBox) ||
        count < 0 || count > GAMEPLAY_MAX_OBSTACLES || (count && !obstacles)) return result;

    double start = CurrentDistance(game);
    double reach = start + RUN_MAX_SPEED * step->dt;
    MileageBox initial = PlayerAt(step, 0, start);
    if (knownThrough < reach || knownThrough < reach - step->currentPlayerBox.min.z ||
        knownThrough < initial.max[2]) return result;
    BoundingBox boxes[GAMEPLAY_MAX_OBSTACLES];
    bool blocked[GAMEPLAY_MAX_OBSTACLES] = {false};
    double time;
    for (int i = 0; i < count; i++) {
        if (obstacles[i].id <= 0 || !ValidBox(obstacles[i].bounds)) return result;
        for (int j = 0; j < i; j++) {
            if (obstacles[i].id == obstacles[j].id) return result;
        }
        boxes[i] = obstacles[i].bounds;
        blocked[i] = AlreadyBlocked(obstacles[i].id) && BoxContact(initial, initial, boxes[i], &time);
    }

    InitGameplay();
    gameplay.previousCoinMotion.valid = false;
    gameplay.runDistance = start;
    result.processed = true;
    AdvanceRun(step, obstacles, count, blocked, &result);
    game->distance = (float)gameplay.runDistance;
    gameplay.coinSpinTime = fmod(gameplay.coinSpinTime + result.elapsed, COIN_SPIN_PERIOD);
    RecycleObjects(gameplay.runDistance);
    if (result.fatalHit) {
        FinishRun(game, gameplay.runDistance);
    } else {
        // 跨步只保留終點仍接觸的 ID。
        MileageBox final = AtDistance(step->currentPlayerBox, gameplay.runDistance);
        gameplay.contactCount = 0;
        for (int i = 0; i < count; i++) {
            if (blocked[i] && BoxContact(final, final, boxes[i], &time))
                gameplay.contacts[gameplay.contactCount++] = obstacles[i].id;
        }
        gameplay.stats.score = CalculateScore(gameplay.runDistance, gameplay.stats.coins);
        GenerateCoinsAhead(game->distance, boxes, count, knownThrough);
        GenerateItems(game->distance, step->currentPlayerBox, boxes, count, knownThrough);
        gameplay.difficulty = DifficultyAt(gameplay.runDistance);
        game->speed = (float)RunSpeed(gameplay.difficulty);
    }
    return result;
}
