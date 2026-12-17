#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "campus.h"
#include "core/game.h"
#include "rlgl.h"

typedef enum ZoneType {
    ZONE_GATE = 0,
    ZONE_HISTORIC = 1,
    ZONE_GARDEN = 2,
    ZONE_GONGGUAN = 3,
    ZONE_COUNT = 4
} ZoneType;

typedef struct MapSegment {
    ZoneType type;
    float startZ;
    float length;
    int variant;
} MapSegment;

static CampusSystem gCampusState;
static bool gCampusInitialized = false;

static CampusElevatedRamp gElevatedRamps[CAMPUS_MAX_ELEVATED_RAMP_SEGMENTS];
static int gElevatedRampCount = 0;

static Texture2D confuciusTexture = { 0 };
static bool confuciusLoaded = false;

static bool gSignTexturesLoaded = false;
static Texture2D gTexNtnuGateSign = { 0 };
static Texture2D gTexAuditoriumSign = { 0 };
static Texture2D gTexNtnuRoadSignBlue = { 0 };
static Texture2D gTexNtnuRoadSignRed = { 0 };
static Texture2D gTexBuildingNameSigns[CAMPUS_LANDMARK_COUNT];

// 帶面別明暗的立方體、批次送出，以及地標建築的佔地查詢（定義在 ShadeColor 之後）
static void DrawCubeShaded(Vector3 center, float width, float height, float depth, Color color);
static void FlushCubeBatch(void);
static bool IsInsideAnyFootprint(float x, float z);

static float SanitizeDistance(float d) {
    if (isnan(d) || isinf(d)) return 0.0f;
    float absD = fabsf(d);
    if (absD > 1000000.0f) return fmodf(absD, 100000.0f);
    return absD;
}

static void DrawPixelThickSegment(Image *img, int x0, int y0, int x1, int y1, int thick, Color col) {
    int dx = x1 - x0;
    int dy = y1 - y0;
    int steps = (abs(dx) > abs(dy)) ? abs(dx) : abs(dy);
    if (steps < 1) steps = 1;
    int r = thick / 2;

    for (int i = 0; i <= steps; i++) {
        float t = (float)i / (float)steps;
        int cx = (int)lroundf((float)x0 + (float)dx * t);
        int cy = (int)lroundf((float)y0 + (float)dy * t);
        for (int oy = -r; oy <= r; oy++) {
            for (int ox = -r; ox <= r; ox++) {
                int px = cx + ox;
                int py = cy + oy;
                if (px >= 0 && px < img->width && py >= 0 && py < img->height) {
                    ImageDrawPixel(img, px, py, col);
                }
            }
        }
    }
}

static void DrawLetterNTNUOnImage(Image *img, char ch, float x, float y, float w, float h, int thick, Color col) {
    int x0 = (int)lroundf(x);
    int y0 = (int)lroundf(y);
    int x1 = (int)lroundf(x + w);
    int y1 = (int)lroundf(y + h);
    int xm = (int)lroundf(x + w * 0.5f);

    if (ch == 'N') {
        DrawPixelThickSegment(img, x0, y1, x0, y0, thick, col);
        DrawPixelThickSegment(img, x0, y0, x1, y1, thick, col);
        DrawPixelThickSegment(img, x1, y1, x1, y0, thick, col);
    } else if (ch == 'T') {
        DrawPixelThickSegment(img, x0, y0, x1, y0, thick, col);
        DrawPixelThickSegment(img, xm, y0, xm, y1, thick, col);
    } else if (ch == 'U') {
        DrawPixelThickSegment(img, x0, y0, x0, y1, thick, col);
        DrawPixelThickSegment(img, x0, y1, x1, y1, thick, col);
        DrawPixelThickSegment(img, x1, y1, x1, y0, thick, col);
    }
}

static Texture2D CreateNtnuBannerTexture(int width, int height,
                                         Color bgColor, Color borderColor, Color textColor) {
    Image img = GenImageColor(width, height, bgColor);
    ImageDrawRectangleLines(&img, 6, 6, width - 12, height - 12, borderColor);
    ImageDrawRectangleLines(&img, 10, 10, width - 20, height - 20, borderColor);

    const char *word = "NTNU";
    int nChars = 4;
    float padX = (float)width * 0.12f;
    float padY = (float)height * 0.22f;
    float usableW = (float)width - padX * 2.0f;
    float usableH = (float)height - padY * 2.0f;

    float slotW = usableW / (float)nChars;
    float letterW = slotW * 0.62f;
    float gapW = slotW * 0.38f;
    int thick = (int)fmaxf(6.0f, usableH * 0.14f);

    for (int i = 0; i < nChars; i++) {
        float lx = padX + (float)i * (letterW + gapW);
        DrawLetterNTNUOnImage(&img, word[i], lx, padY, letterW, usableH, thick, textColor);
    }

    Texture2D tex = LoadTextureFromImage(img);
    SetTextureFilter(tex, TEXTURE_FILTER_BILINEAR);
    UnloadImage(img);
    return tex;
}

// 各棟建築的正式名稱，對應校園場景中的地標
static const char *GetLandmarkSignName(CampusLandmarkType landmark) {
    switch (landmark) {
        case CAMPUS_LANDMARK_GATE: return "公館校區大門";
        case CAMPUS_LANDMARK_ADMIN_HALL: return "行政大樓";
        case CAMPUS_LANDMARK_AUDITORIUM: return "中正堂";
        case CAMPUS_LANDMARK_PU_BUILDING: return "學一舍";
        case CAMPUS_LANDMARK_WENHUI_HALL: return "禮堂";
        case CAMPUS_LANDMARK_SUNLIGHT_AVENUE: return "椰林大道";
        case CAMPUS_LANDMARK_TRACK_FIELD: return "操場";
        case CAMPUS_LANDMARK_MAIN_LIBRARY: return "圖書館";
        case CAMPUS_LANDMARK_SILVER_HALL: return "美術館";
        case CAMPUS_LANDMARK_CLASSROOM_COMPLEX: return "理學院大樓";
        case CAMPUS_LANDMARK_HIGH_RISE: return "學二舍";
        case CAMPUS_LANDMARK_ROUND_GABLE_HALL: return "羅馬廣場";
        case CAMPUS_LANDMARK_TENNIS_COURT: return "操場";
        default: return "";
    }
}

// 字型檔內的位移與長度採 big-endian 儲存，這裡提供簡單的讀寫小工具
static uint32_t ReadFontBe32(const unsigned char *p) {
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static uint16_t ReadFontBe16(const unsigned char *p) {
    return (uint16_t)(((uint16_t)p[0] << 8) | (uint16_t)p[1]);
}

static void WriteFontBe32(unsigned char *p, uint32_t value) {
    p[0] = (unsigned char)(value >> 24);
    p[1] = (unsigned char)(value >> 16);
    p[2] = (unsigned char)(value >> 8);
    p[3] = (unsigned char)value;
}

// raylib 的 LoadFontEx 只能直接讀 .ttf；.ttc 是「字型集合」，
// 這裡把集合裡的第一個字型（例如微軟正黑體）抽成獨立的 .ttf 記憶體資料。
// 回傳的緩衝區由呼叫者用 free() 釋放，失敗時回傳 NULL。
static unsigned char *ConvertTtcFirstFontToTtf(const unsigned char *data, int size, int *outSize) {
    if (size < 12 || memcmp(data, "ttcf", 4) != 0) return NULL;

    uint32_t fontOffset = ReadFontBe32(data + 12);
    if (fontOffset + 12 > (uint32_t)size) return NULL;

    uint16_t numTables = ReadFontBe16(data + fontOffset + 4);
    if (numTables == 0 || numTables > 256) return NULL;

    uint32_t headerSize = 12u + 16u * (uint32_t)numTables;
    if (fontOffset + headerSize > (uint32_t)size) return NULL;

    uint32_t totalSize = headerSize;
    for (uint16_t i = 0; i < numTables; i++) {
        const unsigned char *record = data + fontOffset + 12 + (uint32_t)i * 16u;
        uint32_t tableOffset = ReadFontBe32(record + 8);
        uint32_t tableLength = ReadFontBe32(record + 12);
        if ((uint64_t)tableOffset + (uint64_t)tableLength > (uint64_t)size) return NULL;
        totalSize += (tableLength + 3u) & ~3u;
    }

    unsigned char *ttfData = (unsigned char *)calloc(1, totalSize);
    if (!ttfData) return NULL;

    // 先複製 12 bytes 的檔頭，再逐一重寫表格位移並接在後面
    memcpy(ttfData, data + fontOffset, 12);
    uint32_t writePos = headerSize;
    for (uint16_t i = 0; i < numTables; i++) {
        const unsigned char *record = data + fontOffset + 12 + (uint32_t)i * 16u;
        uint32_t tableOffset = ReadFontBe32(record + 8);
        uint32_t tableLength = ReadFontBe32(record + 12);

        unsigned char *newRecord = ttfData + 12 + (uint32_t)i * 16u;
        memcpy(newRecord, record, 8);
        WriteFontBe32(newRecord + 8, writePos);
        memcpy(newRecord + 12, record + 12, 4);

        memcpy(ttfData + writePos, data + tableOffset, tableLength);
        writePos += (tableLength + 3u) & ~3u;
    }

    *outSize = (int)totalSize;
    return ttfData;
}

static bool FontContainsCodepoint(Font font, int codepoint) {
    for (int i = 0; i < font.glyphCount; i++) {
        if (font.glyphs[i].value == codepoint) return true;
    }
    return false;
}

// 從單一字型檔載入指定的中文字；同時支援 .ttf 與 .ttc（抽取第一個字型）
static Font TryLoadCampusFontFromFile(const char *path, int fontSize,
                                      const int *codepoints, int codepointCount) {
    Font emptyFont = { 0 };
    if (!FileExists(path)) return emptyFont;

    int fileSize = 0;
    unsigned char *fileData = LoadFileData(path, &fileSize);
    if (!fileData || fileSize < 4) {
        if (fileData) UnloadFileData(fileData);
        return emptyFont;
    }

    Font font = emptyFont;
    if (fileData[0] == 't' && fileData[1] == 't' && fileData[2] == 'c' && fileData[3] == 'f') {
        int ttfSize = 0;
        unsigned char *ttfData = ConvertTtcFirstFontToTtf(fileData, fileSize, &ttfSize);
        if (ttfData) {
            font = LoadFontFromMemory(".ttf", ttfData, ttfSize, fontSize, codepoints, codepointCount);
            free(ttfData);
        }
    } else {
        font = LoadFontFromMemory(".ttf", fileData, fileSize, fontSize, codepoints, codepointCount);
    }
    UnloadFileData(fileData);

    // 載入失敗時 raylib 可能退回英文預設字型，因此確認「中」「堂」真的有進來
    if (font.texture.id == 0 || font.glyphCount <= 0 ||
        !FontContainsCodepoint(font, 0x4E2D) || !FontContainsCodepoint(font, 0x5802)) {
        if (font.texture.id != 0) UnloadFont(font);
        return emptyFont;
    }
    return font;
}

// 載入 Windows 內建繁體中文字型，用來產生建築名稱與中正堂牌匾貼圖
static Font LoadCampusChineseFont(void) {
    const char *fontPaths[7] = {
        "C:/Windows/Fonts/msjhbd.ttc",
        "C:/Windows/Fonts/msjh.ttc",
        "C:/Windows/Fonts/msyhbd.ttc",
        "C:/Windows/Fonts/msyh.ttc",
        "C:/Windows/Fonts/NotoSansTC-VF.ttf",
        "C:/Windows/Fonts/NotoSerifTC-VF.ttf",
        "C:/Windows/Fonts/kaiu.ttf"
    };
    const char *charset =
        "中正堂學一舍美術館理學院大樓禮羅馬廣場圖書椰林道行政二公校區門操網球";
    Font emptyFont = { 0 };

    int codepointCount = 0;
    int *codepoints = LoadCodepoints(charset, &codepointCount);
    if (!codepoints || codepointCount <= 0) {
        if (codepoints) UnloadCodepoints(codepoints);
        return emptyFont;
    }

    Font result = emptyFont;
    for (int i = 0; i < 7; i++) {
        result = TryLoadCampusFontFromFile(fontPaths[i], 96, codepoints, codepointCount);
        if (result.texture.id != 0) break;
    }

    UnloadCodepoints(codepoints);
    return result;
}

// 用指定字型把文字畫成貼圖，回傳可直接貼在招牌或牌匾上的 Texture2D
static Texture2D CreateCampusTextTexture(Font font, const char *text, int width, int height,
                                         Color bgColor, Color borderOuter, Color borderInner,
                                         Color textColor, float spacing) {
    Image img = GenImageColor(width, height, bgColor);
    ImageDrawRectangleLines(&img, 5, 5, width - 10, height - 10, borderOuter);
    ImageDrawRectangleLines(&img, 11, 11, width - 22, height - 22, borderInner);

    if (font.texture.id != 0 && text && text[0] != '\0') {
        float fontSize = (float)height * 0.60f;
        float maxTextW = (float)width - 64.0f;
        Vector2 measured = MeasureTextEx(font, text, fontSize, spacing);
        if (measured.x > maxTextW && measured.x > 0.0f) {
            float shrink = maxTextW / measured.x;
            fontSize *= shrink;
            spacing *= shrink;
            measured = MeasureTextEx(font, text, fontSize, spacing);
        }
        Vector2 pos = {
            ((float)width - measured.x) * 0.5f,
            ((float)height - measured.y) * 0.5f - 2.0f
        };
        ImageDrawTextEx(&img, font, text, pos, fontSize, spacing, textColor);
    }

    Texture2D tex = LoadTextureFromImage(img);
    SetTextureFilter(tex, TEXTURE_FILTER_BILINEAR);
    UnloadImage(img);
    return tex;
}

static Texture2D CreateHallPlaqueTexture(Font font, int width, int height) {
    // 白底深字的長條牌匾，對應參考圖「中正堂」白色門楣上的深色字
    return CreateCampusTextTexture(
        font, "中正堂", width, height,
        (Color){ 246, 242, 232, 255 },
        (Color){ 172, 150, 122, 255 },
        (Color){ 210, 194, 166, 255 },
        (Color){ 58, 54, 50, 255 },
        42.0f
    );
}

// 中正堂使用門楣牌匾，校門口與羅馬廣場不立中文名牌
static bool LandmarkUsesNameSign(CampusLandmarkType landmark) {
    if (landmark == CAMPUS_LANDMARK_AUDITORIUM) return false;
    if (landmark == CAMPUS_LANDMARK_GATE) return false;
    if (landmark == CAMPUS_LANDMARK_ROUND_GABLE_HALL) return false;
    return true;
}

static Texture2D CreateBuildingNameSignTexture(Font font, const char *name) {
    // 深綠底、金色框線與米白字的校園建築名牌，和路邊藍紅 NTNU 告示牌區分
    return CreateCampusTextTexture(
        font, name, 640, 160,
        (Color){ 24, 82, 64, 255 },
        (Color){ 238, 202, 118, 255 },
        (Color){ 248, 240, 216, 255 },
        (Color){ 252, 248, 234, 255 },
        6.0f
    );
}

static bool IsNearWhitePixel(Color c) {
    return c.r >= 235 && c.g >= 235 && c.b >= 235;
}

// 讀入白底照片後自動去背、裁掉多餘白邊，再做成貼圖。
// 從四個邊界做洪水填充，只移除「連到外圍」的白色，雕像內部的白色文字不會被挖洞。
static bool RemoveWhiteBackdrop(Image *img) {
    if (!img || !img->data || img->width <= 0 || img->height <= 0) return false;

    ImageFormat(img, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
    int w = img->width;
    int h = img->height;
    Color *pixels = (Color *)img->data;
    int *queue = (int *)malloc((size_t)w * (size_t)h * sizeof(int));
    if (!queue) return false;

    int head = 0, tail = 0;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (x != 0 && x != w - 1 && y != 0 && y != h - 1) continue;
            int idx = y * w + x;
            if (pixels[idx].a == 0 || IsNearWhitePixel(pixels[idx])) {
                pixels[idx].a = 0;
                queue[tail++] = idx;
            }
        }
    }

    const int dx[4] = { 1, -1, 0, 0 };
    const int dy[4] = { 0, 0, 1, -1 };
    while (head < tail) {
        int idx = queue[head++];
        int x = idx % w;
        int y = idx / w;
        for (int dir = 0; dir < 4; dir++) {
            int nx = x + dx[dir];
            int ny = y + dy[dir];
            if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
            int nIdx = ny * w + nx;
            if (pixels[nIdx].a == 0) continue;
            if (!IsNearWhitePixel(pixels[nIdx])) continue;
            pixels[nIdx].a = 0;
            queue[tail++] = nIdx;
        }
    }
    free(queue);

    // 邊緣柔化：緊鄰透明背景的白色過渡像素改成半透明，避免白邊
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int idx = y * w + x;
            Color c = pixels[idx];
            if (c.a == 0) continue;
            bool touchesTransparent = false;
            for (int dir = 0; dir < 4 && !touchesTransparent; dir++) {
                int nx = x + dx[dir];
                int ny = y + dy[dir];
                if (nx < 0 || nx >= w || ny < 0 || ny >= h) continue;
                if (pixels[ny * w + nx].a == 0) touchesTransparent = true;
            }
            if (!touchesTransparent) continue;
            unsigned char minCh = c.r;
            if (c.g < minCh) minCh = c.g;
            if (c.b < minCh) minCh = c.b;
            if (minCh > 190) {
                int alpha = ((255 - (int)minCh) * 255) / 65;
                if (alpha < 0) alpha = 0;
                if (alpha > 255) alpha = 255;
                pixels[idx].a = (unsigned char)alpha;
            }
        }
    }

    // 依不透明範圍裁切，讓貼圖比例貼合雕像本體
    int minX = w, minY = h, maxX = -1, maxY = -1;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            if (pixels[y * w + x].a <= 8) continue;
            if (x < minX) minX = x;
            if (x > maxX) maxX = x;
            if (y < minY) minY = y;
            if (y > maxY) maxY = y;
        }
    }
    if (maxX < minX || maxY < minY) return false;

    int pad = 2;
    if (minX > pad) minX -= pad;
    if (minY > pad) minY -= pad;
    if (maxX < w - 1 - pad) maxX += pad;
    if (maxY < h - 1 - pad) maxY += pad;
    ImageCrop(img, (Rectangle){ (float)minX, (float)minY,
                                (float)(maxX - minX + 1), (float)(maxY - minY + 1) });
    return true;
}

// 依檔案開頭的魔術數字判斷實際格式，避免把 JPEG 存成 .png 時 raylib 解碼失敗
static Image LoadConfuciusImage(const char *path) {
    int size = 0;
    unsigned char *data = LoadFileData(path, &size);
    if (!data || size <= 0) {
        if (data) UnloadFileData(data);
        return (Image){ 0 };
    }
    const char *type = ".png";
    if (size >= 3 && data[0] == 0xFF && data[1] == 0xD8 && data[2] == 0xFF) {
        type = ".jpg";
    } else if (!(size >= 8 && data[0] == 0x89 && data[1] == 0x50 &&
                 data[2] == 0x4E && data[3] == 0x47)) {
        type = NULL;  // 未知格式，交給 raylib 依副檔名嘗試
    }
    Image img = type ? LoadImageFromMemory(type, data, size) : LoadImage(path);
    UnloadFileData(data);
    return img;
}

void InitConfucius(void) {
    if (confuciusLoaded) return;
    if (!IsWindowReady()) return;

    Image img = LoadConfuciusImage("assets/campus/confucius_statue.png");
    if (!img.data) {
        TraceLog(LOG_WARNING, "Campus: 找不到或無法讀取 assets/campus/confucius_statue.png，孔子像將不顯示");
        confuciusLoaded = true;
        return;
    }
    if (RemoveWhiteBackdrop(&img)) {
        confuciusTexture = LoadTextureFromImage(img);
        SetTextureFilter(confuciusTexture, TEXTURE_FILTER_BILINEAR);
    }
    UnloadImage(img);
    confuciusLoaded = true;
}

// position 是雕像底座中心（貼齊地面）；Raylib 的 DrawBillboardPro 以 origin (0,0)
// 從左下角往右上延伸，所以這裡自行換算成左下角，避免雕像整座浮在半空。
void DrawConfucius(Camera3D camera, Vector3 position) {
    if (!confuciusLoaded && IsWindowReady()) {
        InitConfucius();
    }
    if (confuciusTexture.id == 0) return;

    float height = 7.8f;
    float aspect = (float)confuciusTexture.width / (float)confuciusTexture.height;
    float width = height * aspect;
    Rectangle source = { 0.0f, 0.0f, (float)confuciusTexture.width, (float)confuciusTexture.height };
    Vector3 bottomLeft = { position.x - width * 0.5f, position.y, position.z };
    DrawBillboardPro(camera, confuciusTexture, source, bottomLeft,
                     (Vector3){ 0.0f, 1.0f, 0.0f }, (Vector2){ width, height },
                     (Vector2){ 0.0f, 0.0f }, 0.0f, WHITE);
}

void UnloadConfucius(void) {
    if (!confuciusLoaded) return;
    if (confuciusTexture.id != 0) {
        UnloadTexture(confuciusTexture);
        confuciusTexture.id = 0;
    }
    confuciusLoaded = false;
}

static void EnsureCampusSignTextures(void) {
    if (!confuciusLoaded && IsWindowReady()) {
        InitConfucius();
    }
    if (gSignTexturesLoaded) return;
    if (!IsWindowReady()) return;

    Font signFont = LoadCampusChineseFont();

    gTexNtnuGateSign = CreateNtnuBannerTexture(
        768, 160,
        (Color){ 156, 36, 36, 255 },
        (Color){ 246, 228, 176, 255 },
        (Color){ 255, 252, 240, 255 }
    );
    gTexAuditoriumSign = CreateHallPlaqueTexture(signFont, 640, 110);

    // 每棟需要名牌的地標建築專屬中文名牌
    for (int lm = 0; lm < CAMPUS_LANDMARK_COUNT; lm++) {
        if (!LandmarkUsesNameSign((CampusLandmarkType)lm)) {
            gTexBuildingNameSigns[lm] = (Texture2D){ 0 };
            continue;
        }
        gTexBuildingNameSigns[lm] = CreateBuildingNameSignTexture(
            signFont, GetLandmarkSignName((CampusLandmarkType)lm));
    }

    if (signFont.texture.id != 0) {
        UnloadFont(signFont);
    }

    // 路邊 NTNU 告示牌：藍底與紅底兩款交替，呼應校園內的紅磚與藍天配色
    gTexNtnuRoadSignBlue = CreateNtnuBannerTexture(
        640, 220,
        (Color){ 30, 66, 122, 255 },
        (Color){ 244, 238, 214, 255 },
        (Color){ 252, 250, 242, 255 }
    );
    gTexNtnuRoadSignRed = CreateNtnuBannerTexture(
        640, 220,
        (Color){ 164, 40, 40, 255 },
        (Color){ 246, 232, 190, 255 },
        (Color){ 255, 252, 242, 255 }
    );
    gSignTexturesLoaded = true;
}

void UnloadCampusTextures(void) {
    UnloadConfucius();
    if (!gSignTexturesLoaded) return;
    for (int lm = 0; lm < CAMPUS_LANDMARK_COUNT; lm++) {
        if (gTexBuildingNameSigns[lm].id != 0) {
            UnloadTexture(gTexBuildingNameSigns[lm]);
            gTexBuildingNameSigns[lm].id = 0;
        }
    }
    if (gTexNtnuGateSign.id != 0) {
        UnloadTexture(gTexNtnuGateSign);
        gTexNtnuGateSign.id = 0;
    }
    if (gTexAuditoriumSign.id != 0) {
        UnloadTexture(gTexAuditoriumSign);
        gTexAuditoriumSign.id = 0;
    }
    if (gTexNtnuRoadSignBlue.id != 0) {
        UnloadTexture(gTexNtnuRoadSignBlue);
        gTexNtnuRoadSignBlue.id = 0;
    }
    if (gTexNtnuRoadSignRed.id != 0) {
        UnloadTexture(gTexNtnuRoadSignRed);
        gTexNtnuRoadSignRed.id = 0;
    }
    gSignTexturesLoaded = false;
}

static void DrawTexturedSignQuadColored(Texture2D tex, Vector3 center, float width, float height, Color tint) {
    if (tex.id == 0) {
        DrawCubeShaded(center, width, height, 0.12f, (Color){ 166, 42, 42, 255 });
        return;
    }

    float hw = width * 0.5f;
    float hh = height * 0.5f;

    Vector3 bl = { center.x - hw, center.y - hh, center.z };
    Vector3 br = { center.x + hw, center.y - hh, center.z };
    Vector3 tr = { center.x + hw, center.y + hh, center.z };
    Vector3 tl = { center.x - hw, center.y + hh, center.z };

    // 招牌會切換材質，先把前面排隊的方塊送出，避免方塊被貼圖影響
    FlushCubeBatch();

    rlSetTexture(tex.id);
    rlBegin(RL_QUADS);
    rlColor4ub(tint.r, tint.g, tint.b, tint.a);

    rlTexCoord2f(0.0f, 1.0f); rlVertex3f(bl.x, bl.y, bl.z);
    rlTexCoord2f(1.0f, 1.0f); rlVertex3f(br.x, br.y, br.z);
    rlTexCoord2f(1.0f, 0.0f); rlVertex3f(tr.x, tr.y, tr.z);
    rlTexCoord2f(0.0f, 0.0f); rlVertex3f(tl.x, tl.y, tl.z);

    rlTexCoord2f(0.0f, 1.0f); rlVertex3f(br.x, br.y, br.z);
    rlTexCoord2f(1.0f, 1.0f); rlVertex3f(bl.x, bl.y, bl.z);
    rlTexCoord2f(1.0f, 0.0f); rlVertex3f(tl.x, tl.y, tl.z);
    rlTexCoord2f(0.0f, 0.0f); rlVertex3f(tr.x, tr.y, tr.z);

    rlEnd();
    // 這裡不能用 rlSetTexture(0)：rlgl 的 id 0 分支不會切換 draw call，
    // 後面的立方體會沿用招牌貼圖。改用預設白色貼圖才會強制切回無貼圖批次。
    rlSetTexture(rlGetTextureIdDefault());
}

