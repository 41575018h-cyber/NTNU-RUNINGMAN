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
    PAUSE, RESUME, RESTART, HOME, CONTROLS_TAB, ITEMS_TAB,
    MUTE, RELOAD_BGM, BUTTON_COUNT
} ButtonId;

typedef struct {
    ButtonId id;
    Rectangle box;
    const char *label;
    Color color;
} Button;

static Page page;
static bool itemsTab;
static int dragging = -1, hotSlider = -1;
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
static float pulse[2], recordTime, coinCooldown;
static Texture2D itemAtlas;
typedef struct {
    float pop, fade;
    bool broken;
} ItemAnimation;
typedef struct {
    GameplayItemStats stats;
    ItemAnimation slots[ITEM_TYPE_COUNT];
    GameplayItemType notices[GAMEPLAY_MAX_ITEMS];
    int head, count;
    float noticeTime, prizeTime, phase;
} ItemDisplay;
static ItemDisplay hud;
static const float noticeLength = 1.35f, fadeLength = 0.34f;
static int bestBeforeRun;
static UIStats finalStats;
static float resultTime;
static RenderTexture2D resultPanel;
enum { PANEL_WIDTH = 480, PANEL_HEIGHT = 576 };

// 原創合成音：首頁用木琴分解和弦，跑酷改用切分旋律與低鼓。
enum { RATE = 24000 };
typedef enum {
    CLICK, TICK, GO_SOUND, JUMP, SLIDE, COIN, PICKUP, HIT, FINISH, FANFARE,
    PROTECT, PULL, DASH, SUCCESS, SHIELD, REWARD, BREAK_SHIELD, SOUND_COUNT
} Cue;
static Sound sounds[SOUND_COUNT];
static AudioStream tracks[2];
static AudioStream wind;
// 音樂與風聲共用衝刺強度，玩家設定值獨立保留。
static const float duckLevel = 0.40f, duckIn = 0.30f, duckOut = 0.60f, windGain = 0.58f;
static float boostMix;
static bool windPlaying;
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

// 不使用遊戲亂數。兩級低通消除嘶聲，扣掉緩慢漂移的低頻。
typedef struct {
    unsigned seed;
    float a, b, low;
} Air;

static float AirSample(Air *air, float cutoff)
{
    air->seed = air->seed * 1664525u + 1013904223u;
    float noise = (air->seed >> 8) / 8388608.0f - 1;
    air->a += cutoff * (noise - air->a);
    air->b += cutoff * (air->a - air->b);
    air->low += 0.024f * (air->b - air->low);
    return air->b - air->low;
}

static void WindStream(void *out, unsigned int frames)
{
    // 回呼只持有自己的濾波器，音量與啟停全部由主執行緒控制。
    static Air air;
    static unsigned cursor;
    float *samples = out;
    for (unsigned i = 0; i < frames; i++) {
        float phase = 2 * PI * cursor / (RATE * 7);
        float gust = 0.32f + 0.06f * sinf(phase * 5) + 0.04f * sinf(phase * 13);
        samples[i] = AirSample(&air, 0.16f) * gust;
        cursor = (cursor + 1) % (RATE * 7);
    }
}

static float Chime(float t, float Hz, float decay)
{
    if (t < 0) return 0;
    float a = 2 * PI * Hz * t;
    float ring = expf(-decay * t);
    return fminf(1, t * 140) * ring * (sinf(a) + 0.18f * ring * sinf(2.01f * a));
}

static float SpecialSample(Cue cue, float t, float u, Air *air)
{
    float env = fminf(1, u * 12) * (1 - u);
    switch (cue) {
        case SLIDE: {
            float shoe = 0.12f + 0.04f * sinf(2 * PI * 32 * t);
            float rush = AirSample(air, 0.29f - 0.16f * u);
            return env * (0.53f * rush + shoe * (air->a - air->b));
        }
        case PICKUP:
            return 0.16f * (Chime(t, 523, 10) + Chime(t - .078f, 659, 10)
                         + Chime(t - .156f, 784, 9) + Chime(t - .24f, 1047, 7)
                         + .45f * Chime(t - .32f, 1319, 9));
        case DASH:
            return env * (0.41f * AirSample(air, .10f + .22f * u)
                        + .082f * sinf(2 * PI * t * (105 + 180 * u)));
        case REWARD: {
            float sum = 0;
            for (int i = 0; i < 7; i++)
                sum += Chime(t - .07f * i, 790 + (i * 167 % 450), 26);
            return .105f * sum;
        }
        case PROTECT: return .10f * (Chime(t, 262, 5) + Chime(t - .11f, 392, 6));
        case PULL: return .13f * env * sinf(2 * PI * t * (184 + 100 * u) + 1.5f * sinf(32 * t));
        case SUCCESS: return .11f * (Chime(t - .12f, 392, 9) + Chime(t - .26f, 523, 8));
        case SHIELD: return .10f * (Chime(t, 330, 6) + Chime(t - .08f, 494, 6));
        case BREAK_SHIELD: return .13f * (Chime(t, 494, 9) + Chime(t - .095f, 294, 7))
                                + .22f * env * AirSample(air, .19f);
        default: return 0;
    }
}

