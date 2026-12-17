#ifndef GAMEPLAY_BRIDGE_H
#define GAMEPLAY_BRIDGE_H
#include "render/renderer.h"
#include "campus/campus.h"

// 適用 develop cddfcb0 的單視窗接入層。呼叫端保有 Game 與 CampusSystem。
void GPResetRun(Game *game, CampusSystem *campus, GameState state);
bool GPUpdateGame(Game *game, CampusSystem *campus, float dt);
bool GPOpenScene(Quality quality);
void GPSelect(Quality quality);
void GPAutomatic(const Game *game, const CampusSystem *campus, Camera3D camera);
void GPPrepare(const Game *game, float dt);
void GPScene(const Game *game, const CampusSystem *campus, Camera3D camera, const GPFrame *preview);
void GPCloseScene(void);
bool GPUsesAuto(void);
bool GPSceneReady(void);
#endif
