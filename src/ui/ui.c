#include "ui.h"
#include <math.h>

static const Color ink = {24, 53, 87, 255};
static const Color red = {186, 28, 60, 255};
static const Color gold = {255, 206, 62, 255};
static const Color cream = {255, 249, 228, 255};
static const Color sky = {69, 179, 236, 255};

typedef enum { ROOT, HELP, RECORDS, SETTINGS } Page;
typedef enum {
    NONE, START, HELP_PAGE, BEST_PAGE, SETTINGS_PAGE, QUIT, BACK,
    PAUSE, RESUME, RESTART, HOME, MUSIC_DOWN, MUSIC_UP, FX_DOWN, FX_UP,
    BUTTON_COUNT
} ButtonId;

typedef struct {
    ButtonId id;
    Rectangle box;
    const char *label;
    Color color;
} Button;

static Page page;
static UIStats stats;
static UIVolume volume = {70, 80};
static Font chinese;
static ButtonId pressed;
static float hover[BUTTON_COUNT];
static GameState previous;

// 僅載入介面用字；缺字或載入失敗時整套切回英文。
static const char *zh[] = {
    "師大跑酷", "開始遊戲", "操作說明", "最高紀錄", "設定", "離開遊戲",
    "返回", "暫停", "繼續遊戲", "重新開始", "返回首頁", "再玩一次",
    "遊戲結束", "分數", "金幣", "道具", "音樂", "音效", "新紀錄！",
    "避開障礙物，沿途收集金幣", "換道、跳躍與滑行待角色模組接入",
    "右上角按鈕或 P 鍵可暫停", "Esc 離開遊戲"
};
static const char *en[] = {
    "CAMPUS DASH", "START RUN", "HOW TO PLAY", "BEST SCORE", "SETTINGS", "EXIT",
    "BACK", "PAUSED", "RESUME", "RESTART", "MAIN MENU", "PLAY AGAIN",
    "GAME OVER", "SCORE", "COINS", "ITEM", "MUSIC", "SFX", "NEW RECORD!",
    "Dodge obstacles and collect coins.",
    "Lane, jump and slide controls pending.",
    "Click pause or press P to pause.", "Esc to exit"
};
typedef enum {
    TITLE, PLAY, GUIDE, BEST, OPTIONS, EXIT_GAME, RETURN_PAGE, PAUSED,
    CONTINUE_RUN, RESET_RUN, MENU, AGAIN, OVER, SCORE, COINS, ITEM,
    MUSIC, EFFECTS, NEW_BEST, GOAL, MOVES, PAUSE_HINT, EXIT_HINT
} Caption;

static const char *Text(Caption id)
{
    return chinese.texture.id ? zh[id] : en[id];
}

void UnloadUI(void)
{
    if (chinese.texture.id) UnloadFont(chinese);
    chinese = (Font){0};
}

void InitUI(void)
{
    UnloadUI();
    page = ROOT;
    pressed = NONE;
    stats = (UIStats){0};
    for (int i = 0; i < BUTTON_COUNT; i++) hover[i] = 0;

    const char *path = "assets/ui/TraditionalChinese.ttf";
    if (!FileExists(path)) return;
    int chars[256];
    int count = 0;
    for (int c = 32; c <= 126; c++) chars[count++] = c;
    for (int i = 0; i <= EXIT_HINT; i++) {
        const char *s = zh[i];
        while (*s) {
            int bytes;
            int code = GetCodepointNext(s, &bytes);
            s += bytes;
            int j = 0;
            while (j < count && chars[j] != code) j++;
            if (j == count) {
                if (count == 256) return;
                chars[count++] = code;
            }
        }
    }
    Font font = LoadFontEx(path, 64, chars, count);
    if (!font.texture.id || font.texture.id == GetFontDefault().texture.id) return;
    for (int i = 1; i < count; i++) {
        int index = GetGlyphIndex(font, chars[i]);
        if (index < 0 || font.glyphs[index].value != chars[i] ||
            font.recs[index].width <= 0) {
            UnloadFont(font);
            return;
        }
    }
    SetTextureFilter(font.texture, TEXTURE_FILTER_BILINEAR);
    chinese = font;
}

void SetUIStats(UIStats value) { stats = value; }
UIVolume GetUIVolume(void) { return volume; }

// 虛擬畫布以頂端中央為原點。窄視窗保留至少 540 單位寬。
static Camera2D Layout(void)
{
    float w = GetScreenWidth(), h = GetScreenHeight();
    float zoom = fminf(w / 540, h / 720);
    if (zoom <= 0) zoom = 1;
    return (Camera2D){{w / 2, (h - 720 * zoom) / 2}, {0, 0}, 0, zoom};
}

static void Label(const char *s, float x, float y, float size, float width, Color color)
{
    Font font = chinese.texture.id ? chinese : GetFontDefault();
    Vector2 dim = MeasureTextEx(font, s, size, 1);
    float scale = dim.x > width ? width / dim.x : 1;
    Vector2 origin = {x - dim.x * scale / 2, y - dim.y * scale / 2};
    DrawTextEx(font, s, origin, size * scale, scale, color);
}

