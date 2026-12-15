#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>

#include "campus.h"
#include "core/game.h"
#include "rlgl.h"

static CampusSystem gCampusState;
static bool gCampusInitialized = false;

static bool gGateSignTextureLoaded = false;
static Texture2D gTexNtnuGateSign = { 0 };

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

static void EnsureGateSignTexture(void) {
    if (gGateSignTextureLoaded) return;
    if (!IsWindowReady()) return;

    gTexNtnuGateSign = CreateNtnuBannerTexture(
        768, 160,
        (Color){ 152, 34, 34, 255 },
        (Color){ 242, 224, 172, 255 },
        (Color){ 255, 252, 240, 255 }
    );

    gGateSignTextureLoaded = true;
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
            obs->mainColor = (Color){ 64, 118, 186, 255 };
            obs->accentColor = (Color){ 238, 224, 176, 255 };
            break;

        case OBSTACLE_CARDDBOARD_BOX:
            obs->action = OBSTACLE_ACTION_JUMP;
            obs->halfExtents = (Vector3){ 0.70f, 0.60f, 0.70f };
            obs->y = obs->halfExtents.y;
            obs->mainColor = (Color){ 184, 134, 82, 255 };
            obs->accentColor = (Color){ 142, 98, 54, 255 };
            break;

        case OBSTACLE_TRAFFIC_CONE:
            obs->action = OBSTACLE_ACTION_JUMP;
            obs->halfExtents = (Vector3){ 0.45f, 0.65f, 0.45f };
            obs->y = obs->halfExtents.y;
            obs->mainColor = (Color){ 242, 108, 36, 255 };
            obs->accentColor = (Color){ 245, 245, 245, 255 };
            break;

        case OBSTACLE_CONSTRUCTION_BARRIER:
            obs->action = OBSTACLE_ACTION_SLIDE;
            obs->halfExtents = (Vector3){ 1.05f, 0.45f, 0.65f };
            obs->y = 1.65f;
            obs->mainColor = (Color){ 244, 196, 48, 255 };
            obs->accentColor = (Color){ 42, 46, 52, 255 };
            break;

        case OBSTACLE_BICYCLE:
            obs->action = OBSTACLE_ACTION_JUMP;
            obs->halfExtents = (Vector3){ 0.55f, 0.75f, 1.10f };
            obs->y = obs->halfExtents.y;
            obs->mainColor = (Color){ 72, 152, 118, 255 };
            obs->accentColor = (Color){ 52, 58, 66, 255 };
            break;

        case OBSTACLE_SPORTS_GEAR:
        default:
            obs->action = OBSTACLE_ACTION_JUMP;
            obs->halfExtents = (Vector3){ 0.85f, 0.65f, 0.55f };
            obs->y = obs->halfExtents.y;
            obs->mainColor = (Color){ 198, 64, 72, 255 };
            obs->accentColor = (Color){ 240, 240, 240, 255 };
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

static void DrawCampusObstacleAtViewZ(const CampusObstacle *obs, float viewZ) {
    if (!obs || !obs->active) return;

    Vector3 pos = { obs->x, obs->y, viewZ };
    Vector3 size = { obs->halfExtents.x * 2.0f, obs->halfExtents.y * 2.0f, obs->halfExtents.z * 2.0f };

    switch (obs->kind) {
        case OBSTACLE_CONSTRUCTION_BARRIER: {
            float legH = obs->y - obs->halfExtents.y;
            if (legH < 0.1f) legH = 0.1f;
            DrawCube((Vector3){ obs->x - obs->halfExtents.x * 0.78f, legH * 0.5f, viewZ },
                     0.20f, legH, 0.20f, obs->accentColor);
            DrawCube((Vector3){ obs->x + obs->halfExtents.x * 0.78f, legH * 0.5f, viewZ },
                     0.20f, legH, 0.20f, obs->accentColor);
            DrawCube(pos, size.x, size.y, size.z, obs->mainColor);
            DrawCube((Vector3){ obs->x, obs->y, viewZ + obs->halfExtents.z + 0.02f },
                     size.x * 0.85f, size.y * 0.4f, 0.06f, obs->accentColor);
            break;
        }
        case OBSTACLE_TRAFFIC_CONE:
            DrawCylinder((Vector3){ obs->x, 0.0f, viewZ }, 0.10f, obs->halfExtents.x, size.y, 8,
                         obs->mainColor);
            DrawCube((Vector3){ obs->x, obs->y * 0.9f, viewZ },
                     size.x * 0.75f, 0.16f, size.z * 0.75f, obs->accentColor);
            break;
        case OBSTACLE_BICYCLE:
            DrawCube(pos, size.x, size.y * 0.65f, size.z, obs->mainColor);
            DrawCube((Vector3){ obs->x, obs->y + size.y * 0.35f, viewZ + size.z * 0.3f },
                     size.x * 1.15f, 0.16f, 0.22f, obs->accentColor);
            break;
        case OBSTACLE_BOOK_STACK:
        case OBSTACLE_CARDDBOARD_BOX:
        case OBSTACLE_SPORTS_GEAR:
        default:
            DrawCube(pos, size.x, size.y, size.z, obs->mainColor);
            DrawCube((Vector3){ obs->x, obs->y + obs->halfExtents.y * 0.25f, viewZ },
                     size.x * 1.04f, 0.14f, size.z * 1.04f, obs->accentColor);
            break;
    }
}

static void DrawCampusSkyAndHorizon(void) {
    ClearBackground((Color){ 152, 206, 244, 255 });

    Color mountainFar = (Color){ 112, 152, 186, 255 };
    Color mountainNear = (Color){ 82, 128, 162, 255 };

    for (int i = -5; i <= 5; i++) {
        float x = (float)i * 42.0f;
        float h = 24.0f + (float)(abs(i * 7 + 3) % 5) * 6.0f;
        DrawCube((Vector3){ x, h * 0.5f - 4.0f, -210.0f }, 48.0f, h, 18.0f, mountainFar);
        DrawCube((Vector3){ x + 14.0f, h * 0.35f - 4.0f, -195.0f }, 36.0f, h * 0.7f, 14.0f, mountainNear);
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

    float linePeriod = 8.0f;
    float lineScroll = fmodf(scrollMod, linePeriod);
    for (int l = -1; l <= 1; l++) {
        float lx = CampusGetLaneX(campus, l);
        Color lineColor = (l == 0)
            ? (Color){ 245, 214, 120, 255 }
            : (Color){ 235, 240, 245, 220 };
        for (float baseZ = 12.0f; baseZ >= -192.0f; baseZ -= linePeriod) {
            float z = WrapScrollZ(baseZ, lineScroll, linePeriod);
            DrawCube((Vector3){ lx, 0.02f, z }, 0.28f, 0.04f, 3.6f, lineColor);
        }
    }

    for (int k = 0; k < 26; k++) {
        float baseZ = 12.0f - (float)k * 4.0f;
        float z = baseZ + fmodf(scrollMod, 4.0f);
        int idx = (int)llroundf(floorf((baseZ + scrollMod) / 4.0f));
        Color tileColor = (abs(idx) % 2 == 0)
            ? (Color){ 216, 206, 192, 255 }
            : (Color){ 196, 184, 168, 255 };

        DrawCube((Vector3){ -10.5f, 0.05f, z }, 4.5f, 0.1f, 3.8f, tileColor);
        DrawCube((Vector3){ 10.5f, 0.05f, z }, 4.5f, 0.1f, 3.8f, tileColor);
    }
}

static void DrawTreesGrassAndFlowerBeds(float scrollMod) {
    float period = 14.0f;
    float s = fmodf(scrollMod, period);

    for (int k = 0; k < 15; k++) {
        float baseZ = 8.0f - (float)k * period;
        float z = baseZ + s;
        int seed = (int)llroundf((float)k + floorf(scrollMod / period));
        float sides[2] = { -15.5f, 15.5f };

        for (int sIdx = 0; sIdx < 2; sIdx++) {
            float x = sides[sIdx];
            DrawCube((Vector3){ x * 1.18f, 0.0f, z }, 5.2f, 0.12f, period - 0.6f,
                     (Color){ 96, 168, 86, 255 });

            Color flowerColor = ((seed + sIdx) % 2 == 0)
                ? (Color){ 235, 92, 108, 255 }
                : (Color){ 248, 196, 68, 255 };
            DrawCube((Vector3){ x * 1.05f, 0.22f, z + 3.0f }, 2.2f, 0.35f, 2.4f, flowerColor);

            float trunkHeight = 3.2f;
            float crownHeight = 4.2f + (float)(abs(seed * 3 + sIdx) % 3) * 0.5f;
            DrawCylinder((Vector3){ x * 1.25f, 0.0f, z - 2.0f }, 0.35f, 0.45f, trunkHeight, 6,
                         (Color){ 116, 78, 52, 255 });
            DrawCylinder((Vector3){ x * 1.25f, trunkHeight, z - 2.0f }, 0.2f, 2.4f, crownHeight, 6,
                         (Color){ 58, 138, 68, 255 });
        }
    }
}

static void DrawStreetLampsAndBenches(float scrollMod) {
    float period = 18.0f;
    float s = fmodf(scrollMod, period);

    for (int k = 0; k < 12; k++) {
        float baseZ = 4.0f - (float)k * period;
        float z = baseZ + s;

        DrawCylinder((Vector3){ 8.4f, 0.0f, z }, 0.12f, 0.16f, 5.2f, 6,
                     (Color){ 56, 64, 74, 255 });
        DrawCube((Vector3){ 8.4f, 5.35f, z }, 0.65f, 0.55f, 0.65f,
                 (Color){ 255, 236, 168, 255 });

        DrawCube((Vector3){ -8.4f, 0.55f, z + 2.5f }, 1.1f, 0.16f, 2.6f,
                 (Color){ 148, 98, 58, 255 });
        DrawCube((Vector3){ -8.4f, 0.28f, z + 1.5f }, 1.0f, 0.56f, 0.2f,
                 (Color){ 56, 64, 74, 255 });
        DrawCube((Vector3){ -8.4f, 0.28f, z + 3.5f }, 1.0f, 0.56f, 0.2f,
                 (Color){ 56, 64, 74, 255 });
    }
}

static void DrawCampusGate(const CampusSystem *campus, float zPos) {
    DrawCube((Vector3){ -5.8f, 3.3f, zPos }, 1.8f, 6.6f, 2.0f, campus->style.primaryColor);
    DrawCube((Vector3){ 5.8f, 3.3f, zPos }, 1.8f, 6.6f, 2.0f, campus->style.primaryColor);
    DrawCube((Vector3){ -8.8f, 2.5f, zPos }, 1.4f, 5.0f, 1.6f, campus->style.primaryColor);
    DrawCube((Vector3){ 8.8f, 2.5f, zPos }, 1.4f, 5.0f, 1.6f, campus->style.primaryColor);

    DrawCube((Vector3){ 0.0f, 6.45f, zPos }, 13.6f, 1.7f, 2.2f, campus->style.accentColor);
    DrawCube((Vector3){ 0.0f, 7.50f, zPos }, 14.2f, 0.5f, 2.6f, campus->style.roofColor);

    DrawTexturedSignQuad(gTexNtnuGateSign,
                         (Vector3){ 0.0f, 6.45f, zPos + 1.18f },
                         7.6f, 1.35f);
}

static void DrawAdminBuilding(const CampusSystem *campus, float zPos) {
    (void)campus;
    float cx = -13.5f;
    float w = 10.5f;
    float h = 11.4f;
    float d = 15.0f;

    Color redBrick = (Color){ 152, 66, 56, 255 };
    Color stoneTrim = (Color){ 214, 206, 196, 255 };
    Color glass = (Color){ 198, 218, 232, 255 };
    Color poolWater = (Color){ 116, 152, 168, 230 };
    Color hedgeGreen = (Color){ 156, 186, 78, 255 };

    DrawCube((Vector3){ cx, h * 0.5f, zPos }, w, h, d, redBrick);
    DrawCube((Vector3){ cx, h + 0.35f, zPos }, w + 0.4f, 0.7f, d + 0.4f, stoneTrim);

    float faceX = cx + w * 0.5f + 0.04f;
    for (int s = -2; s <= 2; s++) {
        float pz = zPos + (float)s * 2.6f;
        DrawCube((Vector3){ faceX, h * 0.5f, pz }, 0.24f, h, 0.42f, stoneTrim);
    }
    for (int floor = 0; floor < 3; floor++) {
        float wy = 2.1f + (float)floor * 3.1f;
        for (int i = -2; i <= 1; i++) {
            float wz = zPos + ((float)i + 0.5f) * 2.6f;
            DrawCube((Vector3){ faceX, wy, wz }, 0.16f, 1.45f, 1.65f, stoneTrim);
            DrawCube((Vector3){ faceX + 0.02f, wy, wz }, 0.18f, 1.15f, 1.25f, glass);
        }
    }

    DrawCube((Vector3){ faceX + 0.8f, 2.2f, zPos }, 1.8f, 4.4f, 4.2f, stoneTrim);
    DrawCube((Vector3){ faceX + 0.9f, 1.6f, zPos }, 1.9f, 2.8f, 2.2f, (Color){ 64, 58, 54, 255 });
    DrawCube((Vector3){ faceX + 0.7f, 6.2f, zPos }, 1.4f, 4.2f, 3.6f, redBrick);
    DrawCube((Vector3){ faceX + 0.75f, 6.2f, zPos }, 1.5f, 3.2f, 2.2f, stoneTrim);
    DrawCylinder((Vector3){ faceX + 0.7f, h + 1.3f, zPos }, 0.1f, 2.4f, 1.8f, 3, stoneTrim);

    DrawCylinder((Vector3){ cx + 4.8f, 0.04f, zPos + 4.2f }, 3.8f, 3.8f, 0.08f, 16, poolWater);
    DrawCube((Vector3){ cx + 4.8f, 0.22f, zPos + 7.6f }, 6.8f, 0.44f, 0.9f, hedgeGreen);
}

static void DrawAuditorium(const CampusSystem *campus, float zPos) {
    (void)campus;
    float cx = 13.5f;
    float w = 11.2f;
    float h = 11.2f;
    float d = 14.5f;

    Color hallBrick = (Color){ 136, 52, 46, 255 };
    Color darkStone = (Color){ 78, 82, 88, 255 };
    Color warmWindow = (Color){ 152, 92, 68, 255 };
    Color archTrim = (Color){ 122, 120, 118, 255 };

    DrawCube((Vector3){ cx, h * 0.5f, zPos }, w, h, d, hallBrick);
    DrawCylinder((Vector3){ cx, h + 1.5f, zPos }, 0.1f, 3.4f, 2.6f, 3, hallBrick);

    float faceX = cx - w * 0.5f - 0.04f;
    DrawCube((Vector3){ faceX, 4.2f, zPos - 5.2f }, 0.35f, 8.4f, 2.4f, darkStone);
    DrawCube((Vector3){ faceX, 4.2f, zPos + 5.2f }, 0.35f, 8.4f, 2.4f, darkStone);
    DrawCube((Vector3){ faceX, 5.2f, zPos - 5.2f }, 0.42f, 3.2f, 1.5f, warmWindow);
    DrawCube((Vector3){ faceX, 5.2f, zPos + 5.2f }, 0.42f, 3.2f, 1.5f, warmWindow);

    // 乾淨的三開間門廊（無多餘文字立牌）
    DrawCube((Vector3){ faceX - 0.7f, 2.2f, zPos }, 1.6f, 4.4f, 9.6f, darkStone);
    for (int k = -1; k <= 1; k++) {
        float pz = zPos + (float)k * 2.8f;
        DrawCube((Vector3){ faceX - 0.75f, 1.65f, pz }, 1.7f, 3.2f, 1.75f, (Color){ 58, 54, 52, 255 });
    }

    for (int g = -1; g <= 1; g++) {
        float gz = zPos + (float)g * 3.1f;
        DrawCube((Vector3){ faceX, 7.4f, gz }, 0.28f, 2.1f, 2.3f, archTrim);
        DrawCube((Vector3){ faceX - 0.03f, 7.2f, gz - 0.55f }, 0.30f, 1.25f, 0.75f, warmWindow);
        DrawCube((Vector3){ faceX - 0.03f, 7.2f, gz + 0.55f }, 0.30f, 1.25f, 0.75f, warmWindow);
    }
    DrawCube((Vector3){ faceX, h + 0.8f, zPos }, 0.32f, 1.6f, 1.4f, warmWindow);
}

static void DrawPuBuilding(const CampusSystem *campus, float zPos) {
    float cx = -13.5f;
    float w = 8.5f;
    float h = 9.6f;
    float d = 14.0f;
    Color brickTone = (Color){ 168, 76, 62, 255 };
    Color glass = (Color){ 72, 116, 156, 255 };
    Color frame = campus->style.primaryColor;

    DrawCube((Vector3){ cx, h * 0.5f, zPos }, w, h, d, brickTone);

    for (int floor = 1; floor <= 2; floor++) {
        DrawCube((Vector3){ cx, (float)floor * 3.2f, zPos }, w + 0.5f, 0.35f, d + 0.4f, frame);
    }
    DrawCube((Vector3){ cx, h + 0.5f, zPos }, w + 0.9f, 1.0f, d + 0.8f, campus->style.roofColor);

    float faceX = cx + w * 0.5f + 0.05f;
    for (int floor = 0; floor < 3; floor++) {
        float wy = 1.65f + (float)floor * 3.2f;
        for (int i = -2; i <= 2; i++) {
            float wz = zPos + (float)i * 2.3f;
            DrawCube((Vector3){ faceX, wy, wz }, 0.14f, 1.25f, 1.15f, frame);
            DrawCube((Vector3){ faceX + 0.02f, wy, wz }, 0.16f, 0.95f, 0.85f, glass);
        }
    }
}

static void DrawWenhuiHall(const CampusSystem *campus, float zPos) {
    DrawCube((Vector3){ 13.5f, 4.5f, zPos }, 9.0f, 9.0f, 13.0f, campus->style.primaryColor);
    DrawCube((Vector3){ 13.5f, 4.5f, zPos + 6.6f }, 7.0f, 6.4f, 0.4f,
             (Color){ 130, 188, 224, 210 });
    DrawCube((Vector3){ 13.5f, 9.5f, zPos }, 9.8f, 0.9f, 13.8f, campus->style.accentColor);
}

static void DrawSunlightAvenue(float scrollMod) {
    float period = 10.0f;
    float s = fmodf(scrollMod, period);
    for (int k = 0; k < 20; k++) {
        float z = 10.0f - (float)k * period + s;
        DrawCube((Vector3){ -6.2f, 0.06f, z }, 0.6f, 0.04f, 4.5f,
                 (Color){ 255, 242, 190, 140 });
        DrawCube((Vector3){ 6.2f, 0.06f, z + 5.0f }, 0.6f, 0.04f, 4.5f,
                 (Color){ 255, 242, 190, 140 });
    }
}

static void DrawTrackField(float zPos) {
    DrawCube((Vector3){ 14.5f, 0.12f, zPos }, 10.5f, 0.24f, 24.0f,
             (Color){ 198, 86, 66, 255 });
    DrawCube((Vector3){ 14.5f, 0.20f, zPos }, 6.2f, 0.24f, 16.0f,
             (Color){ 84, 158, 78, 255 });
}

static void DrawMainLibrary(const CampusSystem *campus, float zPos) {
    float cx = -14.0f;
    float w = 10.0f;
    float h = 16.0f;
    float d = 15.0f;
    Color glass = (Color){ 68, 122, 168, 255 };
    Color trim = (Color){ 236, 230, 218, 255 };

    DrawCube((Vector3){ cx, h * 0.5f, zPos }, w, h, d, campus->style.primaryColor);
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
    campus->scrollOffset = SanitizeDistance(currentDistance) + forwardSpeed * deltaTime;
    CampusEnsureObstaclesAhead(campus, campus->scrollOffset);
}

void DrawCampusWithSystem(const CampusSystem *campus, float distance) {
    if (!campus) return;
    float d = SanitizeDistance(distance);
    float segLen = (campus->segmentLength > 4.0f) ? campus->segmentLength : 48.0f;
    float scrollMod = fmodf(d, segLen);
    int baseCycle = (int)llroundf(floorf(d / segLen));

    EnsureGateSignTexture();
    DrawCampusSkyAndHorizon();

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
    gGateSignTextureLoaded = false;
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
