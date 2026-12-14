#include "ui.h"

// 只供獨立預覽，不加入正式遊戲的編譯清單。
#ifdef UI_PREVIEW
#include "campus/campus.h"
#include "player/player.h"

int main(void)
{
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(1280, 720, "NTNU UI Preview | P: pause | G: results | N: new record");
    SetTargetFPS(60);
    InitUI();
    Game game = {.state = GAME_MENU};
    InitPlayer(&game.player);
    Camera3D camera = {{0, 4, 7}, {0, 1, -5}, {0, 1, 0}, 55, CAMERA_PERSPECTIVE};
    UIStats sample = {.best = 9600};
    bool quit = false;
    while (!quit && !WindowShouldClose()) {
        switch (UpdateUI(&game, GetFrameTime())) {
            case UI_START:
            case UI_RESTART:
                sample = (UIStats){0, 0, sample.best, false};
                game.state = GAME_RUNNING;
                break;
            case UI_RESUME: game.state = GAME_RUNNING; break;
            case UI_PAUSE: game.state = GAME_PAUSED; break;
            case UI_HOME: game.state = GAME_MENU; break;
            case UI_QUIT: quit = true; break;
            case UI_NONE: break;
        }
        // 固定展示資料，供檢查位數、版面與結算提示。
        if (game.state == GAME_RUNNING) {
            if (IsKeyPressed(KEY_SPACE)) sample = (UIStats){4820, 37, sample.best, false};
            if (IsKeyPressed(KEY_G)) game.state = GAME_OVER;
            if (IsKeyPressed(KEY_N)) {
                sample = (UIStats){12500, 84, 12500, true};
                game.state = GAME_OVER;
            }
        }
        SetUIStats(sample);
        BeginDrawing();
        ClearBackground(SKYBLUE);
        BeginMode3D(camera);
        DrawCampus(0);
        DrawPlayer(&game.player);
        EndMode3D();
        DrawUI(&game);
        EndDrawing();
    }
    UnloadUI();
    CloseWindow();
    return 0;
}
#endif
