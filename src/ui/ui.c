#include "ui.h"
#include "rlgl.h"
#include <math.h>
#include <stddef.h>

static const Color ink = {21, 44, 82, 255};
static const Color red = {207, 33, 63, 255};
static const Color gold = {255, 205, 48, 255};
static const Color cream = {255, 249, 228, 255};
static const Color sky = {34, 162, 240, 255};
static const Color blue = {39, 76, 128, 255};
static const Color amber = {232, 133, 25, 255};

typedef enum { ROOT, HELP, RECORDS, SETTINGS, CREDITS } Page;
typedef enum {
    NONE, START, HELP_PAGE, BEST_PAGE, SETTINGS_PAGE, TEAM_PAGE, QUIT, BACK,
    PAUSE, RESUME, RESTART, HOME, MUSIC_DOWN, MUSIC_UP, FX_DOWN, FX_UP,
    MUTE, RELOAD_BGM, BUTTON_COUNT
} ButtonId;

typedef struct {
    ButtonId id;
    Rectangle box;
    const char *label;
    Color color;
} Button;

static Page page;
static UIStats stats;
static UIVolume volume = {70, 80, false};
static Font chinese;
enum { GROUPS = 8 };
static const float period = 10.0f, fadeTime = 1.5f, manualFade = 0.45f;
typedef struct {
    Texture2D left, right;
} CampusPair;
typedef struct {
    float weight, zoom;
} ViewLayer;
typedef struct {
    ViewLayer layers[GROUPS];
} GalleryFrame;
typedef struct {
    CampusPair pairs[GROUPS];
    Shader blend;
    int rightLocation, viewLocation;
    int current;
    double elapsed;
    bool manual;
    GalleryFrame outgoing;
} Gallery;
static Gallery gallery = {.current = -1};
static ButtonId pressed;
static float hover[BUTTON_COUNT];
static float push[BUTTON_COUNT];
static GameState previous;
static UIAction pending;
static float countdown, goTime, transition;
static float pulse[2], recordTime, itemFraction;
static int bestBeforeRun;
static UIStats finalStats;
static float resultTime;
static RenderTexture2D resultPanel;
enum { PANEL_WIDTH = 480, PANEL_HEIGHT = 576 };

// 原創合成音：首頁用木琴分解和弦，跑酷改用切分旋律與低鼓。
enum { RATE = 24000 };
typedef enum {
    CLICK, TICK, GO_SOUND, JUMP, SLIDE, COIN, PICKUP, HIT, FINISH, FANFARE, SOUND_COUNT
} Cue;
static Sound sounds[SOUND_COUNT];
static AudioStream tracks[2];
static bool ownDevice;
static int activeTrack = -1;

// 保留壓縮音檔供 raylib 串流解碼，避免 Windows 鎖住檔案而無法替換。
typedef struct {
    Music music;
    unsigned char *data;
} Song;
enum { MENU_SONG, RUN_SONG, THEME_SONG, SONG_COUNT };
static Song songs[SONG_COUNT];
static bool pausedMusic;

static Music TrackMusic(int scene)
{
    if (IsMusicValid(songs[scene].music)) return songs[scene].music;
    return songs[THEME_SONG].music;
}

static void FreeSongs(void)
{
    for (int i = 0; i < SONG_COUNT; i++) {
        if (IsMusicValid(songs[i].music)) UnloadMusicStream(songs[i].music);
        if (songs[i].data) UnloadFileData(songs[i].data);
        songs[i] = (Song){0};
    }
}

static void LoadSongs(void)
{
    static const char *names[] = {"menu", "run", "theme"};
    static const char *formats[] = {".ogg", ".mp3", ".wav"};
    if (!IsAudioDeviceReady()) return;
    for (int i = 0; i < SONG_COUNT; i++) {
        if (i == THEME_SONG && songs[MENU_SONG].data && songs[RUN_SONG].data) break;
        for (int j = 0; j < 3; j++) {
            const char *path = TextFormat("assets/audio/%s%s", names[i], formats[j]);
            if (!FileExists(path)) continue;
            int size = 0;
            unsigned char *data = LoadFileData(path, &size);
            if (!data) continue;
            Music music = LoadMusicStreamFromMemory(formats[j], data, size);
            if (IsMusicValid(music) && music.frameCount > 0) {
                music.looping = true;
                songs[i] = (Song){music, data};
                break;
            }
            if (IsMusicValid(music)) UnloadMusicStream(music);
            UnloadFileData(data);
        }
    }
}

static void FillTrack(void *buffer, unsigned int frames, int run)
{
    static const int notes[2][32] = {
        {523,659,784,988,880,784,659,0, 440,523,659,784,659,523,494,0,
         349,440,523,659,784,659,523,440, 392,494,587,784,880,784,587,494},
        {784,0,659,784,1047,0,988,784, 880,659,0,523,659,784,880,0,
         1047,880,784,0,880,784,659,523, 587,0,784,880,988,784,587,0}
    };
    static const int bass[] = {131, 110, 87, 98};
    static int cursor[2];
    int step = run ? 5000 : 7500;
    float *out = buffer;
    for (unsigned int i = 0; i < frames; i++) {
        int pos = cursor[run];
        int beat = pos / step;
        float u = (float)(pos % step) / step;
        float t = 2 * PI * (pos % step) / RATE;
        float a = t * notes[run][beat];
        float env = fminf(1, 60 * u) * (1 - u);
        float lead = sinf(a) + 0.23f * sinf(2 * a);
        float low = sinf(t * bass[beat / 8]);
        float kick = run && beat % 2 == 0 ? sinf(t * (125 - 55 * u)) * (1 - u) : 0;
        out[i] = env * (0.14f * lead * (1 - u) + 0.09f * low + 0.16f * kick);
        cursor[run] = (pos + 1) % (32 * step);
    }
}

static void MenuMusic(void *out, unsigned int n) { FillTrack(out, n, 0); }
static void RunMusic(void *out, unsigned int n) { FillTrack(out, n, 1); }