static Sound MakeSound(Cue cue)
{
    // 起音頻率、每段滑音幅度、每段毫秒數。
    static const struct { int note[6], sweep, ms; } motif[SOUND_COUNT] = {
        {{800}, 350, 65}, {{660}, 0, 145}, {{880, 1320}, 0, 160},
        {{340}, 740, 250}, {{0}, 0, 330}, {{988, 1480}, 0, 90},
        {{0}, 0, 710}, {{165}, -115, 260},
        {{523, 440, 392, 262}, -35, 180}, {{523, 659, 784, 1047, 1320, 1568}, 0, 155},
        [PROTECT] = {{0}, 0, 680}, [PULL] = {{0}, 0, 400}, [DASH] = {{0}, 0, 460},
        [SUCCESS] = {{0}, 0, 650}, [SHIELD] = {{0}, 0, 600}, [REWARD] = {{0}, 0, 610},
        [BREAK_SHIELD] = {{0}, 0, 490}
    };
    static short pcm[RATE];
    int n = 0, length = RATE * motif[cue].ms / 1000;
    if (!motif[cue].note[0]) {
        Air air = {.seed = (unsigned)cue};
        for (; n < length; n++) {
            float u = (float)n / length;
            float sample = SpecialSample(cue, (float)n / RATE, u, &air);
            pcm[n] = (short)(30000 * fmaxf(-1, fminf(1, sample)) * fminf(1, (1-u)*12));
        }
    }
    for (int k = 0; k < 6 && motif[cue].note[k]; k++) {
        for (int i = 0; i < length && n < RATE; i++) {
            float u = (float)i / length;
            float a = 2 * PI * i / RATE * (motif[cue].note[k] + motif[cue].sweep * u / 2);
            float tone = sinf(a) + 0.25f * sinf(2 * a);
            if (cue == HIT) tone += 0.5f * sinf(7 * a + 8 * sinf(13 * a));
            pcm[n++] = (short)((cue == COIN ? 6700 : 11500) * tone * fminf(1, 50 * u) * (1 - u));
        }
    }
    return LoadSoundFromWave((Wave){n, RATE, 16, 1, pcm});
}

static void ApplyMix(void)
{
    float music = volume.muted ? 0 : (volume.music / 100.0f) * (1 - (1 - duckLevel) * boostMix);
    float fx = volume.muted ? 0 : volume.effects / 100.0f;
    for (int i = 0; i < 2; i++)
        if (IsAudioStreamValid(tracks[i])) SetAudioStreamVolume(tracks[i], music);
    for (int i = 0; i < SONG_COUNT; i++)
        if (IsMusicValid(songs[i].music)) SetMusicVolume(songs[i].music, music);
    if (IsAudioStreamValid(wind)) SetAudioStreamVolume(wind, fx * windGain * boostMix);
}

static void ApplyVolume(void)
{
    ApplyMix();
    float fx = volume.muted ? 0 : volume.effects / 100.0f;
    for (int i = 0; i < SOUND_COUNT; i++)
        if (IsSoundValid(sounds[i])) SetSoundVolume(sounds[i], fx);
}

