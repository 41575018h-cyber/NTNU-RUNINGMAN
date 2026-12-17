#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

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

static bool gSignTexturesLoaded = false;
static Texture2D gTexNtnuGateSign = { 0 };
static Texture2D gTexAuditoriumSign = { 0 };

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

static Texture2D CreateHallPlaqueTexture(int width, int height) {
    Image img = GenImageColor(width, height, (Color){ 48, 52, 58, 255 });
    ImageDrawRectangleLines(&img, 4, 4, width - 8, height - 8, (Color){ 214, 186, 118, 255 });

    int lx0 = (int)((float)width * 0.18f);
    int lw = (int)((float)width * 0.24f);
    int ty0 = (int)((float)height * 0.22f);
    int th = (int)((float)height * 0.56f);
    DrawPixelThickSegment(&img, lx0 + lw / 2, ty0, lx0 + lw / 2, ty0 + th / 3, 6, (Color){ 242, 206, 112, 255 });
    DrawPixelThickSegment(&img, lx0, ty0 + th / 3, lx0 + lw, ty0 + th / 3, 6, (Color){ 242, 206, 112, 255 });
    DrawPixelThickSegment(&img, lx0 + lw / 4, ty0 + th / 2, lx0 + (lw * 3) / 4, ty0 + th / 2, 5, (Color){ 242, 206, 112, 255 });
    DrawPixelThickSegment(&img, lx0 + lw / 2, ty0 + th / 2, lx0 + lw / 2, ty0 + th, 6, (Color){ 242, 206, 112, 255 });

    int rx0 = (int)((float)width * 0.58f);
    int rw = (int)((float)width * 0.24f);
    DrawPixelThickSegment(&img, rx0 + rw / 2, ty0, rx0 + rw / 2, ty0 + th / 4, 6, (Color){ 242, 206, 112, 255 });
    DrawPixelThickSegment(&img, rx0, ty0 + th / 4, rx0 + rw, ty0 + th / 4, 6, (Color){ 242, 206, 112, 255 });
    ImageDrawRectangleLines(&img, rx0 + 4, ty0 + th / 3, rw - 8, th / 3, (Color){ 242, 206, 112, 255 });
    DrawPixelThickSegment(&img, rx0, ty0 + th, rx0 + rw, ty0 + th, 6, (Color){ 242, 206, 112, 255 });

    Texture2D tex = LoadTextureFromImage(img);
    SetTextureFilter(tex, TEXTURE_FILTER_BILINEAR);
    UnloadImage(img);
    return tex;
}

static void EnsureCampusSignTextures(void) {
    if (gSignTexturesLoaded) return;
    if (!IsWindowReady()) return;

    gTexNtnuGateSign = CreateNtnuBannerTexture(
        768, 160,
        (Color){ 156, 36, 36, 255 },
        (Color){ 246, 228, 176, 255 },
        (Color){ 255, 252, 240, 255 }
    );
    gTexAuditoriumSign = CreateHallPlaqueTexture(360, 110);
    gSignTexturesLoaded = true;
}

void UnloadCampusTextures(void) {
    if (!gSignTexturesLoaded) return;
    if (gTexNtnuGateSign.id != 0) {
        UnloadTexture(gTexNtnuGateSign);
        gTexNtnuGateSign.id = 0;
    }
    if (gTexAuditoriumSign.id != 0) {
        UnloadTexture(gTexAuditoriumSign);
        gTexAuditoriumSign.id = 0;
    }
    gSignTexturesLoaded = false;
}