static void DrawTexturedSignQuad(Texture2D tex, Vector3 center, float width, float height) {
    DrawTexturedSignQuadColored(tex, center, width, height, WHITE);
}

static unsigned int CampusNextRand(CampusSystem *campus) {
    campus->rngState = campus->rngState * 1664525u + 1013904223u;
    return campus->rngState;
}

static int CampusRandRange(CampusSystem *campus, int minVal, int maxVal) {
    if (maxVal <= minVal) return minVal;
    unsigned int span = (unsigned int)(maxVal - minVal + 1);
    return minVal + (int)(CampusNextRand(campus) % span);
}

// 每局開局用新的種子，讓障礙物、斜坡、地標與分區順序都不一樣。
// 保留 CampusResetWorld 的 seed 參數給需要重現固定地圖的測試使用。
static unsigned int CampusMakeRunSeed(void) {
    static unsigned int counter = 0;
    counter++;
    unsigned int t = (unsigned int)(GetTime() * 1000.0);
    unsigned int seed = (unsigned int)time(NULL) * 2654435761u;
    seed ^= (unsigned int)clock() * 2246822519u;
    seed ^= t * 3266489917u;
    seed ^= counter * 668265263u;
    // 做幾次混合，避免同一秒內重開時低 bits 太接近
    seed ^= seed >> 16;
    seed *= 0x7feb352du;
    seed ^= seed >> 15;
    seed *= 0x846ca68bu;
    seed ^= seed >> 16;
    return seed ? seed : counter;
}

static void CampusClearElevatedRamps(void) {
    gElevatedRampCount = 0;
    for (int i = 0; i < CAMPUS_MAX_ELEVATED_RAMP_SEGMENTS; i++) {
        gElevatedRamps[i].active = false;
    }
}

static void CampusAddElevatedRamp(CampusSystem *campus, int lane, float startZ, float deckHeight) {
    if (!campus || gElevatedRampCount >= CAMPUS_MAX_ELEVATED_RAMP_SEGMENTS) return;

    CampusElevatedRamp *r = &gElevatedRamps[gElevatedRampCount++];
    r->active = true;
    r->lane = (lane == 99) ? 99 : CampusClampLane(lane);
    r->startZ = startZ;
    r->rampEndZ = startZ + 14.0f;
    r->deckEndZ = startZ + 38.0f;
    r->endZ = startZ + 48.0f;
    r->deckHeight = deckHeight;

    float laneX = (r->lane == 99) ? 0.0f : CampusGetLaneX(campus, r->lane);

    if (campus->obstacleCount < CAMPUS_MAX_OBSTACLES - 2) {
        CampusObstacle *highSlide = &campus->obstacles[campus->obstacleCount++];
        highSlide->active = true;
        highSlide->id = campus->nextObstacleId++;
        highSlide->lane = (r->lane == 99) ? 0 : r->lane;
        highSlide->x = laneX;
        highSlide->z = startZ + 22.0f;
        highSlide->kind = OBSTACLE_CONSTRUCTION_BARRIER;
        highSlide->action = OBSTACLE_ACTION_SLIDE;
        highSlide->halfExtents = (Vector3){ (r->lane == 99) ? 4.2f : 1.05f, 0.45f, 0.65f };
        highSlide->y = deckHeight + 1.65f;
        highSlide->mainColor = (Color){ 250, 204, 46, 255 };
        highSlide->accentColor = (Color){ 46, 50, 58, 255 };
    }

    if (campus->obstacleCount < CAMPUS_MAX_OBSTACLES - 2) {
        CampusObstacle *highJump = &campus->obstacles[campus->obstacleCount++];
        highJump->active = true;
        highJump->id = campus->nextObstacleId++;
        highJump->lane = (r->lane == 99) ? -1 : r->lane;
        highJump->x = CampusGetLaneX(campus, highJump->lane);
        highJump->z = startZ + 32.0f;
        highJump->kind = OBSTACLE_BOOK_STACK;
        highJump->action = OBSTACLE_ACTION_JUMP;
        highJump->halfExtents = (Vector3){ 0.75f, 0.55f, 0.75f };
        highJump->y = deckHeight + 0.55f;
        highJump->mainColor = (Color){ 58, 124, 198, 255 };
        highJump->accentColor = (Color){ 248, 234, 186, 255 };
    }
}

static void CampusEnsureElevatedRampsAhead(CampusSystem *campus, float currentDistance) {
    if (!campus) return;
    float d = SanitizeDistance(currentDistance);

    int writeIdx = 0;
    for (int i = 0; i < gElevatedRampCount; i++) {
        if (!gElevatedRamps[i].active || gElevatedRamps[i].endZ < d - 15.0f) continue;
        if (writeIdx != i) gElevatedRamps[writeIdx] = gElevatedRamps[i];
        writeIdx++;
    }
    gElevatedRampCount = writeIdx;

    float nextStartZ = d + 32.0f;
    for (int i = 0; i < gElevatedRampCount; i++) {
        float candidate = gElevatedRamps[i].endZ + 52.0f;
        if (candidate > nextStartZ) nextStartZ = candidate;
    }

    while (nextStartZ < d + 180.0f && gElevatedRampCount < CAMPUS_MAX_ELEVATED_RAMP_SEGMENTS) {
        // 每座斜坡的車道用亂數決定，不再依照距離固定循環
        int pick = CampusRandRange(campus, 0, 3);
        int lane = (pick == 0) ? 99 : (pick - 2);  // 0->99 全線, 1->-1 左, 2->0 中, 3->1 右
        CampusAddElevatedRamp(campus, lane, nextStartZ, 2.4f);
        nextStartZ += 92.0f;
    }
}

static bool IsPositionOnElevatedDeck(const CampusSystem *campus, float x, float z) {
    float spacing = campus ? campus->laneSpacing : 3.2f;
    for (int i = 0; i < gElevatedRampCount; i++) {
        const CampusElevatedRamp *r = &gElevatedRamps[i];
        if (!r->active) continue;
        if (z < r->startZ - 2.0f || z > r->endZ + 2.0f) continue;
        if (r->lane == 99) return true;
        float laneX = (float)r->lane * spacing;
        if (fabsf(x - laneX) <= spacing * 0.55f) return true;
    }
    return false;
}

static void CampusAddObstacle(CampusSystem *campus, int lane, float zPos, CampusObstacleKind kind) {
    if (!campus || campus->obstacleCount >= CAMPUS_MAX_OBSTACLES) return;

    int clampedLane = CampusClampLane(lane);
    float xPos = CampusGetLaneX(campus, clampedLane);

    if (IsPositionOnElevatedDeck(campus, xPos, zPos)) return;

    for (int i = 0; i < campus->obstacleCount; i++) {
        if (!campus->obstacles[i].active) continue;
        if (campus->obstacles[i].lane == clampedLane && fabsf(campus->obstacles[i].z - zPos) < 5.5f) {
            return;
        }
    }

    CampusObstacle *obs = &campus->obstacles[campus->obstacleCount++];
    obs->active = true;
    obs->id = campus->nextObstacleId++;
    obs->lane = clampedLane;
    obs->x = xPos;
    obs->z = zPos;
    obs->kind = kind;

    switch (kind) {
        case OBSTACLE_BOOK_STACK:
            obs->action = OBSTACLE_ACTION_JUMP;
            obs->halfExtents = (Vector3){ 0.75f, 0.55f, 0.75f };
            obs->y = obs->halfExtents.y;
            obs->mainColor = (Color){ 58, 124, 198, 255 };
            obs->accentColor = (Color){ 248, 234, 186, 255 };
            break;

        case OBSTACLE_CARDBOARD_BOX:
            obs->action = OBSTACLE_ACTION_JUMP;
            obs->halfExtents = (Vector3){ 0.70f, 0.60f, 0.70f };
            obs->y = obs->halfExtents.y;
            obs->mainColor = (Color){ 196, 144, 88, 255 };
            obs->accentColor = (Color){ 150, 104, 58, 255 };
            break;

        case OBSTACLE_TRAFFIC_CONE:
            obs->action = OBSTACLE_ACTION_JUMP;
            obs->halfExtents = (Vector3){ 0.45f, 0.65f, 0.45f };
            obs->y = obs->halfExtents.y;
            obs->mainColor = (Color){ 248, 110, 32, 255 };
            obs->accentColor = (Color){ 254, 254, 254, 255 };
            break;

        case OBSTACLE_CONSTRUCTION_BARRIER:
            obs->action = OBSTACLE_ACTION_SLIDE;
            obs->halfExtents = (Vector3){ 1.05f, 0.45f, 0.65f };
            obs->y = 1.65f;
            obs->mainColor = (Color){ 250, 204, 46, 255 };
            obs->accentColor = (Color){ 46, 50, 58, 255 };
            break;

        case OBSTACLE_BICYCLE:
            obs->action = OBSTACLE_ACTION_JUMP;
            obs->halfExtents = (Vector3){ 0.55f, 0.75f, 1.10f };
            obs->y = obs->halfExtents.y;
            obs->mainColor = (Color){ 68, 166, 120, 255 };
            obs->accentColor = (Color){ 48, 54, 62, 255 };
            break;

        case OBSTACLE_SPORTS_GEAR:
        default:
            obs->action = OBSTACLE_ACTION_JUMP;
            obs->halfExtents = (Vector3){ 0.85f, 0.65f, 0.55f };
            obs->y = obs->halfExtents.y;
            obs->mainColor = (Color){ 212, 62, 70, 255 };
            obs->accentColor = (Color){ 248, 248, 248, 255 };
            break;
    }
}

// 產生一排障礙物：每排最多 2 個（一定留 1 條安全車道），並回傳這排的安全車道
static int CampusGeneratePatternRow(CampusSystem *campus, float zPos, int prevSafeLane) {
    if (!campus) return prevSafeLane;
    int lanes[3] = { -1, 0, 1 };
    int safeLane = lanes[CampusRandRange(campus, 0, 2)];

    // 避免安全車道從最左直接跳到最右，讓玩家有機會換道
    if (abs(safeLane - prevSafeLane) == 2) {
        safeLane = (CampusRandRange(campus, 0, 1) == 0) ? 0 : prevSafeLane;
    }

    // 大約四分之三的排會放 2 個障礙物，其餘放 1 個，比原本更密集
    int countInRow = (CampusRandRange(campus, 0, 3) == 0) ? 1 : 2;
    int placed = 0;
    for (int i = 0; i < 3 && placed < countInRow; i++) {
        if (lanes[i] == safeLane) continue;
        CampusObstacleKind kind = (CampusObstacleKind)CampusRandRange(campus, 0, OBSTACLE_TYPE_COUNT - 1);
        CampusAddObstacle(campus, lanes[i], zPos, kind);
        placed++;
    }
    return safeLane;
}

static void CampusEnsureObstaclesAhead(CampusSystem *campus, float currentDistance) {
    if (!campus) return;
    float d = SanitizeDistance(currentDistance);

    int writeIdx = 0;
    for (int i = 0; i < campus->obstacleCount; i++) {
        CampusObstacle *obs = &campus->obstacles[i];
        if (!obs->active) continue;
        if (obs->z < d - 12.0f) {
            obs->active = false;
            continue;
        }
        if (writeIdx != i) {
            campus->obstacles[writeIdx] = *obs;
        }
        writeIdx++;
    }
    campus->obstacleCount = writeIdx;

    CampusEnsureElevatedRampsAhead(campus, d);

    // 原本每 18 公尺一排、每排 1~2 個；改成每 10 公尺一排、每排大多 2 個，障礙物明顯變多
    const float rowSpacing = 10.0f;
    float farthestZ = d + 12.0f;
    int lastSafeLane = 0;
    for (int i = 0; i < campus->obstacleCount; i++) {
        const CampusObstacle *obs = &campus->obstacles[i];
        // 高架斜坡上的跳躍／滑行障礙物高度會偏離 halfExtents.y；
        // 這裡只找一般路面的最後一排，才不會讓斜坡障礙物把整段路面的生成起點往後推。
        if (fabsf(obs->y - obs->halfExtents.y) > 0.05f) continue;
        if (obs->active && obs->z > farthestZ) {
            farthestZ = obs->z;
            lastSafeLane = 0;
        }
    }

    while (farthestZ < d + 180.0f && campus->obstacleCount < CAMPUS_MAX_OBSTACLES - 4) {
        farthestZ += rowSpacing;
        lastSafeLane = CampusGeneratePatternRow(campus, farthestZ, lastSafeLane);
    }
}

static void DrawGroundShadowDiscAtY(float x, float groundY, float z, float radius) {
    // 太遠的影子看不見，直接跳過；段數從 20 降到 12 以減少頂點數
    if (z < -100.0f) return;
    // 影子是半透明的，必須先送出已排隊的方塊，混色順序才和原本一致
    FlushCubeBatch();
    Vector3 shadowPos = { x, groundY + 0.015f, z };
    DrawCylinder(shadowPos, radius, radius, 0.01f, 12, Fade(BLACK, 0.20f));
}

static void DrawGroundShadowDisc(float x, float z, float radius) {
    DrawGroundShadowDiscAtY(x, 0.0f, z, radius);
}

static Color ShadeColor(Color col, float factor) {
    int r = (int)lroundf((float)col.r * factor);
    int g = (int)lroundf((float)col.g * factor);
    int b = (int)lroundf((float)col.b * factor);
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    return (Color){ (unsigned char)r, (unsigned char)g, (unsigned char)b, col.a };
}

static Color BlendFogColor(Color col, float fogAmount) {
    if (fogAmount <= 0.0f) return col;
    if (fogAmount > 1.0f) fogAmount = 1.0f;
    // 霧色對齊天空底部的顏色，遠景才會自然融進天空
    Color fogCol = (Color){ 204, 238, 252, col.a };
    int r = (int)lroundf((float)col.r * (1.0f - fogAmount) + (float)fogCol.r * fogAmount);
    int g = (int)lroundf((float)col.g * (1.0f - fogAmount) + (float)fogCol.g * fogAmount);
    int b = (int)lroundf((float)col.b * (1.0f - fogAmount) + (float)fogCol.b * fogAmount);
    return (Color){ (unsigned char)r, (unsigned char)g, (unsigned char)b, col.a };
}

static float ComputeViewZFog(float viewZ) {
    // 90 公尺內不霧化，90~155 公尺間用 smoothstep 拉高到 0.90，
    // 讓遠景在剔除距離（-150）附近幾乎完全融入天空，不會看到突然消失。
    float dist = -viewZ;
    if (dist <= 90.0f) return 0.0f;
    float t = (dist - 90.0f) / 65.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    t = t * t * (3.0f - 2.0f * t);
    return t * 0.90f;
}

// ---------------------------------------------------------------------------
// 視覺 + P2：帶面別明暗的立方體，並批次合併送出
//
// raylib 內建 DrawCube 每畫一顆方塊都要各自呼叫 rlCheckRenderBatchLimit、
// rlBegin、rlEnd。這裡先把不透明方塊放進陣列，累積一批後再一起送出，
// 減少重複的批次檢查與狀態切換。
//
// 半透明方塊（alpha < 255）需要維持和場景其他半透明物件的繪製順序，
// 所以不排隊，會先送出已累積的方塊再立刻畫出。
// ---------------------------------------------------------------------------
#define CUBE_BATCH_CAPACITY 1024
// 每段最多 128 顆方塊（128 * 24 = 3072 個頂點），低於 rlgl 預設的 8192 上限
#define CUBE_BATCH_CHUNK 128

typedef struct CubeBatchItem {
    Vector3 center;
    float width;
    float height;
    float depth;
    Color color;
} CubeBatchItem;

static CubeBatchItem gCubeBatch[CUBE_BATCH_CAPACITY];
static int gCubeBatchCount = 0;

// 把單顆方塊的六個面寫進目前的 rlgl 批次（呼叫前要先 rlBegin(RL_QUADS)）
static void EmitCubeShadedFaces(Vector3 center, float width, float height, float depth, Color color) {
    float hx = width * 0.5f;
    float hy = height * 0.5f;
    float hz = depth * 0.5f;

    // 假設光從左上前方來：頂面最亮、面向鏡頭的 +Z 面次之、背面與側面較暗
    Color top = ShadeColor(color, 1.00f);
    Color front = ShadeColor(color, 0.95f);   // +Z
    Color back = ShadeColor(color, 0.86f);    // -Z
    Color left = ShadeColor(color, 0.78f);    // -X
    Color right = ShadeColor(color, 0.68f);   // +X
    Color bottom = ShadeColor(color, 0.55f);  // -Y

    float x0 = center.x - hx;
    float x1 = center.x + hx;
    float y0 = center.y - hy;
    float y1 = center.y + hy;
    float z0 = center.z - hz;
    float z1 = center.z + hz;

    // 每個面的頂點順序都維持逆時針（從面外側看），和 raylib 的 DrawCube 一致
    rlColor4ub(front.r, front.g, front.b, front.a);
    rlVertex3f(x0, y0, z1); rlVertex3f(x1, y0, z1); rlVertex3f(x1, y1, z1); rlVertex3f(x0, y1, z1);

    rlColor4ub(back.r, back.g, back.b, back.a);
    rlVertex3f(x1, y0, z0); rlVertex3f(x0, y0, z0); rlVertex3f(x0, y1, z0); rlVertex3f(x1, y1, z0);

    rlColor4ub(top.r, top.g, top.b, top.a);
    rlVertex3f(x0, y1, z1); rlVertex3f(x1, y1, z1); rlVertex3f(x1, y1, z0); rlVertex3f(x0, y1, z0);

    rlColor4ub(bottom.r, bottom.g, bottom.b, bottom.a);
    rlVertex3f(x0, y0, z0); rlVertex3f(x1, y0, z0); rlVertex3f(x1, y0, z1); rlVertex3f(x0, y0, z1);

    rlColor4ub(right.r, right.g, right.b, right.a);
    rlVertex3f(x1, y0, z1); rlVertex3f(x1, y0, z0); rlVertex3f(x1, y1, z0); rlVertex3f(x1, y1, z1);

    rlColor4ub(left.r, left.g, left.b, left.a);
    rlVertex3f(x0, y0, z0); rlVertex3f(x0, y0, z1); rlVertex3f(x0, y1, z1); rlVertex3f(x0, y1, z0);
}

// 送出所有排隊中的方塊；碰到需要維持順序的半透明物件或材質切換前會呼叫這裡
static void FlushCubeBatch(void) {
    int sent = 0;
    while (sent < gCubeBatchCount) {
        int chunk = gCubeBatchCount - sent;
        if (chunk > CUBE_BATCH_CHUNK) chunk = CUBE_BATCH_CHUNK;

        rlCheckRenderBatchLimit(chunk * 24);
        rlBegin(RL_QUADS);
        for (int i = sent; i < sent + chunk; i++) {
            const CubeBatchItem *item = &gCubeBatch[i];
            EmitCubeShadedFaces(item->center, item->width, item->height, item->depth, item->color);
        }
        rlEnd();
        sent += chunk;
    }
    gCubeBatchCount = 0;
}

static void DrawCubeShaded(Vector3 center, float width, float height, float depth, Color color) {
    // 半透明方塊立即畫，避免和影子、欄杆、玻璃的混色順序顛倒
    if (color.a < 255) {
        FlushCubeBatch();
        rlCheckRenderBatchLimit(24);
        rlBegin(RL_QUADS);
        EmitCubeShadedFaces(center, width, height, depth, color);
        rlEnd();
        return;
    }

    if (gCubeBatchCount >= CUBE_BATCH_CAPACITY) FlushCubeBatch();
    CubeBatchItem item;
    item.center = center;
    item.width = width;
    item.height = height;
    item.depth = depth;
    item.color = color;
    gCubeBatch[gCubeBatchCount++] = item;
}

// 線框是半透明線段，先送出排隊的方塊才不會和線框的深度、混色順序打架
static void CampusDrawCubeWires(Vector3 pos, float width, float height, float depth, Color color) {
    FlushCubeBatch();
    DrawCubeWires(pos, width, height, depth, color);
}

// ---------------------------------------------------------------------------
// 視覺：地標建築的佔地矩形，讓圍牆、樹、花圃、路燈避開建築本體
// ---------------------------------------------------------------------------
#define CAMPUS_MAX_FOOTPRINTS 16

typedef struct CampusFootprint {
    float x0;
    float x1;
    float z0;
    float z1;
} CampusFootprint;

static CampusFootprint gFootprints[CAMPUS_MAX_FOOTPRINTS];
static int gFootprintCount = 0;

static void CampusClearFootprints(void) {
    gFootprintCount = 0;
}

static void CampusAddFootprint(float x0, float x1, float z0, float z1) {
    if (gFootprintCount >= CAMPUS_MAX_FOOTPRINTS) return;
    gFootprints[gFootprintCount].x0 = x0;
    gFootprints[gFootprintCount].x1 = x1;
    gFootprints[gFootprintCount].z0 = z0;
    gFootprints[gFootprintCount].z1 = z1;
    gFootprintCount++;
}

static bool IsInsideAnyFootprint(float x, float z) {
    for (int i = 0; i < gFootprintCount; i++) {
        const CampusFootprint *f = &gFootprints[i];
        if (x >= f->x0 && x <= f->x1 && z >= f->z0 && z <= f->z1) return true;
    }
    return false;
}

// 依地標種類與位置登記建築佔地（數字取自各 Draw* 函式裡的實際尺寸，再加一點餘裕）
static void CampusRegisterLandmarkFootprints(CampusLandmarkType lm, int variant, float zFront) {
    switch (lm) {
        case CAMPUS_LANDMARK_GATE:
            CampusAddFootprint(-9.6f, 9.6f, zFront - 13.7f, zFront - 10.3f);
            if (variant % 2 == 0) {
                // 普字樓（cx -13.5, w 8.5, d 14, z = zFront - 30）
                CampusAddFootprint(-18.3f, -8.7f, zFront - 37.6f, zFront - 22.4f);
            } else {
                // 文薈廳（cx 13.5, w 9, d 13, z = zFront - 30）
                CampusAddFootprint(8.4f, 18.6f, zFront - 37.1f, zFront - 22.9f);
            }
            break;
        case CAMPUS_LANDMARK_ADMIN_HALL:
            // 行政大樓（cx -17.5, w 13.5, d 23, z = zFront - 18）
            CampusAddFootprint(-24.9f, -10.1f, zFront - 30.1f, zFront - 5.9f);
            // 文薈廳（cx 13.5, w 9, d 13, z = zFront - 32）
            CampusAddFootprint(8.4f, 18.6f, zFront - 39.1f, zFront - 24.9f);
            break;
        case CAMPUS_LANDMARK_AUDITORIUM:
            // 師大禮堂（cx 13.5, w 11.4, d 14.8, z = zFront - 20），含側面招牌
            CampusAddFootprint(6.0f, 19.8f, zFront - 28.0f, zFront - 12.0f);
            if (variant % 2 == 1) {
                CampusAddFootprint(-18.3f, -8.7f, zFront - 41.6f, zFront - 26.4f);
            }
            break;
        case CAMPUS_LANDMARK_PU_BUILDING:
            CampusAddFootprint(-18.3f, -8.7f, zFront - 23.6f, zFront - 8.4f);
            // 操場（cx 13.5, w 7.6, d 20, z = zFront - 32）
            CampusAddFootprint(9.1f, 17.9f, zFront - 42.6f, zFront - 21.4f);
            break;
        case CAMPUS_LANDMARK_WENHUI_HALL:
            CampusAddFootprint(8.4f, 18.6f, zFront - 25.1f, zFront - 10.9f);
            if (variant % 2 == 0) {
                CampusAddFootprint(-24.9f, -10.1f, zFront - 46.1f, zFront - 21.9f);
            } else {
                CampusAddFootprint(9.1f, 17.9f, zFront - 43.6f, zFront - 22.4f);
            }
            break;
        case CAMPUS_LANDMARK_SUNLIGHT_AVENUE:
            // 棕櫚步道兩側的紅磚校舍（z = zFront - 26，w 10.6, d 19）
            CampusAddFootprint(-22.7f, -11.3f, zFront - 36.0f, zFront - 16.0f);
            CampusAddFootprint(11.3f, 22.7f, zFront - 36.0f, zFront - 16.0f);
            break;
        case CAMPUS_LANDMARK_TRACK_FIELD:
            CampusAddFootprint(9.1f, 17.9f, zFront - 34.6f, zFront - 13.4f);
            {
                // 每次操場場景都放孔子像（x = ±13.4, z = zFront - 6），避免圍牆欄杆穿過雕像
                float statueX = (variant % 2 == 0) ? 13.4f : -13.4f;
                CampusAddFootprint(statueX - 2.0f, statueX + 2.0f, zFront - 8.2f, zFront - 3.8f);
            }
            break;
        case CAMPUS_LANDMARK_MAIN_LIBRARY:
            // 總圖書館（cx -14, w 10, d 15, z = zFront - 22）
            CampusAddFootprint(-19.3f, -8.7f, zFront - 30.1f, zFront - 13.9f);
            // 禮堂（cx 13.5, w 11.4, d 14.8, z = zFront - 36）
            CampusAddFootprint(6.0f, 19.8f, zFront - 44.0f, zFront - 28.0f);
            break;
        case CAMPUS_LANDMARK_SILVER_HALL:
            // 美術館（cx -16, w 10, d 14, z = zFront - 22）與右側紅磚配樓
            CampusAddFootprint(-22.0f, -9.8f, zFront - 29.8f, zFront - 14.2f);
            CampusAddFootprint(11.8f, 21.2f, zFront - 29.4f, zFront - 14.6f);
            break;
        case CAMPUS_LANDMARK_CLASSROOM_COMPLEX:
            // 右側大型紅磚校舍與左側長條校舍（z = zFront - 22）
            CampusAddFootprint(9.8f, 23.8f, zFront - 32.3f, zFront - 11.7f);
            CampusAddFootprint(-22.5f, -11.9f, zFront - 30.8f, zFront - 13.2f);
            break;
        case CAMPUS_LANDMARK_HIGH_RISE:
            // 右側米色高樓與左側低樓（z = zFront - 24）
            CampusAddFootprint(10.5f, 22.1f, zFront - 32.0f, zFront - 16.0f);
            CampusAddFootprint(-21.2f, -11.8f, zFront - 31.0f, zFront - 17.0f);
            break;
        case CAMPUS_LANDMARK_ROUND_GABLE_HALL:
            // 左側橘紅圓弧立面館舍（z = zFront - 20）與右側圓形玻璃亭
            CampusAddFootprint(-22.8f, -10.2f, zFront - 28.5f, zFront - 11.5f);
            CampusAddFootprint(12.2f, 16.8f, zFront - 23.6f, zFront - 18.4f);
            break;
        case CAMPUS_LANDMARK_TENNIS_COURT:
            // 左側網球場圍籬與後方校舍（z = zFront - 26）
            CampusAddFootprint(-27.4f, -9.5f, zFront - 35.8f, zFront - 16.2f);
            break;
        default:
            // 未知地標時仍保留總圖書館的佔地，避免裝飾物穿模
            CampusAddFootprint(-19.3f, -8.7f, zFront - 30.1f, zFront - 13.9f);
            break;
    }
}

