#ifndef NTNU_GAMEPLAY_H
#define NTNU_GAMEPLAY_H

#include "core/game.h"

// 對應 UIStats，最高分與新紀錄在遊戲結束時結算。
typedef struct {
    int score;
    int coins;
    int best;
    bool newRecord;
} GameplayStats;

void InitGameplay(void);
// 開新局時保留最高分；距離歸零與切換遊戲狀態由主程式負責。
void ResetGameplay(Game *game);
// 舊入口：輸入無效或非跑酷狀態時中斷金幣移動歷史，不推進玩法。
void UpdateGameplay(Game *game, float dt);
// 在 BeginMode3D() 與 EndMode3D() 之間呼叫，只繪製目前有效的金幣。
void DrawGameplay(const Game *game);
void GameplayGameOver(Game *game);
GameplayStats GetGameplayStats(void);
bool GameplayOverlaps(BoundingBox playerBox, BoundingBox objectBox);
// 角色盒使用世界座標，障礙物盒的 Z 使用里程，distance 須與場景繪圖一致。
bool GameplayHitsObstacle(BoundingBox playerBox, BoundingBox obstacleBox, float distance);

// 玩家世界碰撞盒的六個邊界及里程在兩幀間線性變化，物件盒固定於里程座標。
// 接觸邊界也算命中。hitTime 可傳 NULL；命中才寫入首次接觸比例 [0, 1]。
// 未命中、數值非有限或碰撞盒上下界顛倒時回傳 false，不改寫 hitTime。
bool GameplaySweepHit(BoundingBox previousPlayerBox, float previousDistance,
                      BoundingBox currentPlayerBox, float currentDistance,
                      BoundingBox objectBox, float *hitTime);

// 僅在明確呼叫時更新。玩家盒用世界座標，障礙物盒的 Z 用里程。
// knownThrough 是從目前位置起已完整查明的最遠絕對里程（含跨界障礙物）。
// NULL、0 表示該段確定無障礙物；範圍未知時傳 game->distance，僅處理既有金幣。
// 每個遊戲幀呼叫一次。首幀、里程倒退或單次前進超過 12 公尺時僅檢查當前位置。
// 本函式或 UpdateGameplay 收到無效輸入或暫停狀態後，下次有效更新視為首幀。
void GameplayUpdateCoins(const Game *game, BoundingBox playerBox,
                         const BoundingBox *obstacles, int obstacleCount, float knownThrough);

// B-3 待組長確認：以下介面與死亡時修正 game->distance 的契約。
// 同一模擬步驟更新前後的玩家世界盒與絕對里程。暫停恢復、重開須重新取起點。
// 無起點或傳送時設 hasPrevious=false；此時及里程倒退時只檢查終點 (t=1)。
typedef struct {
    bool hasPrevious;
    BoundingBox previousPlayerBox;
    float previousDistance;
    BoundingBox currentPlayerBox;
    float currentDistance;
} GameplayMotion;

typedef struct {
    bool valid;  // false 表示輸入錯誤，不能解讀成安全
    bool hit;
    int obstacleIndex;  // 僅對本次輸入陣列有效，未命中為 -1
    float hitTime;  // 僅供回報；不同內部時間可能捨入為相同值
    float hitDistance;
} GameplayObstacleHit;

typedef struct {
    bool processed;
    bool gameOverTriggered;
    int coinsCollected;
    GameplayObstacleHit obstacle;
} GameplayFrameResult;

// 純查詢：只判斷給定的里程盒，不保證場景完整。內部以 double 排序；
// 只有時間完全相等時才取最小障礙物索引，金幣與障礙物同時則死亡優先。
GameplayObstacleHit GameplayFindFirstObstacleHit(const GameplayMotion *motion,
                                               const BoundingBox *obstacles, int obstacleCount);

// 正式入口每步只呼叫一次，取代 UpdateGameplay 和 GameplayUpdateCoins。
// main 已推進 game->distance 至 currentDistance。dt、里程須有限且非負。
// 快照須含整段玩家掃過範圍（含起點後緣、跨界及待回收障礙物）至 knownThrough
// 的所有盒；NULL、0 僅代表確定無障礙。未知傳 NAN；已知上界不足以涵蓋
// 玩家前緣時拒絕處理。processed=false 時 Game、玩法及舊入口歷史均不變，
// 呼叫端不得提交本步移動。暫停恢復時須重新取得起點。
// 有連續起點時兩種事件共用完整區間，不設 12 公尺限制。只收集嚴格早於死亡
// 的既有金幣；命中時修正里程、結算且只回報一次。分數與金幣數上限為 INT_MAX。
GameplayFrameResult GameplayProcessFrame(Game *game, float dt, const GameplayMotion *motion,
                                         const BoundingBox *obstacles, int obstacleCount,
                                         float knownThrough);

#endif
