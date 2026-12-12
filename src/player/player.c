#include "player.h"

void InitPlayer(Player *player)
{
    player->lane = 1;
    player->position = (Vector3){LaneX(player->lane), 0.0f, 0.0f};
    player->size = (Vector3){0.8f, 1.8f, 0.6f};
}

void UpdatePlayer(Player *player, float dt)
{
    // TODO：加入換道、跳躍、下滑與動畫。
    (void)player;
    (void)dt;
}

void DrawPlayer(const Player *player)
{
    // DrawCubeV 使用中心點，需從腳底往上移半個身高。
    Vector3 center = player->position;
    center.y += player->size.y / 2.0f;
    DrawCubeV(center, player->size, ORANGE);
    DrawCubeWiresV(center, player->size, BROWN);
}

BoundingBox PlayerBounds(const Player *player)
{
    Vector3 p = player->position;
    float halfWidth = player->size.x / 2.0f;
    float halfDepth = player->size.z / 2.0f;
    return (BoundingBox){
        {p.x - halfWidth, p.y, p.z - halfDepth},
        {p.x + halfWidth, p.y + player->size.y, p.z + halfDepth}
    };
}