// ---------------------------------------------------------------------------
// 視覺：長條板面依距離分段上霧，避免遠端出現一條硬邊
// ---------------------------------------------------------------------------
static void DrawFogBandedSlab(float cx, float y, float width, float height,
                              float zNear, float zFar, Color base) {
    const float cuts[4] = { 0.0f, 0.30f, 0.62f, 1.0f };
    for (int i = 0; i < 3; i++) {
        float z0 = zNear + (zFar - zNear) * cuts[i];
        float z1 = zNear + (zFar - zNear) * cuts[i + 1];
        float mid = (z0 + z1) * 0.5f;
        float len = fabsf(z1 - z0);
        Color col = BlendFogColor(base, ComputeViewZFog(mid));
        DrawCubeShaded((Vector3){ cx, y, mid }, width, height, len + 0.1f, col);
    }
}

static MapSegment GetCurrentMapSegment(const CampusSystem *campus, float distance, float segLen) {
    float d = SanitizeDistance(distance);
    int segIndex = (int)llroundf(floorf(d / segLen));
    int zoneIndex = campus ? campus->zoneOrder[abs(segIndex) % ZONE_COUNT] : (abs(segIndex) % ZONE_COUNT);
    if (zoneIndex < 0 || zoneIndex >= ZONE_COUNT) zoneIndex = abs(segIndex) % ZONE_COUNT;
    ZoneType zType = (ZoneType)zoneIndex;
    int variant = abs(segIndex) / ZONE_COUNT;

    MapSegment seg;
    seg.type = zType;
    seg.startZ = (float)segIndex * segLen;
    seg.length = segLen;
    seg.variant = variant;
    return seg;
}

static void DrawCampusObstacleAtViewZ(const CampusSystem *campus, const CampusObstacle *obs, float viewZ) {
    if (!obs || !obs->active) return;

    float fog = ComputeViewZFog(viewZ);
    Color mainCol = BlendFogColor(obs->mainColor, fog);
    Color accentCol = BlendFogColor(obs->accentColor, fog);

    Vector3 pos = { obs->x, obs->y, viewZ };
    Vector3 size = { obs->halfExtents.x * 2.0f, obs->halfExtents.y * 2.0f, obs->halfExtents.z * 2.0f };
    Color outline = (Color){ 44, 38, 34, 150 };

    float surfaceY = CampusGetSurfaceHeightAt(campus, obs->x, obs->z);
    DrawGroundShadowDiscAtY(obs->x, surfaceY, viewZ, fmaxf(obs->halfExtents.x, obs->halfExtents.z) * 0.95f);

    switch (obs->kind) {
        case OBSTACLE_CONSTRUCTION_BARRIER: {
            float postBottomY = surfaceY - 0.05f;
            float postH = (obs->y + obs->halfExtents.y) - postBottomY;

            DrawCubeShaded((Vector3){ obs->x - obs->halfExtents.x * 0.82f, postBottomY + postH * 0.5f, viewZ },
                     0.20f, postH, 0.20f, accentCol);
            DrawCubeShaded((Vector3){ obs->x + obs->halfExtents.x * 0.82f, postBottomY + postH * 0.5f, viewZ },
                     0.20f, postH, 0.20f, accentCol);

            DrawCubeShaded(pos, size.x, size.y, size.z, mainCol);
            CampusDrawCubeWires(pos, size.x, size.y, size.z, outline);
            DrawCubeShaded((Vector3){ obs->x, obs->y, viewZ + obs->halfExtents.z + 0.02f },
                     size.x * 0.86f, size.y * 0.34f, 0.06f, accentCol);
            break;
        }
        case OBSTACLE_TRAFFIC_CONE:
            DrawCylinder((Vector3){ obs->x, surfaceY - 0.04f, viewZ }, 0.10f, obs->halfExtents.x, size.y + 0.04f, 12,
                         mainCol);
            DrawCubeShaded((Vector3){ obs->x, obs->y * 0.9f, viewZ },
                     size.x * 0.76f, 0.18f, size.z * 0.76f, accentCol);
            break;
        case OBSTACLE_BICYCLE:
            DrawCubeShaded(pos, size.x, size.y * 0.65f, size.z, mainCol);
            CampusDrawCubeWires(pos, size.x, size.y * 0.65f, size.z, outline);
            DrawCubeShaded((Vector3){ obs->x, obs->y + size.y * 0.35f, viewZ + size.z * 0.3f },
                     size.x * 1.15f, 0.16f, 0.22f, accentCol);
            break;
        case OBSTACLE_BOOK_STACK:
        case OBSTACLE_CARDBOARD_BOX:
        case OBSTACLE_SPORTS_GEAR:
        default:
            DrawCubeShaded(pos, size.x, size.y, size.z, mainCol);
            CampusDrawCubeWires(pos, size.x, size.y, size.z, outline);
            DrawCubeShaded((Vector3){ obs->x, obs->y + obs->halfExtents.y * 0.25f, viewZ },
                     size.x * 1.04f, 0.14f, size.z * 1.04f, accentCol);
            break;
    }
}

static void DrawElevatedRampsAtDistance(const CampusSystem *campus, float distance) {
    float d = SanitizeDistance(distance);
    float spacing = campus ? campus->laneSpacing : 3.2f;

    for (int i = 0; i < gElevatedRampCount; i++) {
        const CampusElevatedRamp *r = &gElevatedRamps[i];
        if (!r->active) continue;

        float relStart = r->startZ - d;
        float relEnd = r->endZ - d;
        if (relEnd < -10.0f || relStart > 180.0f) continue;

        float width = (r->lane == 99) ? (spacing * 2.9f) : (spacing * 0.92f);
        float centerX = (r->lane == 99) ? 0.0f : ((float)r->lane * spacing);

        float rampLen = r->rampEndZ - r->startZ;
        float deckLen = r->deckEndZ - r->rampEndZ;
        float downLen = r->endZ - r->deckEndZ;

        // 用細切片逼近平順斜坡；不再另外疊白色頂板，直接讓切片頂面受光，
        // 避免小階差被高對比的白邊放大成一階一階的樓梯
        int steps = 40;
        float stepDz = rampLen / (float)steps;
        for (int s = 0; s < steps; s++) {
            float tMid = ((float)s + 0.5f) / (float)steps;
            float hMid = r->deckHeight * tMid;
            float zMid = -(relStart + ((float)s + 0.5f) * stepDz);
            float fog = ComputeViewZFog(zMid);
            DrawCubeShaded((Vector3){ centerX, hMid * 0.5f, zMid }, width, fmaxf(0.18f, hMid), stepDz + 0.06f,
                     BlendFogColor((Color){ 206, 202, 192, 255 }, fog));
        }

        float deckMidViewZ = -(relStart + rampLen + deckLen * 0.5f);
        float deckFog = ComputeViewZFog(deckMidViewZ);
        DrawCubeShaded((Vector3){ centerX, r->deckHeight * 0.5f, deckMidViewZ },
                 width, r->deckHeight, deckLen, BlendFogColor((Color){ 200, 196, 186, 255 }, deckFog));
        for (int edge = -1; edge <= 1; edge += 2) {
            DrawCubeShaded((Vector3){ centerX + (float)edge * (width * 0.5f - 0.10f),
                                      r->deckHeight + 0.03f, deckMidViewZ },
                           0.16f, 0.06f, deckLen, BlendFogColor((Color){ 252, 252, 248, 255 }, deckFog));
        }

        float downDz = downLen / (float)steps;
        for (int s = 0; s < steps; s++) {
            float tMid = 1.0f - (((float)s + 0.5f) / (float)steps);
            float hMid = r->deckHeight * tMid;
            float zMid = -(relStart + rampLen + deckLen + ((float)s + 0.5f) * downDz);
            float fog = ComputeViewZFog(zMid);
            DrawCubeShaded((Vector3){ centerX, hMid * 0.5f, zMid }, width, fmaxf(0.18f, hMid), downDz + 0.06f,
                     BlendFogColor((Color){ 206, 202, 192, 255 }, fog));
        }
    }
}

// 2D 動畫風雲朵：下緣淡藍陰影 + 上方純白多球堆疊，必須在正交螢幕座標下呼叫
static void DrawBackdropCloud(float cx, float cy, float s) {
    Color shade = (Color){ 204, 228, 248, 235 };
    Color body = (Color){ 255, 255, 255, 248 };

    DrawCircle((int)cx, (int)(cy + 11.0f * s), (int)(30.0f * s), shade);
    DrawCircle((int)(cx - 36.0f * s), (int)(cy + 13.0f * s), (int)(23.0f * s), shade);
    DrawCircle((int)(cx + 38.0f * s), (int)(cy + 14.0f * s), (int)(25.0f * s), shade);
    DrawCircle((int)(cx - 64.0f * s), (int)(cy + 17.0f * s), (int)(16.0f * s), shade);
    DrawCircle((int)(cx + 66.0f * s), (int)(cy + 17.0f * s), (int)(17.0f * s), shade);

    DrawCircle((int)cx, (int)cy, (int)(30.0f * s), body);
    DrawCircle((int)(cx - 34.0f * s), (int)(cy + 5.0f * s), (int)(22.0f * s), body);
    DrawCircle((int)(cx + 35.0f * s), (int)(cy + 6.0f * s), (int)(24.0f * s), body);
    DrawCircle((int)(cx - 61.0f * s), (int)(cy + 12.0f * s), (int)(15.0f * s), body);
    DrawCircle((int)(cx + 63.0f * s), (int)(cy + 12.0f * s), (int)(16.0f * s), body);
    DrawCircle((int)(cx - 10.0f * s), (int)(cy - 16.0f * s), (int)(21.0f * s), body);
    DrawCircle((int)(cx + 18.0f * s), (int)(cy - 10.0f * s), (int)(19.0f * s), body);
}

// 畫面角落的樹葉框景（參考圖常見的左上、右上樹枝），只佔角落一小塊，不遮住天空
static void DrawBackdropCornerFoliage(float w, float h, float distance) {
    float sway = sinf(distance * 0.45f) * 5.0f;
    Color branch = (Color){ 104, 72, 44, 255 };
    Color leafDark = (Color){ 58, 138, 56, 250 };
    Color leafMid = (Color){ 96, 176, 62, 250 };
    Color leafLight = (Color){ 158, 218, 78, 250 };

    for (int side = 0; side < 2; side++) {
        float dir = (side == 0) ? 1.0f : -1.0f;
        float originX = (side == 0) ? -12.0f : (w + 12.0f);
        float sx = sway * dir;
        DrawLineEx((Vector2){ originX, 6.0f },
                   (Vector2){ originX + dir * 150.0f + sx, 78.0f }, 7.0f, branch);
        DrawLineEx((Vector2){ originX, 6.0f },
                   (Vector2){ originX + dir * 95.0f + sx * 0.6f, 96.0f }, 5.0f, branch);

        float bx = originX + dir * 30.0f + sx * 0.5f;
        float by = 18.0f;
        DrawCircle((int)(bx + dir * 40.0f), (int)(by + 10.0f), 34, leafDark);
        DrawCircle((int)(bx + dir * 76.0f), (int)(by + 34.0f), 30, leafDark);
        DrawCircle((int)(bx + dir * 12.0f), (int)(by + 34.0f), 27, leafMid);
        DrawCircle((int)(bx + dir * 52.0f), (int)(by - 2.0f), 26, leafMid);
        DrawCircle((int)(bx + dir * 96.0f), (int)(by + 12.0f), 22, leafMid);
        DrawCircle((int)(bx + dir * 26.0f), (int)(by + 12.0f), 14, leafLight);
        DrawCircle((int)(bx + dir * 68.0f), (int)(by + 28.0f), 13, leafLight);
        DrawCircle((int)(bx + dir * 112.0f), (int)(by + 46.0f), 16, leafMid);
        (void)h;
    }
}

static void DrawIllustrationSkyBackdrop(float distance, ZoneType zone) {
    (void)zone;
    int w = GetScreenWidth();
    int h = GetScreenHeight();

    // 背景永遠最早畫，先確保前一輪的方塊批次已送出
    FlushCubeBatch();

    // DrawCampusWithSystem 是在 BeginMode3D 內被呼叫的，但這裡的漸層、雲、樹葉
    // 都是用螢幕座標畫的 2D 圖形。直接畫會被 3D 攝影機投影到錯誤位置（整個背景看不到），
    // 所以先暫存矩陣、切成螢幕座標的正交投影，畫完再還原。
    // 注意：rlPushMatrix/rlPopMatrix 在 rlgl 是共用堆疊，這裡改用 Get/Set 矩陣最安全。
    rlDrawRenderBatchActive();
    Matrix savedProjection = rlGetMatrixProjection();
    Matrix savedModelview = rlGetMatrixModelview();

    // 對應 rlOrtho(0, w, h, 0, -1, 1) 的螢幕座標正交矩陣
    Matrix ortho = { 0 };
    ortho.m0 = 2.0f / (float)w;
    ortho.m5 = -2.0f / (float)h;
    ortho.m10 = -1.0f;
    ortho.m12 = -1.0f;
    ortho.m13 = 1.0f;
    ortho.m15 = 1.0f;
    Matrix identity = { 0 };
    identity.m0 = 1.0f;
    identity.m5 = 1.0f;
    identity.m10 = 1.0f;
    identity.m15 = 1.0f;
    rlSetMatrixProjection(ortho);
    rlSetMatrixModelview(identity);
    rlDisableDepthTest();
    rlDisableDepthMask();

    // 動畫風天空：上方濃郁的蔚藍色，中段轉亮藍，地平線附近過渡到霧色 skyBottom，
    // 以下整片填滿 skyBottom，遠景霧化後會直接融進背景，不會留下淺色剪影。
    Color skyTop = (Color){ 20, 108, 226, 255 };
    Color skyMid = (Color){ 84, 176, 246, 255 };
    Color skyBottom = (Color){ 204, 238, 252, 255 };
    int band1 = (int)((float)h * 0.20f);
    int band2 = (int)((float)h * 0.38f);
    if (band1 < 1) band1 = 1;
    if (band2 <= band1) band2 = band1 + 1;
    DrawRectangleGradientV(0, 0, w, band1, skyTop, skyMid);
    DrawRectangleGradientV(0, band1, w, band2 - band1, skyMid, skyBottom);
    DrawRectangle(0, band2, w, h - band2, skyBottom);

    // 兩排蓬鬆的積雲，緩慢往後飄並環繞畫面
    float cloudScroll = fmodf(distance * 1.8f, 1180.0f);
    for (int i = 0; i < 8; i++) {
        float baseX = (float)i * 185.0f + (float)((i * 53) % 70);
        float cx = fmodf(baseX - cloudScroll + 2360.0f, (float)w + 460.0f) - 230.0f;
        float s = 0.62f + (float)((i * 3 + 1) % 4) * 0.24f;
        float cy = (float)h * (0.065f + 0.055f * (float)(i % 3)) + 12.0f;
        DrawBackdropCloud(cx, cy, s * ((float)h / 720.0f));
    }

    // 左右上角的樹葉框景
    DrawBackdropCornerFoliage((float)w, (float)h, distance);

    // 2D 圖形要先送出（深度測試狀態是送出當下才生效），再還原矩陣與狀態
    rlDrawRenderBatchActive();
    rlEnableDepthMask();
    rlEnableDepthTest();
    rlSetMatrixProjection(savedProjection);
    rlSetMatrixModelview(savedModelview);

    // 遠景城市剪影是真正的 3D 方塊，留在攝影機座標系畫；改成粉彩色系呼應參考圖的天際線
    const Color skylineCols[5] = {
        { 246, 214, 184, 220 },
        { 204, 226, 244, 220 },
        { 238, 176, 154, 220 },
        { 250, 232, 204, 220 },
        { 190, 218, 192, 220 }
    };
    for (int i = -6; i <= 6; i++) {
        float bx = (float)i * 17.0f;
        float bh = 12.0f + (float)(abs(i * 5 + 2) % 4) * 3.6f;
        float bw = 12.0f + (float)(abs(i * 3 + 1) % 3) * 1.4f;
        // 不透明方塊才能排進批次；再混一點霧色讓遠景柔和地退到天空裡
        Color silCol = BlendFogColor(skylineCols[abs(i * 2 + 1) % 5], 0.42f);
        silCol.a = 255;
        DrawCubeShaded((Vector3){ bx, bh * 0.5f, -186.0f }, bw, bh, 10.0f, silCol);
    }
}

static float WrapScrollZ(float baseZ, float scrollMod, float period) {
    float z = baseZ + scrollMod;
    while (z > 15.0f) z -= period;
    while (z < -195.0f) z += period;
    return z;
}

static void DrawRoadAndTiles(const CampusSystem *campus, float scrollMod, ZoneType zone) {
    (void)zone;
    // 動畫風配色：藍灰色柏油路、雪白標線、暖色人行道地磚與紅磚邊條
    Color roadBase = (Color){ 92, 104, 122, 255 };
    Color roadCenterBand = (Color){ 108, 120, 138, 255 };
    Color curbStone = (Color){ 212, 210, 204, 255 };
    Color curbShadow = (Color){ 130, 136, 144, 255 };
    Color tileWarmA = (Color){ 230, 224, 214, 255 };
    Color tileWarmB = (Color){ 198, 192, 182, 255 };
    Color wallCap = (Color){ 200, 84, 66, 255 };

    // 長條的路面與標線改成 3 段式上霧，遠端才不會出現一條沒霧化的硬邊
    const float roadNearZ = 16.0f;
    const float roadFarZ = -196.0f;
    DrawFogBandedSlab(0.0f, -0.25f, 28.0f, 0.5f, roadNearZ, roadFarZ, roadBase);
    DrawFogBandedSlab(0.0f, 0.005f, 4.8f, 0.012f, roadNearZ, roadFarZ, roadCenterBand);

    DrawFogBandedSlab(-5.25f, 0.04f, 0.35f, 0.08f, roadNearZ, roadFarZ, (Color){ 248, 246, 240, 255 });
    DrawFogBandedSlab(5.25f, 0.04f, 0.35f, 0.08f, roadNearZ, roadFarZ, (Color){ 248, 246, 240, 255 });
    DrawFogBandedSlab(-5.62f, 0.03f, 0.32f, 0.06f, roadNearZ, roadFarZ, (Color){ 178, 64, 52, 255 });
    DrawFogBandedSlab(5.62f, 0.03f, 0.32f, 0.06f, roadNearZ, roadFarZ, (Color){ 178, 64, 52, 255 });

    DrawFogBandedSlab(-8.15f, 0.07f, 0.36f, 0.14f, roadNearZ, roadFarZ, curbStone);
    DrawFogBandedSlab(8.15f, 0.07f, 0.36f, 0.14f, roadNearZ, roadFarZ, curbStone);
    DrawFogBandedSlab(-7.95f, 0.02f, 0.12f, 0.04f, roadNearZ, roadFarZ, curbShadow);
    DrawFogBandedSlab(7.95f, 0.02f, 0.12f, 0.04f, roadNearZ, roadFarZ, curbShadow);

    // 圍牆：只畫到 -150（超過就被霧蓋掉），並且避開地標建築的佔地
    float wallPeriod = 14.0f;
    float wallScroll = fmodf(scrollMod, wallPeriod);
    for (float baseZ = 8.0f; baseZ >= -150.0f; baseZ -= wallPeriod) {
        float wz = WrapScrollZ(baseZ, wallScroll, wallPeriod);
        if (wz < -150.0f) continue;
        float fog = ComputeViewZFog(wz);
        Color postCol = BlendFogColor(wallCap, fog);
        Color railCol = BlendFogColor((Color){ 244, 240, 232, 255 }, fog);

        float railMidZ = wz - wallPeriod * 0.5f;
        float railHalf = wallPeriod * 0.41f;

        if (!IsInsideAnyFootprint(-13.6f, wz)) {
            DrawCubeShaded((Vector3){ -13.6f, 0.42f, wz }, 0.44f, 0.84f, 0.44f, postCol);
        }
        if (!IsInsideAnyFootprint(13.6f, wz)) {
            DrawCubeShaded((Vector3){ 13.6f, 0.42f, wz }, 0.44f, 0.84f, 0.44f, postCol);
        }

        bool leftRailBlocked = IsInsideAnyFootprint(-13.6f, railMidZ - railHalf) ||
                               IsInsideAnyFootprint(-13.6f, railMidZ) ||
                               IsInsideAnyFootprint(-13.6f, railMidZ + railHalf);
        bool rightRailBlocked = IsInsideAnyFootprint(13.6f, railMidZ - railHalf) ||
                                IsInsideAnyFootprint(13.6f, railMidZ) ||
                                IsInsideAnyFootprint(13.6f, railMidZ + railHalf);
        if (!leftRailBlocked) {
            DrawCubeShaded((Vector3){ -13.6f, 0.58f, railMidZ }, 0.22f, 0.20f, wallPeriod * 0.82f, railCol);
        }
        if (!rightRailBlocked) {
            DrawCubeShaded((Vector3){ 13.6f, 0.58f, railMidZ }, 0.22f, 0.20f, wallPeriod * 0.82f, railCol);
        }
    }

    float linePeriod = 8.0f;
    float lineScroll = fmodf(scrollMod, linePeriod);
    for (int l = -1; l <= 1; l++) {
        float lx = CampusGetLaneX(campus, l);
        Color lineColor = (l == 0)
            ? (Color){ 242, 186, 48, 255 }
            : (Color){ 255, 255, 253, 255 };
        for (float baseZ = 12.0f; baseZ >= -150.0f; baseZ -= linePeriod) {
            float z = WrapScrollZ(baseZ, lineScroll, linePeriod);
            if (z < -150.0f) continue;
            DrawCubeShaded((Vector3){ lx, 0.025f, z }, 0.32f, 0.045f, 3.8f, lineColor);
        }
    }

    float crossPeriod = 36.0f;
    float crossScroll = fmodf(scrollMod, crossPeriod);
    for (float baseZ = 4.0f; baseZ >= -150.0f; baseZ -= crossPeriod) {
        float cz = WrapScrollZ(baseZ, crossScroll, crossPeriod);
        if (cz < -150.0f) continue;
        // 斑馬線用不透明的暖白色（不再半透明），才能跟其他方塊一起批次送出
        float zebraFog = ComputeViewZFog(cz);
        Color zebraCol = BlendFogColor((Color){ 236, 234, 226, 255 }, zebraFog);
        for (int s = -2; s <= 2; s++) {
            float sx = (float)s * 1.85f;
            DrawCubeShaded((Vector3){ sx, 0.025f, cz }, 0.82f, 0.03f, 0.45f, zebraCol);
        }
    }

    // 地磚延伸到 -150，讓遠處不會在 -88 突然斷掉一條線
    for (int k = 0; k < 42; k++) {
        float baseZ = 12.0f - (float)k * 4.0f;
        float z = baseZ + fmodf(scrollMod, 4.0f);
        if (z < -150.0f) break;
        int idx = (int)llroundf(floorf((baseZ + scrollMod) / 4.0f));
        float tileFog = ComputeViewZFog(z);
        Color tileColor = BlendFogColor((abs(idx) % 2 == 0) ? tileWarmA : tileWarmB, tileFog);
        Color borderTile = BlendFogColor((abs(idx) % 2 == 0)
            ? (Color){ 194, 98, 78, 255 }
            : (Color){ 172, 82, 64, 255 }, tileFog);

        DrawCubeShaded((Vector3){ -10.5f, 0.05f, z }, 4.5f, 0.1f, 3.76f, tileColor);
        DrawCubeShaded((Vector3){ 10.5f, 0.05f, z }, 4.5f, 0.1f, 3.76f, tileColor);
        DrawCubeShaded((Vector3){ -12.4f, 0.055f, z }, 0.65f, 0.11f, 3.76f, borderTile);
        DrawCubeShaded((Vector3){ 12.4f, 0.055f, z }, 0.65f, 0.11f, 3.76f, borderTile);
    }
}