static void Card(Rectangle r, Color fill)
{
    Rectangle shadow = r;
    shadow.y += 6;
    DrawRectangleRounded(shadow, 0.35f, 10, Fade(ink, 0.45f));
    DrawRectangleRounded(r, 0.35f, 10, fill);
}

static Button Row(ButtonId id, float y, Caption caption, Color color)
{
    return (Button){id, {-165, y, 330, 54}, Text(caption), color};
}

// 更新與繪製共用按鈕位置，避免縮放後點擊位置偏移。
static int Buttons(GameState state, float right, float top, Button *buttons)
{
    int n = 0;
    if (state == GAME_RUNNING) {
        buttons[n++] = (Button){PAUSE, {right - 76, top + 16, 60, 60}, "", gold};
    } else if (state == GAME_MENU && page == ROOT) {
        buttons[n++] = Row(START, 273, PLAY, gold);
        buttons[n++] = Row(HELP_PAGE, 344, GUIDE, cream);
        buttons[n++] = Row(BEST_PAGE, 415, BEST, cream);
        buttons[n++] = Row(SETTINGS_PAGE, 486, OPTIONS, cream);
        buttons[n++] = Row(QUIT, 557, EXIT_GAME, red);
    } else if (state == GAME_MENU) {
        buttons[n++] = Row(BACK, 513, RETURN_PAGE, gold);
    } else if (state == GAME_PAUSED) {
        buttons[n++] = Row(RESUME, 185, CONTINUE_RUN, gold);
        buttons[n++] = Row(RESTART, 253, RESET_RUN, cream);
        buttons[n++] = Row(HOME, 321, MENU, red);
    } else if (state == GAME_OVER) {
        buttons[n++] = Row(RESTART, 453, AGAIN, gold);
        buttons[n++] = Row(HOME, 524, MENU, red);
    }
    if (state == GAME_PAUSED || (state == GAME_MENU && page == SETTINGS)) {
        float y = state == GAME_PAUSED ? 415 : 292;
        buttons[n++] = (Button){MUSIC_DOWN, {0, y, 44, 44}, "-", cream};
        buttons[n++] = (Button){MUSIC_UP, {121, y, 44, 44}, "+", gold};
        buttons[n++] = (Button){FX_DOWN, {0, y + 68, 44, 44}, "-", cream};
        buttons[n++] = (Button){FX_UP, {121, y + 68, 44, 44}, "+", gold};
    }
    return n;
}

static UIAction Activate(ButtonId id)
{
    switch (id) {
        case START: return UI_START;
        case PAUSE: return UI_PAUSE;
        case RESUME: return UI_RESUME;
        case RESTART: return UI_RESTART;
        case HOME: return UI_HOME;
        case QUIT: return UI_QUIT;
        case HELP_PAGE: page = HELP; break;
        case BEST_PAGE: page = RECORDS; break;
        case SETTINGS_PAGE: page = SETTINGS; break;
        case BACK: page = ROOT; break;
        case MUSIC_DOWN: if (volume.music > 0) volume.music -= 10; break;
        case MUSIC_UP: if (volume.music < 100) volume.music += 10; break;
        case FX_DOWN: if (volume.effects > 0) volume.effects -= 10; break;
        case FX_UP: if (volume.effects < 100) volume.effects += 10; break;
        case NONE:
        case BUTTON_COUNT: break;
    }
    return UI_NONE;
}

UIAction UpdateUI(const Game *game, float dt)
{
    if (game->state != previous) {
        page = ROOT;
        pressed = NONE;
        previous = game->state;
    }
    if (IsKeyPressed(KEY_P)) {
        if (game->state == GAME_RUNNING) return UI_PAUSE;
        if (game->state == GAME_PAUSED) return UI_RESUME;
    }
    Camera2D camera = Layout();
    Vector2 edge = GetScreenToWorld2D((Vector2){0, 0}, camera);
    Vector2 mouse = GetScreenToWorld2D(GetMousePosition(), camera);
    Button buttons[BUTTON_COUNT];
    int n = Buttons(game->state, -edge.x, edge.y, buttons);
    ButtonId hit = NONE;
    for (int i = 0; i < n; i++) {
        if (CheckCollisionPointRec(mouse, buttons[i].box)) hit = buttons[i].id;
    }
    for (int i = 1; i < BUTTON_COUNT; i++) {
        float target = hit == (ButtonId)i ? 1 : 0;
        hover[i] += (target - hover[i]) * fminf(1, dt * 14);
    }
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) pressed = hit;
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
        ButtonId click = pressed;
        pressed = NONE;
        if (hit == click) return Activate(click);
    }
    return UI_NONE;
}

