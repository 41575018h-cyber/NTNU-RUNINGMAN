#ifndef NTNU_GAMEPLAY_H
#define NTNU_GAMEPLAY_H

#include "core/game.h"

void UpdateGameplay(Game *game, float dt);
bool GameplayOverlaps(BoundingBox playerBox, BoundingBox objectBox);

#endif
