#include "core/game.h"
#include "player/player.h"
#include "campus/campus.h"
#include "gameplay/gameplay.h"
#include "ui/ui.h"
#include <math.h>
#include <stddef.h>

static void ResetRun(Game *game, CampusSystem *campus, GameState state)
{
    *game = (Game){.state = state};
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
    if (result.gameOverTriggered) {
        // 碰撞反應與音效只在首次命中時觸發一次，結算已由 Gameplay 完成。
        TriggerPlayerHit(player);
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
            break;
    }

    GameplayStats stats = GetGameplayStats();
    SetUIStats((UIStats){stats.score, stats.coins, stats.best, stats.newRecord});
    return true;
}

int main(void)
{
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(1280, 720, "NTNU-RUNINGMAN");
    SetTargetFPS(60);
    InitUI();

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

        BeginDrawing();
        ClearBackground(SKYBLUE);
        BeginMode3D(camera);
        DrawCampusWithSystem(&campus, game.distance);
        DrawGameplay(&game);
        DrawPlayer(&game.player);
        EndMode3D();
        DrawUI(&game);
        EndDrawing();
    }

    UnloadUI();
    UnloadCampus();
    CloseWindow();
    return 0;
}
