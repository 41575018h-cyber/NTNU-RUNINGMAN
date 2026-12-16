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
    // 撞擊動畫期間停止前進，避免重複碰撞或繼續得分。
    if (IsPlayerHit(player)) {
        UpdatePlayerInGame(game, dt);
        if (!IsPlayerHit(player)) GameplayGameOver(game);
        return;
    }

    float previousDistance = game->distance;
    BoundingBox previousBox = PlayerBounds(player);
    UpdatePlayerInGame(game, dt);
    if (WasPlayerJumpStarted(player)) NotifyUI(UI_JUMP);
    if (WasPlayerSlideStarted(player)) NotifyUI(UI_SLIDE);

    game->distance += game->speed * dt;
    // CampusUpdateWorld 會自行加上本幀位移，因此傳入幀初里程。
    CampusUpdateWorld(campus, previousDistance, game->speed, dt);
    UpdateGameplay(game, dt);

    BoundingBox currentBox = PlayerBounds(player);
    BoundingBox boxes[CAMPUS_MAX_OBSTACLES];
    int count = 0;
    float knownThrough = game->distance;
    int total;
    const CampusObstacle *obstacles = CampusGetObstacles(campus, &total);
    for (int i = 0; i < total; i++) {
        if (!obstacles[i].active) continue;
        // 校園障礙盒的 Z 已是絕對里程，碰撞和金幣生成共用同一份資料。
        BoundingBox box = CampusGetObstacleBounds(&obstacles[i]);
        if (GameplaySweepHit(previousBox, previousDistance, currentBox,
                             game->distance, box, NULL)) {
            TriggerPlayerHit(player);
            NotifyUI(UI_HIT);
            return;
        }
        boxes[count++] = box;
        knownThrough = fmaxf(knownThrough, obstacles[i].z);
    }
    GameplayUpdateCoins(game, currentBox, boxes, count, knownThrough);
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
