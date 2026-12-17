#include "core/game.h"
#include "player/player.h"
#include "campus/campus.h"
#include "gameplay/gameplay.h"
#include "ui/ui.h"
#include <math.h>
#include <stddef.h>

// 地面查詢接線（玩家模組回呼）：viewZ（玩家 0、追逐者後方正值）換算里程 = distance - viewZ，
// 再以 CampusGetSurfaceHeightAt 查斜坡平台高度；未初始化時回退 0。
static const CampusSystem *groundCampus = NULL;
static float groundDistance = 0.0f;

static float QueryGroundAt(float x, float viewZ)
{
    return groundCampus ? CampusGetSurfaceHeightAt(groundCampus, x, groundDistance - viewZ) : 0.0f;
}

static void ResetRun(Game *game, CampusSystem *campus, GameState state)
{
    *game = (Game){.state = state};
    groundCampus = campus;
    groundDistance = 0.0f;
    InitPlayer(&game->player);
    InitCampus(campus);
    ResetGameplay(game);
    SetUIItemTime(0, 0);
}

static void UpdateRun(Game *game, CampusSystem *campus, float dt)
{
    Player *player = &game->player;
    float previousDistance = game->distance;
    BoundingBox previousBox = PlayerBounds(player);

    UpdatePlayerInGame(game, dt);
    if (WasPlayerJumpStarted(player)) NotifyUI(UI_JUMP);
    if (WasPlayerSlideStarted(player)) NotifyUI(UI_SLIDE);

    game->distance += game->speed * dt;
    CampusUpdateWorld(campus, game->distance, game->speed, dt);

    BoundingBox currentBox = PlayerBounds(player);
    BoundingBox boxes[CAMPUS_MAX_OBSTACLES];
    int count = 0;
    // 已知區域至少涵蓋最後一個有效障礙盒的終點，供金幣生成與碰撞共用。
    float knownThrough = NAN;
    int total = 0;
    const CampusObstacle *obstacles = CampusGetObstacles(campus, &total);
    for (int i = 0; i < total; i++) {
        if (!obstacles[i].active) continue;
        // 校園障礙盒的 Z 已是絕對里程，碰撞和金幣生成共用同一份資料。
        BoundingBox box = CampusGetObstacleBounds(&obstacles[i]);
        boxes[count++] = box;
        knownThrough = fmaxf(knownThrough, box.max.z);
    }

    GameplayMotion motion = {
        .hasPrevious = true,
        .previousPlayerBox = previousBox,
        .previousDistance = previousDistance,
        .currentPlayerBox = currentBox,
        .currentDistance = game->distance
    };
    // 正式入口每幀只呼叫一次，統一處理金幣收集、障礙碰撞與 Game Over。
    GameplayFrameResult result = GameplayProcessFrame(game, dt, &motion, boxes, count, knownThrough);
    if (!result.processed) {
        game->distance = previousDistance;
        return;
    }
    if (result.stumbleTriggered) {
        // 輕擦/受保護抵擋（不死亡）：進入危機狀態或消耗保護（玩家模組處理彈開/碎裂/召回教授）；
        // 若此次輕擦因追逐者已在畫面中直接被抓（致命旗標已亮），順帶補結算避免漏結算。
        PlayerTriggerStumbleDanger(player);
        if (WasPlayerFatalHit(player) && game->state == GAME_RUNNING) {
            GameplayGameOver(game);
        }
        NotifyUI(UI_HIT);
    } else if (result.gameOverTriggered) {
        // 碰撞反應與音效只在首次命中時觸發一次，結算已由 Gameplay 完成。
        TriggerPlayerHit(player);
        NotifyUI(UI_HIT);
    } else if (WasPlayerFatalHit(player) && game->state == GAME_RUNNING) {
        // 玩家端判定致命（斜坡正面牆/危機二次失誤）而 gameplay 未結算：補結算（跌倒姿勢已由玩家模組觸發）。
        GameplayGameOver(game);
        NotifyUI(UI_HIT);
    }
}

static bool UpdateGame(Game *game, CampusSystem *campus, float dt)
{
    switch (UpdateUI(game, dt)) {
        case UI_START:
        case UI_RESTART: ResetRun(game, campus, GAME_RUNNING); break;
        case UI_PAUSE:
            if (!IsPlayerHit(&game->player)) game->state = GAME_PAUSED;
            break;
        case UI_RESUME: game->state = GAME_RUNNING; break;
        case UI_HOME: ResetRun(game, campus, GAME_MENU); break;
        case UI_QUIT: return false;
        case UI_NONE:
            if (game->state == GAME_RUNNING) UpdateRun(game, campus, dt);
            // 結算畫面期間讓碰撞後仰動畫播完，不推進遊戲里程或玩法。
            else if (game->state == GAME_OVER && IsPlayerHit(&game->player))
                UpdatePlayer(&game->player, dt);
            // 主選單：只推進待機呼吸與姿勢平滑（教授不生成、開局倒數不扣）。
            else if (game->state == GAME_MENU)
                UpdatePlayerInGame(game, dt);
            break;
    }

    GameplayStats stats = GetGameplayStats();
    SetUIStats((UIStats){stats.score, stats.coins, stats.best, stats.newRecord});
    groundDistance = game->distance; // 同步地面查詢里程（本幀繪製與下一幀物理共用）
    return true;
}

int main(void)
{
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(1280, 720, "NTNU-RUNINGMAN");
    SetTargetFPS(60);
    InitUI();
    SetPlayerGroundHeightQuery(QueryGroundAt); // 註冊斜坡地面查詢（未註冊時玩家端回退平面 0）

    Camera3D camera = {0};
    camera.position = (Vector3){0, 4, 7};
    camera.target = (Vector3){0, 1, -5};
    camera.up = (Vector3){0, 1, 0};
    camera.fovy = 55.0f;
    camera.projection = CAMERA_PERSPECTIVE;

    Game game;
    CampusSystem campus;
    ResetRun(&game, &campus, GAME_MENU);

    while (!WindowShouldClose()) {
        // 避免拖曳視窗或切回遊戲時一次前進過遠。
        float dt = fminf(GetFrameTime(), 0.05f);
        if (!UpdateGame(&game, &campus, dt)) break;

        // 相機隨玩家腳下坡面微幅跟隨（地面高 2.4 時同升，避免角色離開畫面；平地不變）。
        {
            float camGround = GetPlayerGroundHeight(game.player.position.x, 0.0f);
            Vector2 shake = PlayerGetDangerShakeOffset(&game.player); // 進入危機瞬間微晃（約 0.35 秒衰減，不改視角）
            camera.position.x = shake.x;
            camera.position.y = 4.0f + camGround * 0.75f + shake.y;
            camera.target.x = shake.x;
            camera.target.y = 1.0f + camGround * 0.75f + shake.y;
        }
        BeginDrawing();
        ClearBackground(SKYBLUE);
        BeginMode3D(camera);
        DrawCampusWithSystem(&campus, game.distance);
        DrawGameplay(&game);
        DrawPlayer(&game.player);
        DrawStudentIdShield(&game, PlayerBounds(&game.player), camera.position); // 組員學生證藍盾（不透明場景與角色之後）
        EndMode3D();
        PlayerDrawDangerOverlay(&game.player); // 紅色受傷暗角（2D 疊加，UI 在其上層不被遮擋）
        DrawUI(&game);
        EndDrawing();
    }

    UnloadUI();
    UnloadCampus();
    PlayerUnload(); // 釋放紅色暗角貼圖
    CloseWindow();
    return 0;
}