static void DrawButton(Button b)
{
    Rectangle r = b.box;
    r.y += pressed == b.id ? 4 : -4 * hover[b.id];
    Card(r, b.color);
    DrawRectangleRounded(r, 0.35f, 10, Fade(WHITE, hover[b.id] * 0.18f));
    float x = r.x + r.width / 2, y = r.y + r.height / 2;
    if (b.id == PAUSE) {
        DrawRectangleRec((Rectangle){x - 11, y - 13, 8, 26}, ink);
        DrawRectangleRec((Rectangle){x + 3, y - 13, 8, 26}, ink);
    } else {
        Color textColor = (b.id == QUIT || b.id == HOME) ? WHITE : ink;
        Label(b.label, x, y, 26, r.width - 16, textColor);
    }
}

static void DrawVolume(float y)
{
    Label(Text(MUSIC), -95, y, 24, 142, cream);
    Label(Text(EFFECTS), -95, y + 68, 24, 142, cream);
    Label(TextFormat("%d", volume.music), 82, y, 24, 66, gold);
    Label(TextFormat("%d", volume.effects), 82, y + 68, 24, 66, gold);
}

static void DrawMenu(void)
{
    if (page == ROOT) {
        // 校門剪影與校名緞帶。
        DrawTriangle((Vector2){0, 28}, (Vector2){-82, 66}, (Vector2){82, 66}, red);
        Card((Rectangle){-107, 63, 214, 53}, red);
        Label("NTNU", 0, 88, 38, 182, cream);
        Label("RUNNING MAN", 0, 167, 64, 485, ink);
        Label("RUNNING MAN", 0, 161, 64, 485, gold);
        Label(Text(TITLE), 0, 222, 33, 380, ink);
        return;
    }
    Card((Rectangle){-242, 120, 484, 490}, ink);
    Caption title = page == HELP ? GUIDE : page == RECORDS ? BEST : OPTIONS;
    Label(Text(title), 0, 193, 40, 420, gold);
    if (page == HELP) {
        Label(Text(GOAL), 0, 275, 23, 438, cream);
        Label(Text(MOVES), 0, 329, 23, 438, cream);
        Label(Text(PAUSE_HINT), 0, 383, 23, 438, cream);
        Label(Text(EXIT_HINT), 0, 437, 23, 438, cream);
    } else if (page == RECORDS) {
        Label(TextFormat("%d", stats.best), 0, 350, 68, 420, cream);
    } else DrawVolume(314);
}

static void DrawHUD(float left, float top)
{
    Caption labels[] = {SCORE, COINS, BEST};
    int values[] = {stats.score, stats.coins, stats.best};
    for (int i = 0; i < 3; i++) {
        float x = left + 83 + 143 * i;
        Card((Rectangle){x - 67, top + 16, 134, 68}, ink);
        Label(Text(labels[i]), x, top + 35, 17, 120, gold);
        Label(TextFormat("%d", values[i]), x, top + 62, 26, 120, cream);
    }
    Card((Rectangle){left + 16, top + 100, 134, 38}, Fade(ink, 0.8f));
    Label(Text(ITEM), left + 66, top + 119, 17, 84, cream);
    Label("-", left + 126, top + 119, 24, 24, gold);
}

static void DrawResults(void)
{
    Card((Rectangle){-224, 77, 448, 550}, ink);
    Label(Text(OVER), 0, 143, 46, 412, cream);
    if (stats.newRecord) Label(Text(NEW_BEST), 0, 207, 28, 396, gold);
    Caption labels[] = {SCORE, COINS, BEST};
    int values[] = {stats.score, stats.coins, stats.best};
    for (int i = 0; i < 3; i++) {
        Label(Text(labels[i]), -100, 269 + i * 58, 23, 172, cream);
        Label(TextFormat("%d", values[i]), 100, 269 + i * 58, 29, 175, gold);
    }
}

void DrawUI(const Game *game)
{
    int w = GetScreenWidth(), h = GetScreenHeight();
    if (game->state == GAME_MENU) {
        DrawRectangleGradientV(0, 0, w, h, sky, Fade(cream, 0.62f));
    } else if (game->state != GAME_RUNNING) {
        DrawRectangle(0, 0, w, h, Fade(ink, 0.55f));
    }
    Camera2D camera = Layout();
    Vector2 edge = GetScreenToWorld2D((Vector2){0, 0}, camera);
    BeginMode2D(camera);
    switch (game->state) {
        case GAME_MENU: DrawMenu(); break;
        case GAME_RUNNING: DrawHUD(edge.x, edge.y); break;
        case GAME_PAUSED:
            Card((Rectangle){-224, 64, 448, 526}, ink);
            Label(Text(PAUSED), 0, 123, 43, 398, gold);
            DrawVolume(437);
            break;
        case GAME_OVER: DrawResults(); break;
    }
    Button buttons[BUTTON_COUNT];
    int count = Buttons(game->state, -edge.x, edge.y, buttons);
    for (int i = 0; i < count; i++) DrawButton(buttons[i]);
    EndMode2D();
}
