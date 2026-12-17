#include "gameplay/bridge.h"
#include "player/player.h"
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

static void UpdateQuality(const Game *game, const CampusSystem *campus, Camera3D camera, float dt)
{
    static int lastQuality = -1;
    static bool lastAuto;
    GPPrepare(game, dt);
    for (int i = 0; i < LEVELS; i++) {
        if (IsKeyPressed(KEY_F1 + i)) GPSelect((Quality)i);
    }
    if (IsKeyPressed(KEY_F7)) GPAutomatic(game, campus, camera);

    int quality = GPSceneReady() ? GPQuality() : LEVELS;
    bool automatic = GPUsesAuto();
    if (quality != lastQuality || automatic != lastAuto) {
        const char *name = quality == LEVELS ? "Legacy" : presets[quality].name;
        SetWindowTitle(TextFormat("NTNU-RUNINGMAN | %s%s", automatic ? "Auto " : "", name));
        lastQuality = quality;
        lastAuto = automatic;
    }
}

int main(void)
{
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(1280, 720, "NTNU-RUNINGMAN");
    if (!IsWindowReady()) return 1;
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
    groundCampus = &campus;
    groundDistance = 0.0f;
    GPResetRun(&game, &campus, GAME_MENU);
    if (GPOpenScene(LOW)) GPAutomatic(&game, &campus, camera);

    while (!WindowShouldClose()) {
        // 玩法限制單步時間；自動畫質使用實際幀時間。
        float dt = GetFrameTime();
        if (!GPUpdateGame(&game, &campus, fminf(dt, 0.05f))) break;
        if (game.state == GAME_MENU) {
            UpdatePlayerInGame(&game, dt); // 主選單待機呼吸（教授不生成、開局倒數不扣）
        }
        groundDistance = game.distance; // 同步地面查詢里程（本幀繪製與下一幀物理共用）
        UpdateQuality(&game, &campus, camera, dt);

        // 相機隨玩家腳下坡面微幅跟隨（地面高 2.4 時同升，避免角色離開畫面；平地不變）。
        {
            float camGround = GetPlayerGroundHeight(game.player.position.x, 0.0f);
            Vector2 shake = PlayerGetDangerShakeOffset(&game.player); // 進入危機瞬間微晃（約 0.5 秒衰減，不改視角）
            camera.position.x = shake.x;
            camera.position.y = 4.0f + camGround * 0.75f + shake.y;
            camera.target.x = shake.x;
            camera.target.y = 1.0f + camGround * 0.75f + shake.y;
        }
        BeginDrawing();
        GPScene(&game, &campus, camera, NULL);
        // 玩家端備援道具特效在 GPScene 外另開 3D 段繪製（GP 管線內原生透明繪製會被吞），與組員效果疊加。
        BeginMode3D(camera);
        PlayerDrawPowerUpEffects(&game.player);
        EndMode3D();
        PlayerDrawDangerOverlay(&game.player); // 紅色受傷暗角（2D 疊加，UI 在其上層不被遮擋）
        DrawUI(&game);
        EndDrawing();
    }

    GPCloseScene();
    UnloadUI();
    UnloadCampus();
    PlayerUnload(); // 釋放紅色暗角貼圖
    CloseWindow();
    return 0;
}