static void DrawLushCanopyTree(Vector3 pos, float scale, int variant, float distance) {
    float fog = ComputeViewZFog(pos.z);
    float swayPhase = distance * 0.22f + (float)variant * 1.35f + pos.z * 0.08f;
    float swayX = sinf(swayPhase) * 0.18f * scale;
    float swayZ = cosf(swayPhase * 0.8f) * 0.10f * scale;

    // 三種明亮黃綠色調循環，接近動畫背景裡被陽光照亮的樹冠；
    // 樹冠分受光、主色與背光三層，立體感更強
    int palette = abs(variant) % 3;
    Color trunkCol = BlendFogColor((Color){ 128, 84, 52, 255 }, fog);
    Color crownMain = BlendFogColor((palette == 0)
        ? (Color){ 100, 192, 66, 255 }
        : ((palette == 1) ? (Color){ 84, 176, 74, 255 } : (Color){ 112, 202, 64, 255 }), fog);
    Color crownHighlight = BlendFogColor((palette == 0)
        ? (Color){ 166, 228, 84, 255 }
        : ((palette == 1) ? (Color){ 148, 216, 78, 255 } : (Color){ 178, 236, 92, 255 }), fog);
    Color crownShade = BlendFogColor((palette == 0)
        ? (Color){ 56, 140, 58, 255 }
        : ((palette == 1) ? (Color){ 50, 128, 54, 255 } : (Color){ 66, 148, 54, 255 }), fog);

    float rootDip = 0.14f * scale;
    float trunkH = 3.1f * scale + rootDip;

    float dist = -pos.z;

    DrawGroundShadowDisc(pos.x, pos.z, 1.9f * scale);
    DrawCylinder((Vector3){ pos.x, pos.y - rootDip, pos.z },
                 0.22f * scale, 0.36f * scale, trunkH, 8, trunkCol);

    Vector3 center = { pos.x + swayX, pos.y + 3.9f * scale, pos.z + swayZ };
    if (dist < 70.0f) {
        // 近景：4 顆 12x12（含 1 顆 10x10）球（原本 3 顆 16x16，並加入明暗層次）
        DrawSphereEx(center, 1.85f * scale, 12, 12, crownMain);
        DrawSphereEx((Vector3){ center.x + (0.8f + swayX * 0.6f) * scale, center.y - 0.25f * scale, center.z + 0.45f * scale },
                     1.30f * scale, 12, 12, crownHighlight);
        DrawSphereEx((Vector3){ center.x + (-0.75f + swayX * 0.5f) * scale, center.y - 0.15f * scale, center.z - 0.35f * scale },
                     1.20f * scale, 12, 12, crownShade);
        // 底部再疊一團背光樹葉，讓樹冠有上下層次
        DrawSphereEx((Vector3){ center.x + 0.15f * scale, center.y - 0.75f * scale, center.z - 0.15f * scale },
                     1.15f * scale, 10, 10, crownShade);
    } else {
        // 遠景：只畫 1 顆 6x6 球，省下大量三角形
        DrawSphereEx(center, 2.10f * scale, 6, 6, crownMain);
    }
}

// 低多邊形棕櫚樹：兩節樹幹 + 兩層放射狀下垂的葉片，呼應參考圖裡的校園棕櫚
static void DrawPalmTree(Vector3 pos, float scale, int variant, float distance) {
    float fog = ComputeViewZFog(pos.z);
    float sway = sinf(distance * 0.18f + (float)variant * 1.7f + pos.z * 0.05f) * 0.10f * scale;

    Color trunkCol = BlendFogColor((Color){ 166, 120, 78, 255 }, fog);
    Color trunkDark = BlendFogColor((Color){ 122, 86, 58, 255 }, fog);
    Color frondLight = BlendFogColor((variant % 2 == 0)
        ? (Color){ 112, 206, 74, 255 }
        : (Color){ 132, 216, 82, 255 }, fog);
    Color frondDark = BlendFogColor((Color){ 62, 150, 62, 255 }, fog);
    Color frondTip = BlendFogColor((Color){ 174, 230, 90, 255 }, fog);

    float rootDip = 0.12f * scale;
    float trunkH = 4.9f * scale + rootDip;

    DrawGroundShadowDisc(pos.x, pos.z, 1.25f * scale);

    float midH = trunkH * 0.55f;
    DrawCylinder((Vector3){ pos.x, pos.y - rootDip, pos.z },
                 0.13f * scale, 0.20f * scale, midH, 8, trunkCol);
    DrawCylinder((Vector3){ pos.x + sway * 0.4f, pos.y - rootDip + midH, pos.z },
                 0.10f * scale, 0.14f * scale, trunkH - midH, 8, trunkCol);

    // 樹幹上的深色節紋
    for (int r = 1; r <= 3; r++) {
        float ry = pos.y - rootDip + trunkH * ((float)r / 4.0f);
        float rr = 0.19f * scale - (float)r * 0.015f * scale;
        DrawCylinder((Vector3){ pos.x + sway * 0.4f * ((float)r / 3.0f), ry, pos.z },
                     rr, rr + 0.02f * scale, 0.08f * scale, 8, trunkDark);
    }

    Vector3 crown = { pos.x + sway, pos.y - rootDip + trunkH, pos.z };
    DrawSphereEx(crown, 0.34f * scale, 6, 6, frondDark);

    for (int layer = 0; layer < 2; layer++) {
        int count = (layer == 0) ? 7 : 5;
        float reach = (layer == 0) ? 2.25f * scale : 1.65f * scale;
        float droop = (layer == 0) ? 1.05f * scale : 0.35f * scale;
        for (int i = 0; i < count; i++) {
            float ang = ((float)i / (float)count) * 6.2831853f
                      + (float)layer * 0.45f + (float)(variant % 5) * 0.2f;
            float dx = cosf(ang);
            float dz = sinf(ang);
            Color col = (layer == 0) ? frondDark : ((i % 2 == 0) ? frondLight : frondTip);
            Vector3 base = { crown.x + dx * 0.12f * scale, crown.y + 0.12f * scale, crown.z + dz * 0.12f * scale };
            Vector3 tip = { crown.x + dx * reach,
                            crown.y + ((layer == 0) ? 0.15f : 0.35f) * scale - droop,
                            crown.z + dz * reach };
            DrawCylinderEx(base, tip, 0.17f * scale, 0.035f * scale, 5, col);
        }
    }
}

// 側街區塊上的格子窗：在牆面外側疊一塊米白窗框與一塊藍色玻璃
static void DrawSideWindowX(float faceX, float wy, float wz, bool facingPlusX,
                            float frameW, Color trimCol, Color glassCol) {
    float dir = facingPlusX ? 1.0f : -1.0f;
    DrawCubeShaded((Vector3){ faceX + dir * 0.06f, wy, wz }, 0.14f, frameW * 1.28f, frameW, trimCol);
    DrawCubeShaded((Vector3){ faceX + dir * 0.12f, wy, wz }, 0.12f, frameW * 0.98f, frameW * 0.74f, glassCol);
}

static void DrawSideWindowZ(float wx, float wy, float faceZ, float frameW, Color trimCol, Color glassCol) {
    DrawCubeShaded((Vector3){ wx, wy, faceZ + 0.06f }, frameW, frameW * 1.28f, 0.14f, trimCol);
    DrawCubeShaded((Vector3){ wx, wy, faceZ + 0.12f }, frameW * 0.74f, frameW * 0.98f, 0.12f, glassCol);
}

static void DrawDenseSideStreetBlocks(const CampusSystem *campus, float scrollMod) {
    float period = 32.0f;
    float s = fmodf(scrollMod, period);
    int visualSalt = campus ? (int)(campus->visualSeed % 10000u) : 0;

    const Color wallPalette[4] = {
        { 244, 228, 202, 255 },
        { 216, 124, 86, 255 },
        { 198, 96, 82, 255 },
        { 158, 200, 232, 255 }
    };
    const Color trimPalette = { 248, 244, 236, 255 };

    for (int k = 0; k < 6; k++) {
        float baseZ = 2.0f - (float)k * period;
        float z = baseZ + s;
        // 側街建築最遠會延伸到 z - 21.5；把剔除線放到霧化視距之外，
        // 避免遠處街屋在還沒完全被霧蓋住時突然消失。
        if (z - 16.0f < -185.0f) break;
        int seed = visualSalt + (int)llroundf((float)k + floorf(scrollMod / period));
        float fog = ComputeViewZFog(z);

        // 側街區塊從 ±22.5 外移到 ±30，避免和行政大樓（x -24.4 ~ -10.6）互相穿插
        float lh = 8.8f + (float)(abs(seed * 3) % 2) * 1.4f;
        float rh = 9.0f + (float)(abs(seed * 5 + 1) % 2) * 1.4f;

        Color leftWall = BlendFogColor(wallPalette[abs(seed * 3 + 1) % 4], fog);
        Color rightWall = BlendFogColor(wallPalette[abs(seed * 5 + 2) % 4], fog);
        Color trimCol = BlendFogColor(trimPalette, fog);
        Color winCol = BlendFogColor((Color){ 118, 190, 240, 255 }, fog);
        Color winShade = BlendFogColor((Color){ 86, 156, 210, 255 }, fog);

        // ---- 左側街屋 ----
        float lx = -30.0f;
        float lzc = z - 12.0f;
        DrawCubeShaded((Vector3){ lx, lh * 0.5f, lzc }, 4.4f, lh, 11.0f, leftWall);
        DrawCubeShaded((Vector3){ lx, lh + 0.20f, lzc }, 4.9f, 0.40f, 11.5f, trimCol);
        for (int floor = 0; floor < 3; floor++) {
            float bandY = 1.15f + (float)floor * 2.25f;
            DrawCubeShaded((Vector3){ -27.74f, bandY, lzc }, 0.16f, 0.16f, 11.1f, trimCol);
        }
        if (z > -60.0f) {
            CampusDrawCubeWires((Vector3){ lx, lh * 0.5f, lzc }, 4.4f, lh, 11.0f, (Color){ 72, 44, 38, 95 });
        }
        for (int floor = 0; floor < 3; floor++) {
            float wy = 2.30f + (float)floor * 2.25f;
            for (int w = -1; w <= 1; w++) {
                DrawSideWindowX(-27.8f, wy, lzc + (float)w * 3.35f, true, 1.35f,
                                trimCol, (w == 0) ? winCol : winShade);
            }
        }
        for (int floor = 0; floor < 2; floor++) {
            float wy = 2.30f + (float)floor * 2.25f;
            for (int w = -1; w <= 1; w += 2) {
                DrawSideWindowZ(lx + (float)w * 1.05f, wy, lzc + 5.5f, 1.30f, trimCol, winCol);
            }
        }

        // ---- 右側街屋 ----
        float rx = 30.0f;
        float rzc = z - 16.0f;
        DrawCubeShaded((Vector3){ rx, rh * 0.5f, rzc }, 4.4f, rh, 11.0f, rightWall);
        DrawCubeShaded((Vector3){ rx, rh + 0.20f, rzc }, 4.9f, 0.40f, 11.5f, trimCol);
        for (int floor = 0; floor < 3; floor++) {
            float bandY = 1.15f + (float)floor * 2.25f;
            DrawCubeShaded((Vector3){ 27.74f, bandY, rzc }, 0.16f, 0.16f, 11.1f, trimCol);
        }
        if (z > -60.0f) {
            CampusDrawCubeWires((Vector3){ rx, rh * 0.5f, rzc }, 4.4f, rh, 11.0f, (Color){ 72, 44, 38, 95 });
        }
        for (int floor = 0; floor < 3; floor++) {
            float wy = 2.30f + (float)floor * 2.25f;
            for (int w = -1; w <= 1; w++) {
                DrawSideWindowX(27.8f, wy, rzc + (float)w * 3.35f, false, 1.35f,
                                trimCol, (w == 0) ? winShade : winCol);
            }
        }
        for (int floor = 0; floor < 2; floor++) {
            float wy = 2.30f + (float)floor * 2.25f;
            for (int w = -1; w <= 1; w += 2) {
                DrawSideWindowZ(rx + (float)w * 1.05f, wy, rzc + 5.5f, 1.30f, trimCol, winShade);
            }
        }
    }
}

static void DrawTreesGrassAndFlowerBeds(const CampusSystem *campus, float scrollMod, float distance, ZoneType zone) {
    int visualSalt = campus ? (int)(campus->visualSeed % 10000u) : 0;
    Color lawnBase = (zone == ZONE_GARDEN)
        ? (Color){ 138, 214, 92, 255 }
        : (Color){ 126, 204, 86, 255 };

    DrawFogBandedSlab(-34.5f, 0.0f, 44.0f, 0.16f, 20.0f, -200.0f, lawnBase);
    DrawFogBandedSlab(34.5f, 0.0f, 44.0f, 0.16f, 20.0f, -200.0f, lawnBase);

    float period = 14.0f;
    float s = fmodf(scrollMod, period);

    for (int k = 0; k < 15; k++) {
        float baseZ = 8.0f - (float)k * period;
        float z = baseZ + s;
        if (z < -150.0f) break;
        int seed = visualSalt + (int)llroundf((float)k + floorf(scrollMod / period));
        float sides[2] = { -15.5f, 15.5f };

        for (int sIdx = 0; sIdx < 2; sIdx++) {
            float x = sides[sIdx];
            float fog = ComputeViewZFog(z);

            if (!IsInsideAnyFootprint(x * 1.18f, z)) {
                DrawCubeShaded((Vector3){ x * 1.18f, 0.04f, z }, 6.4f, 0.16f, period + 0.4f,
                         BlendFogColor((Color){ 136, 212, 94, 255 }, fog));
            }

            Color flowerColor = ((seed + sIdx) % 2 == 0)
                ? (Color){ 248, 98, 118, 255 }
                : (Color){ 255, 214, 74, 255 };
            Vector3 bedPos = { x * 1.04f, 0.24f, z + 3.0f };
            if (!IsInsideAnyFootprint(bedPos.x, bedPos.z)) {
                DrawCubeShaded(bedPos, 2.3f, 0.36f, 2.5f, BlendFogColor((Color){ 244, 238, 226, 255 }, fog));
                DrawCubeShaded((Vector3){ bedPos.x, bedPos.y + 0.22f, bedPos.z }, 1.95f, 0.22f, 2.15f,
                         BlendFogColor(flowerColor, fog));
                // 近景花圃頂端點綴幾朵白色小花，讓花圃不會只是一整塊平面色
                if (z > -70.0f) {
                    Color petalCol = BlendFogColor((Color){ 255, 248, 228, 255 }, fog);
                    for (int f = 0; f < 3; f++) {
                        float dotX = bedPos.x + ((float)((seed + sIdx + f * 2) % 3) - 1.0f) * 0.62f;
                        float dotZ = bedPos.z + ((float)((seed + sIdx + f) % 3) - 1.0f) * 0.68f;
                        DrawCubeShaded((Vector3){ dotX, 0.59f, dotZ }, 0.16f, 0.08f, 0.16f, petalCol);
                    }
                }
            }

            if (abs(seed + sIdx) % 3 == 0 && z > -100.0f) {
                float boardX = x * 0.88f;
                float boardZ = z + 6.2f;
                if (!IsInsideAnyFootprint(boardX, boardZ)) {
                    DrawGroundShadowDisc(boardX, boardZ, 0.65f);
                    DrawCubeShaded((Vector3){ boardX, 1.05f, boardZ }, 0.14f, 2.10f, 0.14f,
                             BlendFogColor((Color){ 64, 72, 82, 255 }, fog));
                    DrawCubeShaded((Vector3){ boardX, 1.95f, boardZ }, 0.22f, 1.35f, 2.10f,
                             BlendFogColor((Color){ 158, 56, 48, 255 }, fog));
                    DrawCubeShaded((Vector3){ boardX + ((boardX < 0.0f) ? 0.12f : -0.12f), 1.95f, boardZ },
                             0.04f, 1.05f, 1.75f, BlendFogColor((Color){ 246, 240, 226, 255 }, fog));
                }
            }

            float scale = 1.05f + (float)(abs(seed * 5 + sIdx) % 3) * 0.14f;
            if (!IsInsideAnyFootprint(x * 1.24f, z - 2.0f)) {
                DrawLushCanopyTree((Vector3){ x * 1.24f, 0.08f, z - 2.0f }, scale, seed + sIdx, distance);
            }
            if (!IsInsideAnyFootprint(x * 1.68f, z - 7.5f)) {
                DrawLushCanopyTree((Vector3){ x * 1.68f, 0.08f, z - 7.5f }, scale * 1.22f, seed + sIdx + 3, distance);
            }

            // 人行道外緣每隔一段距離種一棵棕櫚，讓街景更有師大校園的味道
            float palmX = x * 0.78f;
            float palmZ = z - 4.5f;
            if (abs(seed * 3 + sIdx) % 2 == 0 && palmZ > -120.0f && !IsInsideAnyFootprint(palmX, palmZ)) {
                DrawPalmTree((Vector3){ palmX, 0.08f, palmZ },
                             0.92f + (float)(abs(seed + sIdx) % 2) * 0.16f, seed + sIdx + 2, distance);
            }
        }
    }
}

static void DrawStreetLampsAndBenches(float scrollMod) {
    float period = 18.0f;
    float s = fmodf(scrollMod, period);

    Color poleBase = (Color){ 48, 56, 66, 255 };
    Color baseBase = (Color){ 68, 76, 86, 255 };
    Color bulbBase = (Color){ 255, 240, 172, 255 };
    Color woodBase = (Color){ 158, 104, 60, 255 };

    float sink = 0.08f;

    for (int k = 0; k < 12; k++) {
        float baseZ = 4.0f - (float)k * period;
        float z = baseZ + s;
        if (z < -150.0f) break;

        float fog = ComputeViewZFog(z);
        Color poleColor = BlendFogColor(poleBase, fog);
        Color baseColor = BlendFogColor(baseBase, fog);
        Color bulbColor = BlendFogColor(bulbBase, fog);
        Color woodColor = BlendFogColor(woodBase, fog);

        float lampX = 8.2f;
        float baseH = 0.36f + sink;
        float poleH = 5.05f;
        float poleBottomY = baseH - sink - 0.02f;

        if (!IsInsideAnyFootprint(lampX, z)) {
            DrawGroundShadowDisc(lampX, z, 0.55f);
            DrawCylinder((Vector3){ lampX, -sink, z }, 0.22f, 0.28f, baseH, 10, baseColor);
            DrawCylinder((Vector3){ lampX, poleBottomY, z }, 0.11f, 0.15f, poleH, 10, poleColor);

            float capY = poleBottomY + poleH - 0.02f;
            DrawCylinder((Vector3){ lampX, capY, z }, 0.22f, 0.14f, 0.22f, 10, baseColor);
            DrawSphereEx((Vector3){ lampX, capY + 0.32f, z }, 0.34f, 6, 6, bulbColor);

            // 路燈旗幟：紅、藍兩色交替，讓街道有校園活動的氣氛
            Color bannerCol = BlendFogColor((k % 2 == 0)
                ? (Color){ 170, 48, 48, 255 }
                : (Color){ 52, 84, 138, 255 }, fog);
            Color bannerTrim = BlendFogColor((Color){ 244, 232, 200, 255 }, fog);
            DrawCubeShaded((Vector3){ lampX + 0.28f, 4.98f, z }, 0.78f, 0.07f, 0.07f, poleColor);
            DrawCubeShaded((Vector3){ lampX + 0.50f, 4.34f, z }, 0.54f, 1.18f, 0.10f, bannerCol);
            DrawCubeShaded((Vector3){ lampX + 0.50f, 4.66f, z }, 0.56f, 0.16f, 0.11f, bannerTrim);
        }

        float benchX = -8.2f;
        float benchZ = z + 2.5f;
        float legH = 0.48f + sink;
        float seatH = 0.14f;
        float seatCenterY = (legH - sink) + seatH * 0.5f - 0.01f;

        if (IsInsideAnyFootprint(benchX, benchZ)) continue;

        DrawGroundShadowDisc(benchX, benchZ, 1.35f);

        DrawCubeShaded((Vector3){ benchX, (legH - sink) * 0.5f - sink * 0.5f, benchZ - 0.95f },
                 0.96f, legH, 0.18f, poleColor);
        DrawCubeShaded((Vector3){ benchX, (legH - sink) * 0.5f - sink * 0.5f, benchZ + 0.95f },
                 0.96f, legH, 0.18f, poleColor);

        DrawCubeShaded((Vector3){ benchX, seatCenterY, benchZ },
                 1.12f, seatH, 2.50f, woodColor);

        float backX = benchX - 0.48f;
        float backH = 0.46f;
        float backCenterY = seatCenterY + seatH * 0.5f + backH * 0.5f - 0.02f;
        DrawCubeShaded((Vector3){ backX, backCenterY - 0.08f, benchZ - 0.95f },
                 0.12f, backH + 0.16f, 0.16f, poleColor);
        DrawCubeShaded((Vector3){ backX, backCenterY - 0.08f, benchZ + 0.95f },
                 0.12f, backH + 0.16f, 0.16f, poleColor);
        DrawCubeShaded((Vector3){ backX, backCenterY, benchZ },
                 0.14f, backH, 2.50f, woodColor);
    }
}

// 單一座路邊 NTNU 告示牌：混凝土地座、兩根金屬立柱、看板外框與可讀的 NTNU 貼圖
static void DrawNtnuRoadSignAt(float x, float z, int variant) {
    float fog = ComputeViewZFog(z);
    Color metal = BlendFogColor((Color){ 54, 62, 74, 255 }, fog);
    Color foot = BlendFogColor((Color){ 198, 196, 190, 255 }, fog);
    Color trim = BlendFogColor((Color){ 246, 242, 230, 255 }, fog);
    Color boardBlue = BlendFogColor((Color){ 30, 66, 122, 255 }, fog);
    Color boardRed = BlendFogColor((Color){ 164, 40, 40, 255 }, fog);
    bool useBlue = (variant % 2 == 0);
    Color boardCol = useBlue ? boardBlue : boardRed;
    Texture2D tex = useBlue ? gTexNtnuRoadSignBlue : gTexNtnuRoadSignRed;

    DrawGroundShadowDisc(x, z, 1.2f);

    // 兩根立柱與混凝土基座
    for (int side = -1; side <= 1; side += 2) {
        float px = x + (float)side * 1.10f;
        DrawCubeShaded((Vector3){ px, 0.16f, z }, 0.44f, 0.32f, 0.44f, foot);
        DrawCubeShaded((Vector3){ px, 1.42f, z }, 0.13f, 2.55f, 0.13f, metal);
        DrawSphereEx((Vector3){ px, 3.46f, z }, 0.11f, 6, 6, trim);
    }
    // 中央輔助支柱
    DrawCubeShaded((Vector3){ x, 1.12f, z }, 0.10f, 2.24f, 0.10f, metal);

    // 看板外框、底板與上下金屬壓條
    DrawCubeShaded((Vector3){ x, 2.70f, z }, 3.06f, 1.34f, 0.16f, trim);
    DrawCubeShaded((Vector3){ x, 2.70f, z + 0.01f }, 2.86f, 1.14f, 0.19f, boardCol);
    DrawCubeShaded((Vector3){ x, 3.42f, z }, 3.18f, 0.14f, 0.24f, metal);
    DrawCubeShaded((Vector3){ x, 1.98f, z }, 3.14f, 0.10f, 0.20f, metal);

    // 面向來車（+Z）的 NTNU 字樣貼圖
    DrawTexturedSignQuadColored(tex, (Vector3){ x, 2.70f, z + 0.115f },
                                2.70f, 1.00f, BlendFogColor(WHITE, fog));
}

// 路邊 NTNU 告示牌：沿著人行道每 32 公尺交錯左右擺放，並避開地標建築佔地
static void DrawRoadsideNtnuSigns(float distance) {
    float d = SanitizeDistance(distance);
    const float period = 32.0f;
    float s = fmodf(d, period);
    int baseCycle = (int)floorf(d / period);
    for (int k = 0; k < 6; k++) {
        float z = 6.0f - (float)k * period + s;
        if (z > 13.0f) continue;
        if (z < -145.0f) continue;

        int cycle = baseCycle + k;
        int side = ((cycle & 1) == 0) ? -1 : 1;
        float sx = (float)side * 10.9f;

        if (IsInsideAnyFootprint(sx, z) || IsInsideAnyFootprint(sx - 1.5f, z) ||
            IsInsideAnyFootprint(sx + 1.5f, z) || IsInsideAnyFootprint(sx, z - 0.5f)) {
            continue;
        }
        DrawNtnuRoadSignAt(sx, z, abs(cycle));
    }
}