static Sound MakeSound(Cue cue)
{
    // 起音頻率、每段滑音幅度、每段毫秒數。
    static const struct { int note[6], sweep, ms; } motif[SOUND_COUNT] = {
        {{800}, 350, 65}, {{660}, 0, 145}, {{880, 1320}, 0, 160},
        {{340}, 740, 250}, {{740}, -620, 330}, {{988, 1480}, 0, 90},
        {{523, 659, 784, 1047}, 0, 95}, {{165}, -115, 260},
        {{523, 440, 392, 262}, -35, 180}, {{523, 659, 784, 1047, 1320, 1568}, 0, 155}
    };
    static short pcm[RATE];
    int n = 0, length = RATE * motif[cue].ms / 1000;
    for (int k = 0; k < 6 && motif[cue].note[k]; k++) {
        for (int i = 0; i < length && n < RATE; i++) {
            float u = (float)i / length;
            float a = 2 * PI * i / RATE * (motif[cue].note[k] + motif[cue].sweep * u / 2);
            float tone = sinf(a) + 0.25f * sinf(2 * a);
            if (cue == HIT || cue == SLIDE) tone += 0.5f * sinf(7 * a + 8 * sinf(13 * a));
            pcm[n++] = (short)(11500 * tone * fminf(1, 50 * u) * (1 - u));
        }
    }
    return LoadSoundFromWave((Wave){n, RATE, 16, 1, pcm});
}

static void ApplyVolume(void)
{
    float music = volume.muted ? 0 : volume.music / 100.0f;
    float fx = volume.muted ? 0 : volume.effects / 100.0f;
    for (int i = 0; i < 2; i++)
        if (IsAudioStreamValid(tracks[i])) SetAudioStreamVolume(tracks[i], music);
    for (int i = 0; i < SONG_COUNT; i++)
        if (IsMusicValid(songs[i].music)) SetMusicVolume(songs[i].music, music);
    for (int i = 0; i < SOUND_COUNT; i++)
        if (IsSoundValid(sounds[i])) SetSoundVolume(sounds[i], fx);
}

static void PlayCue(Cue cue)
{
    if (!volume.muted && volume.effects && IsSoundValid(sounds[cue])) PlaySound(sounds[cue]);
}

void NotifyUI(UIEvent event)
{
    switch (event) {
        case UI_JUMP: PlayCue(JUMP); break;
        case UI_SLIDE: PlayCue(SLIDE); break;
        case UI_PICKUP: PlayCue(PICKUP); break;
        case UI_HIT: PlayCue(HIT); break;
    }
}

static void StopTrack(void)
{
    if (activeTrack < 0) return;
    Music song = TrackMusic(activeTrack);
    if (IsMusicValid(song)) StopMusicStream(song);
    else if (IsAudioStreamValid(tracks[activeTrack])) StopAudioStream(tracks[activeTrack]);
    activeTrack = -1;
    pausedMusic = false;
}

static void SwitchTrack(GameState state)
{
    if (state == GAME_PAUSED && activeTrack == RUN_SONG) {
        if (!pausedMusic) {
            Music song = TrackMusic(RUN_SONG);
            if (IsMusicValid(song)) PauseMusicStream(song);
            else if (IsAudioStreamValid(tracks[RUN_SONG])) PauseAudioStream(tracks[RUN_SONG]);
            pausedMusic = true;
        }
        return;
    }
    int next = state == GAME_MENU ? MENU_SONG : state == GAME_RUNNING ? RUN_SONG : -1;
    if (next != activeTrack) StopTrack();
    if (next < 0) return;
    Music song = TrackMusic(next);
    if (pausedMusic) {
        if (IsMusicValid(song)) ResumeMusicStream(song);
        else if (IsAudioStreamValid(tracks[next])) ResumeAudioStream(tracks[next]);
        pausedMusic = false;
    } else if (activeTrack < 0) {
        activeTrack = next;
        if (IsMusicValid(song)) PlayMusicStream(song);
        else if (IsAudioStreamValid(tracks[next])) PlayAudioStream(tracks[next]);
    }
    if (IsMusicValid(song)) UpdateMusicStream(song);
}

// 僅載入介面用字；缺字或載入失敗時整套切回英文。
static const char *zh[] = {
    "師大跑酷", "開始遊戲", "操作說明", "最高紀錄", "設定", "離開遊戲",
    "返回", "暫停", "繼續遊戲", "重新開始", "返回首頁", "再玩一次",
    "遊戲結束", "分數", "金幣", "道具", "音樂", "音效", "新紀錄！",
    "避開障礙物，沿途收集金幣", "A/D 換道、W 或空白鍵跳躍、S 滑行",
    "右上角按鈕或 P 鍵可暫停", "M 靜音 / Esc 離開遊戲", "靜音", "解除靜音",
    "製作團隊", "隊長｜介面、音樂與音效", "角色組｜跑者與動作動畫",
    "校園組｜師大地景與跑道", "玩法組｜計分、碰撞與道具", "字型：粉圓",
    "重載配樂 F5", "首頁", "跑酷", "內建", "專屬", "共用", "師大校園風景"
};
static const char *en[] = {
    "CAMPUS DASH", "START RUN", "HOW TO PLAY", "BEST SCORE", "SETTINGS", "EXIT",
    "BACK", "PAUSED", "RESUME", "RESTART", "MAIN MENU", "PLAY AGAIN",
    "GAME OVER", "SCORE", "COINS", "ITEM", "MUSIC", "SFX", "NEW RECORD!",
    "Dodge obstacles and collect coins.",
    "A/D: move, W/Space: jump, S: slide",
    "Click pause or press P to pause.", "M to mute / Esc to exit", "MUTE", "UNMUTE",
    "CREDITS", "Lead / UI, music and sound", "Player / Runner and animation",
    "Campus / NTNU scenery and track", "Gameplay / Score, collisions and items", "Font: jf open huninn",
    "RELOAD F5", "Menu", "Run", "Built-in", "Custom", "Shared", "NTNU Campus"
};
typedef enum {
    TITLE, PLAY, GUIDE, BEST, OPTIONS, EXIT_GAME, RETURN_PAGE, PAUSED,
    CONTINUE_RUN, RESET_RUN, MENU, AGAIN, OVER, SCORE, COINS, ITEM,
    MUSIC, EFFECTS, NEW_BEST, GOAL, MOVES, PAUSE_HINT, EXIT_HINT, SILENCE, UNMUTE,
    TEAM, LEAD_ROLE, PLAYER_ROLE, CAMPUS_ROLE, GAMEPLAY_ROLE, TYPEFACE,
    RELOAD_LABEL, MENU_LABEL, RUN_LABEL, BUILTIN, CUSTOM, SHARED, SCENERY, CAPTION_COUNT
} Caption;

