#include "campus.h"
#include <math.h>

void DrawCampus(float distance)
{
    const Color grass = {126, 193, 112, 255};
    const Color pavement = {206, 172, 136, 255};
    const float roadWidth = LANE_COUNT * LANE_WIDTH;
    const float spacing = 5.0f;
    float offset = fmodf(distance, spacing);

    // 草地略低於路面，避免兩個平面重疊閃爍。
    DrawPlane((Vector3){0, -0.02f, -40}, (Vector2){100, 100}, grass);
    DrawPlane((Vector3){0, 0, -40}, (Vector2){roadWidth, 100}, pavement);

    // 角色固定在 Z = 0，標線往 +Z 移動，呈現向前跑的效果。
    for (int lane = 0; lane < LANE_COUNT - 1; lane++) {
        float x = LaneX(lane) + LANE_WIDTH / 2.0f;
        for (float z = -90.0f + offset; z < 10.0f; z += spacing) {
            DrawPlane((Vector3){x, 0.01f, z}, (Vector2){0.12f, 2.5f}, RAYWHITE);
        }
    }
}