static void UpdateBoost(GameState state, bool active, float dt)
{
    float old = boostMix;
    if (state == GAME_RUNNING) {
        boostMix = active ? fminf(1, boostMix + dt / duckIn) : fmaxf(0, boostMix - dt / duckOut);
    } else if (state != GAME_PAUSED) boostMix = 0;
    if (old != boostMix) ApplyMix();
    bool play = state == GAME_RUNNING && boostMix > 0 && IsAudioStreamValid(wind);
    if (play != windPlaying) {
        if (play) PlayAudioStream(wind);
        else StopAudioStream(wind);
        windPlaying = play;
    }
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
    "避開障礙物，沿途收集金幣與道具", "基本操作", "六大道具與技能", "靜音", "解除靜音",
    "製作團隊", "隊長｜介面、音樂與音效", "角色組｜跑者與動作動畫",
    "校園組｜師大地景與跑道", "玩法組｜計分、碰撞與道具", "字型：粉圓",
    "重載配樂 F5", "首頁", "跑酷", "內建", "專屬", "共用", "師大校園風景",
    "左右換道", "跳躍", "滑鏟 / 空中快速落地", "暫停 / 繼續（或點右上角按鈕）",
    "靜音 / 恢復", "重載配樂", "切換首頁背景", "畫質：低 / 中 / 高 / 極高", "自動畫質", "離開遊戲",
    "獲得%s！", "已抵擋碰撞", "金幣 +10", "×2"
};
static const char *en[] = {
    "CAMPUS DASH", "START RUN", "HOW TO PLAY", "BEST SCORE", "SETTINGS", "EXIT",
    "BACK", "PAUSED", "RESUME", "RESTART", "MAIN MENU", "PLAY AGAIN",
    "GAME OVER", "SCORE", "COINS", "ITEM", "MUSIC", "SFX", "NEW RECORD!",
    "Dodge obstacles and collect coins.",
    "Controls", "Power-ups", "MUTE", "UNMUTE",
    "CREDITS", "Lead / UI, music and sound", "Player / Runner and animation",
    "Campus / NTNU scenery and track", "Gameplay / Score, collisions and items", "Font: jf open huninn",
    "RELOAD F5", "Menu", "Run", "Built-in", "Custom", "Shared", "NTNU Campus",
    "Switch lanes", "Jump", "Slide / fast fall", "Pause / resume (or click pause)",
    "Mute / unmute", "Reload music", "Next menu scene", "Low / Medium / High / Ultra", "Auto quality", "Exit",
    "Got %s!", "Hit blocked", "+10 coins", "x2"
};
typedef enum {
    TITLE, PLAY, GUIDE, BEST, OPTIONS, EXIT_GAME, RETURN_PAGE, PAUSED,
    CONTINUE_RUN, RESET_RUN, MENU, AGAIN, OVER, SCORE, COINS, ITEM,
    MUSIC, EFFECTS, NEW_BEST, GOAL, CONTROLS, POWERUPS, SILENCE, UNMUTE,
    TEAM, LEAD_ROLE, PLAYER_ROLE, CAMPUS_ROLE, GAMEPLAY_ROLE, TYPEFACE,
    RELOAD_LABEL, MENU_LABEL, RUN_LABEL, BUILTIN, CUSTOM, SHARED, SCENERY,
    CHANGE_LANE, JUMP_KEY, SLIDE_KEY, PAUSE_KEY, MUTE_KEY, RELOAD_KEY, GALLERY_KEY,
    QUALITY_KEY, AUTO_KEY, EXIT_KEY, GOT_ITEM, BLOCKED, PLUS_TEN, DOUBLE_SCORE, CAPTION_COUNT
} Caption;

// 圖集按 GameplayItemType 排列；名稱、狀態與說明由 HUD 和教學共用。
typedef struct {
    Color accent;
    Cue cue;
    const char *zh[4], *en[4];
} ItemInfo;
static const ItemInfo itemInfo[ITEM_TYPE_COUNT] = {
    [ITEM_STUDENT_ID] = {{255,221,114,255}, PROTECT,
        {"師大學生證", "限時無敵", "在有效期間內獲得無敵效果。", "可抵擋多次碰撞。"},
        {"Student ID", "Invincible", "Blocks every collision", "while active."}},
    [ITEM_CREDIT_MAGNET] = {{91,217,255,255}, PULL,
        {"學分磁鐵", "吸引金幣", "在有效期間內自動吸引", "附近的金幣。"},
        {"Credit Magnet", "Coin magnet", "Automatically attracts", "nearby coins."}},
    [ITEM_ENERGY_DRINK] = {{255,168,65,255}, DASH,
        {"能量飲料", "衝刺加速", "短時間提升跑者速度，", "進入高速衝刺狀態。"},
        {"Energy Drink", "Sprint", "Temporarily increases", "your running speed."}},
    [ITEM_PERFECT_EXAM] = {{255,137,147,255}, SUCCESS,
        {"滿分考卷", "雙倍分數", "在有效期間內獲得雙倍分數。", "里程與金幣得分都加倍。"},
        {"Perfect Exam", "Double score", "Doubles points from", "distance and coins."}},
    [ITEM_CAMPUS_PASS] = {{101,245,205,255}, SHIELD,
        {"校園通行證", "抵擋一次碰撞", "10 秒內提供一次碰撞保護，", "抵擋成功後消耗。"},
        {"Campus Pass", "Block one hit", "Blocks one hit within", "10 seconds, then breaks."}},
    [ITEM_SCHOLARSHIP] = {{255,201,61,255}, REWARD,
        {"幸運獎學金", "獲得 10 枚金幣", "取得後立即增加 10 枚金幣。", ""},
        {"Lucky Scholarship", "Get 10 coins", "Adds 10 coins instantly.", ""}}
};

