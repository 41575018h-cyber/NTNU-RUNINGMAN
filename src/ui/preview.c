#include "ui.h"

// 只供獨立預覽，不加入正式遊戲的編譯清單。
#ifdef UI_PREVIEW
#include <math.h>
#include "campus/campus.h"
#include "player/player.h"

// 獨立預覽沒有連結 gameplay.c；讓 Player 與 HUD 讀取同一份示範資料。
static GameplayItemStats items;
GameplayItemStats GetGameplayItemStats(void)
{
    return items;
}

int main(void)
{
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(1280, 720, "NTNU UI Preview | P: pause | G: results | N: new record");
    SetTargetFPS(60);
    InitUI();
    Game game = {.state = GAME_MENU};
    InitPlayer(&game.player);
    Camera3D camera = {{0, 4, 7}, {0, 1, -5}, {0, 1, 0}, 55, CAMERA_PERSPECTIVE};
    UIStats sample = {.best = 8910};
    int startingBest = sample.best;
    int nextItem = 0;
    bool quit = false;
    while (!quit && !WindowShouldClose()) {
        float dt = GetFrameTime();
        switch (UpdateUI(&game, dt)) {
            case UI_START:
            case UI_RESTART:
                startingBest = sample.best;
                sample = (UIStats){0, 0, sample.best, false};
                game.distance = 0;
                items = (GameplayItemStats){0};
                nextItem = 0;
                game.state = GAME_RUNNING;
                break;
            case UI_RESUME: game.state = GAME_RUNNING; break;
            case UI_PAUSE: game.state = GAME_PAUSED; break;
            case UI_HOME:
                sample = (UIStats){.best = sample.best};
                items = (GameplayItemStats){0};
                game.state = GAME_MENU;
                break;
            case UI_QUIT: quit = true; break;
            case UI_NONE: break;
        }
        // 固定展示資料，供檢查位數、版面與結算提示。
        GameplayRunResult events = {0};
        if (game.state == GAME_RUNNING) {
            game.distance += RUN_SPEED * dt;
            if (IsKeyPressed(KEY_J)) NotifyUI(UI_JUMP);
            if (IsKeyPressed(KEY_S)) NotifyUI(UI_SLIDE);
            if (IsKeyPressed(KEY_H)) NotifyUI(UI_HIT);
            for (int i = 0; i < ITEM_TYPE_COUNT; i++)
                items.remaining[i] = fmax(0, items.remaining[i] - dt);
            if (IsKeyPressed(KEY_I)) {
                static const double seconds[] = {5, 8, 5, 10, 10, 0};
                events.pickups[events.itemsCollected++] = (GameplayItemType)nextItem;
                items.remaining[nextItem] = items.duration[nextItem] = seconds[nextItem];
                if (nextItem == ITEM_SCHOLARSHIP) sample.coins += 10;
                nextItem = (nextItem + 1) % ITEM_TYPE_COUNT;
            }
            if (IsKeyPressed(KEY_B) && items.remaining[ITEM_CAMPUS_PASS] > 0) {
                items.remaining[ITEM_CAMPUS_PASS] = 0;
                events.passConsumed = true;
            }
            items.passAvailable = items.remaining[ITEM_CAMPUS_PASS] > 0;
            items.speedMultiplier = items.remaining[ITEM_ENERGY_DRINK] > 0 ? 1.3f : 1;
            if (IsKeyPressed(KEY_F)) sample.score += 100;
            if (IsKeyPressed(KEY_R)) sample.score = sample.best + 100;
            if (IsKeyPressed(KEY_C)) sample.coins++;
            if (IsKeyPressed(KEY_SPACE)) {
                sample.score += 4820;
                sample.coins += 37;
            }
            if (IsKeyPressed(KEY_G)) game.state = GAME_OVER;
            if (IsKeyPressed(KEY_N)) {
                sample.score = sample.best + 2900;
                sample.coins = 84;
                game.state = GAME_OVER;
            }
            // 獨立預覽代替玩法提供低分、平手、破紀錄三種測試成績。
            static const int scores[] = {5200, 8910, 11030};
            for (int i = 0; i < 3; i++) {
                if (IsKeyPressed(KEY_ONE + i)) {
                    sample.score = scores[i];
                    sample.coins = 37;
                    game.state = GAME_OVER;
                }
            }
            sample.newRecord = sample.score > startingBest;
            sample.best = sample.newRecord ? sample.score : startingBest;
        }
        if (game.state == GAME_OVER) items = (GameplayItemStats){0};
        SetUIItems(game.state, &items, &events, dt);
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
