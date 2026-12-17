#ifndef GAMEPLAY_LEGACY_H
#define GAMEPLAY_LEGACY_H
#include "frame.h"
// 由舊版繪製器持有，呼叫端不得釋放回傳的借用模型。
Model GameplayCard(void);
Shader GameplayLoadShader(const char *vs,const char *fs);
void GameplayFallback(GPItem item);
void GameplayDrawLegacy(const GPFrame *frame);
void GameplayLabels(Vector3 center,bool exam,float prize);
#endif