// 在各地標建築前方人行道立一座深綠底金框的中文名稱告示牌；
// 中正堂、校門口與羅馬廣場不另外立牌。
static void DrawLandmarkNameSign(CampusLandmarkType landmark, float zFront) {
    if (!LandmarkUsesNameSign(landmark)) return;
    Texture2D tex = gTexBuildingNameSigns[landmark];
    if (tex.id == 0) return;

    float side = 1.0f;
    float z = zFront - 10.0f;
    switch (landmark) {
        case CAMPUS_LANDMARK_ADMIN_HALL:      side = -1.0f; z = zFront - 4.8f; break;
        case CAMPUS_LANDMARK_PU_BUILDING:     side = -1.0f; z = zFront - 7.6f; break;
        case CAMPUS_LANDMARK_WENHUI_HALL:     side =  1.0f; z = zFront - 9.2f; break;
        case CAMPUS_LANDMARK_SUNLIGHT_AVENUE: side =  1.0f; z = zFront - 13.0f; break;
        case CAMPUS_LANDMARK_TRACK_FIELD:     side =  1.0f; z = zFront - 11.8f; break;
        case CAMPUS_LANDMARK_MAIN_LIBRARY:    side = -1.0f; z = zFront - 12.0f; break;
        case CAMPUS_LANDMARK_SILVER_HALL:     side = -1.0f; z = zFront - 12.0f; break;
        case CAMPUS_LANDMARK_CLASSROOM_COMPLEX: side = 1.0f; z = zFront - 9.8f; break;
        case CAMPUS_LANDMARK_HIGH_RISE:       side =  1.0f; z = zFront - 13.8f; break;
        case CAMPUS_LANDMARK_TENNIS_COURT:    side = -1.0f; z = zFront - 14.0f; break;
        default: break;
    }

    float x = side * 9.45f;
    if (z > 12.5f || z < -145.0f) return;

    float fogFactor = ComputeViewZFog(z);
    Color post = BlendFogColor((Color){ 72, 62, 54, 255 }, fogFactor);
    Color foot = BlendFogColor((Color){ 198, 194, 184, 255 }, fogFactor);
    Color frame = BlendFogColor((Color){ 246, 238, 214, 255 }, fogFactor);
    Color board = BlendFogColor((Color){ 24, 82, 64, 255 }, fogFactor);
    Color cap = BlendFogColor((Color){ 232, 196, 112, 255 }, fogFactor);

    DrawGroundShadowDisc(x, z, 1.5f);

    for (int s = -1; s <= 1; s += 2) {
        float px = x + (float)s * 0.80f;
        DrawCubeShaded((Vector3){ px, 0.18f, z }, 0.46f, 0.36f, 0.46f, foot);
        DrawCubeShaded((Vector3){ px, 1.40f, z }, 0.14f, 2.50f, 0.14f, post);
        DrawCubeShaded((Vector3){ px, 2.72f, z }, 0.20f, 0.12f, 0.20f, cap);
    }

    DrawCubeShaded((Vector3){ x, 2.34f, z }, 2.60f, 0.76f, 0.16f, frame);
    DrawCubeShaded((Vector3){ x, 2.34f, z + 0.02f }, 2.42f, 0.62f, 0.18f, board);
    DrawCubeShaded((Vector3){ x, 2.75f, z }, 2.66f, 0.08f, 0.22f, cap);
    DrawCubeShaded((Vector3){ x, 1.93f, z }, 2.62f, 0.07f, 0.20f, cap);

    DrawTexturedSignQuadColored(tex, (Vector3){ x, 2.34f, z + 0.125f },
                                2.36f, 0.59f, BlendFogColor(WHITE, fogFactor));
}

static void DrawConfuciusStatueAt(const CampusSystem *campus, float cx, float zPos) {
    (void)campus;

    FlushCubeBatch();   // 雕像使用帶透明通道的貼圖看板，要先送出前面排隊的方塊
    DrawGroundShadowDisc(cx, zPos, 2.3f);

    Camera3D cam = { 0 };
    cam.position = (Vector3){ 0.0f, 4.6f, 10.5f };
    cam.target = (Vector3){ 0.0f, 2.2f, -24.0f };
    cam.up = (Vector3){ 0.0f, 1.0f, 0.0f };
    cam.fovy = 52.0f;
    cam.projection = CAMERA_PERSPECTIVE;

    DrawConfucius(cam, (Vector3){ cx, 0.14f, zPos });
}

static void DrawCampusGate(const CampusSystem *campus, float zPos, float distance) {
    (void)campus;
    float fog = ComputeViewZFog(zPos);
    Color gateBrick = BlendFogColor((Color){ 204, 92, 68, 255 }, fog);
    Color gateBrickDark = BlendFogColor((Color){ 168, 68, 54, 255 }, fog);
    Color stoneBase = BlendFogColor((Color){ 234, 232, 226, 255 }, fog);
    Color stoneCrest = BlendFogColor((Color){ 250, 248, 242, 255 }, fog);
    Color beamColor = BlendFogColor((Color){ 248, 244, 234, 255 }, fog);
    Color flagColor = BlendFogColor((Color){ 226, 48, 46, 255 }, fog);
    Color flagBlue = BlendFogColor((Color){ 44, 74, 168, 255 }, fog);
    Color flagStar = BlendFogColor((Color){ 250, 214, 82, 255 }, fog);
    Color outline = (Color){ 72, 38, 32, 130 };

    float pillarX[4] = { -8.6f, -5.6f, 5.6f, 8.6f };
    for (int i = 0; i < 4; i++) {
        bool isMain = (i == 1 || i == 2);
        float px = pillarX[i];
        float pw = isMain ? 1.85f : 1.45f;
        float mainH = isMain ? 6.6f : 5.2f;
        float baseH = 1.35f;

        DrawCubeShaded((Vector3){ px, baseH * 0.5f, zPos }, pw + 0.16f, baseH, 2.1f, stoneBase);
        DrawCubeShaded((Vector3){ px, baseH + (mainH - baseH) * 0.5f, zPos }, pw, mainH - baseH, 1.95f, gateBrick);
        // 紅磚柱身上交錯白色石帶，接近參考圖校門口的磚石配色
        for (int band = 1; band <= 2; band++) {
            float by = baseH + (mainH - baseH) * ((float)band / 3.0f);
            DrawCubeShaded((Vector3){ px, by, zPos }, pw + 0.08f, 0.24f, 2.02f, stoneBase);
        }
        DrawCubeShaded((Vector3){ px, mainH - 0.35f, zPos }, pw + 0.06f, 0.30f, 1.99f, gateBrickDark);
        if (zPos > -60.0f) {
            CampusDrawCubeWires((Vector3){ px, mainH * 0.5f, zPos }, pw, mainH, 1.95f, outline);
        }

        float topY = mainH + 0.55f;
        DrawCubeShaded((Vector3){ px, topY, zPos }, pw + 0.22f, 0.75f, 2.15f, stoneCrest);
        DrawCubeShaded((Vector3){ px - pw * 0.28f, topY + 0.55f, zPos }, pw * 0.34f, 0.55f, 2.15f, stoneCrest);
        DrawCubeShaded((Vector3){ px + pw * 0.28f, topY + 0.55f, zPos }, pw * 0.34f, 0.55f, 2.15f, stoneCrest);
    }

    DrawCubeShaded((Vector3){ 0.0f, 6.45f, zPos }, 13.0f, 1.55f, 2.1f, beamColor);
    DrawCubeShaded((Vector3){ 0.0f, 5.55f, zPos }, 11.2f, 0.26f, 1.9f, stoneBase);
    DrawCubeShaded((Vector3){ 0.0f, 7.30f, zPos }, 13.3f, 0.20f, 2.24f, gateBrickDark);

    DrawCylinder((Vector3){ 0.0f, 8.8f, zPos }, 0.05f, 0.06f, 3.2f, 8, (Color){ 210, 214, 220, 255 });
    float wavePhase = distance * 0.28f + zPos * 0.12f;
    for (int seg = 0; seg < 4; seg++) {
        float t0 = (float)seg / 4.0f;
        float t1 = (float)(seg + 1) / 4.0f;
        float segW = 0.88f / 4.0f;
        float fx = 0.08f + (t0 + t1) * 0.5f * 0.88f;
        float fy = 9.92f + sinf(wavePhase - t1 * 2.4f) * (0.04f + t1 * 0.08f);
        float fz = zPos + cosf(wavePhase - t1 * 2.2f) * (0.04f + t1 * 0.10f);
        DrawCubeShaded((Vector3){ fx, fy, fz }, segW + 0.02f, 0.52f - t0 * 0.04f, 0.06f, flagColor);
    }
    // 國旗左上角的藍底與黃色小星
    DrawCubeShaded((Vector3){ 0.34f, 10.08f, zPos + 0.07f }, 0.30f, 0.24f, 0.07f, flagBlue);
    DrawCubeShaded((Vector3){ 0.34f, 10.08f, zPos + 0.09f }, 0.10f, 0.10f, 0.06f, flagStar);

    DrawTexturedSignQuad(gTexNtnuGateSign,
                         (Vector3){ 0.0f, 6.45f, zPos + 1.12f },
                         7.4f, 1.25f);
}

static void DrawAdminBuilding(const CampusSystem *campus, float zPos) {
    (void)campus;
    float fog = ComputeViewZFog(zPos);
    float cx = -17.5f;
    float w = 13.5f;
    float h = 14.5f;
    float d = 23.0f;
    float faceX = cx + w * 0.5f;

    Color brickMain = BlendFogColor((Color){ 198, 88, 68, 255 }, fog);
    Color brickDark = BlendFogColor((Color){ 148, 58, 48, 255 }, fog);
    Color brickLight = BlendFogColor((Color){ 224, 118, 90, 255 }, fog);
    Color trimStone = BlendFogColor((Color){ 248, 244, 234, 255 }, fog);
    Color trimShadow = BlendFogColor((Color){ 208, 202, 192, 255 }, fog);
    Color windowPane = BlendFogColor((Color){ 120, 192, 240, 255 }, fog);
    Color archVoid = BlendFogColor((Color){ 46, 58, 76, 255 }, fog);
    Color poolWater = BlendFogColor((Color){ 102, 192, 238, 235 }, fog);
    Color hedgeYellowGreen = BlendFogColor((Color){ 188, 216, 86, 255 }, fog);
    Color shrubGreen = BlendFogColor((Color){ 86, 166, 72, 255 }, fog);

    DrawCubeShaded((Vector3){ cx, h * 0.5f, zPos }, w, h, d, brickMain);
    if (zPos > -60.0f) {
        CampusDrawCubeWires((Vector3){ cx, h * 0.5f, zPos }, w, h, d, (Color){ 74, 36, 30, 120 });
    }
    DrawCubeShaded((Vector3){ cx, h + 0.38f, zPos }, w + 0.45f, 0.76f, d + 0.45f, trimStone);
    DrawCubeShaded((Vector3){ cx, h + 0.06f, zPos }, w + 0.55f, 0.26f, d + 0.55f, brickDark);
    DrawCubeShaded((Vector3){ cx, 4.80f, zPos }, w + 0.25f, 0.28f, d + 0.25f, trimShadow);
    DrawCubeShaded((Vector3){ cx, 9.50f, zPos }, w + 0.25f, 0.28f, d + 0.25f, trimShadow);

    for (int bay = -4; bay <= 4; bay++) {
        float bz = zPos + (float)bay * 2.45f;
        if (fabsf((float)bay) < 1.35f) continue;

        DrawCubeShaded((Vector3){ faceX + 0.07f, h * 0.5f, bz - 1.22f }, 0.34f, h, 0.40f, trimStone);
        DrawCubeShaded((Vector3){ faceX + 0.12f, h * 0.5f, bz - 1.22f }, 0.36f, h * 0.86f, 0.16f, brickLight);

        for (int floor = 0; floor < 3; floor++) {
            float wy = 2.40f + (float)floor * 4.70f;
            DrawCubeShaded((Vector3){ faceX + 0.05f, wy, bz }, 0.18f, 2.25f, 1.95f, trimStone);
            DrawCubeShaded((Vector3){ faceX + 0.09f, wy, bz - 0.48f }, 0.20f, 1.75f, 0.72f, windowPane);
            DrawCubeShaded((Vector3){ faceX + 0.09f, wy, bz + 0.48f }, 0.20f, 1.75f, 0.72f, windowPane);
            DrawCubeShaded((Vector3){ faceX + 0.12f, wy - 1.18f, bz }, 0.30f, 0.22f, 2.15f, trimStone);
        }
    }

    // 面向鏡頭的 +Z 側牆：三層樓各一排米白窗框與藍色玻璃，讓正面不再是一整片紅牆
    float adminFaceZ = zPos + d * 0.5f;
    for (int col = -2; col <= 2; col++) {
        float wx = cx + (float)col * 2.35f;
        for (int floor = 0; floor < 3; floor++) {
            float wy = 2.40f + (float)floor * 4.70f;
            DrawCubeShaded((Vector3){ wx, wy + 0.22f, adminFaceZ + 0.06f }, 1.75f, 2.70f, 0.16f, trimStone);
            DrawCubeShaded((Vector3){ wx - 0.40f, wy, adminFaceZ + 0.12f }, 0.62f, 1.82f, 0.16f, windowPane);
            DrawCubeShaded((Vector3){ wx + 0.40f, wy, adminFaceZ + 0.12f }, 0.62f, 1.82f, 0.16f, windowPane);
            DrawCubeShaded((Vector3){ wx, wy - 1.22f, adminFaceZ + 0.16f }, 1.95f, 0.24f, 0.24f, trimStone);
        }
    }
    // 正面兩側的石造隅柱
    for (int side = -1; side <= 1; side += 2) {
        float qx = cx + (float)side * (w * 0.5f - 0.34f);
        DrawCubeShaded((Vector3){ qx, h * 0.5f, adminFaceZ + 0.05f }, 0.62f, h, 0.14f, trimStone);
    }

    float towerW = 1.85f;
    float towerD = 5.6f;
    float towerCenterX = faceX + towerW * 0.45f;

    DrawCubeShaded((Vector3){ towerCenterX, h * 0.5f + 0.45f, zPos }, towerW, h + 0.9f, towerD, brickMain);
    if (zPos > -60.0f) {
        CampusDrawCubeWires((Vector3){ towerCenterX, h * 0.5f + 0.45f, zPos }, towerW, h + 0.9f, towerD,
                      (Color){ 74, 36, 30, 125 });
    }
    DrawCubeShaded((Vector3){ towerCenterX + 0.08f, (h + 0.9f) * 0.5f, zPos - towerD * 0.5f + 0.28f },
             towerW + 0.16f, h + 0.9f, 0.56f, trimStone);
    DrawCubeShaded((Vector3){ towerCenterX + 0.08f, (h + 0.9f) * 0.5f, zPos + towerD * 0.5f - 0.28f },
             towerW + 0.16f, h + 0.9f, 0.56f, trimStone);

    DrawCubeShaded((Vector3){ towerCenterX + 0.10f, h + 1.25f, zPos }, towerW + 0.30f, 0.95f, towerD + 0.30f, trimStone);
    DrawCubeShaded((Vector3){ towerCenterX + 0.14f, h + 1.90f, zPos }, towerW + 0.14f, 0.52f, 2.1f, brickLight);
    DrawCylinder((Vector3){ towerCenterX + 0.12f, h + 2.65f, zPos }, 0.10f, 1.9f, 1.15f, 3, brickMain);

    DrawCubeShaded((Vector3){ towerCenterX + 0.18f, 1.95f, zPos }, towerW + 0.26f, 3.9f, 3.2f, trimStone);
    DrawCubeShaded((Vector3){ towerCenterX + 0.24f, 1.65f, zPos }, towerW + 0.30f, 3.1f, 2.2f, archVoid);
    DrawSphere((Vector3){ towerCenterX + 0.24f, 3.15f, zPos }, 1.10f, archVoid);

    for (int floor = 1; floor < 3; floor++) {
        float wy = 2.55f + (float)floor * 4.65f;
        DrawCubeShaded((Vector3){ towerCenterX + 0.18f, wy, zPos }, towerW + 0.28f, 2.95f, 4.30f, trimStone);
        for (int wIdx = -1; wIdx <= 1; wIdx++) {
            float wz = zPos + (float)wIdx * 1.25f;
            DrawCubeShaded((Vector3){ towerCenterX + 0.22f, wy + 0.32f, wz }, 0.24f, 1.70f, 0.88f, windowPane);
            DrawCubeShaded((Vector3){ towerCenterX + 0.22f, wy - 0.90f, wz }, 0.26f, 0.52f, 0.88f, trimShadow);
        }
    }

    // 原本的噴水池半徑 4.2 壓在左車道上，而建築立面幾乎貼著路緣，沒有空間放大型水池。
    // 改成縮小路緣與車道邊線之間的小水池（x = -6.88，半徑 0.95），
    // 完全避開車道與建築；矮灌木也縮小並收在人行道範圍內。
    FlushCubeBatch();   // 池水是半透明的，先送出前面排隊的方塊
    float plazaX = -6.88f;
    DrawCylinder((Vector3){ plazaX, 0.02f, zPos }, 0.95f, 1.02f, 0.26f, 14, trimStone);
    DrawCylinder((Vector3){ plazaX, 0.24f, zPos }, 0.84f, 0.84f, 0.10f, 14, poolWater);

    DrawCubeShaded((Vector3){ plazaX, 0.26f, zPos - 3.9f }, 0.90f, 0.52f, 2.0f, hedgeYellowGreen);
    DrawCubeShaded((Vector3){ plazaX, 0.26f, zPos + 3.9f }, 0.90f, 0.52f, 2.0f, hedgeYellowGreen);

    DrawSphereEx((Vector3){ -9.55f, 1.25f, zPos - 8.4f }, 0.85f, 10, 10, shrubGreen);
    DrawSphereEx((Vector3){ -9.55f, 1.25f, zPos + 8.4f }, 0.85f, 10, 10, shrubGreen);
}

// 中正堂：黃色牆面 + 大片白色懸挑屋頂 + 直條藍玻璃窗，依照參考圖重新塑造
static void DrawAuditorium(const CampusSystem *campus, float zPos) {
    (void)campus;
    float fog = ComputeViewZFog(zPos);
    float cx = 13.5f;
    float w = 11.4f;
    float h = 11.2f;
    float d = 14.8f;
    float faceX = cx - w * 0.5f;

    Color wallYellow = BlendFogColor((Color){ 240, 200, 96, 255 }, fog);
    Color wallShade = BlendFogColor((Color){ 216, 172, 74, 255 }, fog);
    Color trimWhite = BlendFogColor((Color){ 252, 249, 240, 255 }, fog);
    Color trimShade = BlendFogColor((Color){ 224, 218, 206, 255 }, fog);
    Color glassBlue = BlendFogColor((Color){ 92, 172, 238, 255 }, fog);
    Color glassDeep = BlendFogColor((Color){ 64, 126, 194, 255 }, fog);
    Color frameDark = BlendFogColor((Color){ 62, 74, 90, 255 }, fog);
    Color stepStone = BlendFogColor((Color){ 232, 228, 218, 255 }, fog);

    DrawGroundShadowDisc(cx - 1.2f, zPos, 7.8f);

    // 主體黃牆與屋頂下緣的陰影帶
    DrawCubeShaded((Vector3){ cx, h * 0.5f, zPos }, w, h, d, wallYellow);
    DrawCubeShaded((Vector3){ cx, h - 0.15f, zPos }, w + 0.1f, 0.30f, d + 0.1f, wallShade);

    // 大片白色懸挑平屋頂
    DrawCubeShaded((Vector3){ cx, h + 0.55f, zPos }, w + 3.0f, 0.95f, d + 3.2f, trimWhite);
    DrawCubeShaded((Vector3){ cx, h + 1.08f, zPos }, w + 2.8f, 0.14f, d + 3.0f, trimShade);
    DrawCubeShaded((Vector3){ cx, h - 0.04f, zPos }, w + 2.0f, 0.22f, d + 2.2f, trimShade);
    for (int rib = -2; rib <= 2; rib++) {
        DrawCubeShaded((Vector3){ faceX - 0.9f, h + 0.08f, zPos + (float)rib * 2.6f },
                       1.6f, 0.18f, 0.34f, trimShade);
    }

    // 面向道路的白色角柱
    for (int side = -1; side <= 1; side += 2) {
        DrawCubeShaded((Vector3){ faceX - 0.06f, h * 0.5f, zPos + (float)side * (d * 0.5f - 0.55f) },
                       0.46f, h, 1.05f, trimWhite);
    }
    DrawCubeShaded((Vector3){ faceX - 0.05f, 1.0f, zPos }, 0.30f, 1.4f, d, trimWhite);

    // 正面上半部：白色外框內一整排直條藍色玻璃窗
    DrawCubeShaded((Vector3){ faceX - 0.04f, 7.60f, zPos }, 0.24f, 5.15f, 9.7f, trimWhite);
    for (int k = -4; k <= 4; k++) {
        float wz = zPos + (float)k * 1.0f;
        Color pane = (k % 2 == 0) ? glassBlue : glassDeep;
        DrawCubeShaded((Vector3){ faceX - 0.13f, 7.60f, wz }, 0.24f, 4.45f, 0.72f, pane);
    }
    DrawCubeShaded((Vector3){ faceX - 0.17f, 7.45f, zPos }, 0.20f, 0.13f, 9.5f, trimWhite);
    DrawCubeShaded((Vector3){ faceX - 0.17f, 8.75f, zPos }, 0.20f, 0.13f, 9.5f, trimWhite);

    // 入口上方的白色雨遮（牌匾改掛到面向跑者來向的 +Z 正面，避免斜視看不清楚）
    DrawCubeShaded((Vector3){ faceX - 0.80f, 4.62f, zPos }, 1.80f, 0.98f, 9.6f, trimWhite);
    DrawCubeShaded((Vector3){ faceX - 0.80f, 4.08f, zPos }, 1.60f, 0.12f, 9.2f, trimShade);

    // 入口玻璃門與白色門框
    DrawCubeShaded((Vector3){ faceX - 0.10f, 2.25f, zPos }, 0.30f, 3.95f, 7.6f, frameDark);
    for (int k = -1; k <= 1; k++) {
        float gz = zPos + (float)k * 2.10f;
        Color pane = (k == 0) ? glassBlue : glassDeep;
        DrawCubeShaded((Vector3){ faceX - 0.18f, 2.15f, gz }, 0.24f, 3.25f, 1.68f, pane);
    }
    for (int k = -1; k <= 1; k += 2) {
        DrawCubeShaded((Vector3){ faceX - 0.22f, 2.15f, zPos + (float)k * 1.05f }, 0.28f, 3.4f, 0.20f, trimWhite);
    }
    DrawCubeShaded((Vector3){ faceX - 0.20f, 4.02f, zPos }, 0.34f, 0.28f, 7.8f, trimWhite);
    for (int side = -1; side <= 1; side += 2) {
        DrawCubeShaded((Vector3){ faceX - 0.18f, 2.25f, zPos + (float)side * 3.55f },
                       0.55f, 4.1f, 0.55f, trimWhite);
    }

    // 入口前三級石階，往道路方向逐級降低
    for (int s = 0; s < 3; s++) {
        float stepH = 0.14f + (float)s * 0.14f;
        DrawCubeShaded((Vector3){ 6.88f + (float)s * 0.30f, stepH * 0.5f, zPos },
                       0.38f, stepH, 9.2f, stepStone);
    }

    // 面向鏡頭的 +Z 側牆：底層白帶、白色門楣與「中正堂」牌匾
    float sideZ = zPos + d * 0.5f;
    DrawCubeShaded((Vector3){ cx, 0.75f, sideZ + 0.05f }, w, 1.5f, 0.14f, trimWhite);
    DrawCubeShaded((Vector3){ cx, 3.60f, sideZ + 0.12f }, w - 0.9f, 1.45f, 0.22f, trimWhite);
    DrawCubeShaded((Vector3){ cx, 2.83f, sideZ + 0.14f }, w - 1.3f, 0.10f, 0.26f, trimShade);
    // 門楣下方中央的藍玻璃入口
    DrawCubeShaded((Vector3){ cx, 1.40f, sideZ + 0.14f }, 3.5f, 2.55f, 0.16f, trimWhite);
    DrawCubeShaded((Vector3){ cx, 1.40f, sideZ + 0.18f }, 3.1f, 2.20f, 0.14f, glassDeep);
    DrawCubeShaded((Vector3){ cx, 1.40f, sideZ + 0.24f }, 0.14f, 2.20f, 0.10f, trimWhite);
    DrawCubeShaded((Vector3){ cx, 1.72f, sideZ + 0.24f }, 3.1f, 0.12f, 0.10f, trimWhite);
    DrawTexturedSignQuad(gTexAuditoriumSign, (Vector3){ cx, 3.60f, sideZ + 0.25f }, 6.2f, 1.065f);

    for (int col = -1; col <= 1; col++) {
        float wx = cx + (float)col * 2.65f;
        DrawCubeShaded((Vector3){ wx, 6.95f, sideZ + 0.07f }, 1.42f, 4.5f, 0.16f, trimWhite);
        DrawCubeShaded((Vector3){ wx, 6.95f, sideZ + 0.14f }, 0.98f, 3.95f, 0.14f,
                       (col % 2 == 0) ? glassBlue : glassDeep);
    }
    for (int side = -1; side <= 1; side += 2) {
        DrawCubeShaded((Vector3){ cx + (float)side * (w * 0.5f - 0.42f), h * 0.5f, sideZ + 0.06f },
                       0.78f, h, 0.16f, trimWhite);
    }
}