static const char *Text(Caption id)
{
    return chinese.texture.id ? zh[id] : en[id];
}

static bool HasScenery(int index)
{
    CampusPair pair = gallery.pairs[index];
    return pair.left.id || pair.right.id;
}

static int NextGroup(int index)
{
    for (int i = 0; i < GROUPS; i++) {
        index = (index + 1) % GROUPS;
        if (HasScenery(index)) return index;
    }
    return -1;
}

static Texture2D LoadScenery(int number)
{
    const char *path = TextFormat("assets/ui/backgrounds/campus_%02d.png", number);
    if (!FileExists(path)) return (Texture2D){0};
    Texture2D image = LoadTexture(path);
    if (!IsTextureValid(image)) {
        if (image.id) UnloadTexture(image);
        return (Texture2D){0};
    }
    SetTextureFilter(image, TEXTURE_FILTER_BILINEAR);
    SetTextureWrap(image, TEXTURE_WRAP_CLAMP);
    return image;
}

static void LoadGallery(void)
{
    int loaded = 0;
    for (int i = 0; i < GROUPS; i++) {
        CampusPair *pair = &gallery.pairs[i];
        pair->left = LoadScenery(2 * i + 1);
        pair->right = LoadScenery(2 * i + 2);
        loaded += (pair->left.id != 0) + (pair->right.id != 0);
    }
    TraceLog(LOG_INFO, "UI: Loaded %d/%d campus images", loaded, GROUPS * 2);
    gallery.current = NextGroup(-1);
    if (!loaded) return;
    gallery.blend = LoadShader(NULL, "assets/ui/campus_blend.fs");
    gallery.rightLocation = GetShaderLocation(gallery.blend, "rightImage");
    gallery.viewLocation = GetShaderLocation(gallery.blend, "view");
}

void UnloadUI(void)
{
    if (resultPanel.id) UnloadRenderTexture(resultPanel);
    resultPanel = (RenderTexture2D){0};
    for (int i = 0; i < GROUPS; i++) {
        CampusPair pair = gallery.pairs[i];
        if (pair.left.id) UnloadTexture(pair.left);
        if (pair.right.id) UnloadTexture(pair.right);
    }
    if (gallery.blend.id) UnloadShader(gallery.blend);
    gallery = (Gallery){.current = -1};
    StopTrack();
    FreeSongs();
    for (int i = 0; i < 2; i++) {
        if (IsAudioStreamValid(tracks[i])) UnloadAudioStream(tracks[i]);
        tracks[i] = (AudioStream){0};
    }
    for (int i = 0; i < SOUND_COUNT; i++) {
        if (IsSoundValid(sounds[i])) UnloadSound(sounds[i]);
        sounds[i] = (Sound){0};
    }
    if (ownDevice) CloseAudioDevice();
    ownDevice = false;
    activeTrack = -1;
    if (chinese.texture.id) UnloadFont(chinese);
    chinese = (Font){0};
}

