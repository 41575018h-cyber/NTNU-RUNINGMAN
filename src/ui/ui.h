#ifndef NTNU_UI_H
#define NTNU_UI_H

#include "gameplay/gameplay.h"

typedef enum {
    UI_NONE, UI_START, UI_PAUSE, UI_RESUME, UI_RESTART, UI_HOME, UI_QUIT
} UIAction;

// 由玩法模組提供當前快照；新紀錄由玩法判定，UI 不累加分數。
typedef struct {
    int score;
    int coins;
    int best;
    bool newRecord;
} UIStats;

typedef struct {
    int music;  // 0 到 100
    int effects;
    bool muted;
} UIVolume;

typedef enum {
    UI_JUMP, UI_SLIDE, UI_HIT
} UIEvent;

// 動作成功或碰撞時通知一次；金幣由快照差值觸發。
void NotifyUI(UIEvent event);
// 每幀玩法更新後傳入，重設時 items 傳 NULL。events 僅限當步，未推進時傳 NULL。
void SetUIItems(GameState state, const GameplayItemStats *items,
                const GameplayRunResult *events, float dt);
// 開窗後初始化，關窗前釋放。每幀由核心處理 UpdateUI 回傳的事件。
void InitUI(void);
UIAction UpdateUI(const Game *game, float dt);
void SetUIStats(UIStats stats);
UIVolume GetUIVolume(void);
void DrawUI(const Game *game);
void UnloadUI(void);

#endif