static void DrawPuBuilding(const CampusSystem *campus, float zPos) {
    (void)campus;
    float fog = ComputeViewZFog(zPos);
    float cx = -13.5f;
    float w = 8.5f;
    float h = 9.6f;
    float d = 14.0f;
    float faceX = cx + w * 0.5f + 0.05f;

    Color brickTone = BlendFogColor((Color){ 214, 126, 76, 255 }, fog);
    Color brickDark = BlendFogColor((Color){ 162, 84, 50, 255 }, fog);
    Color brickLight = BlendFogColor((Color){ 234, 152, 100, 255 }, fog);
    Color glass = BlendFogColor((Color){ 114, 190, 242, 255 }, fog);
    Color glassDeep = BlendFogColor((Color){ 84, 156, 214, 255 }, fog);
    Color stoneTrim = BlendFogColor((Color){ 248, 242, 230, 255 }, fog);
    Color acBody = BlendFogColor((Color){ 214, 222, 228, 255 }, fog);
    Color acGrille = BlendFogColor((Color){ 122, 134, 146, 255 }, fog);

    DrawGroundShadowDisc(cx + 1.0f, zPos, 6.2f);
    DrawCubeShaded((Vector3){ cx, h * 0.5f, zPos }, w, h, d, brickTone);
    // 一樓石造基座與屋頂女牆
    DrawCubeShaded((Vector3){ cx, 0.60f, zPos }, w + 0.26f, 1.20f, d + 0.26f, stoneTrim);
    if (zPos > -60.0f) {
        CampusDrawCubeWires((Vector3){ cx, h * 0.5f, zPos }, w, h, d, (Color){ 82, 40, 32, 110 });
    }
    DrawCubeShaded((Vector3){ cx, h + 0.22f, zPos }, w + 0.6f, 0.44f, d + 0.6f, stoneTrim);
    DrawCubeShaded((Vector3){ cx, h + 0.66f, zPos }, w + 0.32f, 0.52f, d + 0.32f, brickTone);
    DrawCubeShaded((Vector3){ cx, h + 0.99f, zPos }, w + 0.62f, 0.16f, d + 0.62f, stoneTrim);

    for (int floor = 1; floor <= 2; floor++) {
        float fy = (float)floor * 3.2f;
        DrawCubeShaded((Vector3){ cx, fy, zPos }, w + 0.5f, 0.30f, d + 0.4f, stoneTrim);
        DrawCubeShaded((Vector3){ cx, fy - 0.24f, zPos }, w + 0.26f, 0.16f, d + 0.20f, brickDark);
    }

    float edgeZ[2] = { zPos - d * 0.5f + 0.42f, zPos + d * 0.5f - 0.42f };
    for (int e = 0; e < 2; e++) {
        for (int b = 0; b < 6; b++) {
            float by = 1.30f + (float)b * 1.55f;
            Color c = (b % 2 == 0) ? brickLight : stoneTrim;
            DrawCubeShaded((Vector3){ faceX + 0.03f, by, edgeZ[e] }, 0.30f, 0.68f, 0.84f, c);
        }
    }

    // 面向道路的入口門廊：白色的柱子與深色玻璃門
    float span = d * 0.78f;
    float step = span / 3.0f;
    float startZ = zPos - span * 0.5f;
    DrawCubeShaded((Vector3){ faceX - 0.45f, 1.76f, zPos }, 0.35f, 3.35f, span + 1.2f, (Color){ 68, 76, 88, 255 });
    DrawCubeShaded((Vector3){ faceX + 0.02f, 1.62f, zPos }, 0.20f, 2.62f, 2.15f, glassDeep);
    DrawCubeShaded((Vector3){ faceX + 0.05f, 1.62f, zPos }, 0.18f, 2.62f, 0.14f, stoneTrim);
    DrawCubeShaded((Vector3){ faceX, 3.42f, zPos }, 0.85f, 0.52f, span + 1.6f, stoneTrim);
    for (int i = 0; i < 4; i++) {
        float pz = startZ + (float)i * step;
        DrawCubeShaded((Vector3){ faceX, 0.35f, pz }, 0.92f, 0.70f, 0.92f, stoneTrim);
        DrawCubeShaded((Vector3){ faceX, 1.62f, pz }, 0.70f, 2.25f, 0.70f, stoneTrim);
        DrawCubeShaded((Vector3){ faceX, 2.94f, pz }, 0.96f, 0.32f, 0.96f, brickDark);
    }

    // 道路側（+X）兩層樓的窗戶
    for (int floor = 1; floor < 3; floor++) {
        float wy = 1.65f + (float)floor * 3.2f;
        for (int i = -2; i <= 2; i++) {
            float wz = zPos + (float)i * 2.3f;
            DrawCubeShaded((Vector3){ faceX + 0.03f, wy + 0.74f, wz }, 0.22f, 0.16f, 1.32f, brickDark);
            DrawCubeShaded((Vector3){ faceX + 0.02f, wy, wz }, 0.16f, 1.30f, 1.18f, stoneTrim);
            DrawCubeShaded((Vector3){ faceX + 0.05f, wy - 0.68f, wz }, 0.24f, 0.14f, 1.36f, stoneTrim);
            DrawCubeShaded((Vector3){ faceX + 0.07f, wy, wz }, 0.17f, 0.98f, 0.86f, (i % 2 == 0) ? glass : glassDeep);
            DrawCubeShaded((Vector3){ faceX + 0.09f, wy, wz }, 0.16f, 0.98f, 0.10f, stoneTrim);
        }
    }

    // 正面（+Z）四欄窗戶 + 窗下冷氣機，呼應參考圖的橘磚校舍
    float faceZ = zPos + d * 0.5f;
    for (int floor = 1; floor < 3; floor++) {
        float wy = 1.65f + (float)floor * 3.2f;
        for (int i = 0; i < 4; i++) {
            float wx = cx + ((float)i - 1.5f) * 1.92f;
            DrawCubeShaded((Vector3){ wx, wy, faceZ + 0.03f }, 1.36f, 1.34f, 0.14f, stoneTrim);
            DrawCubeShaded((Vector3){ wx, wy, faceZ + 0.10f }, 1.04f, 1.04f, 0.14f,
                           ((i + floor) % 2 == 0) ? glass : glassDeep);
            DrawCubeShaded((Vector3){ wx, wy, faceZ + 0.13f }, 0.10f, 1.04f, 0.12f, stoneTrim);
            DrawCubeShaded((Vector3){ wx, wy - 0.78f, faceZ + 0.12f }, 1.46f, 0.14f, 0.22f, stoneTrim);
            if ((i + floor) % 2 == 0) {
                DrawCubeShaded((Vector3){ wx + 0.42f, wy - 1.02f, faceZ + 0.16f }, 0.56f, 0.36f, 0.24f, acBody);
                DrawCubeShaded((Vector3){ wx + 0.42f, wy - 1.02f, faceZ + 0.29f }, 0.42f, 0.24f, 0.05f, acGrille);
            }
        }
    }
}

// 文薈廳：紅磚牆體、米白石材基座與窗框、紅瓦屋頂，正面是大片玻璃門廳
static void DrawWenhuiHall(const CampusSystem *campus, float zPos) {
    (void)campus;
    float fog = ComputeViewZFog(zPos);
    float cx = 13.5f;
    float w = 9.0f;
    float h = 9.0f;
    float d = 13.0f;

    Color brickMain = BlendFogColor((Color){ 200, 90, 70, 255 }, fog);
    Color brickShade = ShadeColor(brickMain, 0.85f);
    Color trimStone = BlendFogColor((Color){ 248, 244, 234, 255 }, fog);
    Color roofTile = BlendFogColor((Color){ 190, 76, 58, 255 }, fog);
    Color windowGlass = BlendFogColor((Color){ 120, 192, 240, 255 }, fog);
    Color windowDeep = BlendFogColor((Color){ 92, 160, 218, 255 }, fog);

    DrawGroundShadowDisc(cx - 1.0f, zPos, 6.4f);
    DrawCubeShaded((Vector3){ cx, 0.35f, zPos }, w + 0.55f, 0.70f, d + 0.55f, trimStone);
    DrawCubeShaded((Vector3){ cx, h * 0.5f, zPos }, w, h, d, brickMain);
    DrawCubeShaded((Vector3){ cx + w * 0.44f, h * 0.5f, zPos }, w * 0.12f, h, d + 0.08f, brickShade);
    if (zPos > -60.0f) {
        CampusDrawCubeWires((Vector3){ cx, h * 0.5f, zPos }, w, h, d, (Color){ 88, 68, 56, 105 });
    }
    DrawCubeShaded((Vector3){ cx, 4.72f, zPos }, w + 0.28f, 0.22f, d + 0.28f, trimStone);
    DrawCubeShaded((Vector3){ cx, h + 0.34f, zPos }, w + 0.62f, 0.52f, d + 0.62f, trimStone);
    DrawCubeShaded((Vector3){ cx, h + 0.78f, zPos }, w + 0.86f, 0.42f, d + 0.86f, roofTile);
    DrawCubeShaded((Vector3){ cx, h + 1.05f, zPos }, w + 0.30f, 0.16f, d + 0.30f, trimStone);

    // 面向道路的 -X 側牆：兩排白框窗戶與石造壁柱
    float sideX = cx - w * 0.5f - 0.04f;
    const float pilasterZ[4] = { -5.45f, -1.70f, 1.70f, 5.45f };
    for (int p = 0; p < 4; p++) {
        DrawCubeShaded((Vector3){ sideX + 0.02f, h * 0.5f, zPos + pilasterZ[p] }, 0.20f, h, 0.36f, trimStone);
    }
    for (int row = 0; row < 2; row++) {
        float wy = 3.05f + (float)row * 3.25f;
        for (int col = -1; col <= 1; col++) {
            float wz = zPos + (float)col * 3.4f;
            DrawCubeShaded((Vector3){ sideX, wy, wz }, 0.18f, 2.20f, 2.00f, trimStone);
            DrawCubeShaded((Vector3){ sideX - 0.06f, wy, wz - 0.38f }, 0.16f, 1.78f, 0.74f,
                           (row + col) % 2 == 0 ? windowGlass : windowDeep);
            DrawCubeShaded((Vector3){ sideX - 0.06f, wy, wz + 0.38f }, 0.16f, 1.78f, 0.74f,
                           (row + col) % 2 == 0 ? windowDeep : windowGlass);
            DrawCubeShaded((Vector3){ sideX - 0.09f, wy, wz }, 0.18f, 1.78f, 0.10f, trimStone);
            DrawCubeShaded((Vector3){ sideX - 0.09f, wy - 1.16f, wz }, 0.24f, 0.20f, 2.24f, trimStone);
        }
    }

    // 正面（+Z）大片玻璃門廳：石材外框 + 三面藍色玻璃 + 白色窗格
    float frontGlassZ = zPos + d * 0.5f + 0.08f;
    DrawCubeShaded((Vector3){ cx, 4.55f, frontGlassZ }, 7.7f, 6.6f, 0.30f, trimStone);
    for (int p = -1; p <= 1; p++) {
        float px = cx + (float)p * 2.35f;
        Color pane = (p == 0) ? windowGlass : windowDeep;
        DrawCubeShaded((Vector3){ px, 4.45f, frontGlassZ + 0.08f }, 2.08f, 5.70f, 0.26f, pane);
        // 玻璃上的斜向反光
        DrawCubeShaded((Vector3){ px - 0.28f, 5.55f, frontGlassZ + 0.22f }, 0.55f, 1.55f, 0.04f,
                       BlendFogColor((Color){ 190, 228, 252, 255 }, fog));
    }
    for (int m = -1; m <= 1; m += 2) {
        float mx = cx + (float)m * 1.18f;
        DrawCubeShaded((Vector3){ mx, 4.45f, frontGlassZ + 0.18f }, 0.14f, 5.70f, 0.14f, trimStone);
    }
    DrawCubeShaded((Vector3){ cx, 5.42f, frontGlassZ + 0.18f }, 7.2f, 0.16f, 0.14f, trimStone);
    DrawCubeShaded((Vector3){ cx, 7.88f, frontGlassZ + 0.18f }, 7.4f, 0.30f, 0.14f, trimStone);
    DrawCubeShaded((Vector3){ cx, 1.25f, frontGlassZ + 0.12f }, 7.4f, 0.34f, 0.20f, trimStone);

    // 正面兩側的紅磚牆與窄窗
    float faceZ = zPos + d * 0.5f;
    for (int side = -1; side <= 1; side += 2) {
        float wx = cx + (float)side * 4.12f;
        for (int row = 0; row < 2; row++) {
            float wy = 3.05f + (float)row * 3.25f;
            DrawCubeShaded((Vector3){ wx, wy, faceZ + 0.06f }, 0.66f, 2.05f, 0.14f, trimStone);
            DrawCubeShaded((Vector3){ wx, wy, faceZ + 0.13f }, 0.42f, 1.70f, 0.12f,
                           (side + row) % 2 == 0 ? windowGlass : windowDeep);
        }
    }
    for (int side = -1; side <= 1; side += 2) {
        DrawCubeShaded((Vector3){ cx + (float)side * (w * 0.5f - 0.24f), h * 0.5f, faceZ + 0.07f },
                       0.50f, h, 0.16f, trimStone);
    }
}

static void DrawSunlightAvenue(float scrollMod) {
    float period = 10.0f;
    float s = fmodf(scrollMod, period);
    for (int k = 0; k < 20; k++) {
        float z = 10.0f - (float)k * period + s;
        if (z < -150.0f) break;
        // 用不透明的暖黃色取代半透明方塊，才能跟其他方塊一起批次送出
        DrawCubeShaded((Vector3){ -6.2f, 0.06f, z }, 0.6f, 0.04f, 4.5f,
                 (Color){ 250, 240, 196, 255 });
        DrawCubeShaded((Vector3){ 6.2f, 0.06f, z + 5.0f }, 0.6f, 0.04f, 4.5f,
                 (Color){ 250, 240, 196, 255 });
    }
}

// 操場：參考圖中的寶藍色 PU 跑道、白色跑道線與鮮綠草皮
static void DrawTrackField(float zPos) {
    float fog = ComputeViewZFog(zPos);
    Color trackBlue = BlendFogColor((Color){ 64, 156, 236, 255 }, fog);
    Color trackDeep = BlendFogColor((Color){ 50, 134, 214, 255 }, fog);
    Color infieldGreen = BlendFogColor((Color){ 122, 206, 88, 255 }, fog);
    Color lineWhite = BlendFogColor((Color){ 250, 250, 248, 255 }, fog);

    DrawCubeShaded((Vector3){ 13.5f, 0.14f, zPos }, 7.6f, 0.28f, 20.0f, trackBlue);
    DrawCubeShaded((Vector3){ 13.5f, 0.12f, zPos }, 7.62f, 0.10f, 20.02f, trackDeep);
    DrawCubeShaded((Vector3){ 13.5f, 0.24f, zPos }, 4.2f, 0.28f, 13.0f, infieldGreen);

    // 草皮四周白線
    DrawCubeShaded((Vector3){ 11.42f, 0.30f, zPos }, 0.12f, 0.04f, 13.1f, lineWhite);
    DrawCubeShaded((Vector3){ 15.58f, 0.30f, zPos }, 0.12f, 0.04f, 13.1f, lineWhite);
    DrawCubeShaded((Vector3){ 13.5f, 0.30f, zPos - 6.48f }, 4.28f, 0.04f, 0.12f, lineWhite);
    DrawCubeShaded((Vector3){ 13.5f, 0.30f, zPos + 6.48f }, 4.28f, 0.04f, 0.12f, lineWhite);

    // 左右兩側各三條白色跑道線
    const float laneLines[6] = { 9.82f, 10.58f, 11.30f, 15.70f, 16.42f, 17.18f };
    for (int i = 0; i < 6; i++) {
        DrawCubeShaded((Vector3){ laneLines[i], 0.295f, zPos }, 0.10f, 0.035f, 19.6f, lineWhite);
    }
    DrawCubeShaded((Vector3){ 9.72f, 0.30f, zPos }, 0.12f, 0.04f, 19.8f, lineWhite);
    DrawCubeShaded((Vector3){ 17.28f, 0.30f, zPos }, 0.12f, 0.04f, 19.8f, lineWhite);
}

// 圓弧量體是由三根並排的垂直圓柱疊出膠囊形平面，每層可單獨指定半徑與顏色
static void DrawLibraryPillSlice(float cx, float zPos, float radius, float yBase,
                                 float height, Color col) {
    const float offsets[3] = { -2.0f, 0.0f, 2.0f };
    for (int i = 0; i < 3; i++) {
        DrawCylinder((Vector3){ cx, yBase, zPos + offsets[i] },
                     radius, radius, height, 18, col);
    }
}

// 總圖書館：參考圖中的弧形紅磚建築，外牆是環繞的藍色玻璃帶與米白石材基座
static void DrawMainLibrary(const CampusSystem *campus, float zPos) {
    (void)campus;
    float fog = ComputeViewZFog(zPos);
    float cx = -14.0f;
    float h = 16.0f;
    float radius = 5.0f;

    Color brickMain = BlendFogColor((Color){ 208, 96, 72, 255 }, fog);
    Color brickShade = BlendFogColor((Color){ 178, 76, 58, 255 }, fog);
    Color baseStone = BlendFogColor((Color){ 242, 236, 224, 255 }, fog);
    Color trimCream = BlendFogColor((Color){ 252, 248, 238, 255 }, fog);
    Color glassBlue = BlendFogColor((Color){ 98, 176, 238, 255 }, fog);
    Color glassDeep = BlendFogColor((Color){ 72, 140, 206, 255 }, fog);
    Color roofCol = BlendFogColor((Color){ 176, 182, 190, 255 }, fog);

    DrawGroundShadowDisc(cx + 1.2f, zPos, 7.2f);

    // 紅磚主體：上段略深的色帶讓圓弧更有層次
    DrawLibraryPillSlice(cx, zPos, radius, 0.0f, h, brickMain);
    DrawLibraryPillSlice(cx, zPos, radius + 0.015f, h - 2.1f, 2.1f, brickShade);

    // 一樓石材基座與壓頂
    DrawLibraryPillSlice(cx, zPos, radius + 0.06f, 0.0f, 1.40f, baseStone);
    DrawLibraryPillSlice(cx, zPos, radius + 0.09f, 1.40f, 0.14f, trimCream);

    // 四道環繞建築的細長藍色玻璃帶，上下各加一條薄米白窗台；
    // 玻璃帶收窄、窗台收薄，讓紅磚牆面占比更大，比較像弧形紅磚圖書館而不是條紋燈塔
    for (int band = 0; band < 4; band++) {
        float bandY = 3.15f + (float)band * 3.10f;
        Color pane = (band % 2 == 0) ? glassBlue : glassDeep;
        DrawLibraryPillSlice(cx, zPos, radius + 0.085f, bandY - 0.12f, 0.12f, trimCream);
        DrawLibraryPillSlice(cx, zPos, radius + 0.055f, bandY, 0.92f, pane);
        DrawLibraryPillSlice(cx, zPos, radius + 0.085f, bandY + 0.92f, 0.12f, trimCream);
    }

    // 屋頂壓頂與頂版
    DrawLibraryPillSlice(cx, zPos, radius + 0.10f, h - 0.34f, 0.34f, trimCream);
    DrawLibraryPillSlice(cx, zPos, radius - 0.20f, h, 0.36f, roofCol);

    // 面向道路的入口門廳：米白石框 + 藍色玻璃門 + 懸挑雨遮
    float surroundX = cx + 4.45f;
    DrawCubeShaded((Vector3){ surroundX, 2.62f, zPos }, 1.10f, 5.24f, 5.8f, baseStone);
    DrawCubeShaded((Vector3){ surroundX + 0.54f, 2.25f, zPos }, 0.16f, 3.75f, 4.55f, glassDeep);
    DrawCubeShaded((Vector3){ surroundX + 0.60f, 2.25f, zPos - 1.52f }, 0.14f, 3.75f, 0.14f, trimCream);
    DrawCubeShaded((Vector3){ surroundX + 0.60f, 2.25f, zPos }, 0.14f, 3.75f, 0.14f, trimCream);
    DrawCubeShaded((Vector3){ surroundX + 0.60f, 2.25f, zPos + 1.52f }, 0.14f, 3.75f, 0.14f, trimCream);
    DrawCubeShaded((Vector3){ surroundX + 0.58f, 3.40f, zPos }, 0.16f, 0.16f, 4.55f, trimCream);
    DrawCubeShaded((Vector3){ cx + 5.02f, 5.32f, zPos }, 1.35f, 0.34f, 6.4f, trimCream);
    DrawCubeShaded((Vector3){ cx + 5.02f, 5.08f, zPos }, 1.15f, 0.14f, 6.0f, baseStone);

    // 入口階梯
    for (int s = 0; s < 3; s++) {
        float stepH = 0.14f + (float)s * 0.14f;
        DrawCubeShaded((Vector3){ cx + 5.72f - (float)s * 0.32f, stepH * 0.5f, zPos },
                       0.38f, stepH, 6.2f, baseStone);
    }
}

// ---------------------------------------------------------------------------
// 新增的 5 個參考場景，以及棕櫚步道
// ---------------------------------------------------------------------------

// 沿著 X 面（面向道路）排出一整片校舍窗戶；ac 的 alpha 設為 0 就不畫冷氣機
static void DrawClassroomWindowGridX(float faceX, float zCenter, float spanZ,
                                     bool facingPlusX, int floors, int cols,
                                     float firstY, float floorStep, float frameW,
                                     Color trim, Color glassA, Color glassB, Color ac) {
    float dir = facingPlusX ? 1.0f : -1.0f;
    for (int f = 0; f < floors; f++) {
        float wy = firstY + (float)f * floorStep;
        for (int c = 0; c < cols; c++) {
            float wz = zCenter + ((float)c - (float)(cols - 1) * 0.5f) * (spanZ / (float)cols);
            Color pane = ((f + c) % 2 == 0) ? glassA : glassB;
            DrawSideWindowX(faceX, wy, wz, facingPlusX, frameW, trim, pane);
            if (ac.a != 0 && ((f * 2 + c) % 5 == 0)) {
                DrawCubeShaded((Vector3){ faceX + dir * 0.22f, wy - frameW * 0.72f, wz + frameW * 0.46f },
                               0.24f, 0.34f, 0.56f, ac);
            }
        }
    }
}

// 沿著 +Z 面（面向鏡頭）排出校舍窗戶
static void DrawClassroomWindowGridZ(float faceZ, float xCenter, float spanX,
                                     int floors, int cols, float firstY, float floorStep,
                                     float frameW, Color trim, Color glassA, Color glassB) {
    for (int f = 0; f < floors; f++) {
        float wy = firstY + (float)f * floorStep;
        for (int c = 0; c < cols; c++) {
            float wx = xCenter + ((float)c - (float)(cols - 1) * 0.5f) * (spanX / (float)cols);
            DrawSideWindowZ(wx, wy, faceZ, frameW, trim, ((f + c) % 2 == 0) ? glassA : glassB);
        }
    }
}