void InitUI(void)
{
    UnloadUI();
    LoadGallery();
    if (!IsAudioDeviceReady()) {
        InitAudioDevice();
        ownDevice = IsAudioDeviceReady();
    }
    if (IsAudioDeviceReady()) {
        for (int i = 0; i < SOUND_COUNT; i++) sounds[i] = MakeSound((Cue)i);
        for (int i = 0; i < 2; i++) {
            tracks[i] = LoadAudioStream(RATE, 32, 1);
            if (IsAudioStreamValid(tracks[i]))
                SetAudioStreamCallback(tracks[i], i ? RunMusic : MenuMusic);
        }
        LoadSongs();
        ApplyVolume();
    }
    previous = GAME_MENU;
    pending = UI_NONE;
    countdown = goTime = transition = resultTime = 0;
    pulse[0] = pulse[1] = recordTime = itemFraction = 0;
    page = ROOT;
    pressed = NONE;
    stats = (UIStats){0};
    finalStats = (UIStats){0};
    bestBeforeRun = -1;
    for (int i = 0; i < BUTTON_COUNT; i++) hover[i] = push[i] = 0;

    const char *path = "assets/ui/TraditionalChinese.ttf";
    if (!FileExists(path)) return;
    int chars[384];
    int count = 0;
    for (int c = 32; c <= 126; c++) chars[count++] = c;
    for (int i = 0; i < CAPTION_COUNT; i++) {
        const char *s = zh[i];
        while (*s) {
            int bytes;
            int code = GetCodepointNext(s, &bytes);
            s += bytes;
            int j = 0;
            while (j < count && chars[j] != code) j++;
            if (j == count) {
                if (count == 384) return;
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
    GenTextureMipmaps(&font.texture);
    SetTextureFilter(font.texture, TEXTURE_FILTER_TRILINEAR);
    chinese = font;
}

void SetUIStats(UIStats value)
{
    // 倒數與結算期間，玩法可能仍在傳送上一局的快照。
    if (pending != UI_NONE || previous == GAME_OVER) return;
    if (previous == GAME_MENU || bestBeforeRun < 0 || (value.score == 0 && !value.newRecord))
        bestBeforeRun = value.best;
    // 玩法可能已把 best 更新為本局分數，須用開局時的紀錄排除平手。
    value.newRecord = value.newRecord && value.score > bestBeforeRun;
    if (value.score > stats.score && pulse[0] <= 0) pulse[0] = 0.32f;
    if (value.coins > stats.coins) {
        pulse[1] = 0.32f;
        PlayCue(COIN);
    }
    if (value.newRecord && !stats.newRecord) recordTime = 2;
    stats = value;
}

void SetUIItemTime(float remaining, float duration)
{
    itemFraction = duration > 0 ? fminf(1, fmaxf(0, remaining / duration)) : 0;
}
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

static float Smooth(float t)
{
    t = fmaxf(0, fminf(1, t));
    return t * t * (3 - 2 * t);
}

static float ResultFade(void)
{
    return Smooth(resultTime / 0.34f);
}

// 面板以畫面中心縮放，按鈕的滑鼠座標也套用相同變換。
static Camera2D MenuCamera(Camera2D camera, GameState state)
{
    if (state == GAME_OVER) {
        camera.offset.y += 360 * camera.zoom;
        camera.target.y = 360;
        camera.zoom *= 0.94f + 0.06f * ResultFade();
    } else if (state != GAME_RUNNING) {
        camera.offset.y += 32 * transition * transition * camera.zoom;
    }
    return camera;
}

static Vector2 DotPosition(int index, Vector2 edge)
{
    // 窄視窗向右讓出景點文字的空間，座標與滑鼠判定共用。
    float center = fmaxf(0, edge.x + 340);
    return (Vector2){center + (index - (GROUPS - 1) / 2.0f) * 26, 720 - edge.y - 28};
}

static float AutoFade(void)
{
    return Smooth(((float)gallery.elapsed - (period - fadeTime)) / fadeTime);
}

// 只記錄各組的比重與縮放，連續切換也能從當前混合畫面接續，不必擷取螢幕。
static GalleryFrame CurrentFrame(void)
{
    GalleryFrame frame = {0};
    float zoom = 1 + 0.03f * Smooth((float)gallery.elapsed / period);
    if (gallery.manual) frame = gallery.outgoing;
    else frame.layers[gallery.current] = (ViewLayer){1, zoom};

    float mix = gallery.manual ? Smooth((float)gallery.elapsed / manualFade) : AutoFade();
    if (mix == 0) return frame;
    for (int i = 0; i < GROUPS; i++) frame.layers[i].weight *= 1 - mix;
    int target = gallery.manual ? gallery.current : NextGroup(gallery.current);
    ViewLayer *incoming = &frame.layers[target];
    // 點回尚未淡出的組別時，同時平滑還原取景比例。
    float targetZoom = gallery.manual ? zoom : 1;
    incoming->weight += mix;
    incoming->zoom += (targetZoom - incoming->zoom) * (mix / incoming->weight);
    return frame;
}

static void UpdateGallery(float dt, Camera2D camera, Vector2 edge)
{
    int target = IsKeyPressed(KEY_F6) ? NextGroup(gallery.current) : -1;
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        Vector2 mouse = GetScreenToWorld2D(GetMousePosition(), camera);
        for (int i = 0; i < GROUPS; i++) {
            if (HasScenery(i) && CheckCollisionPointCircle(mouse, DotPosition(i, edge), 13))
                target = i;
        }
    }
    if (target >= 0) {
        gallery.outgoing = CurrentFrame();
        gallery.manual = true;
        gallery.current = target;
        gallery.elapsed = 0;
        return;
    }
    gallery.elapsed += dt;
    if (gallery.elapsed >= manualFade) gallery.manual = false;
    while (gallery.elapsed >= period) {
        gallery.elapsed -= period;
        gallery.current = NextGroup(gallery.current);
    }
}

static void DrawPair(int index, Rectangle screen, float zoom, float opacity)
{
    // 各圖建築的水平位置（0 為最左、1 為最右）。
    static const Vector2 focus[GROUPS] = {
        {0.19f, 0.51f}, {0.50f, 0.41f}, {0.50f, 0.48f}, {0.48f, 0.60f},
        {0.49f, 0.52f}, {0.50f, 0.46f}, {0.47f, 0.39f}, {0.47f, 0.50f}
    };
    CampusPair pair = gallery.pairs[index];
    Texture2D image = pair.left.id ? pair.left : pair.right;
    Rectangle source = {0, 0, image.width, image.height};
    Color tint = Fade(WHITE, opacity);
    if (pair.left.id && pair.right.id && gallery.rightLocation >= 0 && gallery.viewLocation >= 0) {
        Vector4 view = {screen.width / screen.height, zoom, focus[index].x, focus[index].y};
        BeginShaderMode(gallery.blend);
        SetShaderValue(gallery.blend, gallery.viewLocation, &view, SHADER_UNIFORM_VEC4);
        SetShaderValueTexture(gallery.blend, gallery.rightLocation, pair.right);
        DrawTexturePro(image, source, screen, (Vector2){0}, 0, tint);
        EndShaderMode();
    } else {
        // 缺一張圖片或無法使用著色器時，單張等比例填滿。
        float scale = zoom * fmaxf(screen.width / image.width, screen.height / image.height);
        source.width = screen.width / scale;
        source.height = screen.height / scale;
        source.x = (image.width - source.width) / 2;
        source.y = (image.height - source.height) / 2;
        DrawTexturePro(image, source, screen, (Vector2){0}, 0, tint);
    }
}

static void DrawGallery(Camera2D camera, Vector2 edge)
{
    GalleryFrame frame = CurrentFrame();
    Rectangle screen = {0, 0, GetScreenWidth(), GetScreenHeight()};
    int index = gallery.current;
    float total = 0;
    for (int i = 0; i < GROUPS; i++) {
        ViewLayer layer = frame.layers[i];
        if (layer.weight <= 0) continue;
        if (layer.weight > frame.layers[index].weight) index = i;
        // 底圖不透明，其餘依累計比重疊上，避免淡化時透出底色。
        total += layer.weight;
        DrawPair(i, screen, layer.zoom, layer.weight / total);
    }

    if (page != ROOT) return;
    BeginMode2D(camera);
    Vector2 start = DotPosition(0, edge);
    DrawRectangleRounded((Rectangle){start.x - 16, start.y - 15, 26 * (GROUPS - 1) + 32, 30},
                         1, 10, Fade(ink, 0.60f));
    for (int i = 0; i < GROUPS; i++) {
        bool active = i == gallery.current;
        Color color = active ? gold : Fade(WHITE, HasScenery(i) ? 0.62f : 0.16f);
        DrawCircleV(DotPosition(i, edge), active ? 6 : 4, color);
    }

    CampusPair pair = gallery.pairs[index];
    int number = 2 * index + 1;
    const char *name = pair.left.id && pair.right.id ?
        TextFormat("%s %02d + %02d", Text(SCENERY), number, number + 1) :
        TextFormat("%s %02d", Text(SCENERY), number + !pair.left.id);
    float alpha = fmaxf(0, 2 * frame.layers[index].weight - 1);
    DrawRectangleRounded((Rectangle){edge.x + 14, start.y - 16, 206, 32},
                         1, 10, Fade(ink, 0.68f * alpha));
    Label(name, edge.x + 117, start.y, 18, 184, Fade(WHITE, alpha));
    EndMode2D();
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
        buttons[n++] = (Button){TEAM_PAGE, {-165, 585, 157, 54}, Text(TEAM), cream};
        buttons[n++] = (Button){QUIT, {8, 585, 157, 54}, Text(EXIT_GAME), red};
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
        buttons[n++] = (Button){MUTE, {-149, y + 125, 140, 32},
                                Text(volume.muted ? UNMUTE : SILENCE), volume.muted ? gold : cream};
        buttons[n++] = (Button){RELOAD_BGM, {9, y + 125, 140, 32}, Text(RELOAD_LABEL), cream};
    }
    return n;
}

static void ResetResults(void)
{
    resultTime = recordTime = 0;
    finalStats = (UIStats){0};
    stats = (UIStats){.best = stats.best};
    bestBeforeRun = stats.best;
    hover[RESTART] = push[RESTART] = hover[HOME] = push[HOME] = 0;
    if (IsSoundValid(sounds[FINISH])) StopSound(sounds[FINISH]);
    if (IsSoundValid(sounds[FANFARE])) StopSound(sounds[FANFARE]);
}

static UIAction Activate(ButtonId id)
{
    if (id == NONE) return UI_NONE;
    if (id == MUTE) volume.muted = !volume.muted;
    if (id < MUSIC_DOWN) PlayCue(CLICK);
    switch (id) {
        case START:
        case RESTART:
            ResetResults();
            pending = id == START ? UI_START : UI_RESTART;
            countdown = 3;
            StopTrack();
            PlayCue(TICK);
            break;
        case PAUSE: return UI_PAUSE;
        case RESUME: return UI_RESUME;
        case HOME:
            ResetResults();
            return UI_HOME;
        case QUIT: return UI_QUIT;
        case HELP_PAGE: page = HELP; transition = 1; break;
        case BEST_PAGE: page = RECORDS; transition = 1; break;
        case SETTINGS_PAGE: page = SETTINGS; transition = 1; break;
        case TEAM_PAGE: page = CREDITS; transition = 1; break;
        case BACK: page = ROOT; transition = 1; break;
        case MUSIC_DOWN: if (volume.music > 0) volume.music -= 10; break;
        case MUSIC_UP: if (volume.music < 100) volume.music += 10; break;
        case FX_DOWN: if (volume.effects > 0) volume.effects -= 10; break;
        case FX_UP: if (volume.effects < 100) volume.effects += 10; break;
        case RELOAD_BGM:
            StopTrack();
            FreeSongs();
            LoadSongs();
            break;
        case MUTE:
        case NONE:
        case BUTTON_COUNT: break;
    }
    if (id >= MUSIC_DOWN) {
        ApplyVolume();
        PlayCue(CLICK);
    }
    return UI_NONE;
}

UIAction UpdateUI(const Game *game, float dt)
{
    if (IsKeyPressed(KEY_M)) Activate(MUTE);
    if (IsKeyPressed(KEY_F5)) Activate(RELOAD_BGM);
    if (pending != UI_NONE) {
        float last = countdown;
        countdown = fmaxf(0, countdown - dt);
        if (countdown > 0) {
            if (ceilf(last) != ceilf(countdown)) PlayCue(TICK);
            return UI_NONE;
        }
        UIAction action = pending;
        pending = UI_NONE;
        previous = GAME_RUNNING;
        goTime = 0.7f;
        pulse[0] = pulse[1] = recordTime = itemFraction = 0;
        SwitchTrack(GAME_RUNNING);
        PlayCue(GO_SOUND);
        return action;
    }
    SwitchTrack(game->state);
    transition = fmaxf(0, transition - dt * 4);
    if (game->state != previous) {
        if (previous == GAME_OVER) ResetResults();
        if (game->state == GAME_OVER) {
            resultTime = 0;
            finalStats = stats;
            // 進入結算時只選一種音效；重複的成績快照不會觸發音效。
            PlayCue(finalStats.newRecord ? FANFARE : FINISH);
            if (!resultPanel.id) {
                resultPanel = LoadRenderTexture(PANEL_WIDTH * 2, PANEL_HEIGHT * 2);
                if (IsRenderTextureValid(resultPanel))
                    SetTextureFilter(resultPanel.texture, TEXTURE_FILTER_BILINEAR);
            }
        }
        if (game->state != GAME_RUNNING) transition = 1;
        page = ROOT;
        pressed = NONE;
        previous = game->state;
    }
    if (game->state == GAME_OVER) resultTime += dt;
    if (game->state == GAME_RUNNING) {
        goTime = fmaxf(0, goTime - dt);
        recordTime = fmaxf(0, recordTime - dt);
        for (int i = 0; i < 2; i++) pulse[i] = fmaxf(0, pulse[i] - dt);
    }
    if (IsKeyPressed(KEY_P)) {
        if (game->state == GAME_RUNNING) return UI_PAUSE;
        if (game->state == GAME_PAUSED) return UI_RESUME;
    }
    Camera2D camera = Layout();
    Vector2 edge = GetScreenToWorld2D((Vector2){0, 0}, camera);
    if (game->state == GAME_MENU && page == ROOT && gallery.current >= 0)
        UpdateGallery(dt, camera, edge);
    camera = MenuCamera(camera, game->state);
    Vector2 mouse = GetScreenToWorld2D(GetMousePosition(), camera);
    Button buttons[BUTTON_COUNT];
    int n = Buttons(game->state, -edge.x, edge.y, buttons);
    ButtonId hit = NONE;
    for (int i = 0; i < n; i++) {
        if (CheckCollisionPointRec(mouse, buttons[i].box)) hit = buttons[i].id;
    }
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) pressed = hit;
    for (int i = 1; i < BUTTON_COUNT; i++) {
        float target = hit == (ButtonId)i ? 1 : 0;
        hover[i] += (target - hover[i]) * fminf(1, dt * 14);
        float down = pressed == (ButtonId)i ? 1 : 0;
        push[i] += (down - push[i]) * fminf(1, dt * 28);
    }
    if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) {
        ButtonId click = pressed;
        pressed = NONE;
        if (hit == click) return Activate(click);
    }
    return UI_NONE;
}

