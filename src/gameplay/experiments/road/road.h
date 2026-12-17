#ifndef GP_ROAD_H
#define GP_ROAD_H
#include "../../render/renderer.h"
enum { WIDTH=1280, HEIGHT=720 };
void RoadDraw(float clock,int lane,bool mixed,bool effects);
void RoadLive(void);
void RoadTests(const char *mode);
void Check(bool ok,const char *message);
#endif
