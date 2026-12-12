#include "gameplay.h"

void UpdateGameplay(Game *game, float dt)
{
    // TODO：取得角色與場景物件的碰撞盒，處理碰撞、計分與道具。
    (void)game;
    (void)dt;
}

bool GameplayOverlaps(BoundingBox playerBox, BoundingBox objectBox)
{
    return CheckCollisionBoxes(playerBox, objectBox);
}