static void DrawButton(Button b, bool result)
{
    Rectangle r = b.box;
    float down = push[b.id];
    float hot = hover[b.id];
    if (result) {
        hot = Smooth(hot);
        down = Smooth(down);
        float lift = hot * (1 - down);
        r.y -= 2 * lift;
        DrawRectangleRounded((Rectangle){r.x - 6, r.y + 4, r.width + 12, r.height + 9},
                             0.60f, 12, Fade(b.color, 0.34f * lift));
    }
    float grow = hot * r.width * 0.023f - down * r.width * 0.04f;
    r.x -= grow;
    r.width += 2 * grow;
    r.y += 8 * down - 3 * hot;
    bool danger = b.id == QUIT || b.id == HOME;
    Color rim = danger ? (Color){143, 23, 52, 255} :
                ColorIsEqual(b.color, gold) ? amber : (Color){154, 195, 220, 255};
    float depth = 6 - 5 * down;
    float roundness = b.id == PAUSE ? 1 : 0.56f;
    Rectangle border = {r.x - 3, r.y - 3, r.width + 6, r.height + 6 + depth};
    DrawRectangleRounded(border, roundness, 12, ink);
    DrawRectangleRoundedLinesEx(border, roundness, 12, 3, Fade(WHITE, hot));
    DrawRectangleRounded((Rectangle){r.x, r.y + depth, r.width, r.height}, roundness, 12, rim);
    DrawRectangleRounded(r, roundness, 12, b.color);
    DrawRectangleRounded(r, roundness, 12, Fade(WHITE, hot * 0.22f));
    DrawRectangleRounded(r, roundness, 12, Fade(ink, down * 0.26f));
    DrawRectangleRounded((Rectangle){r.x + 12, r.y + 4, r.width - 24, 4}, 1, 6, Fade(WHITE, 0.56f));
    float x = r.x + r.width / 2, y = r.y + r.height / 2;
    if (b.id == PAUSE) {
        DrawRectangleRounded((Rectangle){x - 12, y - 13, 9, 26}, 0.6f, 6, ink);
        DrawRectangleRounded((Rectangle){x + 3, y - 13, 9, 26}, 0.6f, 6, ink);
    } else {
        Color color = danger ? WHITE : ink;
        bool small = b.id == MUTE || b.id == RELOAD_BGM;
        bool compact = b.id == QUIT || b.id == TEAM_PAGE || small;
        if (r.width > 100 && !compact) {
            float cx = r.x + 32;
            if (result && b.id == RESTART) {
                DrawRing((Vector2){cx, y}, 9, 13, -90, 190 + 30 * hot, 32, color);
                DrawTriangle((Vector2){cx - 2, y - 17}, (Vector2){cx - 2, y - 5},
                             (Vector2){cx + 7, y - 11}, color);
            } else if (result && b.id == HOME) {
                DrawTriangle((Vector2){cx, y - 14}, (Vector2){cx - 15, y - 1},
                             (Vector2){cx + 15, y - 1}, color);
                Box(cx - 10, y - 2, 20, 6, color);
                Box(cx - 10, y + 4, 7, 8, color);
                Box(cx + 3, y + 4, 7, 8, color);
            } else if (b.id == START || b.id == RESUME) {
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
            }
            float tip = r.x + r.width - 27 + 4 * hot;
            DrawLineEx((Vector2){tip - 7, y - 8}, (Vector2){tip + 1, y + 1}, 4, color);
            DrawLineEx((Vector2){tip - 7, y + 8}, (Vector2){tip + 1, y - 1}, 4, color);
        }
        if (b.id == QUIT) {
            DrawRing((Vector2){r.x + 24, y}, 8, 11, -55, 235, 32, WHITE);
            Box(r.x + 22, y - 13, 4, 12, WHITE);
        } else if (b.id == TEAM_PAGE) Star(r.x + 24, y, 13, amber);
        if (compact && !small) {
            Label(b.label, x + 14, y, 23, r.width - 47, color);
        } else Label(b.label, x, y, b.id == START ? 34 : small ? 21 : 26,
                     r.width - (r.width > 100 && !compact ? 105 : 12), color);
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
        Label(Text(TITLE), 0, 213, 32, 240, WHITE);
        return;
    }
    Card((Rectangle){-242, 120, 484, 490}, ink);
    Caption title = page == HELP ? GUIDE : page == RECORDS ? BEST : page == CREDITS ? TEAM : OPTIONS;
    Label(Text(title), 0, 193, 40, 420, gold);
    if (page == HELP) {
        Label(Text(GOAL), 0, 275, 23, 438, cream);
        Label(Text(MOVES), 0, 329, 23, 438, cream);
        Label(Text(PAUSE_HINT), 0, 383, 23, 438, cream);
        Label(Text(EXIT_HINT), 0, 437, 23, 438, cream);
    } else if (page == RECORDS) {
        Label(TextFormat("%d", stats.best), 0, 350, 68, 420, cream);
    } else if (page == CREDITS) {
        Label("NTNU  /  RUNNING MAN", 0, 237, 20, 360, WHITE);
        for (int i = 0; i < 4; i++) {
            float y = 287 + i * 46;
            DrawRectangleRounded((Rectangle){-202, y - 19, 404, 38}, 0.7f, 8, blue);
            Star(-178, y, 10, gold);
            Label(Text(LEAD_ROLE + i), 10, y, 23, 342, cream);
        }
        Label(Text(TYPEFACE), 0, 470, 19, 380, gold);
    } else {
        for (int i = 0; i < 2; i++) {
            Caption source = songs[i].data ? CUSTOM : songs[THEME_SONG].data ? SHARED : BUILTIN;
            float x = i ? 91 : -91;
            DrawRectangleRounded((Rectangle){x - 85, 232, 170, 36}, 0.85f, 8, blue);
            Label(TextFormat("%s: %s", Text(i ? RUN_LABEL : MENU_LABEL), Text(source)),
                  x, 250, 20, 156, source == BUILTIN ? cream : gold);
        }
        DrawVolume(314);
    }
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
        float pop = i < 2 ? sinf(PI * pulse[i] / 0.32f) : 0;
        Label(TextFormat("%d", values[i]), x, top + 70 - 2 * pop, 30 + 8 * pop, 118,
              i == 1 || pop > 0.5f ? gold : cream);
    }
    Card((Rectangle){left + 17, top + 110, 70, 84}, Fade(ink, 0.78f));
    DrawRectangleRoundedLinesEx((Rectangle){left + 27, top + 118, 50, 46}, 0.5f, 8, 2, Fade(WHITE, 0.6f));
    if (itemFraction > 0) {
        Star(left + 52, top + 141, 18, gold);
        Card((Rectangle){left + 96, top + 128, 166, 26}, ink);
        DrawRectangleRounded((Rectangle){left + 101, top + 133, 156 * itemFraction, 16},
                             1, 8, itemFraction < 0.25f ? red : gold);
    } else Label("+", left + 52, top + 140, 30, 32, Fade(WHITE, 0.7f));
    Label(Text(ITEM), left + 52, top + 179, 16, 60, WHITE);
    if (recordTime > 0) {
        Card((Rectangle){-125, top + 213, 250, 50}, red);
        Label(Text(NEW_BEST), 0, top + 238, 28 + 3 * sinf(recordTime * 8), 220, gold);
    }
}