static void DrawTexturedSignQuad(Texture2D tex, Vector3 center, float width, float height) {
    if (tex.id == 0) {
        DrawCube(center, width, height, 0.12f, (Color){ 166, 42, 42, 255 });
        return;
    }

    float hw = width * 0.5f;
    float hh = height * 0.5f;

    Vector3 bl = { center.x - hw, center.y - hh, center.z };
    Vector3 br = { center.x + hw, center.y - hh, center.z };
    Vector3 tr = { center.x + hw, center.y + hh, center.z };
    Vector3 tl = { center.x - hw, center.y + hh, center.z };

    rlSetTexture(tex.id);
    rlBegin(RL_QUADS);
    rlColor4ub(255, 255, 255, 255);

    rlTexCoord2f(0.0f, 1.0f); rlVertex3f(bl.x, bl.y, bl.z);
    rlTexCoord2f(1.0f, 1.0f); rlVertex3f(br.x, br.y, br.z);
    rlTexCoord2f(1.0f, 0.0f); rlVertex3f(tr.x, tr.y, tr.z);
    rlTexCoord2f(0.0f, 0.0f); rlVertex3f(tl.x, tl.y, tl.z);

    rlTexCoord2f(0.0f, 1.0f); rlVertex3f(br.x, br.y, br.z);
    rlTexCoord2f(1.0f, 1.0f); rlVertex3f(bl.x, bl.y, bl.z);
    rlTexCoord2f(1.0f, 0.0f); rlVertex3f(tl.x, tl.y, tl.z);
    rlTexCoord2f(0.0f, 0.0f); rlVertex3f(tr.x, tr.y, tr.z);

    rlEnd();
    rlSetTexture(0);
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
        int pattern = (int)llroundf(nextStartZ / 48.0f) % 4;
        int lane = (pattern == 0) ? 99 : ((pattern == 1) ? -1 : ((pattern == 2) ? 0 : 1));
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
        if (campus->obstacles[i].lane == clampedLane && fabsf(campus->obstacles[i].z - zPos) < 10.0f) {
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

static void CampusGeneratePatternRow(CampusSystem *campus, float zPos, int prevSafeLane) {
    if (!campus) return;
    int lanes[3] = { -1, 0, 1 };
    int safeLane = lanes[CampusRandRange(campus, 0, 2)];

    if (abs(safeLane - prevSafeLane) == 2 && CampusRandRange(campus, 0, 1) == 0) {
        safeLane = 0;
    }

    int countInRow = CampusRandRange(campus, 1, 2);
    int placed = 0;
    for (int i = 0; i < 3 && placed < countInRow; i++) {
        if (lanes[i] == safeLane) continue;
        CampusObstacleKind kind = (CampusObstacleKind)CampusRandRange(campus, 0, OBSTACLE_TYPE_COUNT - 1);
        CampusAddObstacle(campus, lanes[i], zPos, kind);
        placed++;
    }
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

    float farthestZ = d + 18.0f;
    int lastSafeLane = 0;
    for (int i = 0; i < campus->obstacleCount; i++) {
        if (campus->obstacles[i].active && campus->obstacles[i].z > farthestZ) {
            farthestZ = campus->obstacles[i].z;
            lastSafeLane = 0;
        }
    }

    while (farthestZ < d + 180.0f && campus->obstacleCount < CAMPUS_MAX_OBSTACLES - 2) {
        farthestZ += 18.0f;
        CampusGeneratePatternRow(campus, farthestZ, lastSafeLane);
    }
}

static void DrawGroundShadowDiscAtY(float x, float groundY, float z, float radius) {
    Vector3 shadowPos = { x, groundY + 0.015f, z };
    DrawCylinder(shadowPos, radius, radius, 0.01f, 20, Fade(BLACK, 0.20f));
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
    Color fogCol = (Color){ 196, 232, 250, col.a };
    int r = (int)lroundf((float)col.r * (1.0f - fogAmount) + (float)fogCol.r * fogAmount);
    int g = (int)lroundf((float)col.g * (1.0f - fogAmount) + (float)fogCol.g * fogAmount);
    int b = (int)lroundf((float)col.b * (1.0f - fogAmount) + (float)fogCol.b * fogAmount);
    return (Color){ (unsigned char)r, (unsigned char)g, (unsigned char)b, col.a };
}

static float ComputeViewZFog(float viewZ) {
    float dist = -viewZ;
    if (dist <= 80.0f) return 0.0f;
    float t = (dist - 80.0f) / 135.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 0.30f) t = 0.30f;
    return t;
}

static MapSegment GetCurrentMapSegment(float distance, float segLen) {
    float d = SanitizeDistance(distance);
    int segIndex = (int)llroundf(floorf(d / segLen));
    ZoneType zType = (ZoneType)(abs(segIndex) % ZONE_COUNT);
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

            DrawCube((Vector3){ obs->x - obs->halfExtents.x * 0.82f, postBottomY + postH * 0.5f, viewZ },
                     0.20f, postH, 0.20f, accentCol);
            DrawCube((Vector3){ obs->x + obs->halfExtents.x * 0.82f, postBottomY + postH * 0.5f, viewZ },
                     0.20f, postH, 0.20f, accentCol);

            DrawCube(pos, size.x, size.y, size.z, mainCol);
            DrawCubeWires(pos, size.x, size.y, size.z, outline);
            DrawCube((Vector3){ obs->x, obs->y, viewZ + obs->halfExtents.z + 0.02f },
                     size.x * 0.86f, size.y * 0.34f, 0.06f, accentCol);
            break;
        }
        case OBSTACLE_TRAFFIC_CONE:
            DrawCylinder((Vector3){ obs->x, surfaceY - 0.04f, viewZ }, 0.10f, obs->halfExtents.x, size.y + 0.04f, 12,
                         mainCol);
            DrawCube((Vector3){ obs->x, obs->y * 0.9f, viewZ },
                     size.x * 0.76f, 0.18f, size.z * 0.76f, accentCol);
            break;
        case OBSTACLE_BICYCLE:
            DrawCube(pos, size.x, size.y * 0.65f, size.z, mainCol);
            DrawCubeWires(pos, size.x, size.y * 0.65f, size.z, outline);
            DrawCube((Vector3){ obs->x, obs->y + size.y * 0.35f, viewZ + size.z * 0.3f },
                     size.x * 1.15f, 0.16f, 0.22f, accentCol);
            break;
        case OBSTACLE_BOOK_STACK:
        case OBSTACLE_CARDBOARD_BOX:
        case OBSTACLE_SPORTS_GEAR:
        default:
            DrawCube(pos, size.x, size.y, size.z, mainCol);
            DrawCubeWires(pos, size.x, size.y, size.z, outline);
            DrawCube((Vector3){ obs->x, obs->y + obs->halfExtents.y * 0.25f, viewZ },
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

        int steps = 10;
        float stepDz = rampLen / (float)steps;
        for (int s = 0; s < steps; s++) {
            float tMid = ((float)s + 0.5f) / (float)steps;
            float hMid = r->deckHeight * tMid;
            float zMid = -(relStart + ((float)s + 0.5f) * stepDz);
            float fog = ComputeViewZFog(zMid);
            DrawCube((Vector3){ centerX, hMid * 0.5f, zMid }, width, fmaxf(0.18f, hMid), stepDz + 0.05f,
                     BlendFogColor((Color){ 214, 184, 118, 255 }, fog));
            DrawCube((Vector3){ centerX, hMid + 0.02f, zMid }, width * 0.94f, 0.05f, stepDz,
                     BlendFogColor((Color){ 246, 226, 152, 255 }, fog));
        }

        float deckMidViewZ = -(relStart + rampLen + deckLen * 0.5f);
        float deckFog = ComputeViewZFog(deckMidViewZ);
        DrawCube((Vector3){ centerX, r->deckHeight * 0.5f, deckMidViewZ },
                 width, r->deckHeight, deckLen, BlendFogColor((Color){ 186, 168, 142, 255 }, deckFog));
        DrawCube((Vector3){ centerX, r->deckHeight + 0.02f, deckMidViewZ },
                 width * 0.94f, 0.05f, deckLen, BlendFogColor((Color){ 238, 232, 218, 255 }, deckFog));

        float downDz = downLen / (float)steps;
        for (int s = 0; s < steps; s++) {
            float tMid = 1.0f - (((float)s + 0.5f) / (float)steps);
            float hMid = r->deckHeight * tMid;
            float zMid = -(relStart + rampLen + deckLen + ((float)s + 0.5f) * downDz);
            float fog = ComputeViewZFog(zMid);
            DrawCube((Vector3){ centerX, hMid * 0.5f, zMid }, width, fmaxf(0.18f, hMid), downDz + 0.05f,
                     BlendFogColor((Color){ 214, 184, 118, 255 }, fog));
        }
    }
}

