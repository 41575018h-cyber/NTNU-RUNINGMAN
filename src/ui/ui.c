#include "ui.h"
#include <math.h>

static const Color ink = {21, 44, 82, 255};
static const Color red = {207, 33, 63, 255};
static const Color gold = {255, 205, 48, 255};
static const Color cream = {255, 249, 228, 255};
static const Color sky = {34, 162, 240, 255};
static const Color blue = {39, 76, 128, 255};
static const Color amber = {232, 133, 25, 255};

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
    float spacing = chinese.texture.id ? 1 : size * 0.105f;
    Vector2 dim = MeasureTextEx(font, s, size, spacing);
    float scale = dim.x > width ? width / dim.x : 1;
    Vector2 origin = {x - dim.x * scale / 2, y - dim.y * scale / 2};
    DrawTextEx(font, s, origin, size * scale, spacing * scale, color);
}

static void Card(Rectangle r, Color fill)
{
    Rectangle shadow = r;
    shadow.y += 7;
    DrawRectangleRounded(shadow, 0.42f, 10, Fade(ink, 0.42f));
    DrawRectangleRounded(r, 0.42f, 10, fill);
}

static void Box(float x, float y, float w, float h, Color color)
{
    DrawRectangleRec((Rectangle){x, y, w, h}, color);
}

static void Star(float x, float y, float radius, Color color)
{
    Vector2 prev = {x, y - radius};
    for (int i = 1; i <= 10; i++) {
        float a = i * 36 * DEG2RAD;
        float r = i % 2 ? radius * 0.5f : radius;
        Vector2 point = {x + r * sinf(a), y - r * cosf(a)};
        DrawTriangle((Vector2){x, y}, point, prev, color);
        prev = point;
    }
}