static void Panel(Caption title)
{
    Card((Rectangle){-225, 94, 450, 532}, cream);
    DrawRectangleRounded((Rectangle){-219, 100, 438, 520}, 0.4f, 12, ink);
    Card((Rectangle){-195, 80, 390, 84}, red);
    Label(Text(title), 0, 125, 46, 292, ink);
    Label(Text(title), 0, 121, 46, 292, title == NEW_BEST ? gold : WHITE);
    for (int side = -1; side <= 1; side += 2) {
        if (title == PAUSED) Star(164 * side, 122, 16, gold);
        if (title == OVER) {
            for (int i = 0; i < 3; i++) {
                float x = (150 + i * 5) * side;
                Box(x - 14 + 3 * i, 110 + i * 10, 28 - i * 6, 4, cream);
            }
        }
    }
}

static void DrawConfetti(Vector2 edge)
{
    // 固定種子的位置與速度直接由時間推算，只下落一次。
    const Color colors[] = {gold, cream, sky, red};
    float t = resultTime;
    if (t >= 4) return;
    float alpha = ResultFade() * Smooth((4 - t) / 0.7f);
    for (int i = 0; i < 88; i++) {
        float x = (i % 2 ? 1 : -1) * (227 + (-edge.x - 238) * (i * 71 % 101) / 100
                                      + 14 * sinf(t * 3 + i));
        float y = edge.y + (720 - 2 * edge.y) * ((i * 113 % 101) * 0.009f - 0.6f
                                                 + t * (0.29f + i % 7 * 0.034f));
        DrawRectanglePro((Rectangle){x, y, 8, 19}, (Vector2){4, 9}, 150 * t + i * 31,
                         Fade(colors[i % 4], alpha));
    }
}

