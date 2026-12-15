#ifndef CAMPUS_H
#define CAMPUS_H

#include "raylib.h"
#include <stdbool.h>

#define CAMPUS_LANE_COUNT 3
#define CAMPUS_MAX_CHUNKS 6
#define CAMPUS_MAX_OBSTACLES 48

typedef enum {
    CAMPUS_LANDMARK_GATE = 0,
    CAMPUS_LANDMARK_ADMIN_HALL,
    CAMPUS_LANDMARK_AUDITORIUM,
    CAMPUS_LANDMARK_PU_BUILDING,
    CAMPUS_LANDMARK_WENHUI_HALL,
    CAMPUS_LANDMARK_SUNLIGHT_AVENUE,
    CAMPUS_LANDMARK_TRACK_FIELD,
    CAMPUS_LANDMARK_MAIN_LIBRARY,
    CAMPUS_LANDMARK_COUNT
} CampusLandmarkType;

typedef enum {
    OBSTACLE_BOOK_STACK = 0,          // 書本堆
    OBSTACLE_CARDBOARD_BOX,           // 紙箱
    OBSTACLE_TRAFFIC_CONE,            // 交通錐
    OBSTACLE_CONSTRUCTION_BARRIER,  // 跑道施工路障（可滑行閃避）
    OBSTACLE_BICYCLE,                 // 腳踏車
    OBSTACLE_SPORTS_GEAR,             // 體育用品
    OBSTACLE_TYPE_COUNT
} CampusObstacleKind;

typedef enum {
    OBSTACLE_ACTION_JUMP = 0,         // 需要跳躍通過
    OBSTACLE_ACTION_SLIDE             // 需要滑行通過（上方有橫桿/懸空物，底部可滑行）
} CampusObstacleAction;

typedef struct {
    bool active;
    int id;
    int lane;                         // -1 (左), 0 (中), 1 (右)
    float x;
    float y;
    float z;
    Vector3 halfExtents;              // 碰撞半尺寸
    CampusObstacleKind kind;
    CampusObstacleAction action;
    Color mainColor;
    Color accentColor;
} CampusObstacle;

typedef struct {
    bool active;
    int chunkIndex;
    float zStart;
    float zEnd;
    CampusLandmarkType landmark;
} CampusChunk;

typedef struct {
    Vector3 position;
    Vector3 size;
    Color primaryColor;
    Color accentColor;
    Color roofColor;
} CampusStyleConfig;

typedef struct {
    float segmentLength;
    int activeSegments;
    int laneCount;
    float laneSpacing;
    float scrollOffset;
    float trackLength;
    float trackWidth;
    float recycleBehindDistance;
    float viewAheadDistance;
    unsigned int rngState;
    int nextObstacleId;
    CampusStyleConfig style;
    CampusChunk chunks[CAMPUS_MAX_CHUNKS];
    CampusObstacle obstacles[CAMPUS_MAX_OBSTACLES];
    int obstacleCount;
} CampusSystem;

// 初始化與重置
void InitCampus(CampusSystem *campus);
void UnloadCampus(void);
void CampusResetWorld(CampusSystem *campus, unsigned int seed);

// 場景更新與繪製（相容 main.c 傳入 game.distance）
void UpdateCampus(CampusSystem *campus, float deltaTime, float forwardSpeed);
void CampusUpdateWorld(CampusSystem *campus, float currentDistance, float forwardSpeed, float deltaTime);
void DrawCampus(float distance);
void DrawCampusWithSystem(const CampusSystem *campus, float distance);

// 模組整合介面（供 player / gameplay 呼叫）
float CampusGetLaneX(const CampusSystem *campus, int laneIndex);
int CampusClampLane(int laneIndex);
float CampusGetGroundHeight(const CampusSystem *campus, Vector3 position);
const CampusObstacle *CampusGetObstacles(const CampusSystem *campus, int *outCount);
BoundingBox CampusGetObstacleBounds(const CampusObstacle *obs);
bool CampusCheckBoxCollision(BoundingBox playerBox, const CampusObstacle *obs, CampusObstacleAction *outAction);

#endif // CAMPUS_H
