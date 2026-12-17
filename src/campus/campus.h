#ifndef CAMPUS_H
#define CAMPUS_H

#include <stdbool.h>
#include "raylib.h"

#define CAMPUS_LANE_COUNT 3
#define CAMPUS_MAX_CHUNKS 8
#define CAMPUS_MAX_OBSTACLES 80
#define CAMPUS_MAX_ELEVATED_RAMP_SEGMENTS 16

typedef enum CampusLandmarkType {
    CAMPUS_LANDMARK_GATE = 0,
    CAMPUS_LANDMARK_ADMIN_HALL = 1,
    CAMPUS_LANDMARK_AUDITORIUM = 2,
    CAMPUS_LANDMARK_PU_BUILDING = 3,
    CAMPUS_LANDMARK_WENHUI_HALL = 4,
    CAMPUS_LANDMARK_SUNLIGHT_AVENUE = 5,
    CAMPUS_LANDMARK_TRACK_FIELD = 6,
    CAMPUS_LANDMARK_MAIN_LIBRARY = 7,
    CAMPUS_LANDMARK_SILVER_HALL = 8,
    CAMPUS_LANDMARK_CLASSROOM_COMPLEX = 9,
    CAMPUS_LANDMARK_HIGH_RISE = 10,
    CAMPUS_LANDMARK_ROUND_GABLE_HALL = 11,
    CAMPUS_LANDMARK_TENNIS_COURT = 12,
    CAMPUS_LANDMARK_COUNT = 13
} CampusLandmarkType;

typedef enum CampusObstacleKind {
    OBSTACLE_BOOK_STACK = 0,
    OBSTACLE_CARDBOARD_BOX = 1,
    OBSTACLE_TRAFFIC_CONE = 2,
    OBSTACLE_CONSTRUCTION_BARRIER = 3,
    OBSTACLE_BICYCLE = 4,
    OBSTACLE_SPORTS_GEAR = 5,
    OBSTACLE_TYPE_COUNT = 6
} CampusObstacleKind;

typedef enum CampusObstacleAction {
    OBSTACLE_ACTION_JUMP = 0,
    OBSTACLE_ACTION_SLIDE = 1,
    OBSTACLE_ACTION_DODGE = 2
} CampusObstacleAction;

typedef struct CampusObstacle {
    bool active;
    int id;
    int lane;           // -1: left, 0: center, 1: right
    float x;
    float y;
    float z;
    Vector3 halfExtents;
    CampusObstacleKind kind;
    CampusObstacleAction action;
    Color mainColor;
    Color accentColor;
} CampusObstacle;

typedef struct CampusMapChunk {
    bool active;
    int chunkIndex;
    float zStart;
    float zEnd;
    CampusLandmarkType landmark;
} CampusMapChunk;

typedef struct CampusStyle {
    Vector3 position;
    Vector3 size;
    Color primaryColor;
    Color accentColor;
    Color roofColor;
} CampusStyle;

typedef struct CampusSystem {
    float segmentLength;
    int activeSegments;
    int laneCount;
    float laneSpacing;
    float scrollOffset;
    float trackWidth;
    float trackLength;
    float recycleBehindDistance;
    float viewAheadDistance;
    unsigned int rngState;
    unsigned int visualSeed;  // 每局用來變化路邊街屋、樹木與花圃的視覺種子
    int nextObstacleId;
    int obstacleCount;
    int landmarkOrder[CAMPUS_LANDMARK_COUNT];  // 每局打亂後的地標順序，13 種地標仍全部輪替
    int zoneOrder[4];                          // 每局打亂後的場景分區順序
    CampusStyle style;
    CampusMapChunk chunks[CAMPUS_MAX_CHUNKS];
    CampusObstacle obstacles[CAMPUS_MAX_OBSTACLES];
} CampusSystem;

typedef struct CampusElevatedRamp {
    bool active;
    int lane;          // -1, 0, 1（單線道斜坡）或 99（全三線道高架平台）
    float startZ;      // 斜坡起點世界 Z
    float rampEndZ;    // 爬升結束 Z（到達 deckHeight）
    float deckEndZ;    // 高架平台結束 Z
    float endZ;        // 回到地面（y = 0）的 Z
    float deckHeight;  // 高架平台高度（預設 2.4f）
} CampusElevatedRamp;

// 生命週期與更新
void InitCampus(CampusSystem *campus);
void UnloadCampus(void);
void CampusResetWorld(CampusSystem *campus, unsigned int seed);
void UpdateCampus(CampusSystem *campus, float deltaTime, float forwardSpeed);
void CampusUpdateWorld(CampusSystem *campus, float currentDistance, float forwardSpeed, float deltaTime);

// 繪製與資源釋放
void DrawCampus(float distance);
void DrawCampusWithSystem(const CampusSystem *campus, float distance);
void UnloadCampusTextures(void);

// 車道與地形高度查詢
float CampusGetLaneX(const CampusSystem *campus, int laneIndex);
int CampusClampLane(int laneIndex);
float CampusGetGroundHeight(const CampusSystem *campus, Vector3 position);
float CampusGetSurfaceHeightAt(const CampusSystem *campus, float x, float z);
const CampusElevatedRamp *CampusGetElevatedRamps(const CampusSystem *campus, int *outCount);

// 障礙物與碰撞查詢
const CampusObstacle *CampusGetObstacles(const CampusSystem *campus, int *outCount);
BoundingBox CampusGetObstacleBounds(const CampusObstacle *obs);
bool CampusCheckBoxCollision(BoundingBox playerBox, const CampusObstacle *obs, CampusObstacleAction *outAction);

#endif // CAMPUS_H
