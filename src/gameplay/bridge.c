#include "bridge.h"
#include "render/legacy.h"
#include "player/player.h"
#include "ui/ui.h"
#include "rlgl.h"
#include <math.h>
#include <stdlib.h>

#if GAMEPLAY_MAX_OBSTACLES < CAMPUS_MAX_OBSTACLES
#error "Gameplay obstacle capacity must cover Campus"
#endif

static int width, height;
static bool ready, automatic;
static float pickupAge, hitAge;
static unsigned pickupMask, previous;
static float release[ITEM_TYPE_COUNT];
static bool traceRun;

void GPResetRun(Game *game, CampusSystem *campus, GameState state)
{
    *game = (Game){.state = state};
    InitPlayer(&game->player);
    InitCampus(campus);
    ResetGameplay(game);
    traceRun = getenv("NTNU_RUN_TRACE") != NULL;
    if (traceRun && state == GAME_RUNNING)
        TraceLog(LOG_INFO, "RUN distance speed lane x obstacles through nextType nextLane nextDistance "
                           "pickupMask activeMask passUsed shieldBlocks fatalId coins score");
    pickupAge = hitAge = -1;
    pickupMask = previous = 0;
    for(int i=0;i<ITEM_TYPE_COUNT;i++) release[i]=0;
    SetUIItems(state, NULL, NULL, 0);
}

static bool advance(Game *game, CampusSystem *campus, float dt, GameplayRunResult *events)
{
    // Campus 在重設及每次成功推進後已補齊前方障礙。Z 是絕對里程。
    GameplayObstacle boxes[GAMEPLAY_MAX_OBSTACLES];
    int total = 0, count = 0;
    float through = NAN;
    const CampusObstacle *obs = CampusGetObstacles(campus, &total);
    for (int i = 0; i < total; i++) {
        if (!obs[i].active) continue;
        if (count == GAMEPLAY_MAX_OBSTACLES) return false;
        BoundingBox box = CampusGetObstacleBounds(&obs[i]);
        // 座標契約（與玩家模組一致）：Player.position.y 為絕對高度（著地時貼合 groundY），
        // 障礙盒 Y 亦為絕對高度（校園已依斜坡/平台高度放置），直接送判定不扣地面高度；Z 保持絕對里程。
        boxes[count++] = (GameplayObstacle){obs[i].id, box};
        through = fmaxf(through, box.max.z);
    }
    Player *player = &game->player;
    BoundingBox before = PlayerBounds(player);
    UpdatePlayerInGame(game, dt);
    GameplayStep step = {before, PlayerBounds(player), dt};
    float start = game->distance;
    GameplayRunResult r = GameplayProcessRun(game, &step, boxes, count, through);
    if (!r.processed) return false;
    *events = r;
    CampusUpdateWorld(campus, game->distance, game->speed, (float)r.elapsed);
    if (WasPlayerJumpStarted(player)) NotifyUI(UI_JUMP);
    if (WasPlayerSlideStarted(player)) NotifyUI(UI_SLIDE);
    if (pickupAge >= 0) pickupAge += (float)r.elapsed;
    if (hitAge >= 0) hitAge += (float)r.elapsed;
    if (r.itemsCollected) {
        pickupAge = 0;
        pickupMask = 0;
        // 獎學金已由玩法入帳，這裡只觸發角色動作；HUD 與音效由 SetUIItems 統一處理。
        for (int i = 0; i < r.itemsCollected; i++) {
            pickupMask |= 1u << r.pickups[i];
            if (r.pickups[i] == ITEM_SCHOLARSHIP)
                ApplyPlayerPowerUp(player, PLAYER_POWERUP_SCHOLARSHIP);
        }
    }
    // 只讀取核心狀態的下降沿。暫停、選單與死亡不推進演出。
    GPFrame now;
    GameplaySnapshot(game,&now);
    unsigned current=0;
    for(int i=0;i<ITEM_TYPE_COUNT;i++){
        unsigned bit=1u<<i;
        if(now.active[i] || (i==ITEM_SCHOLARSHIP && now.prize>0)) current |= bit;
        release[i]=fmaxf(0,release[i]-(float)r.elapsed/.42f);
        if((previous&bit) && !(current&bit)) release[i]=1;
        if((current&bit) || r.fatalHit) release[i]=0;
    }
    previous=current;
    // 需要追查生成或碰撞時才輸出正式局的唯讀資料。
    if (traceRun && (start == 0 || (int)start != (int)game->distance ||
                     r.itemsCollected || r.fatalHit || r.passConsumed || r.shieldBlocks)) {
        GameplayItem items[GAMEPLAY_MAX_ITEMS];
        int n = GetGameplayItems(items);
        GameplayStats stats = GetGameplayStats();
        TraceLog(LOG_INFO, "RUN %.2f %.1f %d %.2f %d %.1f %d %d %.1f %u %u %d %d %d %d %d",
                 game->distance, game->speed, player->lane, player->position.x, count, through,
                 n ? (int)items[0].type : -1, n ? items[0].lane : -1, n ? items[0].distance : 0,
                 r.itemsCollected ? pickupMask : 0, current, r.passConsumed, r.shieldBlocks,
                 r.fatalObstacleId, stats.coins, stats.score);
    }
    if (r.shieldBlocks) {
        hitAge = 0;
        PlayerNotifyShieldBlock(player); // 護盾抵擋反應（彈開回穩/受震後仰，不再消耗保護）
    }
    if (r.stumbleTriggered) {
        PlayerTriggerStumbleDanger(player); // 輕擦進入危機（或保護抵擋反應），不直接死亡
    }
    if (r.fatalHit) TriggerPlayerHit(player);
    // 坡壁和一般障礙共用撞擊音；同一步即使又輕擦或致命也只通知一次。
    if (r.passConsumed || r.stumbleTriggered || r.fatalHit) NotifyUI(UI_HIT);
    return true;
}