static void DrawTrophy(void)
{
    float pulse = sinf(resultTime * 5);
    float cy = 122 + 4 * pulse;
    float cx = -158;
    for (int side = -1; side <= 1; side += 2)
        DrawRing((Vector2){cx + side * 17, cy - 8}, 7, 12, 0, 360, 24, amber);
    Box(cx - 4, cy, 8, 22, amber);
    Box(cx - 17, cy + 18, 34, 6, gold);
    DrawCircleV((Vector2){cx, cy - 5}, 18, gold);
    Box(cx - 18, cy - 21, 36, 16, gold);
    Box(cx - 21, cy - 23, 42, 5, cream);
    Star(cx, cy - 6, 10, amber);
    Star(158, 122, 17 + 3 * pulse, gold);
}

static int ResultNumber(int value)
{
    // 動畫只影響顯示數字，不改動玩法提供的成績。
    float progress = Smooth((resultTime - 0.10f) / 0.60f);
    return (int)round((double)value * progress);
}

static void DrawResultPanel(void)
{
    bool record = finalStats.newRecord;
    Panel(record ? NEW_BEST : OVER);
    if (record) DrawTrophy();

    Label(Text(SCORE), 0, 202, 22, 130, cream);
    for (int side = -1; side <= 1; side += 2)
        Box(92 * side - 21, 201, 42, 3, blue);
    Label(TextFormat("%d", ResultNumber(finalStats.score)), 0, 255, 66, 360, record ? gold : WHITE);

    int values[] = {ResultNumber(finalStats.coins), finalStats.best};
    for (int i = 0; i < 2; i++) {
        float y = 324 + i * 62;
        DrawRectangleRounded((Rectangle){-187, y - 26, 374, 52}, 0.46f, 8, blue);
        if (i == 0) Badge(COINS, -158, y);
        else {
            for (int j = 0; j < 3; j++)
                Box(-170 + 9 * j, y + 2 - 7 * j, 6, 10 + 7 * j, gold);
        }
        Label(Text(i == 0 ? COINS : BEST), -59, y, 22, 143, cream);
        Label(TextFormat("%d", values[i]), 100, y, 29, 150, gold);
    }
    Button buttons[BUTTON_COUNT];
    int count = Buttons(GAME_OVER, 0, 0, buttons);
    for (int i = 0; i < count; i++) DrawButton(buttons[i], true);
}

