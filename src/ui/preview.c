#include "ui.h"

// 只供獨立預覽，不加入正式遊戲的編譯清單。
#ifdef UI_PREVIEW
#include <math.h>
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
    float itemTime = 0;
    bool quit = false;
    while (!quit && !WindowShouldClose()) {
        float dt = GetFrameTime();
        switch (UpdateUI(&game, dt)) {
            case UI_START:
            case UI_RESTART:
                sample = (UIStats){0, 0, sample.best, false};
                game.distance = 0;
                itemTime = 0;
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
            game.distance += RUN_SPEED * dt;
            if (IsKeyPressed(KEY_J)) NotifyUI(UI_JUMP);
            if (IsKeyPressed(KEY_S)) NotifyUI(UI_SLIDE);
            if (IsKeyPressed(KEY_H)) NotifyUI(UI_HIT);
            itemTime = fmaxf(0, itemTime - dt);
            if (IsKeyPressed(KEY_I)) {
                NotifyUI(UI_PICKUP);
                itemTime = 8;
            }
            SetUIItemTime(itemTime, 8);
            if (IsKeyPressed(KEY_F)) sample.score += 100;
            if (IsKeyPressed(KEY_R)) sample.score = sample.best + 100;
            if (IsKeyPressed(KEY_C)) sample.coins++;
            if (IsKeyPressed(KEY_SPACE)) {
                sample.score += 4820;
                sample.coins += 37;
            }
            if (sample.score > sample.best) {
                sample.best = sample.score;
                sample.newRecord = true;
            }
            if (IsKeyPressed(KEY_G)) game.state = GAME_OVER;
            if (IsKeyPressed(KEY_N)) {
                sample = (UIStats){sample.best + 2900, 84, sample.best + 2900, true};
                game.state = GAME_OVER;
            }
        }
        SetUIStats(sample);
        BeginDrawing();
        ClearBackground(SKYBLUE);
        BeginMode3D(camera);
        DrawCampus(game.distance);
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
