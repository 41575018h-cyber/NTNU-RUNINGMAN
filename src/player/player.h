#ifndef NTNU_PLAYER_H
#define NTNU_PLAYER_H

#include "core/game.h"

void InitPlayer(Player *player);
void UpdatePlayer(Player *player, float dt);
void DrawPlayer(const Player *player);
BoundingBox PlayerBounds(const Player *player);

#endif
