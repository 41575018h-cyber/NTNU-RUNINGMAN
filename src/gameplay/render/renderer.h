#ifndef GAMEPLAY_RENDERER_H
#define GAMEPLAY_RENDERER_H
#include "frame.h"
#include "quality.h"

// 單一視窗、單一繪製執行緒。所有資源在 CloseWindow 前釋放。
bool GPInit(int width,int height,Quality requested);
bool GPSetQuality(Quality requested);
Quality GPQuality(void);
void GPAutoCalibrate(void (*drawSample)(float));
void GPAutoStep(float dt,bool running);
void GPBegin(Color background);
void GPDraw(const GPFrame *frame,Camera3D camera);
void GPEnd(void);
void GPShutdown(void);
#endif
