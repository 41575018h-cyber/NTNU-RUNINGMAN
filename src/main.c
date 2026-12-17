#include "gameplay/bridge.h"
#include "ui/ui.h"
#include <math.h>
#include <stddef.h>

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

    Camera3D camera = {0};
    camera.position = (Vector3){0, 4, 7};
    camera.target = (Vector3){0, 1, -5};
    camera.up = (Vector3){0, 1, 0};
    camera.fovy = 55.0f;
    camera.projection = CAMERA_PERSPECTIVE;

    Game game;
    CampusSystem campus;
    GPResetRun(&game, &campus, GAME_MENU);
    if (GPOpenScene(LOW)) GPAutomatic(&game, &campus, camera);

    while (!WindowShouldClose()) {
        // 玩法限制單步時間；自動畫質使用實際幀時間。
        float dt = GetFrameTime();
        if (!GPUpdateGame(&game, &campus, fminf(dt, 0.05f))) break;
        UpdateQuality(&game, &campus, camera, dt);

        BeginDrawing();
        GPScene(&game, &campus, camera, NULL);
        DrawUI(&game);
        EndDrawing();
    }

    GPCloseScene();
    UnloadUI();
    UnloadCampus();
    CloseWindow();
    return 0;
}