bool GPUpdateGame(Game *game, CampusSystem *campus, float dt)
{
    GameplayRunResult events = {0};
    switch (UpdateUI(game, dt)) {
        case UI_START: case UI_RESTART: GPResetRun(game, campus, GAME_RUNNING); break;
        case UI_HOME: GPResetRun(game, campus, GAME_MENU); break;
        case UI_PAUSE:
            if (!IsPlayerHit(&game->player)) game->state = GAME_PAUSED;
            break;
        case UI_RESUME: game->state = GAME_RUNNING; break;
        case UI_QUIT: return false;
        case UI_NONE:
            if (game->state == GAME_RUNNING) {
                if (!advance(game, campus, dt, &events)) {
                    TraceLog(LOG_WARNING, "Gameplay: rejected step, check campus coverage and IDs");
                    return false;
                }
            } else if (game->state == GAME_OVER && IsPlayerHit(&game->player))
                UpdatePlayer(&game->player, dt);
            break;
    }
    GameplayStats s = GetGameplayStats();
    GameplayItemStats items = GetGameplayItemStats();
    SetUIItems(game->state, &items, events.processed ? &events : NULL, dt);
    SetUIStats((UIStats){s.score, s.coins, s.best, s.newRecord});
    return true;
}

bool GPSceneReady(void) { return ready; }
bool GPUsesAuto(void) { return automatic; }

void GPCloseScene(void)
{
    if (ready) GPShutdown();
    else {
        UnloadStudentIdTextures();
        UnloadCampusPassTextures();
    }
    ready = automatic = false;
}

bool GPOpenScene(Quality quality)
{
    GPCloseScene();
    width = GetScreenWidth();
    height = GetScreenHeight();
    ready = GPInit(width, height, quality);
    if (!ready) {
        LoadStudentIdTextures();
        LoadCampusPassTextures();
        TraceLog(LOG_WARNING, "Gameplay: initialization failed, using legacy drawing");
    }
    return ready;
}