static void Badge(Caption type, float x, float y)
{
    if (type == SCORE) {
        Star(x, y, 16, gold);
    } else if (type == COINS) {
        DrawCircleV((Vector2){x, y}, 14, amber);
        DrawCircleV((Vector2){x, y - 2}, 12, gold);
        DrawCircleV((Vector2){x, y - 2}, 9, amber);
        Box(x - 2, y - 8, 4, 12, cream);
    } else {
        DrawCircleLinesV((Vector2){x - 9, y - 5}, 6, gold);
        DrawCircleLinesV((Vector2){x + 9, y - 5}, 6, gold);
        DrawCircleV((Vector2){x, y - 4}, 9, gold);
        Box(x - 9, y - 12, 18, 8, gold);
        Box(x - 2, y, 4, 11, gold);
        Box(x - 8, y + 9, 16, 4, amber);
        Box(x - 6, y - 10, 3, 7, cream);
    }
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
        buttons[n++] = (Button){START, {-184, 275, 368, 66}, Text(PLAY), gold};
        buttons[n++] = Row(HELP_PAGE, 363, GUIDE, cream);
        buttons[n++] = Row(BEST_PAGE, 437, BEST, cream);
        buttons[n++] = Row(SETTINGS_PAGE, 511, OPTIONS, cream);
        buttons[n++] = Row(QUIT, 585, EXIT_GAME, red);
    } else if (state == GAME_MENU) {
        buttons[n++] = Row(BACK, 513, RETURN_PAGE, gold);
    } else if (state == GAME_PAUSED) {
        buttons[n++] = Row(RESUME, 201, CONTINUE_RUN, gold);
        buttons[n++] = Row(RESTART, 275, RESET_RUN, cream);
        buttons[n++] = Row(HOME, 349, MENU, red);
    } else if (state == GAME_OVER) {
        buttons[n++] = Row(RESTART, 453, AGAIN, gold);
        buttons[n++] = Row(HOME, 527, MENU, red);
    }
    if (state == GAME_PAUSED || (state == GAME_MENU && page == SETTINGS)) {
        float y = state == GAME_PAUSED ? 453 : 292;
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
    bool down = pressed == b.id;
    float hot = hover[b.id];
    float grow = down ? -2 : hot * r.width * 0.023f;
    r.x -= grow;
    r.width += 2 * grow;
    r.y += down ? 5 : -3 * hot;
    bool danger = b.id == QUIT || b.id == HOME;
    Color rim = danger ? (Color){143, 23, 52, 255} :
                ColorIsEqual(b.color, gold) ? amber : (Color){154, 195, 220, 255};
    float depth = down ? 1 : 6;
    float roundness = b.id == PAUSE ? 1 : 0.56f;
    Rectangle border = {r.x - 3, r.y - 3, r.width + 6, r.height + 6 + depth};
    DrawRectangleRounded(border, roundness, 12, ink);
    DrawRectangleRoundedLinesEx(border, roundness, 12, 3, Fade(WHITE, hot));
    DrawRectangleRounded((Rectangle){r.x, r.y + depth, r.width, r.height}, roundness, 12, rim);
    DrawRectangleRounded(r, roundness, 12, b.color);
    DrawRectangleRounded(r, roundness, 12, down ? Fade(ink, 0.16f) : Fade(WHITE, hot * 0.22f));
    DrawRectangleRounded((Rectangle){r.x + 12, r.y + 4, r.width - 24, 4}, 1, 6, Fade(WHITE, 0.56f));
    float x = r.x + r.width / 2, y = r.y + r.height / 2;
    if (b.id == PAUSE) {
        DrawRectangleRounded((Rectangle){x - 12, y - 13, 9, 26}, 0.6f, 6, ink);
        DrawRectangleRounded((Rectangle){x + 3, y - 13, 9, 26}, 0.6f, 6, ink);
    } else {
        Color color = danger ? WHITE : ink;
        if (r.width > 100) {
            float cx = r.x + 32;
            if (b.id == START || b.id == RESUME) {
                DrawTriangle((Vector2){cx - 7, y - 12}, (Vector2){cx - 7, y + 12},
                             (Vector2){cx + 12, y}, color);
            } else if (b.id == BEST_PAGE) {
                DrawCircleV((Vector2){cx, y}, 18, ink);
                Badge(BEST, cx, y);
            } else if (b.id == SETTINGS_PAGE) {
                for (int i = -1; i <= 1; i++) {
                    Box(cx - 12, y + i * 9 - 1, 24, 3, ink);
                    DrawCircleV((Vector2){cx + (i ? -5 : 5), y + i * 9}, 4, ink);
                }
            } else if (b.id == HELP_PAGE) {
                DrawCircleV((Vector2){cx, y}, 14, ink);
                Label("?", cx, y, 21, 20, WHITE);
            } else if (b.id == QUIT) {
                DrawRing((Vector2){cx, y}, 9, 13, -55, 235, 32, WHITE);
                Box(cx - 2, y - 15, 4, 14, WHITE);
            }
            float tip = r.x + r.width - 27 + 4 * hot;
            DrawLineEx((Vector2){tip - 7, y - 8}, (Vector2){tip + 1, y + 1}, 4, color);
            DrawLineEx((Vector2){tip - 7, y + 8}, (Vector2){tip + 1, y - 1}, 4, color);
        }
        Label(b.label, x, y, b.id == START ? 34 : 26,
              r.width - (r.width > 100 ? 105 : 12), color);
    }
}

static void DrawVolume(float y)
{
    Label(Text(MUSIC), -95, y, 24, 142, cream);
    Label(Text(EFFECTS), -95, y + 68, 24, 142, cream);
    Label(TextFormat("%d", volume.music), 82, y, 24, 66, gold);
    Label(TextFormat("%d", volume.effects), 82, y + 68, 24, 66, gold);
}

static void ClockTower(float x)
{
    Color brick = {192, 68, 56, 255};
    Box(x - 179, 314, 358, 128, brick);
    Box(x - 184, 306, 368, 10, cream);
    Box(x - 182, 300, 364, 6, blue);
    for (int i = -5; i <= 5; i++) {
        float dx = x + i * 31;
        for (int row = 0; row < 2; row++) {
            float y = 346 + row * 54;
            DrawCircleV((Vector2){dx, y}, 11, cream);
            Box(dx - 11, y, 22, 29, cream);
            DrawCircleV((Vector2){dx, y}, 8, blue);
            Box(dx - 8, y, 16, 26, blue);
            Box(dx - 1, y - 8, 2, 34, sky);
        }
    }
    Box(x - 52, 246, 104, 196, brick);
    for (int i = -1; i <= 1; i += 2) Box(x + i * 46 - 5, 246, 10, 196, cream);
    Box(x - 2, 150, 4, 70, ink);
    DrawTriangle((Vector2){x, 150}, (Vector2){x, 179}, (Vector2){x + 57, 163}, red);
    DrawTriangle((Vector2){x, 194}, (Vector2){x - 65, 245}, (Vector2){x + 65, 245}, blue);
    Box(x - 61, 243, 122, 10, cream);
    DrawCircleV((Vector2){x, 291}, 31, blue);
    DrawCircleV((Vector2){x, 291}, 26, cream);
    DrawLineEx((Vector2){x, 291}, (Vector2){x - 13, 283}, 4, ink);
    DrawLineEx((Vector2){x, 291}, (Vector2){x + 11, 277}, 4, ink);
    Box(x - 54, 329, 108, 8, cream);
    DrawCircleV((Vector2){x, 385}, 32, cream);
    Box(x - 32, 385, 64, 55, cream);
    DrawCircleV((Vector2){x, 385}, 26, ink);
    Box(x - 26, 385, 52, 55, ink);
}