// 參考圖 1：不規則折面銀灰量體的美術館，入口是大片藍色玻璃與白色門框
static void DrawSilverHall(const CampusSystem *campus, float zPos) {
    (void)campus;
    float fog = ComputeViewZFog(zPos);
    float cx = -16.0f;
    float w = 10.0f;
    float d = 14.0f;
    float faceX = cx + w * 0.5f;

    Color silverLight = BlendFogColor((Color){ 228, 234, 242, 255 }, fog);
    Color silverMid = BlendFogColor((Color){ 188, 198, 212, 255 }, fog);
    Color silverDark = BlendFogColor((Color){ 146, 158, 176, 255 }, fog);
    Color silverDeep = BlendFogColor((Color){ 112, 126, 148, 255 }, fog);
    Color glassBlue = BlendFogColor((Color){ 104, 174, 236, 255 }, fog);
    Color glassDeep = BlendFogColor((Color){ 70, 136, 204, 255 }, fog);
    Color glassLight = BlendFogColor((Color){ 156, 208, 248, 255 }, fog);
    Color frameWhite = BlendFogColor((Color){ 244, 248, 252, 255 }, fog);
    Color brickRed = BlendFogColor((Color){ 204, 92, 68, 255 }, fog);
    Color creamTrim = BlendFogColor((Color){ 246, 240, 228, 255 }, fog);
    Color winCol = BlendFogColor((Color){ 118, 188, 240, 255 }, fog);
    Color winDeep = BlendFogColor((Color){ 84, 152, 212, 255 }, fog);

    DrawGroundShadowDisc(cx + 1.0f, zPos, 7.4f);

    // 淺色基座與入口石階
    DrawCubeShaded((Vector3){ cx, 0.24f, zPos }, w + 1.2f, 0.48f, d + 1.6f, silverDark);
    for (int s = 0; s < 3; s++) {
        float sh = 0.14f + (float)s * 0.14f;
        DrawCubeShaded((Vector3){ faceX + 1.35f - (float)s * 0.30f, sh * 0.5f, zPos },
                       0.34f, sh, 4.6f, frameWhite);
    }

    // 主量體：由下而上退縮、錯位，做出摺紙般的不規則銀灰幾何
    DrawCubeShaded((Vector3){ cx, 3.9f, zPos }, w, 7.8f, d, silverMid);
    DrawCubeShaded((Vector3){ cx - 0.5f, 8.9f, zPos - 0.6f }, w * 0.80f, 2.2f, d * 0.76f, silverLight);
    DrawCubeShaded((Vector3){ cx + 0.2f, 10.9f, zPos + 0.7f }, w * 0.56f, 1.8f, d * 0.50f, silverDark);
    DrawCubeShaded((Vector3){ cx + 0.5f, 12.4f, zPos - 0.3f }, w * 0.34f, 1.2f, d * 0.30f, silverLight);
    DrawCubeShaded((Vector3){ cx + 0.6f, 13.15f, zPos - 0.3f }, w * 0.18f, 0.30f, d * 0.16f, glassDeep);
    DrawCubeShaded((Vector3){ cx + 0.7f, 13.55f, zPos - 0.3f }, 1.0f, 0.50f, 1.2f, silverDeep);

    // 面向道路的大片玻璃帷幕與白色入口門框
    DrawCubeShaded((Vector3){ faceX + 0.10f, 4.6f, zPos }, 0.24f, 7.4f, 7.2f, frameWhite);
    DrawCubeShaded((Vector3){ faceX + 0.24f, 4.5f, zPos }, 0.18f, 6.9f, 6.5f, glassDeep);
    for (int c = -1; c <= 1; c++) {
        float gz = zPos + (float)c * 2.1f;
        DrawCubeShaded((Vector3){ faceX + 0.34f, 4.8f, gz }, 0.12f, 6.2f, 1.75f,
                       (c == 0) ? glassBlue : glassLight);
    }
    DrawCubeShaded((Vector3){ faceX + 0.42f, 3.8f, zPos - 3.35f }, 0.55f, 7.6f, 0.65f, frameWhite);
    DrawCubeShaded((Vector3){ faceX + 0.42f, 3.8f, zPos + 3.35f }, 0.55f, 7.6f, 0.65f, frameWhite);
    DrawCubeShaded((Vector3){ faceX + 0.42f, 7.75f, zPos }, 0.55f, 0.65f, 7.35f, frameWhite);

    // 玻璃門與門框
    DrawCubeShaded((Vector3){ faceX + 0.48f, 1.55f, zPos }, 0.18f, 2.9f, 2.9f, glassBlue);
    DrawCubeShaded((Vector3){ faceX + 0.58f, 1.55f, zPos - 0.78f }, 0.12f, 2.7f, 0.12f, frameWhite);
    DrawCubeShaded((Vector3){ faceX + 0.58f, 1.55f, zPos + 0.78f }, 0.12f, 2.7f, 0.12f, frameWhite);
    DrawCubeShaded((Vector3){ faceX + 0.58f, 2.62f, zPos }, 0.12f, 0.14f, 1.75f, frameWhite);

    // 玻璃兩側的折板，讓量體有斜切面的錯覺
    for (int p = 0; p < 4; p++) {
        float pz = zPos + ((p < 2) ? -1.0f : 1.0f) * (4.4f + (float)(p % 2) * 1.2f);
        float ph = 6.0f - (float)(p % 2) * 1.6f;
        DrawCubeShaded((Vector3){ faceX + 0.13f, 1.1f + ph * 0.5f, pz }, 0.14f, ph, 1.25f,
                       (p % 2 == 0) ? silverDark : silverLight);
    }

    // 面向鏡頭的 +Z 面：大片玻璃帷幕、白色入口門框與折面銀板
    float sideZ = zPos + d * 0.5f;

    // 中央玻璃帷幕
    DrawCubeShaded((Vector3){ cx, 4.35f, sideZ + 0.08f }, 6.8f, 6.5f, 0.24f, frameWhite);
    DrawCubeShaded((Vector3){ cx, 4.30f, sideZ + 0.22f }, 6.1f, 5.9f, 0.18f, glassDeep);
    for (int c = -1; c <= 1; c++) {
        DrawCubeShaded((Vector3){ cx + (float)c * 2.0f, 4.55f, sideZ + 0.32f },
                       1.75f, 5.35f, 0.14f, (c == 0) ? glassBlue : glassLight);
    }
    DrawCubeShaded((Vector3){ cx, 4.55f, sideZ + 0.40f }, 6.0f, 0.12f, 0.12f, frameWhite);
    DrawCubeShaded((Vector3){ cx, 1.25f, sideZ + 0.40f }, 6.0f, 0.24f, 0.12f, frameWhite);

    // 白色入口門框、玻璃門與階梯
    DrawCubeShaded((Vector3){ cx - 3.55f, 3.70f, sideZ + 0.42f }, 0.62f, 7.40f, 0.55f, frameWhite);
    DrawCubeShaded((Vector3){ cx + 3.55f, 3.70f, sideZ + 0.42f }, 0.62f, 7.40f, 0.55f, frameWhite);
    DrawCubeShaded((Vector3){ cx, 7.55f, sideZ + 0.42f }, 7.72f, 0.62f, 0.55f, frameWhite);
    DrawCubeShaded((Vector3){ cx, 1.55f, sideZ + 0.52f }, 2.9f, 2.9f, 0.18f, glassBlue);
    DrawCubeShaded((Vector3){ cx - 0.78f, 1.55f, sideZ + 0.62f }, 0.12f, 2.7f, 0.12f, frameWhite);
    DrawCubeShaded((Vector3){ cx + 0.78f, 1.55f, sideZ + 0.62f }, 0.12f, 2.7f, 0.12f, frameWhite);
    DrawCubeShaded((Vector3){ cx, 2.62f, sideZ + 0.62f }, 1.75f, 0.14f, 0.12f, frameWhite);
    for (int s = 0; s < 3; s++) {
        float sh = 0.14f + (float)s * 0.14f;
        DrawCubeShaded((Vector3){ cx, sh * 0.5f, sideZ + 1.35f - (float)s * 0.30f },
                       4.6f, sh, 0.34f, frameWhite);
    }

    // 玻璃兩側的銀灰折板與窄窗
    for (int side = -1; side <= 1; side += 2) {
        for (int p = 0; p < 2; p++) {
            float px = cx + (float)side * (4.25f + (float)p * 0.85f);
            float ph = 5.6f - (float)p * 1.5f;
            DrawCubeShaded((Vector3){ px, 1.1f + ph * 0.5f, sideZ + 0.14f },
                           0.72f, ph, 0.18f, (p % 2 == 0) ? silverLight : silverDark);
        }
        for (int row = 0; row < 2; row++) {
            DrawSideWindowZ(cx + (float)side * 4.55f, 2.3f + (float)row * 2.4f, sideZ,
                            1.0f, frameWhite, (row == 0) ? glassBlue : glassDeep);
        }
    }

    // 上層小窗
    for (int col = -1; col <= 1; col++) {
        DrawCubeShaded((Vector3){ cx - 0.5f + (float)col * 2.0f, 9.0f, zPos + 4.72f },
                       1.0f, 0.8f, 0.14f, glassDeep);
    }

    // 右側紅磚配樓，重現參考圖裡被兩側磚樓框住的構圖
    float bx = 16.5f;
    float bw = 9.4f;
    float bh = 12.2f;
    float bd = 14.8f;
    float bFaceX = bx - bw * 0.5f;
    DrawGroundShadowDisc(bx - 1.0f, zPos, 6.8f);
    DrawCubeShaded((Vector3){ bx, bh * 0.5f, zPos }, bw, bh, bd, brickRed);
    DrawCubeShaded((Vector3){ bx, 0.55f, zPos }, bw + 0.25f, 1.1f, bd + 0.25f, creamTrim);
    DrawCubeShaded((Vector3){ bx, bh + 0.24f, zPos }, bw + 0.65f, 0.48f, bd + 0.65f, silverMid);
    DrawCubeShaded((Vector3){ bx, bh + 0.58f, zPos }, bw + 0.35f, 0.28f, bd + 0.35f, silverDark);
    for (int f = 1; f <= 3; f++) {
        DrawCubeShaded((Vector3){ bx, (float)f * 2.9f, zPos }, bw + 0.2f, 0.20f, bd + 0.2f, creamTrim);
    }
    DrawClassroomWindowGridX(bFaceX, zPos, bd * 0.72f, false, 3, 4, 2.35f, 2.9f, 1.25f,
                             creamTrim, winCol, winDeep, (Color){ 0, 0, 0, 0 });
    DrawClassroomWindowGridZ(zPos + bd * 0.5f, bx, bw * 0.68f, 3, 4, 2.35f, 2.9f, 1.2f,
                             creamTrim, winCol, winDeep);
}

// 參考圖 2：成排窗戶與冷氣機的大型紅磚校舍
static void DrawClassroomComplex(const CampusSystem *campus, float zPos) {
    (void)campus;
    float fog = ComputeViewZFog(zPos);
    Color brickMain = BlendFogColor((Color){ 204, 94, 72, 255 }, fog);
    Color brickLight = BlendFogColor((Color){ 226, 122, 92, 255 }, fog);
    Color brickDark = BlendFogColor((Color){ 168, 68, 52, 255 }, fog);
    Color trim = BlendFogColor((Color){ 246, 240, 228, 255 }, fog);
    Color roof = BlendFogColor((Color){ 150, 158, 170, 255 }, fog);
    Color roofDark = BlendFogColor((Color){ 108, 116, 130, 255 }, fog);
    Color glassA = BlendFogColor((Color){ 116, 188, 242, 255 }, fog);
    Color glassB = BlendFogColor((Color){ 82, 152, 216, 255 }, fog);
    Color ac = BlendFogColor((Color){ 214, 220, 226, 255 }, fog);

    // 右側主校舍
    float cx = 16.8f;
    float w = 13.6f;
    float h = 15.8f;
    float d = 20.0f;
    float faceX = cx - w * 0.5f;

    DrawGroundShadowDisc(cx - 1.0f, zPos, 9.0f);
    DrawCubeShaded((Vector3){ cx, h * 0.5f, zPos }, w, h, d, brickMain);
    DrawCubeShaded((Vector3){ cx, 0.70f, zPos }, w + 0.28f, 1.40f, d + 0.28f, trim);
    DrawCubeShaded((Vector3){ cx, h + 0.25f, zPos }, w + 0.80f, 0.50f, d + 0.80f, roof);
    DrawCubeShaded((Vector3){ cx, h + 0.62f, zPos }, w + 0.45f, 0.28f, d + 0.45f, roofDark);
    for (int f = 1; f <= 4; f++) {
        float fy = (float)f * 3.05f;
        DrawCubeShaded((Vector3){ cx, fy, zPos }, w + 0.22f, 0.22f, d + 0.22f, trim);
    }
    DrawClassroomWindowGridX(faceX, zPos, d * 0.82f, false, 5, 7, 2.45f, 2.95f, 1.32f,
                             trim, glassA, glassB, ac);
    DrawClassroomWindowGridZ(zPos + d * 0.5f, cx, w * 0.80f, 5, 5, 2.45f, 2.95f, 1.28f,
                             trim, glassA, glassB);
    DrawCubeShaded((Vector3){ faceX - 0.10f, h * 0.5f, zPos - d * 0.5f + 0.4f }, 0.22f, h, 0.45f, trim);
    DrawCubeShaded((Vector3){ faceX - 0.10f, h * 0.5f, zPos + d * 0.5f - 0.4f }, 0.22f, h, 0.45f, trim);

    // 一樓入口與雨遮
    float entZ = zPos + 4.8f;
    DrawCubeShaded((Vector3){ faceX - 0.12f, 1.70f, entZ }, 0.26f, 3.40f, 3.0f, roofDark);
    DrawCubeShaded((Vector3){ faceX - 0.22f, 1.50f, entZ }, 0.16f, 2.60f, 2.4f, glassB);
    DrawCubeShaded((Vector3){ faceX - 0.50f, 3.65f, entZ }, 1.10f, 0.25f, 3.6f, trim);
    for (int s = 0; s < 2; s++) {
        float sh = 0.14f + (float)s * 0.14f;
        DrawCubeShaded((Vector3){ faceX - 0.62f - (float)s * 0.28f, sh * 0.5f, entZ },
                       0.30f, sh, 3.2f, trim);
    }

    // 屋頂樓梯間
    DrawCubeShaded((Vector3){ cx - 2.4f, h + 1.15f, zPos - 4.5f }, 4.4f, 1.7f, 5.2f, brickDark);
    DrawCubeShaded((Vector3){ cx - 2.4f, h + 2.12f, zPos - 4.5f }, 4.9f, 0.28f, 5.7f, roof);

    // 左側長條校舍
    float lx = -17.2f;
    float lw = 10.2f;
    float lh = 12.6f;
    float ld = 17.0f;
    float lFaceX = lx + lw * 0.5f;
    DrawGroundShadowDisc(lx + 1.0f, zPos, 7.6f);
    DrawCubeShaded((Vector3){ lx, lh * 0.5f, zPos }, lw, lh, ld, brickLight);
    DrawCubeShaded((Vector3){ lx, 0.62f, zPos }, lw + 0.24f, 1.24f, ld + 0.24f, trim);
    DrawCubeShaded((Vector3){ lx, lh + 0.24f, zPos }, lw + 0.70f, 0.48f, ld + 0.70f, roof);
    DrawCubeShaded((Vector3){ lx, lh + 0.58f, zPos }, lw + 0.35f, 0.26f, ld + 0.35f, roofDark);
    for (int f = 1; f <= 3; f++) {
        float fy = (float)f * 2.95f;
        DrawCubeShaded((Vector3){ lx, fy, zPos }, lw + 0.20f, 0.22f, ld + 0.20f, trim);
    }
    DrawClassroomWindowGridX(lFaceX, zPos, ld * 0.78f, true, 4, 6, 2.25f, 2.90f, 1.26f,
                             trim, glassA, glassB, ac);
    DrawClassroomWindowGridZ(zPos + ld * 0.5f, lx, lw * 0.76f, 4, 4, 2.25f, 2.90f, 1.22f,
                             trim, glassA, glassB);
    DrawCubeShaded((Vector3){ lFaceX + 0.12f, 1.65f, zPos + 4.2f }, 0.24f, 3.30f, 2.8f, trim);
    DrawCubeShaded((Vector3){ lFaceX + 0.22f, 1.45f, zPos + 4.2f }, 0.16f, 2.55f, 2.3f, glassB);
}

// 參考圖 6：米色高樓與前方的棕櫚樹群
static void DrawHighRise(const CampusSystem *campus, float zPos) {
    float fog = ComputeViewZFog(zPos);
    Color creamMain = BlendFogColor((Color){ 234, 216, 170, 255 }, fog);
    Color tan = BlendFogColor((Color){ 196, 174, 140, 255 }, fog);
    Color brownTan = BlendFogColor((Color){ 160, 138, 116, 255 }, fog);
    Color whiteTrim = BlendFogColor((Color){ 248, 244, 232, 255 }, fog);
    Color glassA = BlendFogColor((Color){ 106, 178, 238, 255 }, fog);
    Color glassB = BlendFogColor((Color){ 68, 134, 198, 255 }, fog);
    Color baseGray = BlendFogColor((Color){ 170, 168, 160, 255 }, fog);
    Color roofGray = BlendFogColor((Color){ 148, 152, 158, 255 }, fog);

    // 右側高樓
    float cx = 16.2f;
    float w = 11.0f;
    float h = 26.0f;
    float d = 15.0f;
    float faceX = cx - w * 0.5f;
    DrawGroundShadowDisc(cx - 1.2f, zPos, 8.5f);
    DrawCubeShaded((Vector3){ cx, h * 0.5f, zPos }, w, h, d, creamMain);
    DrawCubeShaded((Vector3){ cx, 0.65f, zPos }, w + 0.35f, 1.30f, d + 0.35f, baseGray);

    // 垂直白色翼板與米褐色柱帶
    for (int i = -1; i <= 1; i++) {
        DrawCubeShaded((Vector3){ faceX - 0.18f, h * 0.5f + 0.4f, zPos + (float)i * 4.6f },
                       0.28f, h - 1.0f, 0.62f, whiteTrim);
    }
    DrawCubeShaded((Vector3){ faceX - 0.12f, h * 0.5f, zPos - 5.6f }, 0.16f, h - 1.2f, 2.3f, brownTan);
    DrawCubeShaded((Vector3){ faceX - 0.12f, h * 0.5f, zPos + 5.6f }, 0.16f, h - 1.2f, 2.3f, brownTan);
    for (int b = 0; b < 4; b++) {
        float by = 6.5f + (float)b * 5.2f;
        DrawCubeShaded((Vector3){ cx, by, zPos }, w + 0.18f, 0.14f, d + 0.18f, whiteTrim);
    }

    // 面向道路的 12 層小窗
    for (int f = 0; f < 12; f++) {
        float wy = 3.0f + (float)f * 1.78f;
        for (int c = 0; c < 4; c++) {
            float wz = zPos + ((float)c - 1.5f) * 3.1f;
            DrawCubeShaded((Vector3){ faceX - 0.10f, wy, wz }, 0.14f, 1.02f, 1.55f,
                           ((f + c) % 2 == 0) ? glassA : glassB);
        }
    }
    // +Z 面窗戶與米褐柱帶
    float faceZ = zPos + d * 0.5f;
    for (int f = 0; f < 12; f++) {
        float wy = 3.0f + (float)f * 1.78f;
        for (int c = 0; c < 3; c++) {
            float wx = cx + ((float)c - 1.0f) * 3.2f;
            DrawCubeShaded((Vector3){ wx, wy, faceZ + 0.08f }, 1.45f, 1.02f, 0.14f,
                           ((f + c) % 2 == 0) ? glassB : glassA);
        }
    }
    DrawCubeShaded((Vector3){ cx - 3.4f, h * 0.5f, faceZ + 0.10f }, 0.42f, h, 0.16f, brownTan);
    DrawCubeShaded((Vector3){ cx + 3.4f, h * 0.5f, faceZ + 0.10f }, 0.42f, h, 0.16f, brownTan);

    // 屋頂壓頂與電梯機房
    DrawCubeShaded((Vector3){ cx, h + 0.30f, zPos }, w + 0.50f, 0.60f, d + 0.50f, whiteTrim);
    DrawCubeShaded((Vector3){ cx - 1.0f, h + 1.40f, zPos - 1.5f }, 4.6f, 1.8f, 5.0f, tan);
    DrawCubeShaded((Vector3){ cx - 1.0f, h + 2.40f, zPos - 1.5f }, 5.0f, 0.30f, 5.4f, roofGray);

    // 一樓入口
    DrawCubeShaded((Vector3){ faceX - 0.08f, 1.55f, zPos + 2.0f }, 0.30f, 3.10f, 4.4f, glassB);
    DrawCubeShaded((Vector3){ faceX - 0.22f, 1.55f, zPos + 2.0f }, 0.14f, 2.85f, 0.14f, whiteTrim);
    DrawCubeShaded((Vector3){ faceX - 0.48f, 3.35f, zPos + 2.0f }, 0.90f, 0.24f, 5.2f, whiteTrim);

    // 人行道上的棕櫚樹，呼應參考圖 6 的熱帶校園氣氛
    for (int i = 0; i < 3; i++) {
        float pz = zPos + ((float)i - 1.0f) * 4.6f;
        DrawPalmTree((Vector3){ 9.25f, 0.08f, pz }, 1.12f + (float)(i % 2) * 0.05f,
                     5 + i, campus ? campus->scrollOffset : 0.0f);
    }

    // 左側低樓
    float lx = -16.6f;
    float lw = 8.6f;
    float lh = 9.2f;
    float ld = 13.5f;
    float lFaceX = lx + lw * 0.5f;
    DrawGroundShadowDisc(lx + 1.0f, zPos, 6.0f);
    DrawCubeShaded((Vector3){ lx, lh * 0.5f, zPos }, lw, lh, ld, creamMain);
    DrawCubeShaded((Vector3){ lx, 0.60f, zPos }, lw + 0.28f, 1.20f, ld + 0.28f, baseGray);
    DrawCubeShaded((Vector3){ lx, lh + 0.24f, zPos }, lw + 0.60f, 0.48f, ld + 0.60f, roofGray);
    DrawCubeShaded((Vector3){ lx, lh + 0.56f, zPos }, lw + 0.32f, 0.24f, ld + 0.32f, whiteTrim);
    DrawCubeShaded((Vector3){ lFaceX + 0.12f, 5.2f, zPos }, 0.20f, 5.2f, 6.0f, whiteTrim);
    DrawCubeShaded((Vector3){ lFaceX + 0.24f, 5.2f, zPos }, 0.16f, 4.8f, 5.5f, glassB);
    DrawCubeShaded((Vector3){ lFaceX + 0.34f, 5.2f, zPos - 1.4f }, 0.12f, 4.8f, 0.12f, whiteTrim);
    DrawCubeShaded((Vector3){ lFaceX + 0.34f, 5.2f, zPos + 1.4f }, 0.12f, 4.8f, 0.12f, whiteTrim);
    DrawClassroomWindowGridZ(zPos + ld * 0.5f, lx, lw * 0.66f, 3, 3, 2.15f, 2.70f, 1.18f,
                             whiteTrim, glassA, glassB);
}

// 參考圖 9：橘紅色圓弧立面館舍、圓形玻璃亭與圓柱燈
static void DrawRoundGableHall(const CampusSystem *campus, float zPos) {
    (void)campus;
    float fog = ComputeViewZFog(zPos);
    float cx = -17.4f;
    float w = 10.4f;
    float h = 11.5f;
    float d = 16.0f;
    float faceX = cx + w * 0.5f;

    Color orangeMain = BlendFogColor((Color){ 226, 116, 72, 255 }, fog);
    Color orangeLight = BlendFogColor((Color){ 242, 148, 98, 255 }, fog);
    Color orangeDeep = BlendFogColor((Color){ 190, 86, 52, 255 }, fog);
    Color cream = BlendFogColor((Color){ 248, 242, 230, 255 }, fog);
    Color glassA = BlendFogColor((Color){ 108, 180, 240, 255 }, fog);
    Color glassB = BlendFogColor((Color){ 76, 144, 208, 255 }, fog);
    Color stone = BlendFogColor((Color){ 226, 222, 214, 255 }, fog);
    Color warmLamp = BlendFogColor((Color){ 255, 224, 140, 255 }, fog);

    DrawGroundShadowDisc(cx + 1.2f, zPos, 8.0f);
    DrawCubeShaded((Vector3){ cx, h * 0.5f, zPos }, w, h, d, orangeMain);
    DrawCubeShaded((Vector3){ cx, 0.70f, zPos }, w + 0.30f, 1.40f, d + 0.30f, stone);
    DrawCubeShaded((Vector3){ cx, h + 0.25f, zPos }, w + 0.60f, 0.50f, d + 0.60f, cream);
    for (int f = 1; f <= 3; f++) {
        float fy = (float)f * 3.10f;
        DrawCubeShaded((Vector3){ cx, fy, zPos }, w + 0.22f, 0.24f, d + 0.22f, cream);
    }

    // 面向道路的圓弧量體：三根並排圓柱疊出膠囊形平面
    const float offsets[3] = { -1.5f, 0.0f, 1.5f };
    float bayX = faceX - 0.35f;
    float bayR = 1.85f;
    for (int i = 0; i < 3; i++) {
        DrawCylinder((Vector3){ bayX, 0.0f, zPos + offsets[i] }, bayR, bayR, h, 18, orangeLight);
    }
    for (int b = 0; b < 3; b++) {
        float bandY = 3.10f + (float)b * 2.80f;
        for (int i = 0; i < 3; i++) {
            DrawCylinder((Vector3){ bayX, bandY, zPos + offsets[i] }, bayR + 0.05f, bayR + 0.05f,
                         0.85f, 18, (b % 2 == 0) ? glassA : glassB);
        }
    }
    for (int i = 0; i < 3; i++) {
        DrawCylinder((Vector3){ bayX, h, zPos + offsets[i] }, bayR + 0.18f, bayR + 0.18f, 0.42f, 18, cream);
    }

    // 圓弧立面上的大圓窗
    DrawCylinderEx((Vector3){ faceX + 1.52f, 7.35f, zPos }, (Vector3){ faceX + 1.62f, 7.35f, zPos },
                   1.18f, 1.18f, 20, cream);
    DrawCylinderEx((Vector3){ faceX + 1.60f, 7.35f, zPos }, (Vector3){ faceX + 1.70f, 7.35f, zPos },
                   0.92f, 0.92f, 20, glassB);
    DrawCubeShaded((Vector3){ faceX + 1.72f, 7.35f, zPos }, 0.06f, 0.10f, 1.85f, cream);
    DrawCubeShaded((Vector3){ faceX + 1.72f, 7.35f, zPos }, 0.06f, 1.85f, 0.10f, cream);

    // 兩側窗戶與 +Z 面窗戶
    for (int side = -1; side <= 1; side += 2) {
        for (int col = 0; col < 2; col++) {
            float wz = zPos + (float)side * (4.6f + (float)col * 1.9f);
            for (int row = 0; row < 3; row++) {
                float wy = 2.1f + (float)row * 2.8f;
                DrawSideWindowX(faceX, wy, wz, true, 1.25f, cream,
                                ((row + col) % 2 == 0) ? glassA : glassB);
            }
        }
    }
    DrawClassroomWindowGridZ(zPos + d * 0.5f, cx, w * 0.70f, 3, 4, 2.15f, 2.85f, 1.22f,
                             cream, glassA, glassB);

    // 屋頂中央的階梯式山牆
    DrawCubeShaded((Vector3){ cx, h + 0.70f, zPos }, 7.2f, 0.70f, 8.6f, orangeDeep);
    DrawCubeShaded((Vector3){ cx, h + 1.30f, zPos }, 4.6f, 0.60f, 5.8f, orangeLight);
    DrawCubeShaded((Vector3){ cx, h + 1.80f, zPos }, 2.2f, 0.50f, 3.2f, cream);

    // 左側人行道的圓柱燈
    for (int i = 0; i < 4; i++) {
        float lz = zPos + ((float)i - 1.5f) * 3.2f;
        DrawCubeShaded((Vector3){ -8.95f, 0.55f, lz }, 0.26f, 1.10f, 0.26f, stone);
        DrawSphereEx((Vector3){ -8.95f, 1.28f, lz }, 0.20f, 8, 8, warmLamp);
    }

    // 右側的圓形玻璃亭
    float px = 14.4f;
    float pz = zPos - 1.0f;
    float pr = 1.7f;
    DrawGroundShadowDisc(px, pz, 2.2f);
    DrawCylinder((Vector3){ px, 0.0f, pz }, pr, pr, 0.45f, 20, stone);
    DrawCylinder((Vector3){ px, 0.45f, pz }, pr - 0.12f, pr - 0.12f, 2.30f, 20, glassB);
    for (int i = 0; i < 8; i++) {
        float ang = 6.2831853f * (float)i / 8.0f;
        DrawCubeShaded((Vector3){ px + cosf(ang) * (pr - 0.08f), 1.60f, pz + sinf(ang) * (pr - 0.08f) },
                       0.10f, 2.30f, 0.10f, stone);
    }
    DrawCylinder((Vector3){ px, 2.75f, pz }, pr + 0.18f, pr + 0.18f, 0.35f, 20, cream);
    DrawCylinder((Vector3){ px, 3.10f, pz }, pr + 0.02f, pr + 0.02f, 0.12f, 20, stone);
}