static void DrawResults(Camera2D camera, Vector2 edge)
{
    float fade = ResultFade();
    if (fade <= 0) return;
    DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), Fade(ink, 0.60f * fade));
    if (finalStats.newRecord) {
        BeginMode2D(camera);
        DrawConfetti(edge);
        EndMode2D();
    }
    // 先把面板、文字和按鈕合成同一層，淡入時不會透出彼此的底色。
    bool buffered = fade < 1 && IsRenderTextureValid(resultPanel);
    if (buffered) {
        BeginTextureMode(resultPanel);
        ClearBackground(BLANK);
        // 半透明高亮疊在不透明按鈕上時，保留按鈕原有的不透明度。
        rlSetBlendFactorsSeparate(RL_SRC_ALPHA, RL_ONE_MINUS_SRC_ALPHA, RL_ONE,
                                  RL_ONE_MINUS_SRC_ALPHA, RL_FUNC_ADD, RL_FUNC_ADD);
        BeginBlendMode(BLEND_CUSTOM_SEPARATE);
        BeginMode2D((Camera2D){{PANEL_WIDTH, PANEL_HEIGHT}, {0, 360}, 0, 2});
        DrawResultPanel();
        EndMode2D();
        EndBlendMode();
        EndTextureMode();
    }
    BeginMode2D(MenuCamera(camera, GAME_OVER));
    if (buffered) {
        Rectangle src = {0, 0, resultPanel.texture.width, -resultPanel.texture.height};
        Rectangle dst = {-PANEL_WIDTH / 2, 360 - PANEL_HEIGHT / 2, PANEL_WIDTH, PANEL_HEIGHT};
        BeginBlendMode(BLEND_ALPHA_PREMULTIPLY);
        DrawTexturePro(resultPanel.texture, src, dst, (Vector2){0}, 0, ColorLerp(BLANK, WHITE, fade));
        EndBlendMode();
    } else DrawResultPanel();
    EndMode2D();
}

void DrawUI(const Game *game)
{
    int w = GetScreenWidth(), h = GetScreenHeight();
    if (w <= 0 || h <= 0) return;
    Camera2D camera = Layout();
    Vector2 edge = GetScreenToWorld2D((Vector2){0, 0}, camera);
    if (pending != UI_NONE) {
        DrawRectangle(0, 0, w, h, Fade(ink, 0.32f));
    } else if (game->state == GAME_OVER) {
        DrawResults(camera, edge);
        return;
    } else if (game->state == GAME_MENU) {
        if (gallery.current >= 0) DrawGallery(camera, edge);
        else DrawRectangleGradientV(0, 0, w, h, sky, cream);
    } else if (game->state != GAME_RUNNING) {
        DrawRectangle(0, 0, w, h, Fade(ink, 0.55f));
    }
    BeginMode2D(camera);
    if (pending != UI_NONE || (game->state == GAME_RUNNING && goTime > 0)) {
        bool go = pending == UI_NONE;
        float phase = go ? 1 - goTime / 0.7f : ceilf(countdown) - countdown;
        float radius = 87 + 16 * sinf(PI * phase);
        const char *word = go ? "GO!" : TextFormat("%d", (int)ceilf(countdown));
        DrawCircleV((Vector2){0, 306}, radius + 7, ink);
        DrawCircleV((Vector2){0, 300}, radius, go ? gold : red);
        DrawRing((Vector2){0, 300}, radius - 9, radius - 4, -90, 270 - 360 * phase, 90, cream);
        Label(word, 0, 300, radius * 1.18f, radius * 1.65f, go ? ink : WHITE);
        if (!go) {
            EndMode2D();
            return;
        }
    }
    if (game->state == GAME_MENU && gallery.current < 0) CampusBackdrop(-edge.x, 720 - edge.y);
    if (game->state != GAME_RUNNING) {
        EndMode2D();
        camera = MenuCamera(camera, game->state);
        BeginMode2D(camera);
    }
    switch (game->state) {
        case GAME_MENU:
            DrawMenu();
            break;
        case GAME_RUNNING: DrawHUD(edge.x, edge.y); break;
        case GAME_PAUSED:
            Panel(PAUSED);
            Box(-165, 432, 330, 2, blue);
            DrawVolume(475);
            break;
        case GAME_OVER: break;
    }
    Button buttons[BUTTON_COUNT];
    int count = Buttons(game->state, -edge.x, edge.y, buttons);
    for (int i = 0; i < count; i++) DrawButton(buttons[i], false);
    EndMode2D();
}
