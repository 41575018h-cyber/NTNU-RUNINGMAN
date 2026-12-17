#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#include "campus.h"
#include "core/game.h"
#include "rlgl.h"

static CampusSystem gCampusState;
static bool gCampusInitialized = false;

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

static void CampusAddObstacle(CampusSystem *campus, int lane, float zPos, CampusObstacleKind kind) {
    if (!campus || campus->obstacleCount >= CAMPUS_MAX_OBSTACLES) return;

    int clampedLane = CampusClampLane(lane);
    float xPos = CampusGetLaneX(campus, clampedLane);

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

static void DrawGroundShadowDisc(float x, float z, float radius) {
    DrawCylinder((Vector3){ x, 0.015f, z }, radius, radius, 0.01f, 14, (Color){ 28, 36, 42, 72 });
}

static void DrawCampusObstacleAtViewZ(const CampusObstacle *obs, float viewZ) {
    if (!obs || !obs->active) return;

    Vector3 pos = { obs->x, obs->y, viewZ };
    Vector3 size = { obs->halfExtents.x * 2.0f, obs->halfExtents.y * 2.0f, obs->halfExtents.z * 2.0f };
    Color outline = (Color){ 44, 38, 34, 150 };

    DrawGroundShadowDisc(obs->x, viewZ, fmaxf(obs->halfExtents.x, obs->halfExtents.z) * 0.95f);

    switch (obs->kind) {
        case OBSTACLE_CONSTRUCTION_BARRIER: {
            float postBottomY = -0.05f;
            float postH = (obs->y + obs->halfExtents.y) - postBottomY;

            DrawCube((Vector3){ obs->x - obs->halfExtents.x * 0.82f, postBottomY + postH * 0.5f, viewZ },
                     0.20f, postH, 0.20f, obs->accentColor);
            DrawCube((Vector3){ obs->x + obs->halfExtents.x * 0.82f, postBottomY + postH * 0.5f, viewZ },
                     0.20f, postH, 0.20f, obs->accentColor);

            DrawCube(pos, size.x, size.y, size.z, obs->mainColor);
            DrawCubeWires(pos, size.x, size.y, size.z, outline);
            DrawCube((Vector3){ obs->x, obs->y, viewZ + obs->halfExtents.z + 0.02f },
                     size.x * 0.86f, size.y * 0.34f, 0.06f, obs->accentColor);
            break;
        }
        case OBSTACLE_TRAFFIC_CONE:
            DrawCylinder((Vector3){ obs->x, -0.04f, viewZ }, 0.10f, obs->halfExtents.x, size.y + 0.04f, 12,
                         obs->mainColor);
            DrawCube((Vector3){ obs->x, obs->y * 0.9f, viewZ },
                     size.x * 0.76f, 0.18f, size.z * 0.76f, obs->accentColor);
            break;
        case OBSTACLE_BICYCLE:
            DrawCube(pos, size.x, size.y * 0.65f, size.z, obs->mainColor);
            DrawCubeWires(pos, size.x, size.y * 0.65f, size.z, outline);
            DrawCube((Vector3){ obs->x, obs->y + size.y * 0.35f, viewZ + size.z * 0.3f },
                     size.x * 1.15f, 0.16f, 0.22f, obs->accentColor);
            break;
        case OBSTACLE_BOOK_STACK:
        case OBSTACLE_CARDBOARD_BOX:
        case OBSTACLE_SPORTS_GEAR:
        default:
            DrawCube(pos, size.x, size.y, size.z, obs->mainColor);
            DrawCubeWires(pos, size.x, size.y, size.z, outline);
            DrawCube((Vector3){ obs->x, obs->y + obs->halfExtents.y * 0.25f, viewZ },
                     size.x * 1.04f, 0.14f, size.z * 1.04f, obs->accentColor);
            break;
    }
}

static void DrawIllustrationSkyBackdrop(float distance) {
    int w = GetScreenWidth();
    int h = GetScreenHeight();

    DrawRectangleGradientV(0, 0, w, (int)((float)h * 0.72f),
                           (Color){ 72, 168, 242, 255 },
                           (Color){ 204, 238, 253, 255 });

    float cloudScroll = fmodf(distance * 2.0f, 960.0f);
    for (int i = 0; i < 7; i++) {
        float cx = fmodf((float)i * 230.0f - cloudScroll + 1600.0f, (float)w + 260.0f) - 130.0f;
        float cy = 58.0f + (float)(i % 3) * 30.0f;
        Color cloudFill = (Color){ 255, 255, 255, 235 };
        Color cloudShade = (Color){ 224, 240, 250, 210 };

        DrawCircle((int)cx, (int)(cy + 3.0f), 25, cloudShade);
        DrawCircle((int)cx, (int)cy, 25, cloudFill);
        DrawCircle((int)(cx + 22.0f), (int)(cy + 4.0f), 20, cloudFill);
        DrawCircle((int)(cx - 20.0f), (int)(cy + 5.0f), 19, cloudFill);
    }

    for (int i = -5; i <= 5; i++) {
        float x = (float)i * 48.0f;
        float hFar = 16.0f + (float)(abs(i * 7 + 3) % 4) * 4.0f;
        DrawCylinder((Vector3){ x, -2.0f, -215.0f }, 4.0f, 34.0f, hFar, 10, (Color){ 134, 180, 214, 255 });
        DrawCylinder((Vector3){ x + 20.0f, -2.0f, -198.0f }, 3.0f, 26.0f, hFar * 0.7f, 10, (Color){ 98, 158, 186, 255 });
    }
}

static float WrapScrollZ(float baseZ, float scrollMod, float period) {
    float z = baseZ + scrollMod;
    while (z > 15.0f) z -= period;
    while (z < -195.0f) z += period;
    return z;
}

static void DrawRoadAndTiles(const CampusSystem *campus, float scrollMod) {
    DrawCube((Vector3){ 0.0f, -0.25f, -90.0f }, 28.0f, 0.5f, 212.0f,
             campus->style.primaryColor);

    DrawCube((Vector3){ -5.25f, 0.04f, -90.0f }, 0.35f, 0.08f, 212.0f,
             (Color){ 246, 244, 238, 255 });
    DrawCube((Vector3){ 5.25f, 0.04f, -90.0f }, 0.35f, 0.08f, 212.0f,
             (Color){ 246, 244, 238, 255 });
    DrawCube((Vector3){ -5.62f, 0.03f, -90.0f }, 0.32f, 0.06f, 212.0f,
             (Color){ 172, 68, 56, 255 });
    DrawCube((Vector3){ 5.62f, 0.03f, -90.0f }, 0.32f, 0.06f, 212.0f,
             (Color){ 172, 68, 56, 255 });

    float linePeriod = 8.0f;
    float lineScroll = fmodf(scrollMod, linePeriod);
    for (int l = -1; l <= 1; l++) {
        float lx = CampusGetLaneX(campus, l);
        Color lineColor = (l == 0)
            ? (Color){ 248, 212, 108, 255 }
            : (Color){ 248, 250, 252, 230 };
        for (float baseZ = 12.0f; baseZ >= -192.0f; baseZ -= linePeriod) {
            float z = WrapScrollZ(baseZ, lineScroll, linePeriod);
            DrawCube((Vector3){ lx, 0.02f, z }, 0.26f, 0.04f, 3.6f, lineColor);
        }
    }

    for (int k = 0; k < 26; k++) {
        float baseZ = 12.0f - (float)k * 4.0f;
        float z = baseZ + fmodf(scrollMod, 4.0f);
        int idx = (int)llroundf(floorf((baseZ + scrollMod) / 4.0f));
        Color tileColor = (abs(idx) % 2 == 0)
            ? (Color){ 228, 218, 202, 255 }
            : (Color){ 208, 196, 178, 255 };

        DrawCube((Vector3){ -10.5f, 0.05f, z }, 4.5f, 0.1f, 3.8f, tileColor);
        DrawCube((Vector3){ 10.5f, 0.05f, z }, 4.5f, 0.1f, 3.8f, tileColor);
    }
}

static void DrawLushCanopyTree(Vector3 pos, float scale, int variant) {
    Color trunkCol = (Color){ 116, 74, 46, 255 };
    Color crownMain = (variant % 2 == 0)
        ? (Color){ 76, 168, 72, 255 }
        : (Color){ 64, 154, 68, 255 };
    Color crownHighlight = (variant % 2 == 0)
        ? (Color){ 116, 202, 86, 255 }
        : (Color){ 104, 192, 82, 255 };

    float rootDip = 0.14f * scale;
    float trunkH = 3.1f * scale + rootDip;

    DrawGroundShadowDisc(pos.x, pos.z, 1.9f * scale);
    DrawCylinder((Vector3){ pos.x, pos.y - rootDip, pos.z },
                 0.22f * scale, 0.36f * scale, trunkH, 10, trunkCol);

    Vector3 center = { pos.x, pos.y + 3.9f * scale, pos.z };
    DrawSphere(center, 1.85f * scale, crownMain);
    DrawSphere((Vector3){ center.x + 0.8f * scale, center.y - 0.25f * scale, center.z + 0.45f * scale },
               1.30f * scale, crownHighlight);
    DrawSphere((Vector3){ center.x - 0.75f * scale, center.y - 0.15f * scale, center.z - 0.35f * scale },
               1.20f * scale, crownHighlight);
}

static void DrawTreesGrassAndFlowerBeds(float scrollMod) {
    DrawCube((Vector3){ -34.5f, 0.0f, -90.0f }, 44.0f, 0.16f, 220.0f,
             (Color){ 102, 184, 86, 255 });
    DrawCube((Vector3){ 34.5f, 0.0f, -90.0f }, 44.0f, 0.16f, 220.0f,
             (Color){ 102, 184, 86, 255 });

    float period = 14.0f;
    float s = fmodf(scrollMod, period);

    for (int k = 0; k < 15; k++) {
        float baseZ = 8.0f - (float)k * period;
        float z = baseZ + s;
        int seed = (int)llroundf((float)k + floorf(scrollMod / period));
        float sides[2] = { -15.5f, 15.5f };

        for (int sIdx = 0; sIdx < 2; sIdx++) {
            float x = sides[sIdx];

            DrawCube((Vector3){ x * 1.18f, 0.04f, z }, 6.4f, 0.16f, period + 0.4f,
                     (Color){ 112, 192, 92, 255 });

            Color flowerColor = ((seed + sIdx) % 2 == 0)
                ? (Color){ 244, 92, 104, 255 }
                : (Color){ 252, 206, 62, 255 };
            Vector3 bedPos = { x * 1.04f, 0.24f, z + 3.0f };
            DrawCube(bedPos, 2.3f, 0.36f, 2.5f, (Color){ 232, 224, 210, 255 });
            DrawCube((Vector3){ bedPos.x, bedPos.y + 0.22f, bedPos.z }, 1.95f, 0.22f, 2.15f, flowerColor);

            float scale = 0.95f + (float)(abs(seed * 5 + sIdx) % 3) * 0.12f;
            DrawLushCanopyTree((Vector3){ x * 1.24f, 0.08f, z - 2.0f }, scale, seed + sIdx);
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

    Color pedestalStone = (Color){ 194, 184, 170, 255 };
    Color plaqueRed = (Color){ 134, 46, 40, 255 };
    Color goldText = (Color){ 244, 204, 96, 255 };
    Color bronzeBody = (Color){ 104, 56, 44, 255 };
    Color bronzeDark = (Color){ 76, 38, 30, 255 };
    Color santaRed = (Color){ 214, 38, 46, 255 };
    Color santaWhite = (Color){ 248, 248, 248, 255 };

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

static void DrawCampusGate(const CampusSystem *campus, float zPos) {
    (void)campus;
    Color gateBrick = (Color){ 168, 72, 56, 255 };
    Color stoneBase = (Color){ 198, 202, 206, 255 };
    Color stoneCrest = (Color){ 224, 226, 228, 255 };
    Color beamColor = (Color){ 214, 206, 194, 255 };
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
    DrawCube((Vector3){ 0.45f, 9.9f, zPos }, 0.85f, 0.52f, 0.06f, (Color){ 214, 42, 42, 255 });

    DrawTexturedSignQuad(gTexNtnuGateSign,
                         (Vector3){ 0.0f, 6.45f, zPos + 1.12f },
                         7.4f, 1.25f);
}

static void DrawAdminBuilding(const CampusSystem *campus, float zPos) {
    (void)campus;
    float cx = -17.5f;
    float w = 13.5f;
    float h = 14.5f;
    float d = 23.0f;
    float faceX = cx + w * 0.5f;

    Color brickMain = (Color){ 162, 66, 54, 255 };
    Color brickDark = (Color){ 122, 44, 36, 255 };
    Color brickLight = (Color){ 188, 86, 68, 255 };
    Color trimStone = (Color){ 224, 218, 208, 255 };
    Color trimShadow = (Color){ 176, 170, 162, 255 };
    Color windowPane = (Color){ 198, 218, 232, 255 };
    Color archVoid = (Color){ 48, 42, 40, 255 };
    Color poolWater = (Color){ 108, 138, 152, 235 };
    Color hedgeYellowGreen = (Color){ 178, 198, 72, 255 };
    Color shrubGreen = (Color){ 78, 148, 66, 255 };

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
    float cx = 13.5f;
    float w = 11.4f;
    float h = 11.2f;
    float d = 14.8f;

    Color hallBrick = (Color){ 152, 58, 48, 255 };
    Color darkStone = (Color){ 88, 92, 100, 255 };
    Color warmWindow = (Color){ 184, 124, 92, 255 };
    Color archTrim = (Color){ 216, 210, 202, 255 };

    DrawCube((Vector3){ cx, h * 0.5f, zPos }, w, h, d, hallBrick);
    DrawCubeWires((Vector3){ cx, h * 0.5f, zPos }, w, h, d, (Color){ 72, 32, 28, 120 });
    DrawCylinder((Vector3){ cx, h + 1.6f, zPos }, 0.1f, 4.6f, 3.2f, 3, hallBrick);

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
    float cx = -13.5f;
    float w = 8.5f;
    float h = 9.6f;
    float d = 14.0f;
    float faceX = cx + w * 0.5f + 0.05f;

    Color brickTone = (Color){ 176, 76, 60, 255 };
    Color brickDark = (Color){ 132, 50, 40, 255 };
    Color brickLight = (Color){ 198, 94, 74, 255 };
    Color glass = (Color){ 132, 192, 230, 255 };
    Color stoneTrim = (Color){ 232, 224, 210, 255 };
    Color frame = campus->style.primaryColor;

    DrawCube((Vector3){ cx, h * 0.5f, zPos }, w, h, d, brickTone);
    DrawCubeWires((Vector3){ cx, h * 0.5f, zPos }, w, h, d, (Color){ 82, 40, 32, 125 });
    DrawCube((Vector3){ cx, h + 0.22f, zPos }, w + 0.6f, 0.44f, d + 0.6f, brickDark);
    DrawCube((Vector3){ cx, h + 0.68f, zPos }, w + 0.95f, 0.52f, d + 0.95f, campus->style.roofColor);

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
    DrawCube((Vector3){ 13.5f, 4.5f, zPos }, 9.0f, 9.0f, 13.0f, campus->style.primaryColor);
    DrawCubeWires((Vector3){ 13.5f, 4.5f, zPos }, 9.0f, 9.0f, 13.0f, (Color){ 88, 68, 56, 120 });
    DrawCube((Vector3){ 13.5f, 4.5f, zPos + 6.6f }, 7.0f, 6.4f, 0.4f,
             (Color){ 152, 210, 240, 225 });
    DrawCube((Vector3){ 13.5f, 9.5f, zPos }, 9.8f, 0.9f, 13.8f, campus->style.accentColor);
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
    DrawCube((Vector3){ 14.5f, 0.12f, zPos }, 10.5f, 0.24f, 24.0f,
             (Color){ 210, 86, 62, 255 });
    DrawCube((Vector3){ 14.5f, 0.20f, zPos }, 6.2f, 0.24f, 16.0f,
             (Color){ 96, 178, 80, 255 });
}

static void DrawMainLibrary(const CampusSystem *campus, float zPos) {
    float cx = -14.0f;
    float w = 10.0f;
    float h = 16.0f;
    float d = 15.0f;
    Color glass = (Color){ 92, 160, 212, 255 };
    Color trim = (Color){ 240, 234, 222, 255 };

    DrawCube((Vector3){ cx, h * 0.5f, zPos }, w, h, d, campus->style.primaryColor);
    DrawCubeWires((Vector3){ cx, h * 0.5f, zPos }, w, h, d, (Color){ 84, 68, 56, 120 });
    DrawCube((Vector3){ cx - 1.2f, 3.0f, zPos }, w + 1.6f, 6.0f, d + 1.2f, trim);
    DrawCube((Vector3){ cx, h + 1.0f, zPos }, w - 1.8f, 2.0f, d - 2.5f, campus->style.accentColor);
    DrawCube((Vector3){ cx, h + 2.6f, zPos }, w - 1.0f, 1.2f, d - 1.7f, campus->style.roofColor);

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

    EnsureCampusSignTextures();
    DrawIllustrationSkyBackdrop(d);

    DrawRoadAndTiles(campus, scrollMod);
    DrawSunlightAvenue(scrollMod);
    DrawTreesGrassAndFlowerBeds(scrollMod);
    DrawStreetLampsAndBenches(scrollMod);

    for (int slot = 0; slot < 4; slot++) {
        float zFront = 12.0f - (float)slot * segLen + scrollMod;
        int landmarkIdx = baseCycle + slot;
        CampusLandmarkType lm = (CampusLandmarkType)(abs(landmarkIdx) % CAMPUS_LANDMARK_COUNT);

        switch (lm) {
            case CAMPUS_LANDMARK_GATE:
                DrawCampusGate(campus, zFront - 12.0f);
                DrawPuBuilding(campus, zFront - 30.0f);
                break;
            case CAMPUS_LANDMARK_ADMIN_HALL:
                DrawAdminBuilding(campus, zFront - 18.0f);
                DrawWenhuiHall(campus, zFront - 32.0f);
                break;
            case CAMPUS_LANDMARK_AUDITORIUM:
                DrawAuditorium(campus, zFront - 20.0f);
                break;
            case CAMPUS_LANDMARK_PU_BUILDING:
                DrawPuBuilding(campus, zFront - 16.0f);
                DrawTrackField(zFront - 32.0f);
                break;
            case CAMPUS_LANDMARK_WENHUI_HALL:
                DrawWenhuiHall(campus, zFront - 18.0f);
                DrawAdminBuilding(campus, zFront - 34.0f);
                break;
            case CAMPUS_LANDMARK_SUNLIGHT_AVENUE:
                DrawCampusGate(campus, zFront - 24.0f);
                break;
            case CAMPUS_LANDMARK_TRACK_FIELD:
                DrawTrackField(zFront - 24.0f);
                if (abs(landmarkIdx) % 3 == 0) {
                    float statueX = ((abs(landmarkIdx) / 3) % 2 == 0) ? 13.8f : -13.8f;
                    DrawConfuciusStatueAt(campus, statueX, zFront - 8.0f);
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
        DrawCampusObstacleAtViewZ(obs, viewZ);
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
    (void)campus;
    (void)position;
    return 0.0f;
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
