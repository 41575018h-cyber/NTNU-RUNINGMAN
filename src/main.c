#include "core/game.h"
#include "player/player.h"
#include "campus/campus.h"
#include "gameplay/gameplay.h"
#include "ui/ui.h"

int main(void)
{
    InitWindow(1280, 720, "NTNU-RUNINGMAN");
    SetTargetFPS(60);

    Camera3D camera = {0};
    camera.position = (Vector3){0, 4, 7};
    camera.target = (Vector3){0, 1, -5};
    camera.up = (Vector3){0, 1, 0};
    camera.fovy = 55.0f;
    camera.projection = CAMERA_PERSPECTIVE;

    Game game = {0};
    game.state = GAME_RUNNING;
    game.speed = RUN_SPEED;
    InitPlayer(&game.player);

    while (!WindowShouldClose()) {
        // dt 為上一幀經過的秒數，避免移動速度隨幀率改變。
        float dt = GetFrameTime();
        if (game.state == GAME_RUNNING) {
            game.distance += game.speed * dt;
            UpdatePlayer(&game.player, dt);
            UpdateGameplay(&game, dt);
        }

        BeginDrawing();
        ClearBackground(SKYBLUE);
        BeginMode3D(camera);
        DrawCampus(game.distance);
        DrawPlayer(&game.player);
        EndMode3D();
        DrawUI(&game);
        EndDrawing();
    }

    CloseWindow();
    return 0;
}
