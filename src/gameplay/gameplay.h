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
// InitWindow 後從專案根目錄分別載入一次；跨局共用，CloseWindow 前釋放。
// 學生證優先載入 GLB 與塑膠反光著色器，模型不可用時改用原始 PNG 與程式化卡片。
bool LoadStudentIdTextures(void);
void UnloadStudentIdTextures(void);
bool LoadCampusPassTextures(void);
void UnloadCampusPassTextures(void);
// 在 3D 模式內、角色繪製後畫出金幣與道具（學生證、通行證需先載入貼圖）。
// 玩家特效使用最後提交的玩家盒。獎學金在拾取時入帳，噴發金幣只供繪製，不需另傳 dt。
void DrawGameplay(const Game *game);
// 不透明場景及角色畫完後，在同一個 3D 模式內繪製有效的學生證護盾。
void DrawStudentIdShield(const Game *game, BoundingBox playerBox, Vector3 cameraPosition);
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
    bool stumbleTriggered; // 輕擦/受保護抵擋（不死亡）：呼叫端應呼叫 PlayerTriggerStumbleDanger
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

// 道具版串接契約（待隊長確認）：同一局只選一種更新入口。
#define GAMEPLAY_MAX_ITEMS 16
#define GAMEPLAY_MAX_OBSTACLES 80

typedef enum {
    ITEM_STUDENT_ID, ITEM_CREDIT_MAGNET, ITEM_ENERGY_DRINK,
    ITEM_PERFECT_EXAM, ITEM_CAMPUS_PASS, ITEM_SCHOLARSHIP, ITEM_TYPE_COUNT
} GameplayItemType;

typedef struct {
    unsigned int id;
    GameplayItemType type;
    int lane;
    float distance;  // 固定里程，拾取盒中心高度 1.1 公尺
} GameplayItem;

typedef struct {
    double remaining[ITEM_TYPE_COUNT];
    double duration[ITEM_TYPE_COUNT];
    int bonusScore;
    bool passAvailable;
    float speedMultiplier;
} GameplayItemStats;

typedef struct {
    int id;  // 局內唯一正數，不可用陣列索引代替
    BoundingBox bounds;
} GameplayObstacle;

typedef struct {
    BoundingBox previousPlayerBox;
    BoundingBox currentPlayerBox;
    double dt;  // 同一連續模擬步驟的秒數，0～1；更長的間隔由主程式拆步
} GameplayStep;

typedef struct {
    bool processed;
    bool fatalHit;
    bool stumbleTriggered; // 輕擦進入危機（不死亡）：呼叫端應呼叫 PlayerTriggerStumbleDanger
    bool passConsumed;
    int shieldBlocks;
    int fatalObstacleId;
    int coinsCollected;  // 含獎學金
    int itemsCollected;
    GameplayItemType pickups[GAMEPLAY_MAX_ITEMS];  // 依取得順序，供音效及特效使用
    double elapsed;  // 致命碰撞時只計到首次未被抵擋的接觸
} GameplayRunResult;

GameplayItemStats GetGameplayItemStats(void);
// 複製有效道具並回傳複製數量，呼叫端提供 GAMEPLAY_MAX_ITEMS 個位置。
int GetGameplayItems(GameplayItem items[GAMEPLAY_MAX_ITEMS]);

// 傳入幀初 game->distance，勿預加里程。此入口依難度、飲料分段推進，
// 成功時直接提交 Game 的里程、速度及死亡結算；不可再呼叫其他更新入口。
// 快照須涵蓋起點後緣至 knownThrough 的所有固定里程盒（含跨界及待回收者），
// 至少涵蓋 20.8 m/s 下整步的玩家前緣。未知傳 NAN；NULL、0 表示確定無障礙。
// processed=false 不改狀態。暫停不推進；恢復重取起點；換局必須 ResetGameplay。
// 跑酷中 dt=0 僅用 currentPlayerBox 判斷當下拾取與接觸，仍回收、補生及同步速度分數，
// 不掃過兩盒間路徑、不推進里程、動畫或倒數。新生成物件從下次呼叫才參與判定。
// 磁鐵取得時立即生效，到期瞬間不再吸取；直接拾取仍有效。致命碰撞優先於金幣。
// fatalHit 只回報一次，立即 GAME_OVER，清除增益並恢復該里程基礎速度；受擊動畫由主程式呈現。
GameplayRunResult GameplayProcessRun(Game *game, const GameplayStep *step,
                                     const GameplayObstacle *obstacles, int count,
                                     float knownThrough);

#endif