// 參考圖 13：綠色圍籬內的藍綠網球場，後方是紅磚與米色街屋
static void DrawTennisCourt(const CampusSystem *campus, float zPos) {
    (void)campus;
    float fog = ComputeViewZFog(zPos);
    float cx = -14.0f;
    float courtW = 8.2f;
    float courtD = 18.2f;

    Color concrete = BlendFogColor((Color){ 204, 206, 200, 255 }, fog);
    Color apronGreen = BlendFogColor((Color){ 72, 168, 116, 255 }, fog);
    Color courtBlue = BlendFogColor((Color){ 88, 168, 232, 255 }, fog);
    Color courtDeep = BlendFogColor((Color){ 70, 148, 214, 255 }, fog);
    Color lineWhite = BlendFogColor((Color){ 250, 250, 246, 255 }, fog);
    Color fenceGreen = BlendFogColor((Color){ 40, 144, 90, 255 }, fog);
    Color postGray = BlendFogColor((Color){ 176, 182, 186, 255 }, fog);
    Color netDark = BlendFogColor((Color){ 40, 48, 56, 255 }, fog);
    Color brickMain = BlendFogColor((Color){ 198, 104, 78, 255 }, fog);
    Color creamTrim = BlendFogColor((Color){ 232, 214, 186, 255 }, fog);
    Color glassA = BlendFogColor((Color){ 108, 178, 240, 255 }, fog);
    Color glassB = BlendFogColor((Color){ 74, 140, 206, 255 }, fog);
    Color towerGray = BlendFogColor((Color){ 178, 186, 194, 255 }, fog);
    Color towerDark = BlendFogColor((Color){ 104, 112, 122, 255 }, fog);
    Color warmLight = BlendFogColor((Color){ 255, 240, 186, 255 }, fog);

    // 球場基座、綠色緩衝區與藍色球場
    DrawCubeShaded((Vector3){ cx, 0.10f, zPos }, courtW + 1.2f, 0.20f, courtD + 1.4f, concrete);
    DrawCubeShaded((Vector3){ cx, 0.22f, zPos }, courtW, 0.12f, courtD, apronGreen);
    DrawCubeShaded((Vector3){ cx, 0.285f, zPos }, 5.4f, 0.09f, 15.0f, courtBlue);
    DrawCubeShaded((Vector3){ cx, 0.30f, zPos }, 5.4f, 0.04f, 1.2f, courtDeep);

    // 白色球場線
    float lineY = 0.34f;
    for (int side = -1; side <= 1; side += 2) {
        DrawCubeShaded((Vector3){ cx + (float)side * 2.70f, lineY, zPos }, 0.08f, 0.03f, 15.0f, lineWhite);
    }
    DrawCubeShaded((Vector3){ cx, lineY, zPos - 7.50f }, 5.40f, 0.03f, 0.08f, lineWhite);
    DrawCubeShaded((Vector3){ cx, lineY, zPos + 7.50f }, 5.40f, 0.03f, 0.08f, lineWhite);
    DrawCubeShaded((Vector3){ cx, lineY, zPos - 4.90f }, 4.20f, 0.03f, 0.07f, lineWhite);
    DrawCubeShaded((Vector3){ cx, lineY, zPos + 4.90f }, 4.20f, 0.03f, 0.07f, lineWhite);
    DrawCubeShaded((Vector3){ cx, lineY, zPos }, 0.07f, 0.03f, 9.80f, lineWhite);

    // 球網與網柱
    DrawCubeShaded((Vector3){ cx, 0.58f, zPos }, 5.60f, 0.72f, 0.05f, netDark);
    DrawCubeShaded((Vector3){ cx, 1.02f, zPos }, 5.70f, 0.14f, 0.07f, lineWhite);
    for (int side = -1; side <= 1; side += 2) {
        DrawCubeShaded((Vector3){ cx + (float)side * 2.85f, 0.62f, zPos }, 0.14f, 1.24f, 0.14f, postGray);
    }

    // 綠色圍籬：兩側立柱、橫桿與前後端圍籬
    for (int side = -1; side <= 1; side += 2) {
        float fenceX = cx + (float)side * 4.25f;
        for (int i = 0; i < 7; i++) {
            float pz = zPos - 9.0f + (float)i * 3.0f;
            DrawCubeShaded((Vector3){ fenceX, 1.70f, pz }, 0.14f, 3.40f, 0.14f, fenceGreen);
        }
        for (int r = 0; r < 3; r++) {
            DrawCubeShaded((Vector3){ fenceX, 1.10f + (float)r * 1.10f, zPos },
                           0.10f, 0.10f, courtD + 0.60f, fenceGreen);
        }
    }
    for (int end = -1; end <= 1; end += 2) {
        float fz = zPos + (float)end * 9.10f;
        for (int i = 0; i < 4; i++) {
            float px = cx + ((float)i - 1.5f) * 2.40f;
            DrawCubeShaded((Vector3){ px, 1.70f, fz }, 0.14f, 3.40f, 0.14f, fenceGreen);
        }
        for (int r = 0; r < 3; r++) {
            DrawCubeShaded((Vector3){ cx, 1.10f + (float)r * 1.10f, fz },
                           courtW + 0.80f, 0.10f, 0.10f, fenceGreen);
        }
    }

    // 球場後方的紅磚／米色街屋
    float bx = -24.2f;
    float bw = 6.2f;
    float bh = 12.0f;
    float bd = 14.0f;
    float bFaceX = bx + bw * 0.5f;
    DrawGroundShadowDisc(bx + 1.0f, zPos, 6.0f);
    DrawCubeShaded((Vector3){ bx, bh * 0.5f, zPos }, bw, bh, bd, brickMain);
    DrawCubeShaded((Vector3){ bx, 0.58f, zPos }, bw + 0.24f, 1.16f, bd + 0.24f, creamTrim);
    DrawCubeShaded((Vector3){ bx, bh + 0.24f, zPos }, bw + 0.60f, 0.48f, bd + 0.60f, towerGray);
    DrawCubeShaded((Vector3){ bx, bh + 0.58f, zPos }, bw + 0.32f, 0.26f, bd + 0.32f, towerDark);
    for (int f = 1; f <= 3; f++) {
        DrawCubeShaded((Vector3){ bx, (float)f * 2.85f, zPos }, bw + 0.18f, 0.20f, bd + 0.18f, creamTrim);
    }
    DrawClassroomWindowGridX(bFaceX, zPos, bd * 0.76f, true, 4, 4, 2.15f, 2.80f, 1.20f,
                             creamTrim, glassA, glassB, (Color){ 0, 0, 0, 0 });
    DrawClassroomWindowGridZ(zPos + bd * 0.5f, bx, bw * 0.72f, 4, 3, 2.15f, 2.80f, 1.15f,
                             creamTrim, glassA, glassB);

    // 球場照明燈桿
    float poleX = -19.6f;
    float poleZ = zPos + 6.8f;
    DrawGroundShadowDisc(poleX, poleZ, 0.6f);
    DrawCylinder((Vector3){ poleX, 0.0f, poleZ }, 0.12f, 0.18f, 9.0f, 8, towerGray);
    DrawCubeShaded((Vector3){ poleX, 9.2f, poleZ }, 1.30f, 0.90f, 0.50f, towerDark);
    for (int i = -1; i <= 1; i++) {
        DrawCubeShaded((Vector3){ poleX + (float)i * 0.38f, 9.2f, poleZ + 0.28f },
                       0.28f, 0.55f, 0.10f, warmLight);
    }
}

// 參考圖 10：兩側紅磚校舍夾出的棕櫚步道
static void DrawPalmPromenade(const CampusSystem *campus, float zPos) {
    float fog = ComputeViewZFog(zPos);
    Color brickMain = BlendFogColor((Color){ 198, 92, 72, 255 }, fog);
    Color concrete = BlendFogColor((Color){ 178, 180, 176, 255 }, fog);
    Color concreteLight = BlendFogColor((Color){ 216, 216, 208, 255 }, fog);
    Color trim = BlendFogColor((Color){ 246, 240, 228, 255 }, fog);
    Color glassA = BlendFogColor((Color){ 114, 184, 240, 255 }, fog);
    Color glassB = BlendFogColor((Color){ 80, 148, 210, 255 }, fog);
    Color doorGlass = BlendFogColor((Color){ 66, 126, 188, 255 }, fog);
    Color planter = BlendFogColor((Color){ 116, 174, 92, 255 }, fog);

    for (int side = -1; side <= 1; side += 2) {
        float cx = (float)side * 17.0f;
        float w = 10.6f;
        float h = 12.8f;
        float d = 19.0f;
        float faceX = cx - (float)side * (w * 0.5f);
        bool facingPlusX = (side < 0);
        float faceZ = zPos + d * 0.5f;

        DrawGroundShadowDisc(cx - (float)side * 1.0f, zPos, 8.4f);
        DrawCubeShaded((Vector3){ cx, h * 0.5f, zPos }, w, h, d, brickMain);
        DrawCubeShaded((Vector3){ cx, 0.65f, zPos }, w + 0.24f, 1.30f, d + 0.24f, concrete);
        DrawCubeShaded((Vector3){ cx, h + 0.25f, zPos }, w + 0.70f, 0.50f, d + 0.70f, concreteLight);
        DrawCubeShaded((Vector3){ cx, h + 0.68f, zPos }, w + 0.36f, 0.36f, d + 0.36f, concrete);
        for (int f = 1; f <= 3; f++) {
            float fy = (float)f * 3.15f;
            DrawCubeShaded((Vector3){ cx, fy, zPos }, w + 0.22f, 0.26f, d + 0.22f, concreteLight);
        }
        for (int p = -2; p <= 2; p++) {
            float pz = zPos + (float)p * 4.1f;
            DrawCubeShaded((Vector3){ faceX + (float)side * -0.10f, h * 0.5f, pz },
                           0.24f, h, 0.74f, concreteLight);
        }

        DrawClassroomWindowGridX(faceX, zPos, d * 0.76f, facingPlusX, 4, 5, 2.15f, 3.05f, 1.42f,
                                 trim, glassA, glassB, (Color){ 0, 0, 0, 0 });
        DrawClassroomWindowGridZ(faceZ, cx, w * 0.68f, 4, 4, 2.15f, 3.05f, 1.30f,
                                 trim, glassA, glassB);

        float entZ = zPos + 5.2f;
        DrawCubeShaded((Vector3){ faceX + (float)side * -0.14f, 1.55f, entZ },
                       0.24f, 3.10f, 2.90f, trim);
        DrawCubeShaded((Vector3){ faceX + (float)side * -0.26f, 1.45f, entZ },
                       0.16f, 2.55f, 2.35f, doorGlass);
        DrawCubeShaded((Vector3){ faceX + (float)side * -0.48f, 3.35f, entZ },
                       0.70f, 0.20f, 3.60f, concreteLight);
        for (int st = 0; st < 2; st++) {
            float sh = 0.14f + (float)st * 0.14f;
            DrawCubeShaded((Vector3){ faceX + (float)side * -(0.62f + (float)st * 0.28f),
                                      sh * 0.5f, entZ },
                           0.30f, sh, 3.20f, concreteLight);
        }
    }

    // 人行道上的棕櫚樹列與植栽槽
    for (int side = -1; side <= 1; side += 2) {
        for (int i = 0; i < 4; i++) {
            float pz = zPos + ((float)i - 1.5f) * 4.6f;
            DrawCubeShaded((Vector3){ (float)side * 9.75f, 0.18f, pz }, 1.5f, 0.30f, 1.5f, planter);
            DrawPalmTree((Vector3){ (float)side * 9.75f, 0.30f, pz },
                         1.10f + (float)(i % 2) * 0.10f,
                         3 + i + (side > 0 ? 2 : 0),
                         campus ? campus->scrollOffset : 0.0f);
        }
    }
}

void InitCampus(CampusSystem *campus) {
    if (!campus) return;
    campus->segmentLength = 48.0f;
    campus->activeSegments = CAMPUS_MAX_CHUNKS;
    campus->laneCount = CAMPUS_LANE_COUNT;
    campus->laneSpacing = LANE_WIDTH;
    campus->scrollOffset = 0.0f;
    campus->trackWidth = campus->laneCount * campus->laneSpacing;
    campus->trackLength = campus->segmentLength * (float)campus->activeSegments;
    campus->recycleBehindDistance = 40.0f;
    campus->viewAheadDistance = 220.0f;
    campus->rngState = 20261213u;
    campus->visualSeed = 20261213u;
    campus->nextObstacleId = 1;
    campus->obstacleCount = 0;

    campus->style.position = (Vector3){ 0.0f, 0.0f, 0.0f };
    campus->style.size = (Vector3){ 28.0f, 1.0f, campus->segmentLength };
    campus->style.primaryColor = (Color){ 238, 228, 208, 255 };
    campus->style.accentColor = (Color){ 166, 42, 42, 255 };
    campus->style.roofColor = (Color){ 46, 72, 110, 255 };

    CampusResetWorld(campus, CampusMakeRunSeed());
}

void CampusResetWorld(CampusSystem *campus, unsigned int seed) {
    if (!campus) return;
    campus->rngState = (seed != 0u) ? seed : 20261213u;
    campus->scrollOffset = 0.0f;
    campus->nextObstacleId = 1;
    campus->obstacleCount = 0;
    CampusClearElevatedRamps();

    // 每局重新打亂 13 個地標的出場順序；全部地標仍會在 13 段內各出現一次。
    for (int i = 0; i < CAMPUS_LANDMARK_COUNT; i++) {
        campus->landmarkOrder[i] = i;
    }
    for (int i = CAMPUS_LANDMARK_COUNT - 1; i > 0; i--) {
        int j = CampusRandRange(campus, 0, i);
        int tmp = campus->landmarkOrder[i];
        campus->landmarkOrder[i] = campus->landmarkOrder[j];
        campus->landmarkOrder[j] = tmp;
    }
    for (int i = 0; i < ZONE_COUNT; i++) {
        campus->zoneOrder[i] = i;
    }
    for (int i = ZONE_COUNT - 1; i > 0; i--) {
        int j = CampusRandRange(campus, 0, i);
        int tmp = campus->zoneOrder[i];
        campus->zoneOrder[i] = campus->zoneOrder[j];
        campus->zoneOrder[j] = tmp;
    }
    campus->visualSeed = CampusNextRand(campus);

    for (int i = 0; i < CAMPUS_MAX_CHUNKS; i++) {
        campus->chunks[i].active = true;
        campus->chunks[i].chunkIndex = i;
        campus->chunks[i].zStart = -(float)(i + 1) * campus->segmentLength;
        campus->chunks[i].zEnd = -(float)i * campus->segmentLength;
        campus->chunks[i].landmark = (CampusLandmarkType)campus->landmarkOrder[i % CAMPUS_LANDMARK_COUNT];
    }
    for (int i = 0; i < CAMPUS_MAX_OBSTACLES; i++) {
        campus->obstacles[i].active = false;
    }

    CampusEnsureObstaclesAhead(campus, 0.0f);
}

void UpdateCampus(CampusSystem *campus, float deltaTime, float forwardSpeed) {
    if (!campus) return;
    campus->scrollOffset = SanitizeDistance(campus->scrollOffset + forwardSpeed * deltaTime);
    CampusEnsureObstaclesAhead(campus, campus->scrollOffset);
}

void CampusUpdateWorld(CampusSystem *campus, float currentDistance, float forwardSpeed, float deltaTime) {
    if (!campus) return;
    (void)forwardSpeed;
    (void)deltaTime;
    campus->scrollOffset = SanitizeDistance(currentDistance);
    CampusEnsureObstaclesAhead(campus, campus->scrollOffset);
}

void DrawCampusWithSystem(const CampusSystem *campus, float distance) {
    if (!campus) return;
    float d = SanitizeDistance(distance);
    float segLen = (campus->segmentLength > 4.0f) ? campus->segmentLength : 48.0f;
    float scrollMod = fmodf(d, segLen);
    int baseCycle = (int)llroundf(floorf(d / segLen));
    MapSegment activeSeg = GetCurrentMapSegment(campus, d, segLen);

    EnsureCampusSignTextures();

    // 先算出這一幀 4 個槽位的地標佔地，裝飾物（圍牆、樹、花圃、路燈）才能避開建築
    CampusClearFootprints();
    for (int slot = 0; slot < 4; slot++) {
        float zFront = 12.0f - (float)slot * segLen + scrollMod;
        int landmarkIdx = baseCycle + slot;
        CampusLandmarkType lm = (CampusLandmarkType)campus->landmarkOrder[abs(landmarkIdx) % CAMPUS_LANDMARK_COUNT];
        CampusRegisterLandmarkFootprints(lm, abs(landmarkIdx), zFront);
    }

    DrawIllustrationSkyBackdrop(d, activeSeg.type);

    DrawRoadAndTiles(campus, scrollMod, activeSeg.type);
    DrawSunlightAvenue(scrollMod);
    DrawDenseSideStreetBlocks(campus, scrollMod);
    DrawTreesGrassAndFlowerBeds(campus, scrollMod, d, activeSeg.type);
    DrawStreetLampsAndBenches(scrollMod);
    DrawRoadsideNtnuSigns(d);
    DrawElevatedRampsAtDistance(campus, d);

    for (int slot = 0; slot < 4; slot++) {
        float zFront = 12.0f - (float)slot * segLen + scrollMod;
        // 每個地標最遠會畫到 zFront - 36 公尺左右、深度可達 10 公尺，
        // 所以用 48 公尺的保守後緣來剔除，避免附屬建築還沒被攝影機超過就整組消失。
        if (zFront - 48.0f > 10.0f) continue;
        if (zFront - 48.0f < -165.0f) continue;
        int landmarkIdx = baseCycle + slot;
        CampusLandmarkType lm = (CampusLandmarkType)campus->landmarkOrder[abs(landmarkIdx) % CAMPUS_LANDMARK_COUNT];
        int variant = abs(landmarkIdx);

        switch (lm) {
            case CAMPUS_LANDMARK_GATE:
                DrawCampusGate(campus, zFront - 12.0f, d);
                if (variant % 2 == 0) {
                    DrawPuBuilding(campus, zFront - 30.0f);
                } else {
                    DrawWenhuiHall(campus, zFront - 30.0f);
                }
                break;
            case CAMPUS_LANDMARK_ADMIN_HALL:
                DrawAdminBuilding(campus, zFront - 18.0f);
                DrawWenhuiHall(campus, zFront - 32.0f);
                break;
            case CAMPUS_LANDMARK_AUDITORIUM:
                DrawAuditorium(campus, zFront - 20.0f);
                if (variant % 2 == 1) {
                    DrawPuBuilding(campus, zFront - 34.0f);
                }
                break;
            case CAMPUS_LANDMARK_PU_BUILDING:
                DrawPuBuilding(campus, zFront - 16.0f);
                DrawTrackField(zFront - 32.0f);
                break;
            case CAMPUS_LANDMARK_WENHUI_HALL:
                DrawWenhuiHall(campus, zFront - 18.0f);
                if (variant % 2 == 0) {
                    DrawAdminBuilding(campus, zFront - 34.0f);
                } else {
                    DrawTrackField(zFront - 33.0f);
                }
                break;
            case CAMPUS_LANDMARK_SUNLIGHT_AVENUE:
                // 參考圖 10：兩側紅磚校舍夾出的棕櫚步道
                DrawPalmPromenade(campus, zFront - 26.0f);
                break;
            case CAMPUS_LANDMARK_TRACK_FIELD:
                DrawTrackField(zFront - 24.0f);
                {
                    float statueX = (variant % 2 == 0) ? 13.4f : -13.4f;
                    DrawConfuciusStatueAt(campus, statueX, zFront - 6.0f);
                }
                break;
            case CAMPUS_LANDMARK_MAIN_LIBRARY:
                DrawMainLibrary(campus, zFront - 22.0f);
                DrawAuditorium(campus, zFront - 36.0f);
                break;
            case CAMPUS_LANDMARK_SILVER_HALL:
                DrawSilverHall(campus, zFront - 22.0f);
                break;
            case CAMPUS_LANDMARK_CLASSROOM_COMPLEX:
                DrawClassroomComplex(campus, zFront - 22.0f);
                break;
            case CAMPUS_LANDMARK_HIGH_RISE:
                DrawHighRise(campus, zFront - 24.0f);
                break;
            case CAMPUS_LANDMARK_ROUND_GABLE_HALL:
                DrawRoundGableHall(campus, zFront - 20.0f);
                break;
            case CAMPUS_LANDMARK_TENNIS_COURT:
                DrawTennisCourt(campus, zFront - 26.0f);
                break;
            default:
                DrawMainLibrary(campus, zFront - 22.0f);
                DrawAuditorium(campus, zFront - 36.0f);
                break;
        }
        DrawLandmarkNameSign(lm, zFront);
    }

    for (int i = 0; i < campus->obstacleCount; i++) {
        const CampusObstacle *obs = &campus->obstacles[i];
        if (!obs->active) continue;
        float relAhead = obs->z - d;
        if (relAhead < -6.0f || relAhead > 180.0f) continue;
        float viewZ = -relAhead;
        DrawCampusObstacleAtViewZ(campus, obs, viewZ);
    }

    // 這一幀所有方塊都排進批次了，一次送出
    FlushCubeBatch();
}

void DrawCampus(float distance) {
    if (!gCampusInitialized) {
        InitCampus(&gCampusState);
        gCampusInitialized = true;
    }
    gCampusState.scrollOffset = SanitizeDistance(distance);
    CampusEnsureObstaclesAhead(&gCampusState, gCampusState.scrollOffset);
    DrawCampusWithSystem(&gCampusState, gCampusState.scrollOffset);
}

void UnloadCampus(void) {
    if (gTexNtnuGateSign.id) UnloadTexture(gTexNtnuGateSign);
    gTexNtnuGateSign = (Texture2D){0};
    if (gTexAuditoriumSign.id) UnloadTexture(gTexAuditoriumSign);
    gTexAuditoriumSign = (Texture2D){0};
    gSignTexturesLoaded = false;
}

float CampusGetLaneX(const CampusSystem *campus, int laneIndex) {
    float spacing = campus ? campus->laneSpacing : LANE_WIDTH;
    int clamped = CampusClampLane(laneIndex);
    return (float)clamped * spacing;
}

int CampusClampLane(int laneIndex) {
    if (laneIndex < -1) return -1;
    if (laneIndex > 1) return 1;
    return laneIndex;
}

float CampusGetGroundHeight(const CampusSystem *campus, Vector3 position) {
    return CampusGetSurfaceHeightAt(campus, position.x, position.z);
}

float CampusGetSurfaceHeightAt(const CampusSystem *campus, float x, float z) {
    float maxH = 0.0f;
    float spacing = campus ? campus->laneSpacing : 3.2f;

    for (int i = 0; i < gElevatedRampCount; i++) {
        const CampusElevatedRamp *r = &gElevatedRamps[i];
        if (!r->active) continue;
        if (z < r->startZ || z > r->endZ) continue;

        bool inLane = (r->lane == 99);
        if (!inLane) {
            float laneX = (float)r->lane * spacing;
            if (fabsf(x - laneX) <= spacing * 0.48f) {
                inLane = true;
            }
        }
        if (!inLane) continue;

        float h = 0.0f;
        if (z <= r->rampEndZ) {
            float t = (z - r->startZ) / fmaxf(0.001f, r->rampEndZ - r->startZ);
            h = r->deckHeight * t;
        } else if (z <= r->deckEndZ) {
            h = r->deckHeight;
        } else {
            float t = (z - r->deckEndZ) / fmaxf(0.001f, r->endZ - r->deckEndZ);
            h = r->deckHeight * (1.0f - t);
        }

        if (h > maxH) maxH = h;
    }

    return maxH;
}

const CampusElevatedRamp *CampusGetElevatedRamps(const CampusSystem *campus, int *outCount) {
    (void)campus;
    if (outCount) *outCount = gElevatedRampCount;
    return gElevatedRamps;
}

const CampusObstacle *CampusGetObstacles(const CampusSystem *campus, int *outCount) {
    if (outCount) {
        *outCount = campus ? campus->obstacleCount : 0;
    }
    return campus ? campus->obstacles : NULL;
}

BoundingBox CampusGetObstacleBounds(const CampusObstacle *obs) {
    BoundingBox box = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f } };
    if (!obs) return box;
    box.min = (Vector3){
        obs->x - obs->halfExtents.x,
        obs->y - obs->halfExtents.y,
        obs->z - obs->halfExtents.z
    };
    box.max = (Vector3){
        obs->x + obs->halfExtents.x,
        obs->y + obs->halfExtents.y,
        obs->z + obs->halfExtents.z
    };
    return box;
}

bool CampusCheckBoxCollision(BoundingBox playerBox, const CampusObstacle *obs, CampusObstacleAction *outAction) {
    if (!obs || !obs->active) return false;
    BoundingBox obsBox = CampusGetObstacleBounds(obs);
    bool hit = CheckCollisionBoxes(playerBox, obsBox);
    if (hit && outAction) {
        *outAction = obs->action;
    }
    return hit;
}