// 以透視跑道連接遠景與畫面底端，寬螢幕兩側補上樹列。
static void CampusBackdrop(float halfWidth, float bottom)
{
    Color grass = {113, 202, 101, 255};
    Color leaves = {36, 155, 112, 255};
    for (int side = -1; side <= 1; side += 2) {
        float x = side * fminf(410, halfWidth * 0.73f);
        for (int i = 0; i < 3; i++) {
            float cx = x + side * (i * 220 - 65);
            float cy = 111 + i * 49 + side * 22;
            DrawCircleV((Vector2){cx, cy}, 43, WHITE);
            DrawCircleV((Vector2){cx - 45, cy + 13}, 29, WHITE);
            DrawRectangleRounded((Rectangle){cx - 97, cy + 12, 197, 33}, 1, 12, WHITE);
        }
        ClockTower(x);
    }
    Box(-halfWidth, 436, halfWidth * 2, bottom - 436, grass);
    for (int side = -1; side <= 1; side += 2) {
        for (float dx = 250; dx < halfWidth + 400; dx += 300) {
            float x = side * dx;
            DrawEllipse((int)x, 457, 80, 11, leaves);
            Box(x - 8, 356, 16, 100, (Color){129, 73, 57, 255});
            DrawCircleV((Vector2){x, 357}, 60, leaves);
            DrawCircleV((Vector2){x - 15, 331}, 50, grass);
            DrawCircleV((Vector2){x - 25, 310}, 28, (Color){166, 225, 99, 255});
        }
    }
    Color track = {228, 86, 65, 255};
    float end = 95 + (bottom - 412) * 1.62f;
    DrawTriangle((Vector2){-95, 412}, (Vector2){-end, bottom}, (Vector2){end, bottom}, track);
    DrawTriangle((Vector2){-95, 412}, (Vector2){end, bottom}, (Vector2){95, 412}, track);
    for (int i = -3; i <= 3; i += 2) {
        float x = end * i / 3;
        DrawTriangle((Vector2){95.0f * i / 3, 412}, (Vector2){x - 8, bottom},
                     (Vector2){x + 8, bottom}, cream);
    }
    for (int i = -15; i < 15; i++) {
        for (int j = 0; j < 2; j++) {
            Box(i * 34, 669 + j * 16, 34, 16, (i + j) % 2 ? cream : red);
        }
    }
}

// 自製斜體運動字標：以折線描述字骨，再分層描邊。
static void Wordmark(void)
{
    const char *paths[] = {
        "06004043031346", "00064640", "06004640", "06004640", "2026",
        "06004640", "400006464323", "0600234046", "060040464303", "06004640"
    };
    for (int layer = 0; layer < 3; layer++) {
        float width = layer == 0 ? 27 : layer == 1 ? 23 : 12;
        Color color = layer == 0 ? red : layer == 1 ? ink : gold;
        for (int i = 0; i < 10; i++) {
            const char *p = paths[i];
            Vector2 prev = {0};
            for (int k = 0; p[k]; k += 2) {
                float row = p[k + 1] - '0';
                float spacing = (i >= 4 ? -10 : 0) + (i >= 5 ? -10 : 0) + (i >= 7 ? 19 : 0);
                Vector2 pt = {-221 + i * 45 + spacing + (p[k] - '0') * 7 + (6 - row) * 1.7f,
                              111 + row * 9 - i * 1.4f + (layer == 0 ? 7 : 0)};
                if (k) DrawLineEx(prev, pt, width, color);
                DrawCircleV(pt, width / 2, color);
                prev = pt;
            }
        }
    }
}

