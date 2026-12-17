#ifndef GAMEPLAY_QUALITY_H
#define GAMEPLAY_QUALITY_H
#include <stdbool.h>
#include <math.h>

typedef enum { LOW, MEDIUM, HIGH, ULTRA, LEVELS } Quality;
typedef struct {
    const char *name;
    int scale, bloomLayers, bands, stars, rays;
} Preset;

static const Preset presets[LEVELS]={
    {"Low",    1,0,0,  0, 0},
    {"Medium", 1,1,1, 26,22},
    {"High",   1,2,3, 64,48},
    {"Ultra",  2,3,5,115,85}
};

// 自動模式只在初始校準時升檔。執行中若連續兩個一秒視窗超出預算才降一級。
typedef struct {
    double window, cooldown;
    int frames, slow, misses;
} Governor;

static inline bool overload(Governor *g,double dt)
{
    if(dt<=0 || !isfinite(dt)) return false;
    if(g->cooldown>0){
        g->cooldown-=dt;
        return false;
    }
    // 單次視窗拖曳、切回程式等長停頓不應直接決定畫質。
    g->window+=fmin(dt,.10);
    g->frames++;
    if(dt>.020) g->misses++;
    if(g->window<1) return false;
    bool late=g->window*58>g->frames || g->misses*5>g->frames;
    g->slow=late?g->slow+1:0;
    g->window=0;
    g->frames=g->misses=0;
    if(g->slow<2) return false;
    *g=(Governor){.cooldown=5};
    return true;
}
#endif