void GPSelect(Quality quality)
{
    automatic = false;
    if (ready && !GPSetQuality(quality))
        TraceLog(LOG_WARNING, "Gameplay: requested quality unavailable, using Low");
}

void GPPrepare(const Game *game, float dt)
{
    int w = GetScreenWidth(), h = GetScreenHeight();
    if (w < 16 || h < 16 || IsWindowMinimized()) return;
    if (w != width || h != height) {
        bool resume = automatic;
        GPOpenScene(ready ? GPQuality() : LOW);
        automatic = ready && resume;
    } else if (automatic) {
        GPAutoStep(dt, game->state == GAME_RUNNING && IsWindowFocused());
    }
}

// 把跑道相對高度還原成世界高度。場上物件各自查路面，技能跟隨玩家。
static void placeOnCampus(GPFrame *frame, const CampusSystem *campus, float distance, float ground)
{
    frame->groundY = ground;
    // center 為玩家盒中心（絕對高度，與玩家模組契約一致），不另加地面高度避免雙重偏移。
    for (int i = 0; i < frame->count; i++) {
        Vector3 *p = &frame->items[i].position;
        p->y += CampusGetSurfaceHeightAt(campus, p->x, distance - p->z);
    }
    for (int i = 0; i < frame->coinCount; i++) {
        Vector3 *p = &frame->coins[i];
        p->y += CampusGetSurfaceHeightAt(campus, p->x, distance - p->z);
    }
    for (int i = 0; i < frame->flightCount; i++) {
        frame->flights[i].y += ground;
        frame->trail[i].y += ground;
    }
}

void GPScene(const Game *game, const CampusSystem *campus, Camera3D camera, const GPFrame *preview)
{
    float ground = CampusGetSurfaceHeightAt(campus, game->player.position.x, game->distance);
    // 玩家位置為絕對高度（著地貼合 groundY），不再以地面高度平移玩家或相機（相機跟隨由 main 處理）。
    if (ready) GPBegin(SKYBLUE);
    else ClearBackground(SKYBLUE);
    BeginMode3D(camera);
    DrawCampusWithSystem(campus, game->distance);
    DrawPlayer(&game->player);
    GPFrame frame;
    if (!preview || !ready) {
        GameplaySnapshot(game, &frame);
        placeOnCampus(&frame, campus, game->distance, ground);
        frame.pickupAge = pickupAge;
        frame.hitAge = hitAge;
        frame.pickupMask = pickupMask;
        for(int i=0;i<ITEM_TYPE_COUNT;i++) frame.release[i]=release[i];
        preview = &frame;
    }
    if (ready) {
        GPDraw(preview, camera);
    } else {
        GameplayDrawLegacy(&frame);
        BoundingBox box = PlayerBounds(&game->player); // 絕對高度盒，直接使用
        DrawStudentIdShield(game, box, camera.position);
    }
    EndMode3D();
    if (ready) GPEnd();
}

// 校準回呼同步執行；只借用場景，沒有更新或拾取。
static const Game *sampleGame;
static const CampusSystem *sampleCampus;
static Camera3D sampleCamera;

static void calibrate(float t)
{
    GPFrame f = {.time=t, .center={0,1,0}, .hitAge=-1, .pickupAge=-1};
    for (int i = 0; i < ITEM_TYPE_COUNT; i++) {
        f.items[f.count++] = (GPItem){(GameplayItemType)i, {LaneX(i%3),1.1f,-3-5*(i/3)}};
        f.active[i] = true;
    }
    for (int i = 0; i < 32; i++) f.coins[f.coinCount++] = (Vector3){0,.7f,-i*1.5f};
    GPScene(sampleGame, sampleCampus, sampleCamera, &f);
}

void GPAutomatic(const Game *game, const CampusSystem *campus, Camera3D camera)
{
    if (!ready) return;
    sampleGame = game;
    sampleCampus = campus;
    sampleCamera = camera;
    GPAutoCalibrate(calibrate);
    sampleGame = NULL;
    sampleCampus = NULL;
    automatic = true;
}