static void DrawIllustrationSkyBackdrop(float distance, ZoneType zone) {
    (void)zone;
    int w = GetScreenWidth();
    int h = GetScreenHeight();

    Color skyTop = (Color){ 68, 164, 238, 255 };
    Color skyBottom = (Color){ 204, 238, 252, 255 };
    DrawRectangleGradientV(0, 0, w, (int)((float)h * 0.76f), skyTop, skyBottom);

    int topCrownCount = (w / 92) + 4;
    for (int i = -1; i <= topCrownCount; i++) {
        float x = (float)i * 94.0f + sinf(distance * 0.03f + (float)i) * 4.0f;
        float y = 0.0f + (float)(abs(i * 5 + 2) % 3) * 9.0f;
        DrawCircle((int)x, (int)y, 44, (Color){ 48, 126, 54, 230 });
        DrawCircle((int)(x + 28.0f), (int)(y + 4.0f), 35, (Color){ 74, 158, 66, 220 });
    }

    int lineY1 = (int)((float)h * 0.15f);
    int lineY2 = (int)((float)h * 0.21f);
    DrawLineEx((Vector2){ 0.0f, (float)lineY1 }, (Vector2){ (float)w, (float)lineY1 }, 1.5f,
               (Color){ 72, 108, 138, 115 });
    DrawLineEx((Vector2){ 0.0f, (float)lineY2 }, (Vector2){ (float)w, (float)lineY2 }, 1.2f,
               (Color){ 84, 120, 150, 95 });

    float cloudScroll = fmodf(distance * 2.0f, 960.0f);
    for (int i = 0; i < 6; i++) {
        float cx = fmodf((float)i * 240.0f - cloudScroll + 1440.0f, (float)w + 260.0f) - 130.0f;
        float cy = 56.0f + (float)(i % 2) * 24.0f;
        DrawCircle((int)cx, (int)(cy + 3.0f), 22, (Color){ 224, 240, 250, 200 });
        DrawCircle((int)cx, (int)cy, 22, (Color){ 255, 255, 255, 225 });
        DrawCircle((int)(cx + 18.0f), (int)(cy + 4.0f), 17, (Color){ 255, 255, 255, 225 });
    }

    for (int i = -6; i <= 6; i++) {
        float bx = (float)i * 18.0f;
        float bh = 12.0f + (float)(abs(i * 5 + 2) % 4) * 3.4f;
        Color silCol = (abs(i) % 2 == 0)
            ? (Color){ 166, 94, 82, 215 }
            : (Color){ 194, 178, 158, 215 };
        DrawCube((Vector3){ bx, bh * 0.5f, -186.0f }, 13.0f, bh, 10.0f, silCol);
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
    Color roadBase = (Color){ 222, 208, 186, 255 };
    Color roadCenterBand = (Color){ 236, 224, 204, 255 };
    Color curbStone = (Color){ 184, 178, 168, 255 };
    Color curbShadow = (Color){ 146, 140, 132, 255 };
    Color tileWarmA = (Color){ 232, 222, 206, 255 };
    Color tileWarmB = (Color){ 204, 192, 174, 255 };
    Color wallCap = (Color){ 172, 74, 58, 255 };

    DrawCube((Vector3){ 0.0f, -0.25f, -90.0f }, 28.0f, 0.5f, 212.0f, roadBase);
    DrawCube((Vector3){ 0.0f, 0.005f, -90.0f }, 4.6f, 0.012f, 212.0f, roadCenterBand);

    DrawCube((Vector3){ -5.25f, 0.04f, -90.0f }, 0.35f, 0.08f, 212.0f,
             (Color){ 246, 244, 238, 255 });
    DrawCube((Vector3){ 5.25f, 0.04f, -90.0f }, 0.35f, 0.08f, 212.0f,
             (Color){ 246, 244, 238, 255 });
    DrawCube((Vector3){ -5.62f, 0.03f, -90.0f }, 0.32f, 0.06f, 212.0f,
             (Color){ 172, 68, 56, 255 });
    DrawCube((Vector3){ 5.62f, 0.03f, -90.0f }, 0.32f, 0.06f, 212.0f,
             (Color){ 172, 68, 56, 255 });

    DrawCube((Vector3){ -8.15f, 0.07f, -90.0f }, 0.36f, 0.14f, 212.0f, curbStone);
    DrawCube((Vector3){ 8.15f, 0.07f, -90.0f }, 0.36f, 0.14f, 212.0f, curbStone);
    DrawCube((Vector3){ -7.95f, 0.02f, -90.0f }, 0.12f, 0.04f, 212.0f, curbShadow);
    DrawCube((Vector3){ 7.95f, 0.02f, -90.0f }, 0.12f, 0.04f, 212.0f, curbShadow);

    float wallPeriod = 14.0f;
    float wallScroll = fmodf(scrollMod, wallPeriod);
    for (float baseZ = 8.0f; baseZ >= -188.0f; baseZ -= wallPeriod) {
        float wz = WrapScrollZ(baseZ, wallScroll, wallPeriod);
        float fog = ComputeViewZFog(wz);
        Color postCol = BlendFogColor(wallCap, fog);
        Color railCol = BlendFogColor((Color){ 224, 218, 206, 255 }, fog);

        DrawCube((Vector3){ -13.6f, 0.42f, wz }, 0.44f, 0.84f, 0.44f, postCol);
        DrawCube((Vector3){ 13.6f, 0.42f, wz }, 0.44f, 0.84f, 0.44f, postCol);
        DrawCube((Vector3){ -13.6f, 0.58f, wz - wallPeriod * 0.5f }, 0.22f, 0.20f, wallPeriod * 0.82f, railCol);
        DrawCube((Vector3){ 13.6f, 0.58f, wz - wallPeriod * 0.5f }, 0.22f, 0.20f, wallPeriod * 0.82f, railCol);
    }

    float linePeriod = 8.0f;
    float lineScroll = fmodf(scrollMod, linePeriod);
    for (int l = -1; l <= 1; l++) {
        float lx = CampusGetLaneX(campus, l);
        Color lineColor = (l == 0)
            ? (Color){ 238, 190, 62, 255 }
            : (Color){ 254, 254, 252, 255 };
        for (float baseZ = 12.0f; baseZ >= -192.0f; baseZ -= linePeriod) {
            float z = WrapScrollZ(baseZ, lineScroll, linePeriod);
            DrawCube((Vector3){ lx, 0.025f, z }, 0.30f, 0.045f, 3.8f, lineColor);
        }
    }

    float crossPeriod = 36.0f;
    float crossScroll = fmodf(scrollMod, crossPeriod);
    for (float baseZ = 4.0f; baseZ >= -180.0f; baseZ -= crossPeriod) {
        float cz = WrapScrollZ(baseZ, crossScroll, crossPeriod);
        for (int s = -2; s <= 2; s++) {
            float sx = (float)s * 1.85f;
            DrawCube((Vector3){ sx, 0.025f, cz }, 0.82f, 0.03f, 0.45f,
                     (Color){ 246, 244, 236, 155 });
        }
    }

    for (int k = 0; k < 26; k++) {
        float baseZ = 12.0f - (float)k * 4.0f;
        float z = baseZ + fmodf(scrollMod, 4.0f);
        int idx = (int)llroundf(floorf((baseZ + scrollMod) / 4.0f));
        Color tileColor = (abs(idx) % 2 == 0) ? tileWarmA : tileWarmB;
        Color borderTile = (abs(idx) % 2 == 0)
            ? ShadeColor(tileWarmA, 0.92f)
            : ShadeColor(tileWarmB, 0.92f);

        DrawCube((Vector3){ -10.5f, 0.05f, z }, 4.5f, 0.1f, 3.76f, tileColor);
        DrawCube((Vector3){ 10.5f, 0.05f, z }, 4.5f, 0.1f, 3.76f, tileColor);
        DrawCube((Vector3){ -12.4f, 0.055f, z }, 0.65f, 0.11f, 3.76f, borderTile);
        DrawCube((Vector3){ 12.4f, 0.055f, z }, 0.65f, 0.11f, 3.76f, borderTile);
    }
}

static void DrawLushCanopyTree(Vector3 pos, float scale, int variant, float distance) {
    float fog = ComputeViewZFog(pos.z);
    float swayPhase = distance * 0.22f + (float)variant * 1.35f + pos.z * 0.08f;
    float swayX = sinf(swayPhase) * 0.18f * scale;
    float swayZ = cosf(swayPhase * 0.8f) * 0.10f * scale;

    Color trunkCol = BlendFogColor((Color){ 116, 74, 46, 255 }, fog);
    Color crownMain = BlendFogColor((variant % 2 == 0)
        ? (Color){ 76, 168, 72, 255 }
        : (Color){ 64, 154, 68, 255 }, fog);
    Color crownHighlight = BlendFogColor((variant % 2 == 0)
        ? (Color){ 116, 202, 86, 255 }
        : (Color){ 104, 192, 82, 255 }, fog);

    float rootDip = 0.14f * scale;
    float trunkH = 3.1f * scale + rootDip;

    DrawGroundShadowDisc(pos.x, pos.z, 1.9f * scale);
    DrawCylinder((Vector3){ pos.x, pos.y - rootDip, pos.z },
                 0.22f * scale, 0.36f * scale, trunkH, 10, trunkCol);

    Vector3 center = { pos.x + swayX, pos.y + 3.9f * scale, pos.z + swayZ };
    DrawSphere(center, 1.85f * scale, crownMain);
    DrawSphere((Vector3){ center.x + (0.8f + swayX * 0.6f) * scale, center.y - 0.25f * scale, center.z + 0.45f * scale },
               1.30f * scale, crownHighlight);
    DrawSphere((Vector3){ center.x + (-0.75f + swayX * 0.5f) * scale, center.y - 0.15f * scale, center.z - 0.35f * scale },
               1.20f * scale, crownHighlight);
}

static void DrawDenseSideStreetBlocks(float scrollMod) {
    float period = 32.0f;
    float s = fmodf(scrollMod, period);

    for (int k = 0; k < 7; k++) {
        float baseZ = 2.0f - (float)k * period;
        float z = baseZ + s;
        int seed = (int)llroundf((float)k + floorf(scrollMod / period));
        float fog = ComputeViewZFog(z);

        Color leftWall = BlendFogColor((seed % 2 == 0)
            ? (Color){ 176, 82, 66, 255 }
            : (Color){ 224, 210, 186, 255 }, fog);
        Color rightWall = BlendFogColor((seed % 2 == 0)
            ? (Color){ 216, 204, 184, 255 }
            : (Color){ 166, 74, 58, 255 }, fog);
        Color trimCol = BlendFogColor((Color){ 236, 228, 214, 255 }, fog);
        Color winCol = BlendFogColor((Color){ 126, 178, 214, 255 }, fog);

        float lh = 6.2f + (float)(abs(seed * 3) % 2) * 1.0f;
        float rh = 6.4f + (float)(abs(seed * 5 + 1) % 2) * 1.0f;

        DrawCube((Vector3){ -22.5f, lh * 0.5f, z - 12.0f }, 4.4f, lh, 11.0f, leftWall);
        DrawCubeWires((Vector3){ -22.5f, lh * 0.5f, z - 12.0f }, 4.4f, lh, 11.0f, (Color){ 72, 44, 38, 95 });
        DrawCube((Vector3){ -20.25f, 2.7f, z - 12.0f }, 0.28f, 0.20f, 11.2f, trimCol);
        for (int w = -1; w <= 1; w++) {
            DrawCube((Vector3){ -20.26f, 4.3f, z - 12.0f + (float)w * 3.4f }, 0.12f, 1.2f, 1.2f, winCol);
        }

        DrawCube((Vector3){ 22.5f, rh * 0.5f, z - 16.0f }, 4.4f, rh, 11.0f, rightWall);
        DrawCubeWires((Vector3){ 22.5f, rh * 0.5f, z - 16.0f }, 4.4f, rh, 11.0f, (Color){ 72, 44, 38, 95 });
        DrawCube((Vector3){ 20.25f, 2.7f, z - 16.0f }, 0.28f, 0.20f, 11.2f, trimCol);
        for (int w = -1; w <= 1; w++) {
            DrawCube((Vector3){ 20.26f, 4.3f, z - 16.0f + (float)w * 3.4f }, 0.12f, 1.2f, 1.2f, winCol);
        }
    }
}

static void DrawTreesGrassAndFlowerBeds(float scrollMod, float distance, ZoneType zone) {
    Color lawnBase = (zone == ZONE_GARDEN)
        ? (Color){ 104, 186, 86, 255 }
        : (Color){ 98, 178, 82, 255 };

    DrawCube((Vector3){ -34.5f, 0.0f, -90.0f }, 44.0f, 0.16f, 220.0f, lawnBase);
    DrawCube((Vector3){ 34.5f, 0.0f, -90.0f }, 44.0f, 0.16f, 220.0f, lawnBase);

    float period = 14.0f;
    float s = fmodf(scrollMod, period);

    for (int k = 0; k < 15; k++) {
        float baseZ = 8.0f - (float)k * period;
        float z = baseZ + s;
        int seed = (int)llroundf((float)k + floorf(scrollMod / period));
        float sides[2] = { -15.5f, 15.5f };

        for (int sIdx = 0; sIdx < 2; sIdx++) {
            float x = sides[sIdx];
            float fog = ComputeViewZFog(z);

            DrawCube((Vector3){ x * 1.18f, 0.04f, z }, 6.4f, 0.16f, period + 0.4f,
                     BlendFogColor((Color){ 112, 192, 92, 255 }, fog));

            Color flowerColor = ((seed + sIdx) % 2 == 0)
                ? (Color){ 244, 92, 104, 255 }
                : (Color){ 252, 206, 62, 255 };
            Vector3 bedPos = { x * 1.04f, 0.24f, z + 3.0f };
            DrawCube(bedPos, 2.3f, 0.36f, 2.5f, BlendFogColor((Color){ 232, 224, 210, 255 }, fog));
            DrawCube((Vector3){ bedPos.x, bedPos.y + 0.22f, bedPos.z }, 1.95f, 0.22f, 2.15f,
                     BlendFogColor(flowerColor, fog));

            if (abs(seed + sIdx) % 3 == 0 && z > -165.0f) {
                float boardX = x * 0.88f;
                float boardZ = z + 6.2f;
                DrawGroundShadowDisc(boardX, boardZ, 0.65f);
                DrawCube((Vector3){ boardX, 1.05f, boardZ }, 0.14f, 2.10f, 0.14f,
                         BlendFogColor((Color){ 64, 72, 82, 255 }, fog));
                DrawCube((Vector3){ boardX, 1.95f, boardZ }, 0.22f, 1.35f, 2.10f,
                         BlendFogColor((Color){ 158, 56, 48, 255 }, fog));
                DrawCube((Vector3){ boardX + ((boardX < 0.0f) ? 0.12f : -0.12f), 1.95f, boardZ },
                         0.04f, 1.05f, 1.75f, BlendFogColor((Color){ 246, 240, 226, 255 }, fog));
            }

            float scale = 1.05f + (float)(abs(seed * 5 + sIdx) % 3) * 0.14f;
            DrawLushCanopyTree((Vector3){ x * 1.24f, 0.08f, z - 2.0f }, scale, seed + sIdx, distance);
            DrawLushCanopyTree((Vector3){ x * 1.68f, 0.08f, z - 7.5f }, scale * 1.22f, seed + sIdx + 3, distance);
        }
    }
}

static void DrawStreetLampsAndBenches(float scrollMod) {
    float period = 18.0f;
    float s = fmodf(scrollMod, period);

    Color poleColor = (Color){ 48, 56, 66, 255 };
    Color baseColor = (Color){ 68, 76, 86, 255 };
    Color bulbColor = (Color){ 255, 240, 172, 255 };
    Color woodColor = (Color){ 158, 104, 60, 255 };

    float sink = 0.08f;

    for (int k = 0; k < 12; k++) {
        float baseZ = 4.0f - (float)k * period;
        float z = baseZ + s;

        float lampX = 8.2f;
        float baseH = 0.36f + sink;
        float poleH = 5.05f;
        float poleBottomY = baseH - sink - 0.02f;

        DrawGroundShadowDisc(lampX, z, 0.55f);
        DrawCylinder((Vector3){ lampX, -sink, z }, 0.22f, 0.28f, baseH, 10, baseColor);
        DrawCylinder((Vector3){ lampX, poleBottomY, z }, 0.11f, 0.15f, poleH, 10, poleColor);

        float capY = poleBottomY + poleH - 0.02f;
        DrawCylinder((Vector3){ lampX, capY, z }, 0.22f, 0.14f, 0.22f, 10, baseColor);
        DrawSphere((Vector3){ lampX, capY + 0.32f, z }, 0.34f, bulbColor);

        float benchX = -8.2f;
        float benchZ = z + 2.5f;
        float legH = 0.48f + sink;
        float seatH = 0.14f;
        float seatCenterY = (legH - sink) + seatH * 0.5f - 0.01f;

        DrawGroundShadowDisc(benchX, benchZ, 1.35f);

        DrawCube((Vector3){ benchX, (legH - sink) * 0.5f - sink * 0.5f, benchZ - 0.95f },
                 0.96f, legH, 0.18f, poleColor);
        DrawCube((Vector3){ benchX, (legH - sink) * 0.5f - sink * 0.5f, benchZ + 0.95f },
                 0.96f, legH, 0.18f, poleColor);

        DrawCube((Vector3){ benchX, seatCenterY, benchZ },
                 1.12f, seatH, 2.50f, woodColor);

        float backX = benchX - 0.48f;
        float backH = 0.46f;
        float backCenterY = seatCenterY + seatH * 0.5f + backH * 0.5f - 0.02f;
        DrawCube((Vector3){ backX, backCenterY - 0.08f, benchZ - 0.95f },
                 0.12f, backH + 0.16f, 0.16f, poleColor);
        DrawCube((Vector3){ backX, backCenterY - 0.08f, benchZ + 0.95f },
                 0.12f, backH + 0.16f, 0.16f, poleColor);
        DrawCube((Vector3){ backX, backCenterY, benchZ },
                 0.14f, backH, 2.50f, woodColor);
    }
}

static void DrawConfuciusStatueAt(const CampusSystem *campus, float cx, float zPos) {
    (void)campus;

    float fog = ComputeViewZFog(zPos);
    Color pedestalStone = BlendFogColor((Color){ 194, 184, 170, 255 }, fog);
    Color plaqueRed = BlendFogColor((Color){ 134, 46, 40, 255 }, fog);
    Color goldText = BlendFogColor((Color){ 244, 204, 96, 255 }, fog);
    Color bronzeBody = BlendFogColor((Color){ 104, 56, 44, 255 }, fog);
    Color bronzeDark = BlendFogColor((Color){ 76, 38, 30, 255 }, fog);
    Color santaRed = BlendFogColor((Color){ 214, 38, 46, 255 }, fog);
    Color santaWhite = BlendFogColor((Color){ 248, 248, 248, 255 }, fog);

    float faceDir = (cx >= 0.0f) ? -1.0f : 1.0f;

    DrawGroundShadowDisc(cx, zPos, 2.2f);
    DrawCube((Vector3){ cx, 0.25f, zPos }, 3.4f, 0.70f, 3.4f, pedestalStone);
    DrawCube((Vector3){ cx, 2.35f, zPos }, 2.65f, 3.60f, 2.65f, pedestalStone);
    DrawCubeWires((Vector3){ cx, 2.35f, zPos }, 2.65f, 3.60f, 2.65f, (Color){ 72, 62, 54, 120 });

    float frontX = cx + faceDir * 1.36f;
    DrawCube((Vector3){ frontX, 2.25f, zPos }, 0.14f, 2.45f, 1.55f, plaqueRed);
    for (int i = 0; i < 4; i++) {
        float gy = 2.95f - (float)i * 0.46f;
        DrawCube((Vector3){ frontX + faceDir * 0.08f, gy, zPos }, 0.06f, 0.30f, 0.34f, goldText);
    }

    DrawCube((Vector3){ cx, 4.30f, zPos }, 3.05f, 0.34f, 3.05f, pedestalStone);

    DrawCube((Vector3){ cx, 5.75f, zPos }, 1.65f, 2.55f, 1.45f, bronzeBody);
    DrawCubeWires((Vector3){ cx, 5.75f, zPos }, 1.65f, 2.55f, 1.45f, (Color){ 48, 24, 18, 120 });
    DrawCube((Vector3){ cx + faceDir * 0.32f, 5.95f, zPos }, 1.15f, 0.75f, 1.10f, bronzeDark);

    DrawSphere((Vector3){ cx + faceDir * 0.06f, 7.35f, zPos }, 0.56f, bronzeBody);
    DrawCube((Vector3){ cx + faceDir * 0.06f, 7.78f, zPos }, 1.16f, 0.26f, 1.16f, santaWhite);
    DrawCylinder((Vector3){ cx + faceDir * 0.06f, 8.15f, zPos }, 0.08f, 0.72f, 0.65f, 10, santaRed);
    DrawSphere((Vector3){ cx + faceDir * 0.25f, 8.48f, zPos + 0.18f }, 0.18f, santaWhite);
}

static void DrawCampusGate(const CampusSystem *campus, float zPos, float distance) {
    (void)campus;
    float fog = ComputeViewZFog(zPos);
    Color gateBrick = BlendFogColor((Color){ 168, 72, 56, 255 }, fog);
    Color stoneBase = BlendFogColor((Color){ 198, 202, 206, 255 }, fog);
    Color stoneCrest = BlendFogColor((Color){ 224, 226, 228, 255 }, fog);
    Color beamColor = BlendFogColor((Color){ 214, 206, 194, 255 }, fog);
    Color flagColor = BlendFogColor((Color){ 214, 42, 42, 255 }, fog);
    Color outline = (Color){ 72, 38, 32, 130 };

    float pillarX[4] = { -8.6f, -5.6f, 5.6f, 8.6f };
    for (int i = 0; i < 4; i++) {
        bool isMain = (i == 1 || i == 2);
        float px = pillarX[i];
        float pw = isMain ? 1.85f : 1.45f;
        float mainH = isMain ? 6.6f : 5.2f;
        float baseH = 1.35f;

        DrawCube((Vector3){ px, baseH * 0.5f, zPos }, pw + 0.16f, baseH, 2.1f, stoneBase);
        DrawCube((Vector3){ px, baseH + (mainH - baseH) * 0.5f, zPos }, pw, mainH - baseH, 1.95f, gateBrick);
        DrawCubeWires((Vector3){ px, mainH * 0.5f, zPos }, pw, mainH, 1.95f, outline);

        float topY = mainH + 0.55f;
        DrawCube((Vector3){ px, topY, zPos }, pw + 0.22f, 0.75f, 2.15f, stoneCrest);
        DrawCube((Vector3){ px - pw * 0.28f, topY + 0.55f, zPos }, pw * 0.34f, 0.55f, 2.15f, stoneCrest);
        DrawCube((Vector3){ px + pw * 0.28f, topY + 0.55f, zPos }, pw * 0.34f, 0.55f, 2.15f, stoneCrest);
    }

    DrawCube((Vector3){ 0.0f, 6.45f, zPos }, 13.0f, 1.55f, 2.1f, beamColor);
    DrawCube((Vector3){ 0.0f, 5.55f, zPos }, 11.2f, 0.26f, 1.9f, stoneBase);

    DrawCylinder((Vector3){ 0.0f, 8.8f, zPos }, 0.05f, 0.06f, 3.2f, 8, (Color){ 210, 214, 220, 255 });
    float wavePhase = distance * 0.28f + zPos * 0.12f;
    for (int seg = 0; seg < 4; seg++) {
        float t0 = (float)seg / 4.0f;
        float t1 = (float)(seg + 1) / 4.0f;
        float segW = 0.88f / 4.0f;
        float fx = 0.08f + (t0 + t1) * 0.5f * 0.88f;
        float fy = 9.92f + sinf(wavePhase - t1 * 2.4f) * (0.04f + t1 * 0.08f);
        float fz = zPos + cosf(wavePhase - t1 * 2.2f) * (0.04f + t1 * 0.10f);
        DrawCube((Vector3){ fx, fy, fz }, segW + 0.02f, 0.52f - t0 * 0.04f, 0.06f, flagColor);
    }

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

    Color brickMain = BlendFogColor((Color){ 162, 66, 54, 255 }, fog);
    Color brickDark = BlendFogColor((Color){ 122, 44, 36, 255 }, fog);
    Color brickLight = BlendFogColor((Color){ 188, 86, 68, 255 }, fog);
    Color trimStone = BlendFogColor((Color){ 224, 218, 208, 255 }, fog);
    Color trimShadow = BlendFogColor((Color){ 176, 170, 162, 255 }, fog);
    Color windowPane = BlendFogColor((Color){ 198, 218, 232, 255 }, fog);
    Color archVoid = (Color){ 48, 42, 40, 255 };
    Color poolWater = BlendFogColor((Color){ 108, 138, 152, 235 }, fog);
    Color hedgeYellowGreen = BlendFogColor((Color){ 178, 198, 72, 255 }, fog);
    Color shrubGreen = BlendFogColor((Color){ 78, 148, 66, 255 }, fog);

    DrawCube((Vector3){ cx, h * 0.5f, zPos }, w, h, d, brickMain);
    DrawCubeWires((Vector3){ cx, h * 0.5f, zPos }, w, h, d, (Color){ 74, 36, 30, 120 });
    DrawCube((Vector3){ cx, h + 0.38f, zPos }, w + 0.45f, 0.76f, d + 0.45f, trimStone);
    DrawCube((Vector3){ cx, h + 0.06f, zPos }, w + 0.55f, 0.26f, d + 0.55f, brickDark);
    DrawCube((Vector3){ cx, 4.80f, zPos }, w + 0.25f, 0.28f, d + 0.25f, trimShadow);
    DrawCube((Vector3){ cx, 9.50f, zPos }, w + 0.25f, 0.28f, d + 0.25f, trimShadow);

    for (int bay = -4; bay <= 4; bay++) {
        float bz = zPos + (float)bay * 2.45f;
        if (fabsf((float)bay) < 1.35f) continue;

        DrawCube((Vector3){ faceX + 0.07f, h * 0.5f, bz - 1.22f }, 0.34f, h, 0.40f, trimStone);
        DrawCube((Vector3){ faceX + 0.12f, h * 0.5f, bz - 1.22f }, 0.36f, h * 0.86f, 0.16f, brickLight);

        for (int floor = 0; floor < 3; floor++) {
            float wy = 2.40f + (float)floor * 4.70f;
            DrawCube((Vector3){ faceX + 0.05f, wy, bz }, 0.18f, 2.25f, 1.95f, trimStone);
            DrawCube((Vector3){ faceX + 0.09f, wy, bz - 0.48f }, 0.20f, 1.75f, 0.72f, windowPane);
            DrawCube((Vector3){ faceX + 0.09f, wy, bz + 0.48f }, 0.20f, 1.75f, 0.72f, windowPane);
            DrawCube((Vector3){ faceX + 0.12f, wy - 1.18f, bz }, 0.30f, 0.22f, 2.15f, trimStone);
        }
    }

    float towerW = 1.85f;
    float towerD = 5.6f;
    float towerCenterX = faceX + towerW * 0.45f;

    DrawCube((Vector3){ towerCenterX, h * 0.5f + 0.45f, zPos }, towerW, h + 0.9f, towerD, brickMain);
    DrawCubeWires((Vector3){ towerCenterX, h * 0.5f + 0.45f, zPos }, towerW, h + 0.9f, towerD,
                  (Color){ 74, 36, 30, 125 });
    DrawCube((Vector3){ towerCenterX + 0.08f, (h + 0.9f) * 0.5f, zPos - towerD * 0.5f + 0.28f },
             towerW + 0.16f, h + 0.9f, 0.56f, trimStone);
    DrawCube((Vector3){ towerCenterX + 0.08f, (h + 0.9f) * 0.5f, zPos + towerD * 0.5f - 0.28f },
             towerW + 0.16f, h + 0.9f, 0.56f, trimStone);

    DrawCube((Vector3){ towerCenterX + 0.10f, h + 1.25f, zPos }, towerW + 0.30f, 0.95f, towerD + 0.30f, trimStone);
    DrawCube((Vector3){ towerCenterX + 0.14f, h + 1.90f, zPos }, towerW + 0.14f, 0.52f, 2.1f, brickLight);
    DrawCylinder((Vector3){ towerCenterX + 0.12f, h + 2.65f, zPos }, 0.10f, 1.9f, 1.15f, 3, brickMain);

    DrawCube((Vector3){ towerCenterX + 0.18f, 1.95f, zPos }, towerW + 0.26f, 3.9f, 3.2f, trimStone);
    DrawCube((Vector3){ towerCenterX + 0.24f, 1.65f, zPos }, towerW + 0.30f, 3.1f, 2.2f, archVoid);
    DrawSphere((Vector3){ towerCenterX + 0.24f, 3.15f, zPos }, 1.10f, archVoid);

    for (int floor = 1; floor < 3; floor++) {
        float wy = 2.55f + (float)floor * 4.65f;
        DrawCube((Vector3){ towerCenterX + 0.18f, wy, zPos }, towerW + 0.28f, 2.95f, 4.30f, trimStone);
        for (int wIdx = -1; wIdx <= 1; wIdx++) {
            float wz = zPos + (float)wIdx * 1.25f;
            DrawCube((Vector3){ towerCenterX + 0.22f, wy + 0.32f, wz }, 0.24f, 1.70f, 0.88f, windowPane);
            DrawCube((Vector3){ towerCenterX + 0.22f, wy - 0.90f, wz }, 0.26f, 0.52f, 0.88f, trimShadow);
        }
    }

    float plazaX = faceX + 4.3f;
    DrawCylinder((Vector3){ plazaX, 0.16f, zPos }, 4.2f, 4.4f, 0.32f, 24, trimStone);
    DrawCylinder((Vector3){ plazaX, 0.30f, zPos }, 3.75f, 3.75f, 0.14f, 24, poolWater);

    DrawCube((Vector3){ plazaX - 2.0f, 0.32f, zPos - 6.2f }, 1.4f, 0.64f, 6.6f, hedgeYellowGreen);
    DrawCube((Vector3){ plazaX - 2.0f, 0.32f, zPos + 6.2f }, 1.4f, 0.64f, 6.6f, hedgeYellowGreen);
    DrawCube((Vector3){ plazaX + 3.2f, 0.32f, zPos }, 1.3f, 0.64f, 9.8f, hedgeYellowGreen);

    DrawSphere((Vector3){ faceX + 1.4f, 1.55f, zPos - 7.4f }, 1.70f, shrubGreen);
    DrawSphere((Vector3){ faceX + 1.4f, 1.55f, zPos + 7.4f }, 1.70f, shrubGreen);
}

static void DrawAuditorium(const CampusSystem *campus, float zPos) {
    (void)campus;
    float fog = ComputeViewZFog(zPos);
    float cx = 13.5f;
    float w = 11.4f;
    float h = 11.2f;
    float d = 14.8f;

    Color hallBrick = BlendFogColor((Color){ 152, 58, 48, 255 }, fog);
    Color hallLit = ShadeColor(hallBrick, 1.12f);
    Color hallShade = ShadeColor(hallBrick, 0.84f);
    Color darkStone = BlendFogColor((Color){ 88, 92, 100, 255 }, fog);
    Color warmWindow = BlendFogColor((Color){ 184, 124, 92, 255 }, fog);
    Color archTrim = BlendFogColor((Color){ 216, 210, 202, 255 }, fog);

    DrawGroundShadowDisc(cx - 1.2f, zPos, 7.6f);
    DrawCube((Vector3){ cx, h * 0.5f, zPos }, w, h, d, hallBrick);
    DrawCube((Vector3){ cx - w * 0.42f, h * 0.5f, zPos }, w * 0.16f, h, d + 0.12f, hallLit);
    DrawCube((Vector3){ cx + w * 0.42f, h * 0.5f, zPos }, w * 0.16f, h, d + 0.12f, hallShade);
    DrawCube((Vector3){ cx, h + 0.25f, zPos }, w + 0.7f, 0.5f, d + 0.7f, archTrim);
    DrawCubeWires((Vector3){ cx, h * 0.5f, zPos }, w, h, d, (Color){ 72, 32, 28, 120 });
    DrawCylinder((Vector3){ cx, h + 1.85f, zPos }, 0.1f, 4.8f, 3.2f, 3, hallLit);

    float faceX = cx - w * 0.5f - 0.04f;
    DrawCube((Vector3){ faceX, 4.2f, zPos - 5.2f }, 0.35f, 8.4f, 2.4f, darkStone);
    DrawCube((Vector3){ faceX, 4.2f, zPos + 5.2f }, 0.35f, 8.4f, 2.4f, darkStone);
    DrawCube((Vector3){ faceX, 5.2f, zPos - 5.2f }, 0.42f, 3.2f, 1.5f, warmWindow);
    DrawCube((Vector3){ faceX, 5.2f, zPos + 5.2f }, 0.42f, 3.2f, 1.5f, warmWindow);

    DrawCube((Vector3){ faceX - 0.7f, 2.2f, zPos }, 1.6f, 4.4f, 9.6f, darkStone);
    for (int k = -1; k <= 1; k++) {
        float pz = zPos + (float)k * 2.8f;
        DrawCube((Vector3){ faceX - 0.75f, 1.65f, pz }, 1.7f, 3.2f, 1.75f, (Color){ 54, 50, 48, 255 });
    }

    DrawTexturedSignQuad(gTexAuditoriumSign,
                         (Vector3){ faceX - 1.52f, 4.15f, zPos },
                         2.4f, 0.78f);

    for (int g = -1; g <= 1; g++) {
        float gz = zPos + (float)g * 3.1f;
        DrawCube((Vector3){ faceX, 7.4f, gz }, 0.28f, 2.1f, 2.3f, archTrim);
        DrawCube((Vector3){ faceX - 0.03f, 7.2f, gz - 0.55f }, 0.30f, 1.25f, 0.75f, warmWindow);
        DrawCube((Vector3){ faceX - 0.03f, 7.2f, gz + 0.55f }, 0.30f, 1.25f, 0.75f, warmWindow);
    }
    DrawCube((Vector3){ faceX, h + 0.9f, zPos }, 0.32f, 1.7f, 1.4f, warmWindow);
}

static void DrawPuBuilding(const CampusSystem *campus, float zPos) {
    float fog = ComputeViewZFog(zPos);
    float cx = -13.5f;
    float w = 8.5f;
    float h = 9.6f;
    float d = 14.0f;
    float faceX = cx + w * 0.5f + 0.05f;

    Color brickTone = BlendFogColor((Color){ 176, 76, 60, 255 }, fog);
    Color brickDark = BlendFogColor((Color){ 132, 50, 40, 255 }, fog);
    Color brickLight = BlendFogColor((Color){ 198, 94, 74, 255 }, fog);
    Color glass = BlendFogColor((Color){ 132, 192, 230, 255 }, fog);
    Color stoneTrim = BlendFogColor((Color){ 232, 224, 210, 255 }, fog);
    Color frame = BlendFogColor(campus->style.primaryColor, fog);
    Color roofCol = BlendFogColor(campus->style.roofColor, fog);

    DrawGroundShadowDisc(cx + 1.0f, zPos, 6.2f);
    DrawCube((Vector3){ cx, h * 0.5f, zPos }, w, h, d, brickTone);
    DrawCubeWires((Vector3){ cx, h * 0.5f, zPos }, w, h, d, (Color){ 82, 40, 32, 125 });
    DrawCube((Vector3){ cx, h + 0.22f, zPos }, w + 0.6f, 0.44f, d + 0.6f, brickDark);
    DrawCube((Vector3){ cx, h + 0.68f, zPos }, w + 0.95f, 0.52f, d + 0.95f, roofCol);

    for (int floor = 1; floor <= 2; floor++) {
        float fy = (float)floor * 3.2f;
        DrawCube((Vector3){ cx, fy, zPos }, w + 0.5f, 0.34f, d + 0.4f, frame);
        DrawCube((Vector3){ cx, fy - 0.26f, zPos }, w + 0.26f, 0.18f, d + 0.20f, brickDark);
    }

    float edgeZ[2] = { zPos - d * 0.5f + 0.42f, zPos + d * 0.5f - 0.42f };
    for (int e = 0; e < 2; e++) {
        for (int b = 0; b < 6; b++) {
            float by = 0.75f + (float)b * 1.55f;
            Color c = (b % 2 == 0) ? brickLight : stoneTrim;
            DrawCube((Vector3){ faceX + 0.03f, by, edgeZ[e] }, 0.30f, 0.68f, 0.84f, c);
        }
    }

    float span = d * 0.78f;
    float step = span / 3.0f;
    float startZ = zPos - span * 0.5f;
    DrawCube((Vector3){ faceX - 0.55f, 1.48f, zPos }, 0.35f, 2.95f, span + 1.2f, (Color){ 76, 48, 42, 255 });
    DrawCube((Vector3){ faceX, 3.23f, zPos }, 0.75f, 0.56f, span + 1.6f, stoneTrim);
    for (int i = 0; i < 4; i++) {
        float pz = startZ + (float)i * step;
        DrawCube((Vector3){ faceX, 0.35f, pz }, 0.92f, 0.70f, 0.92f, stoneTrim);
        DrawCube((Vector3){ faceX, 1.48f, pz }, 0.74f, 2.25f, 0.74f, brickTone);
        DrawCube((Vector3){ faceX, 2.79f, pz }, 0.96f, 0.34f, 0.96f, stoneTrim);
    }

    for (int floor = 1; floor < 3; floor++) {
        float wy = 1.65f + (float)floor * 3.2f;
        for (int i = -2; i <= 2; i++) {
            float wz = zPos + (float)i * 2.3f;
            DrawCube((Vector3){ faceX + 0.03f, wy + 0.74f, wz }, 0.22f, 0.16f, 1.32f, brickDark);
            DrawCube((Vector3){ faceX + 0.01f, wy, wz }, 0.16f, 1.26f, 1.16f, frame);
            DrawCube((Vector3){ faceX + 0.05f, wy - 0.66f, wz }, 0.24f, 0.14f, 1.34f, stoneTrim);
            DrawCube((Vector3){ faceX + 0.04f, wy, wz }, 0.17f, 0.96f, 0.86f, glass);
        }
    }
}

static void DrawWenhuiHall(const CampusSystem *campus, float zPos) {
    float fog = ComputeViewZFog(zPos);
    float cx = 13.5f;
    float w = 9.0f;
    float h = 9.0f;
    float d = 13.0f;

    Color baseWall = BlendFogColor(campus->style.primaryColor, fog);
    Color litWall = ShadeColor(baseWall, 1.05f);
    Color shadeWall = ShadeColor(baseWall, 0.86f);
    Color trimStone = BlendFogColor((Color){ 214, 206, 194, 255 }, fog);
    Color accentCol = BlendFogColor(campus->style.accentColor, fog);

    DrawGroundShadowDisc(cx - 1.0f, zPos, 6.2f);
    DrawCube((Vector3){ cx, 0.22f, zPos }, w + 0.8f, 0.44f, d + 0.8f, trimStone);
    DrawCube((Vector3){ cx, h * 0.5f, zPos }, w, h, d, litWall);
    DrawCube((Vector3){ cx + w * 0.44f, h * 0.5f, zPos }, w * 0.12f, h, d + 0.08f, shadeWall);
    DrawCubeWires((Vector3){ cx, h * 0.5f, zPos }, w, h, d, (Color){ 88, 68, 56, 120 });
    DrawCube((Vector3){ cx, h * 0.5f, zPos + d * 0.5f + 0.1f }, 7.0f, 6.4f, 0.4f,
             BlendFogColor((Color){ 152, 210, 240, 225 }, fog));
    DrawCube((Vector3){ cx, h + 0.45f, zPos }, w + 0.9f, 0.9f, d + 0.9f, accentCol);
    DrawCube((Vector3){ cx, h + 1.0f, zPos }, w + 0.2f, 0.24f, d + 0.2f, trimStone);
}

static void DrawSunlightAvenue(float scrollMod) {
    float period = 10.0f;
    float s = fmodf(scrollMod, period);
    for (int k = 0; k < 20; k++) {
        float z = 10.0f - (float)k * period + s;
        DrawCube((Vector3){ -6.2f, 0.06f, z }, 0.6f, 0.04f, 4.5f,
                 (Color){ 255, 244, 194, 155 });
        DrawCube((Vector3){ 6.2f, 0.06f, z + 5.0f }, 0.6f, 0.04f, 4.5f,
                 (Color){ 255, 244, 194, 155 });
    }
}

static void DrawTrackField(float zPos) {
    float fog = ComputeViewZFog(zPos);
    DrawGroundShadowDisc(13.5f, zPos, 7.5f);
    DrawCube((Vector3){ 13.5f, 0.14f, zPos }, 7.6f, 0.28f, 20.0f,
             BlendFogColor((Color){ 210, 86, 62, 255 }, fog));
    DrawCube((Vector3){ 13.5f, 0.24f, zPos }, 4.4f, 0.28f, 13.0f,
             BlendFogColor((Color){ 96, 178, 80, 255 }, fog));
}

static void DrawMainLibrary(const CampusSystem *campus, float zPos) {
    float fog = ComputeViewZFog(zPos);
    float cx = -14.0f;
    float w = 10.0f;
    float h = 16.0f;
    float d = 15.0f;
    Color glass = BlendFogColor((Color){ 92, 160, 212, 255 }, fog);
    Color trim = BlendFogColor((Color){ 240, 234, 222, 255 }, fog);
    Color baseSide = BlendFogColor(campus->style.primaryColor, fog);
    Color litSide = ShadeColor(baseSide, 1.05f);
    Color shadeSide = ShadeColor(baseSide, 0.87f);
    Color accentCol = BlendFogColor(campus->style.accentColor, fog);
    Color roofCol = BlendFogColor(campus->style.roofColor, fog);

    DrawGroundShadowDisc(cx + 1.2f, zPos, 7.2f);
    DrawCube((Vector3){ cx, h * 0.5f, zPos }, w, h, d, litSide);
    DrawCube((Vector3){ cx - w * 0.44f, h * 0.5f, zPos }, w * 0.12f, h, d + 0.08f, shadeSide);
    DrawCubeWires((Vector3){ cx, h * 0.5f, zPos }, w, h, d, (Color){ 84, 68, 56, 120 });
    DrawCube((Vector3){ cx - 1.2f, 3.0f, zPos }, w + 1.6f, 6.0f, d + 1.2f, trim);
    DrawCube((Vector3){ cx, h + 1.0f, zPos }, w - 1.8f, 2.0f, d - 2.5f, accentCol);
    DrawCube((Vector3){ cx, h + 2.6f, zPos }, w - 1.0f, 1.2f, d - 1.7f, roofCol);

    float faceX = cx + w * 0.5f + 0.05f;
    for (int i = -2; i <= 2; i++) {
        float wz = zPos + (float)i * 2.5f;
        DrawCube((Vector3){ faceX, 10.5f, wz }, 0.14f, 6.4f, 1.1f, trim);
        DrawCube((Vector3){ faceX + 0.02f, 10.5f, wz }, 0.16f, 5.8f, 0.72f, glass);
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
    campus->nextObstacleId = 1;
    campus->obstacleCount = 0;

    campus->style.position = (Vector3){ 0.0f, 0.0f, 0.0f };
    campus->style.size = (Vector3){ 28.0f, 1.0f, campus->segmentLength };
    campus->style.primaryColor = (Color){ 238, 228, 208, 255 };
    campus->style.accentColor = (Color){ 166, 42, 42, 255 };
    campus->style.roofColor = (Color){ 46, 72, 110, 255 };

    CampusResetWorld(campus, 20261213u);
}

void CampusResetWorld(CampusSystem *campus, unsigned int seed) {
    if (!campus) return;
    campus->rngState = (seed != 0u) ? seed : 20261213u;
    campus->scrollOffset = 0.0f;
    campus->nextObstacleId = 1;
    campus->obstacleCount = 0;
    CampusClearElevatedRamps();

    for (int i = 0; i < CAMPUS_MAX_CHUNKS; i++) {
        campus->chunks[i].active = true;
        campus->chunks[i].chunkIndex = i;
        campus->chunks[i].zStart = -(float)(i + 1) * campus->segmentLength;
        campus->chunks[i].zEnd = -(float)i * campus->segmentLength;
        campus->chunks[i].landmark = (CampusLandmarkType)(i % CAMPUS_LANDMARK_COUNT);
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
    MapSegment activeSeg = GetCurrentMapSegment(d, segLen);

    EnsureCampusSignTextures();
    DrawIllustrationSkyBackdrop(d, activeSeg.type);

    DrawRoadAndTiles(campus, scrollMod, activeSeg.type);
    DrawSunlightAvenue(scrollMod);
    DrawDenseSideStreetBlocks(scrollMod);
    DrawTreesGrassAndFlowerBeds(scrollMod, d, activeSeg.type);
    DrawStreetLampsAndBenches(scrollMod);
    DrawElevatedRampsAtDistance(campus, d);

    for (int slot = 0; slot < 4; slot++) {
        float zFront = 12.0f - (float)slot * segLen + scrollMod;
        int landmarkIdx = baseCycle + slot;
        CampusLandmarkType lm = (CampusLandmarkType)(abs(landmarkIdx) % CAMPUS_LANDMARK_COUNT);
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
                DrawCampusGate(campus, zFront - 24.0f, d);
                break;
            case CAMPUS_LANDMARK_TRACK_FIELD:
                DrawTrackField(zFront - 24.0f);
                if (variant % 3 == 0) {
                    float statueX = ((variant / 3) % 2 == 0) ? 13.4f : -13.4f;
                    DrawConfuciusStatueAt(campus, statueX, zFront - 6.0f);
                }
                break;
            case CAMPUS_LANDMARK_MAIN_LIBRARY:
            default:
                DrawMainLibrary(campus, zFront - 22.0f);
                DrawAuditorium(campus, zFront - 36.0f);
                break;
        }
    }

    for (int i = 0; i < campus->obstacleCount; i++) {
        const CampusObstacle *obs = &campus->obstacles[i];
        if (!obs->active) continue;
        float relAhead = obs->z - d;
        if (relAhead < -6.0f || relAhead > 180.0f) continue;
        float viewZ = -relAhead;
        DrawCampusObstacleAtViewZ(campus, obs, viewZ);
    }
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