static const char *ItemText(GameplayItemType type, int line)
{
    return chinese.texture.id ? itemInfo[type].zh[line] : itemInfo[type].en[line];
}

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
    if (itemAtlas.id) UnloadTexture(itemAtlas);
    itemAtlas = (Texture2D){0};
    if (IsAudioStreamValid(wind)) {
        StopAudioStream(wind);
        UnloadAudioStream(wind);
    }
    wind = (AudioStream){0};
    boostMix = 0;
    windPlaying = false;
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
    itemAtlas = LoadTexture("assets/ui/powerups.png");
    if (IsTextureValid(itemAtlas)) {
        GenTextureMipmaps(&itemAtlas);
        SetTextureFilter(itemAtlas, TEXTURE_FILTER_TRILINEAR);
    }
    if (!IsAudioDeviceReady()) {
        InitAudioDevice();
        ownDevice = IsAudioDeviceReady();
    }
    if (IsAudioDeviceReady()) {
        for (int i = 0; i < SOUND_COUNT; i++) sounds[i] = MakeSound((Cue)i);
        wind = LoadAudioStream(RATE, 32, 1);
        if (IsAudioStreamValid(wind)) SetAudioStreamCallback(wind, WindStream);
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
    pulse[0] = pulse[1] = recordTime = coinCooldown = 0;
    hud = (ItemDisplay){0};
    dragging = hotSlider = -1;
    page = ROOT;
    pressed = NONE;
    stats = (UIStats){0};
    finalStats = (UIStats){0};
    bestBeforeRun = -1;
    for (int i = 0; i < BUTTON_COUNT; i++) hover[i] = push[i] = 0;

    const char *path = "assets/ui/TraditionalChinese.ttf";
    if (!FileExists(path)) return;
    int chars[512];
    int count = 0;
    for (int c = 32; c <= 126; c++) chars[count++] = c;
    for (int i = 0; i < CAPTION_COUNT + ITEM_TYPE_COUNT * 4; i++) {
        int k = i - CAPTION_COUNT;
        const char *s = k < 0 ? zh[i] : itemInfo[k / 4].zh[k % 4];
        while (*s) {
            int bytes;
            int code = GetCodepointNext(s, &bytes);
            s += bytes;
            int j = 0;
            while (j < count && chars[j] != code) j++;
            if (j == count) {
                if (count == 512) return;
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
    if (value.coins > stats.coins && coinCooldown <= 0) {
        if (pulse[1] <= 0) pulse[1] = 0.32f;
        PlayCue(COIN);
        coinCooldown = 0.095f;
    }
    if (bestBeforeRun > 0 && stats.score <= bestBeforeRun && value.score > bestBeforeRun)
        recordTime = 1.65f;
    stats = value;
}

static void Pickup(GameplayItemType type, bool startedSprint)
{
    hud.slots[type] = (ItemAnimation){.pop = .38f};
    if (hud.count < GAMEPLAY_MAX_ITEMS) {
        int next = (hud.head + hud.count) % GAMEPLAY_MAX_ITEMS;
        hud.notices[next] = type;
        if (!hud.count) hud.noticeTime = noticeLength;
        hud.count++;
    }
    if (type == ITEM_SCHOLARSHIP) {
        hud.prizeTime = 1.15f;
        pulse[1] = .32f;
        coinCooldown = .18f; // 獎勵已含金幣聲，不再從同幀的金幣差值重播。
    }
    if (type != ITEM_ENERGY_DRINK || startedSprint) PlayCue(itemInfo[type].cue);
}

void SetUIItems(GameState state, const GameplayItemStats *items,
                const GameplayRunResult *events, float dt)
{
    if (!items || pending != UI_NONE || state == GAME_MENU || state == GAME_OVER) {
        if (events && events->itemsCollected) PlayCue(PICKUP);
        hud = (ItemDisplay){0};
        coinCooldown = 0;
        UpdateBoost(GAME_MENU, false, 0);
        return;
    }
    bool sprinting = items->speedMultiplier > 1 && items->remaining[ITEM_ENERGY_DRINK] > 0;
    bool startedSprint = sprinting && hud.stats.speedMultiplier <= 1;
    UpdateBoost(state, sprinting, dt);
    if (state != GAME_RUNNING) return;

    // 只推進演出，不自行倒數技能時間。上一幀仍有效才啟動退場。
    hud.phase = fmodf(hud.phase + dt, 10);
    hud.prizeTime = fmaxf(0, hud.prizeTime - dt);
    coinCooldown = fmaxf(0, coinCooldown - dt);
    if (hud.count && (hud.noticeTime -= dt) <= 0) {
        hud.head = (hud.head + 1) % GAMEPLAY_MAX_ITEMS;
        hud.count--;
        hud.noticeTime = noticeLength;
    }
    for (int i = 0; i < ITEM_TYPE_COUNT; i++) {
        ItemAnimation *slot = &hud.slots[i];
        slot->pop = fmaxf(0, slot->pop - dt);
        slot->fade = fmaxf(0, slot->fade - dt);
        if (hud.stats.remaining[i] > 0 && items->remaining[i] <= 0)
            *slot = (ItemAnimation){.fade = fadeLength};
    }
    hud.stats = *items;
    if (!events) return;
    // 同步拾取共用一聲提示；每一個道具仍各自入列。
    if (events->itemsCollected) PlayCue(PICKUP);
    for (int i = 0; i < events->itemsCollected; i++) Pickup(events->pickups[i], startedSprint);
    if (events->passConsumed) {
        if (!items->passAvailable)
            hud.slots[ITEM_CAMPUS_PASS] = (ItemAnimation){.fade = fadeLength, .broken = true};
        PlayCue(BREAK_SHIELD);
    }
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
    } else if (state == GAME_MENU && page == HELP) {
        buttons[n++] = (Button){CONTROLS_TAB, {-218, 71, 207, 43}, Text(CONTROLS), itemsTab ? cream : gold};
        buttons[n++] = (Button){ITEMS_TAB, {11, 71, 207, 43}, Text(POWERUPS), itemsTab ? gold : cream};
        buttons[n++] = Row(BACK, 612, RETURN_PAGE, gold);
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
    if (id < MUTE) PlayCue(CLICK);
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
        case HELP_PAGE: page = HELP; itemsTab = false; transition = 1; break;
        case CONTROLS_TAB: itemsTab = false; break;
        case ITEMS_TAB: itemsTab = true; break;
        case BEST_PAGE: page = RECORDS; transition = 1; break;
        case SETTINGS_PAGE: page = SETTINGS; transition = 1; break;
        case TEAM_PAGE: page = CREDITS; transition = 1; break;
        case BACK: page = ROOT; transition = 1; break;
        case RELOAD_BGM:
            StopTrack();
            FreeSongs();
            LoadSongs();
            break;
        case MUTE:
        case NONE:
        case BUTTON_COUNT: break;
    }
    if (id >= MUTE) {
        ApplyVolume();
        PlayCue(CLICK);
    }
    return UI_NONE;
}

// 點擊、拖曳與繪製共用虛擬座標；拖出軌道仍由起始滑桿接收。
static Rectangle Slider(GameState state, int index)
{
    return (Rectangle){-92, (state == GAME_PAUSED ? 475 : 314) + 68 * index, 198, 10};
}

static bool UpdateSliders(GameState state, Vector2 mouse)
{
    hotSlider = -1;
    if (!(state == GAME_PAUSED || (state == GAME_MENU && page == SETTINGS))) {
        dragging = -1;
        return false;
    }
    for (int i = 0; i < 2; i++) {
        Rectangle bar = Slider(state, i);
        Rectangle hit = {bar.x - 13, bar.y - 20, bar.width + 26, 40};
        if (CheckCollisionPointRec(mouse, hit)) hotSlider = i;
    }
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) dragging = hotSlider;
    if (dragging < 0) return false;
    pressed = NONE;
    Rectangle bar = Slider(state, dragging);
    int *setting = dragging ? &volume.effects : &volume.music;
    int value = (int)roundf(100 * fminf(1, fmaxf(0, (mouse.x - bar.x) / bar.width)));
    if (*setting != value) {
        *setting = value;
        ApplyVolume();
    }
    if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
        if (dragging == 1 && IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) PlayCue(COIN);
        dragging = -1;
    }
    return true;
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
        pulse[0] = pulse[1] = recordTime = 0;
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
        hotSlider = dragging = -1;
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
    if (UpdateSliders(game->state, mouse)) return UI_NONE;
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
        bool small = b.id == MUTE || b.id == RELOAD_BGM || b.id == CONTROLS_TAB || b.id == ITEMS_TAB;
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

static void DrawVolume(GameState state)
{
    for (int i = 0; i < 2; i++) {
        Rectangle bar = Slider(state, i);
        int value = i ? volume.effects : volume.music;
        float y = bar.y;
        bar.y -= bar.height / 2;
        float fill = bar.width * value / 100;
        Vector2 thumb = {bar.x + fill, y};
        bool hot = dragging == i || hotSlider == i;
        Color color = volume.muted ? (Color){159,182,206,255} : gold;
        Label(Text(i ? EFFECTS : MUSIC), -152, y, 22, 78, cream);
        Label(TextFormat("%d%%", value), 157, y, 22, 71, color);
        DrawRectangleRounded(bar, 1, 10, blue);
        bar.width = fill;
        if (fill > 0) DrawRectangleRounded(bar, 1, 10, color);
        DrawCircleV(thumb, hot ? 20 : 15, Fade(color, hot ? .27f : .13f));
        DrawCircleV(thumb, dragging == i ? 13 : 11, cream);
        DrawCircleV(thumb, hot ? 8 : 6, dragging == i ? red : color);
    }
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

static void ItemIcon(GameplayItemType type, float x, float y, float size, float alpha)
{
    if (!itemAtlas.id) {
        Label(ItemText(type, 0), x, y, size * .22f, size, Fade(WHITE, alpha));
        return;
    }
    float cell = itemAtlas.width / 3.0f;
    Rectangle source = {(type % 3) * cell, (type / 3) * cell, cell, cell};
    Rectangle target = {x - size / 2, y - size / 2, size, size};
    DrawTexturePro(itemAtlas, source, target, (Vector2){0}, 0, Fade(WHITE, alpha));
}

static void DrawItemGuide(float width)
{
    float w = (width - 52) / 3;
    for (int i = 0; i < ITEM_TYPE_COUNT; i++) {
        float x = (i % 3 - 1) * (w + 10), y = 139 + (i / 3) * 230;
        Color accent = itemInfo[i].accent;
        Rectangle card = {x - w/2, y, w, 218};
        DrawRectangleRounded(card, .16f, 10, (Color){27,58,103,255});
        DrawRectangleRoundedLinesEx(card, .16f, 10, 1.6f, Fade(accent, .7f));
        DrawCircleV((Vector2){x, y + 55}, 46, Fade(accent, .09f));
        DrawCircleV((Vector2){x, y + 55}, 37, Fade(accent, .07f));
        ItemIcon((GameplayItemType)i, x, y + 55, 97, 1);
        Label(ItemText(i, 0), x, y + 120, 25, w - 12, WHITE);
        float tag = fminf(167, w - 16);
        DrawRectangleRounded((Rectangle){x - tag/2, y + 138, tag, 26}, 1, 8, accent);
        Label(ItemText(i, 1), x, y + 151, 18, tag - 8, ink);
        const char *second = ItemText(i, 3);
        Label(ItemText(i, 2), x, y + (*second ? 178 : 189), 17, w - 14, cream);
        Label(second, x, y + 199, 17, w - 14, cream);
    }
}

static void DrawControlGuide(float width)
{
    static const char *keys[][4] = {
        {"A", "D", "Left", "Right"}, {"W", "Space", "Up"}, {"S", "Down"}, {"P"},
        {"M"}, {"F5"}, {"F6"}, {"F1", "F2", "F3", "F4"}, {"F7"}, {"Esc"}
    };
    Label(Text(GOAL), 0, 151, 21, width - 40, gold);
    for (int i = 0; i < 10; i++) {
        float y = 193 + i * 42;
        float left = -width / 2 + 18;
        DrawRectangleRounded((Rectangle){left, y - 17, width - 36, 35}, .55f, 8, blue);
        float x = left + 12;
        for (int j = 0; j < 4 && keys[i][j]; j++) {
            const char *key = keys[i][j];
            float w = key[1] && key[2] ? 56 : 32;
            DrawRectangleRounded((Rectangle){x, y - 11, w, 26}, .38f, 6, sky);
            DrawRectangleRounded((Rectangle){x, y - 13, w, 25}, .38f, 6, cream);
            Label(key, x + w/2, y, 17, w - 5, ink);
            x += w + 6;
        }
        Label(Text(CHANGE_LANE + i), 109, y, 19, width - 270, WHITE);
    }
}

static void DrawMenu(float halfWidth)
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
    if (page == HELP) {
        float width = fminf(itemsTab ? 982 : 682, halfWidth * 2 - 24);
        DrawRectangleRounded((Rectangle){-width/2, 10, width, 672}, .10f, 12, Fade(ink, .98f));
        Label(Text(GUIDE), 0, 39, 32, 390, WHITE);
        if (itemsTab) DrawItemGuide(width);
        else DrawControlGuide(width);
        return;
    }
    Card((Rectangle){-242, 120, 484, 490}, ink);
    Caption title = page == RECORDS ? BEST : page == CREDITS ? TEAM : OPTIONS;
    Label(Text(title), 0, 193, 40, 420, gold);
    if (page == RECORDS) {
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
        DrawVolume(GAME_MENU);
        Label(TextFormat("F1-F4  %s   /   F7  %s", Text(QUALITY_KEY), Text(AUTO_KEY)),
              0, 481, 16, 389, cream);
    }
}

static void SpeedLines(float right, float top)
{
    if (boostMix <= 0) return;
    for (int i = 0; i < 22; i++) {
        float phase = fmodf(hud.phase * 1.6f + i * .37f, 1);
        float side = i % 2 ? -1 : 1;
        float x = side * right * (.78f + .28f * phase);
        float y = (i * 47 % 101 - 50) * .018f * (360 - top);
        Vector2 a = {x, 360 + y * (.78f + phase * .28f)};
        Vector2 b = {x + side * right * .105f, a.y + y * .105f};
        DrawLineEx(a, b, 1.6f + i % 3, Fade(i % 3 ? cream : gold, .46f * boostMix * sinf(PI * phase)));
    }
}

static void DrawScores(float left, float top)
{
    Caption labels[] = {SCORE, COINS, BEST};
    int values[] = {stats.score, stats.coins, stats.best};
    const float widths[] = {166, 126, 112};
    float start = left + 16;
    for (int i = 0; i < 3; i++) {
        float w = widths[i], x = start + w/2;
        float pop = i < 2 ? sinf(PI * pulse[i] / 0.32f) : 0;
        Rectangle card = {start, top + 16, w, 78};
        Card(card, Fade(ink, .95f));
        DrawRectangleRounded((Rectangle){start + 4, top + 20, w - 8, 29}, .8f, 8, blue);
        Badge(labels[i], start + 23, top + 35);
        bool twice = i == 0 && hud.stats.remaining[ITEM_PERFECT_EXAM] > 0;
        Label(Text(labels[i]), x + (twice ? -8 : 15), top + 35, 16, w - (twice ? 96 : 47), WHITE);
        if (twice) {
            DrawRectangleRounded((Rectangle){start + w - 48, top + 21, 42, 27}, .75f, 8, red);
            Label(Text(DOUBLE_SCORE), start + w - 27, top + 35, 21, 38, WHITE);
        }
        if (i == 1 && pop > 0) {
            DrawRectangleRounded(card, .42f, 8, Fade(gold, pop * .16f));
            DrawRectangleRoundedLinesEx(card, .42f, 8, 3, Fade(gold, pop * .85f));
        }
        float size = i == 0 ? 37 + pop * 3 : i == 1 ? 31 + pop * 8 : 25;
        Label(TextFormat("%d", values[i]), x, top + 71 - 3 * pop, size, w - 12,
              i == 1 ? gold : i == 2 ? (Color){194,218,245,255} : WHITE);
        if (i == 1 && hud.prizeTime > 0) {
            float alpha = Smooth(hud.prizeTime / .38f);
            float y = top + 139 - 25 * (1 - hud.prizeTime / 1.15f);
            float prizeX = x + 18;
            DrawRectangleRounded((Rectangle){prizeX - 33, y - 17, 66, 34}, 1, 8, Fade(ink, alpha));
            Label("+10", prizeX, y, 27, 60, Fade(gold, alpha));
        }
        start += w + 10;
    }
}

static void DrawSlot(GameplayItemType type, Rectangle r)
{
    ItemAnimation slot = hud.slots[type];
    Color accent = itemInfo[type].accent;
    float remaining = (float)hud.stats.remaining[type], duration = (float)hud.stats.duration[type];
    float ratio = duration > 0 ? fminf(1, remaining / duration) : 0;
    float pop = sinf(PI * slot.pop / .38f);
    float alpha = slot.fade > 0 ? Smooth(slot.fade / fadeLength) : 1;
    float glow = ratio < .25f ? .5f + .35f * sinf(remaining * 7) : .38f;
    r.x -= 20 * (1 - alpha);
    Rectangle shadow = r;
    shadow.y += 5;
    DrawRectangleRounded(shadow, .33f, 10, Fade(ink, .34f * alpha));
    DrawRectangleRounded(r, .33f, 10, Fade(ink, .89f * alpha));
    DrawRectangleRoundedLinesEx(r, .33f, 10, 2 + pop, Fade(accent, alpha * fminf(1, glow + pop)));
    float icon = fminf(82, r.width * .38f);
    float x = r.x + 5 + icon/2, y = r.y + 40;
    DrawCircleV((Vector2){x,y}, icon * .47f, Fade(accent, (.14f + .2f * pop) * alpha));
    ItemIcon(type, x, y, icon * (1 + .13f * pop), alpha);
    if (slot.broken) {
        float radius = icon * (.4f + .22f * (1 - alpha));
        for (int j = 0; j < 4; j++)
            DrawRing((Vector2){x,y}, radius - 3, radius, j * 90, j * 90 + 58, 12, Fade(accent, alpha));
    }
    float textWidth = r.width - icon - 15;
    x = r.x + r.width - textWidth / 2 - 6;
    Label(ItemText(type, 0), x, r.y + 20, 21, textWidth, Fade(WHITE, alpha));
    Label(slot.broken ? Text(BLOCKED) : ItemText(type, 1), x, r.y + 42, 17, textWidth, Fade(accent, alpha));
    if (remaining > 0)
        Label(TextFormat("%.1f s", ceilf(remaining * 10) / 10), x, r.y + 63, 16, textWidth, cream);
    Rectangle bar = {r.x + 10, r.y + 83, r.width - 20, 8};
    DrawRectangleRounded(bar, 1, 8, Fade(blue, alpha));
    bar.width *= ratio;
    if (bar.width > 0) DrawRectangleRounded(bar, 1, 8, Fade(accent, alpha));
}

static void DrawNotice(float right, float top)
{
    if (!hud.count) return;
    GameplayItemType type = hud.notices[hud.head];
    float in = Smooth((noticeLength - hud.noticeTime) / .16f);
    float alpha = in * Smooth(hud.noticeTime / .32f);
    float scale = .89f + .11f * in;
    bool wide = right >= 415;
    float w = fminf(278, right * .77f) * scale;
    float x = right - (wide ? 98 : 16) - w/2, y = top + (wide ? 55 : 144);
    Color accent = itemInfo[type].accent;
    Rectangle box = {x - w/2, y - 36 * scale, w, 72 * scale};
    DrawRectangleRounded(box, .48f, 10, Fade(ink, alpha * .96f));
    DrawRectangleRoundedLinesEx(box, .48f, 10, 2, Fade(accent, alpha));
    ItemIcon(type, box.x + 36, y, 61 * scale, alpha);
    Label(TextFormat(Text(GOT_ITEM), ItemText(type, 0)), x + 30, y - 12, 22 * scale, w - 80, Fade(WHITE, alpha));
    Label(type == ITEM_SCHOLARSHIP ? Text(PLUS_TEN) : ItemText(type, 1),
          x + 30, y + 14, 18 * scale, w - 80, Fade(accent, alpha));
}

static void DrawHUD(float left, float top)
{
    SpeedLines(-left, top);
    DrawScores(left, top);
    int row = 0;
    float width = fminf(216, -left * .44f);
    for (int i = 0; i < ITEM_TYPE_COUNT; i++) {
        if (hud.stats.remaining[i] <= 0 && hud.slots[i].fade <= 0) continue;
        DrawSlot((GameplayItemType)i, (Rectangle){left + 16, top + 111 + row * 113, width, 101});
        row++;
    }
    if (!row) {
        Card((Rectangle){left + 16, top + 111, 112, 123}, Fade(ink, .72f));
        DrawRectangleRoundedLinesEx((Rectangle){left + 33, top + 122, 78, 72}, .5f, 8, 2, Fade(WHITE, .5f));
        Label("+", left + 72, top + 157, 42, 65, Fade(WHITE, .72f));
        Label(Text(ITEM), left + 72, top + 213, 19, 94, WHITE);
    }
    DrawNotice(-left, top);
    if (recordTime > 0) {
        float x = -left - 107, y = top + (left > -415 && hud.count ? 212 : 130);
        float alpha = Smooth(recordTime / .3f);
        DrawRectangleRounded((Rectangle){x - 91, y - 20, 182, 40}, 1, 8, Fade(red, alpha));
        Label(Text(NEW_BEST), x, y, 23, 166, Fade(gold, alpha));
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
            DrawMenu(-edge.x);
            break;
        case GAME_RUNNING: DrawHUD(edge.x, edge.y); break;
        case GAME_PAUSED:
            Panel(PAUSED);
            Box(-165, 432, 330, 2, blue);
            DrawVolume(GAME_PAUSED);
            break;
        case GAME_OVER: break;
    }
    Button buttons[BUTTON_COUNT];
    int count = Buttons(game->state, -edge.x, edge.y, buttons);
    for (int i = 0; i < count; i++) DrawButton(buttons[i], false);
    EndMode2D();
}