static void DrawMenu(void)
{
    if (page == ROOT) {
        Card((Rectangle){-115, 35, 230, 74}, red);
        Label("NTNU", 0, 67, 46, 152, WHITE);
        for (int side = -1; side <= 1; side += 2) {
            Star(side * 92, 68, 14, gold);
            for (int i = 0; i < 3; i++) {
                Box(side == 1 ? 114 : -192 + i * 15, 48 + i * 12, 78 - i * 15, 7, cream);
            }
        }
        Wordmark();
        Card((Rectangle){-138, 192, 276, 43}, red);
        Label(Text(TITLE), 0, 213, 26, 240, WHITE);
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
        float x = left + 84 + 144 * i;
        Card((Rectangle){x - 67, top + 16, 134, 76}, ink);
        DrawRectangleRounded((Rectangle){x - 63, top + 20, 126, 30}, 0.8f, 8, blue);
        Badge(labels[i], x - 46, top + 35);
        Label(Text(labels[i]), x + 15, top + 35, 16, 86, WHITE);
        Label(TextFormat("%d", values[i]), x, top + 70, 30, 118, i == 1 ? gold : cream);
    }
    Card((Rectangle){left + 17, top + 110, 70, 84}, Fade(ink, 0.78f));
    DrawRectangleRoundedLinesEx((Rectangle){left + 27, top + 118, 50, 46}, 0.5f, 8, 2, Fade(WHITE, 0.6f));
    Label("+", left + 52, top + 140, 30, 32, Fade(WHITE, 0.7f));
    Label(Text(ITEM), left + 52, top + 179, 16, 60, WHITE);
}

static void Panel(Caption title)
{
    Card((Rectangle){-225, 94, 450, 532}, cream);
    DrawRectangleRounded((Rectangle){-219, 100, 438, 520}, 0.4f, 12, ink);
    Card((Rectangle){-195, 80, 390, 84}, red);
    Label(Text(title), 0, 125, 46, 292, ink);
    Label(Text(title), 0, 121, 46, 292, WHITE);
    for (int side = -1; side <= 1; side += 2) Star(164 * side, 122, 16, gold);
}

static void DrawResults(void)
{
    if (stats.newRecord) {
        Color confetti[] = {gold, WHITE, sky, red};
        float t = (float)GetTime();
        for (int i = 0; i < 60; i++) {
            float x = (i % 2 ? 1 : -1) * (234 + i * 71 % 307 + 13 * sinf(t + i));
            float y = fmodf(i * 113 + 67 * t, 780) - 30;
            DrawRectanglePro((Rectangle){x, y, 8, 19}, (Vector2){4, 9}, 110 * t + i * 31, confetti[i % 4]);
        }
    }
    Panel(OVER);
    if (stats.newRecord) {
        float pulse = sinf((float)GetTime() * 5);
        Label(Text(NEW_BEST), 0, 208, 30 + 2 * pulse, 275, gold);
        for (int i = -1; i <= 1; i += 2) Star(i * 155, 206, 14 + 3 * pulse, gold);
    }
    Caption labels[] = {SCORE, COINS, BEST};
    int values[] = {stats.score, stats.coins, stats.best};
    for (int i = 0; i < 3; i++) {
        float y = (stats.newRecord ? 269 : 237) + i * 62;
        DrawRectangleRounded((Rectangle){-187, y - 26, 374, 52}, 0.46f, 8, blue);
        Badge(labels[i], -158, y);
        Label(Text(labels[i]), -59, y, 22, 143, cream);
        Label(TextFormat("%d", values[i]), 100, y, 29, 150, gold);
    }
}

void DrawUI(const Game *game)
{
    int w = GetScreenWidth(), h = GetScreenHeight();
    if (game->state == GAME_MENU) {
        DrawRectangleGradientV(0, 0, w, h, sky, cream);
    } else if (game->state != GAME_RUNNING) {
        DrawRectangle(0, 0, w, h, Fade(ink, 0.55f));
    }
    Camera2D camera = Layout();
    Vector2 edge = GetScreenToWorld2D((Vector2){0, 0}, camera);
    BeginMode2D(camera);
    switch (game->state) {
        case GAME_MENU:
            CampusBackdrop(-edge.x, 720 - edge.y);
            DrawMenu();
            break;
        case GAME_RUNNING: DrawHUD(edge.x, edge.y); break;
        case GAME_PAUSED:
            Panel(PAUSED);
            Box(-165, 432, 330, 2, blue);
            DrawVolume(475);
            break;
        case GAME_OVER: DrawResults(); break;
    }
    Button buttons[BUTTON_COUNT];
    int count = Buttons(game->state, -edge.x, edge.y, buttons);
    for (int i = 0; i < count; i++) DrawButton(buttons[i]);
    EndMode2D();
}
