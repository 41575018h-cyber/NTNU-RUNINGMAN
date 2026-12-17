#ifndef NTNU_PLAYER_H
#define NTNU_PLAYER_H

#include "core/game.h"

#include <stdbool.h>

// 角色目前的動作狀態，供 UI、音效與 gameplay 模組查詢。
// 狀態轉換：RUNNING --跳躍(先約 0.05 秒微蹲蓄力)--> JUMPING（上升）--到最高點--> FALLING（下落）
//           --觸地--> LANDING（約 0.13 秒吸震下沉）--> RUNNING；
//           空中按 S／下鍵可中斷上升（Jump-Cancel）並以雙倍重力急墜接滑行；
//           RUNNING／FALLING --滑行--> SLIDING（側身滑剷）；
//           任意狀態遭碰撞 --> HIT（反應結束後依物理狀態回到上述狀態）。
typedef enum {
    PLAYER_ACTION_IDLE,     // 尚未開始／非 GAME_RUNNING／無角色
    PLAYER_ACTION_RUNNING,  // 著地奔跑
    PLAYER_ACTION_JUMPING,  // 起跳上升中（垂直速度 > 0）
    PLAYER_ACTION_FALLING,  // 空中下落中（離地且垂直速度 <= 0，含最高點）
    PLAYER_ACTION_LANDING,  // 剛落地吸震下沉緩衝中（約 0.13 秒，著地且無滑行／碰撞）
    PLAYER_ACTION_SLIDING,  // 側身滑剷中
    PLAYER_ACTION_HIT       // 碰撞反應（後仰閃爍）中，優先權最高
} PlayerAction;

// 初始化角色：置於中間跑道、地面上，並重置跳躍、滑行、動畫與碰撞反應狀態。
void InitPlayer(Player *player);

// 更新角色（僅操作與移動，不負責判斷遊戲狀態）。
// 所有移動與動畫皆以傳入的 dt（main.c 每幀的 GetFrameTime()，單位秒）更新，
// 因此結果與幀率無關：三跑道切換、跳躍重力、滑行／碰撞計時、奔跑週期
// 與換道側傾回正皆在此處理；目前由 main.c 只在 GAME_RUNNING 時呼叫本函式。
void UpdatePlayer(Player *player, float dt);

// 以 Game 取得角色並更新：僅在 GAME_RUNNING 時才接收操作輸入，
// 暫停（GAME_PAUSED）、選單或結束（GAME_OVER）時直接返回，不移動角色。
// 同時讀取 game.speed 同步奔跑動畫的速度連動（見 SetPlayerRunSpeed）。
// 給日後直接持有 Game 的呼叫者使用；Game 為 NULL 時同樣直接返回。
void UpdatePlayerInGame(Game *game, float dt);

// 設定奔跑動畫使用的遊戲速度（公尺／秒，會限制在 1～24），擺動頻率與幅度隨之連動。
// 一般由 UpdatePlayerInGame 自動依 game.speed 呼叫；若整合方直接呼叫
// UpdatePlayer，請在每幀先呼叫本函式同步速度，未呼叫時預設為 RUN_SPEED。
void SetPlayerRunSpeed(float speed);
// 讀取目前實際使用的奔跑動畫速度（供 UI 與測試查詢）。
float GetPlayerRunSpeed(void);

// 以純 C99 + raylib 基本幾何（不讀取任何外部模型檔案）建立階層骨架的師大男學生：
// 骨盆 Root -> 胸腔 Spine -> 頸／頭、肩 -> 肘 -> 手；骨盆 -> 髖 -> 膝 -> 踝，
// 每關節以 rlPushMatrix／rlPopMatrix 建立父子矩陣，膠囊與關節球保證彎曲不破洞，
// 站姿總高約 1.75 公尺、著地時腳底貼合地面高度 groundY（斜坡隨坡面起伏起落，
// 以 SetPlayerGroundHeightQuery 查詢、未設定回退 0.0f）；以成人解剖比例為基準塑形：
// 約 7.5 頭身鏈長（頭高約 0.235 公尺、骨盆直立約 0.98），肩寬 ±0.215、髖距 ±0.105；
// 穿著為極深咖啡色短髮、白色長袖T恤（藍灰領口／袖口飾邊，配色簡潔不花俏）、
// 藍色牛仔長褲與白色運動鞋（布鞋底整體灰色）；
// 全身以 3000 個幾何圖元（球／膠囊／圓柱）堆疊衣褶、車縫、鞋帶、拉鍊齒、水壺等細節，
// 關節處以過渡球與膠囊銜接避免斷層；並以幾何表現骨骼標誌與表層肌群、耳鼻軟骨與分開的手指；
// 奔跑擺幅加大、腰扭更明顯且身體前傾加深、空中僅手腳微抖（不晃動全身）、
// 跳躍頂點滯空感加強、側身滑鏟更俐落（核心物理與碰撞箱不變）；
// 背上掛黑色書包（含水壺，皆為膠囊與橢圓球堆疊），為純視覺配件、不計入碰撞深度。
// 動作切換（奔跑／跳躍／急墜／滑行／落地／起身）由全關節指數平滑銜接
// （約 0.12 秒達 95% 目標值），絕無一幀瞬移站直；保留三跑道切換（含空中換道）、
// 換道側傾、起跳蓄力／彈性拉伸／落地擠壓，以及正下方地面（Y = 0.01）
// 隨離地高度（y - groundY）與動作變形的四層柔邊接地陰影，繪於 groundY + 0.02f
// （跳高縮小變淡、滑行拉長加深、換道微幅偏移，在斜坡上亦貼地不閃爍）。
void DrawPlayer(const Player *player);

// 玩家端備援道具特效（3D，須在 BeginMode3D／EndMode3D 內呼叫）：與組員特效去重（同種只畫一次、
// 不同種可疊加）。由 main 於 GPScene 結束後另開 3D 段呼叫（GP 管線內原生透明繪製會被吞，故不在
// DrawPlayer 內畫）；直接呼叫 DrawPlayer 的舊路徑需自行在 3D 段內補呼本函式。
void PlayerDrawPowerUpEffects(const Player *player);

// ---- 地面（斜坡）高度查詢介面（由 main 接線，查不到時回退 0.0f）----
// 回呼以 (x, viewZ) 查詢：viewZ 為玩家目前的世界 Z（玩家固定 0、追逐者在後方正值，
// 里程換算由 main 依 game->distance 負責），回傳該 (x, viewZ) 處地面高度。
// 未設定回呼（舊入口／測試）時一律回傳 0.0f，行為與舊版地面 Y = 0 完全相同。
typedef float (*PlayerGroundHeightQuery)(float x, float viewZ);
void SetPlayerGroundHeightQuery(PlayerGroundHeightQuery query);
// 以目前已設定的回呼查詢地面高度（無回呼時 0.0f），供 main 相機隨坡跟隨與偵錯使用。
float GetPlayerGroundHeight(float x, float viewZ);
// Gameplay 在跑酷步驟驗證成功後取走一次，與一般障礙共用通行證結算。
bool TakePlayerRampPassHit(void);

// 依目前位置與大小即時計算碰撞盒，不快取結果，
// 因此角色移動、跳躍或滑行後呼叫都會得到更新後的 BoundingBox。
// 碰撞盒底部與腳底（position.y）對齊、不往下突出；前後深度僅包住身體核心
// （上限 0.44 公尺，以腳底中心為中心），不含背上書包與擺動腳跟，避免提前勾到箱子。
// 滑行盒高 0.70 公尺：高於金幣盒下緣 0.65（滑行可拾金幣）、低於高架障礙下緣 1.20（仍可鑽過）。
BoundingBox PlayerBounds(const Player *player);

// ---- 狀態查詢（NULL 傳入時一律回傳 false／PLAYER_ACTION_IDLE）----
// 是否處於跳躍的離地期間（含 Rising 與 Falling，舊呼叫端的相容語意）。
bool IsPlayerJumping(const Player *player);
// 是否正在起跳上升（垂直速度 > 0）。
bool IsPlayerRising(const Player *player);
// 是否正在空中下落（離地且垂直速度 <= 0）。
bool IsPlayerFalling(const Player *player);
// 是否處於落地吸震下沉緩衝中（觸地後約 0.13 秒）。
bool IsPlayerLanding(const Player *player);
// 是否正在滑行（PlayerBounds 高度也會同步變矮）。
bool IsPlayerSliding(const Player *player);
// 是否著地。
bool IsPlayerGrounded(const Player *player);
// 是否處於碰撞反應中。
bool IsPlayerHit(const Player *player);
// 目前動作狀態：HIT > SLIDING > LANDING > JUMPING／FALLING > RUNNING。
PlayerAction GetPlayerAction(const Player *player);
// 以 Game 查詢：非 GAME_RUNNING 時回傳 PLAYER_ACTION_IDLE。
PlayerAction GetPlayerActionInGame(const Game *game);

// ---- 事件旗標 ----
// 以下旗標代表「最近一次 UpdatePlayer 是否剛發生該事件」，
// 同一幀內可重複查詢（例如音效模組播放跳躍／落地聲），下一次更新會清除。
bool WasPlayerJumpStarted(const Player *player);  // 剛跳起
bool WasPlayerLanded(const Player *player);       // 剛落地
bool WasPlayerSlideStarted(const Player *player); // 剛開始滑行

// ---- 碰撞反應與重置（供 gameplay 模組串接）----
// 觸發碰撞反應：取消滑行、恢復站立碰撞盒，並在短時間內後仰倒地、紅色閃爍。
// 之後由 UpdatePlayer 的計時自動結束；gameplay 只需在判定碰撞時呼叫本函式。
void TriggerPlayerHit(Player *player);

// 立即結束碰撞反應（恢復可操作與原動作姿勢），不改變位置、跑道或跳躍／滑行狀態。
void ResetPlayerHit(Player *player);

// 重置動畫相關狀態（奔跑週期、碰撞反應與事件旗標），不改變位置等物理狀態。
// 若要連位置一併重置，請改呼叫 InitPlayer。
void ResetPlayerAnimation(Player *player);

// ---- 六種道具（優先讀取組員 gameplay 的 GetGameplayItemStats 統計；3D 特效去重：組員
// DrawGameplay（磁鐵波紋／速度線／考卷星光／通行證六角罩＋碎裂／獎學金噴發）與
// DrawStudentIdShield（學生證藍盾，須由 main 在 DrawPlayer 後呼叫）為正式特效來源時，
// 本模組只在本地計時備援（組員剩餘為 0）時畫同類備援特效，避免雙重疊加；角色動作反應
// （免疫彈開回穩、通行證受震後仰、能量加速跨步前傾、獎學金輕快躍動）則恆由本模組負責）----
//整合方式（供隊長／組員串接）：
//  正式入口 GameplayProcessRun 已結算拾取／抵擋／吸金／計分，本模組查詢自動同步其狀態；
//  若主程式仍走舊入口，可用 ApplyPlayerPowerUp 直接驅動玩家端備援特效與保護。
//  碰撞發生時維持呼叫 TriggerPlayerHit（學生證免疫優先、不消耗次數；通行證次之、消耗 1 次並碎裂）；
//  獎學金噴發由 ApplyPlayerPowerUp(SCHOLARSHIP) 或主程式於拾取時呼叫觸發；
//  暫停時 main 不呼叫 UpdatePlayer，全部道具特效自動凍結；死亡／重開呼叫 InitPlayer 清除。
typedef enum {
    PLAYER_POWERUP_NONE = 0,
    PLAYER_POWERUP_STUDENT_ID,  // 學生證：5 秒免疫障礙物（藍色護盾）
    PLAYER_POWERUP_MAGNET,      // 學分磁鐵：8 秒吸取 5 公尺金幣（紫色波紋）
    PLAYER_POWERUP_ENERGY,      // 能量飲料：5 秒 +30% 奔跑動畫速度（橘金速度線）
    PLAYER_POWERUP_EXAM,        // 滿分考卷：10 秒 2 倍分數（金色星光環繞）
    PLAYER_POWERUP_PASS,        // 校園通行證：10 秒抵擋 1 次碰撞（翠綠防護罩）
    PLAYER_POWERUP_SCHOLARSHIP  // 幸運獎學金：即時事件（金色星光噴發，+10 金幣／+500~1000 分由 gameplay 結算）
} PlayerPowerUp;

// 套用道具（重新套用即刷新持續時間；獎學金為一次性觸發，無持續計時）。
void ApplyPlayerPowerUp(Player *player, PlayerPowerUp type);
// 清除全部道具計時與特效（死亡／重新開始時呼叫；InitPlayer 亦會清除）。
void ClearPlayerPowerUps(Player *player);
// 學生證免疫生效中（碰撞無效，不消耗通行證）。
bool IsPlayerInvincible(const Player *player);
// 磁鐵生效中（gameplay 吸金判定用：玩家腳底 5 公尺範圍）。
bool IsPlayerMagnetActive(const Player *player);
// 能量飲料倍率：生效中 1.3、否則 1.0（僅連動奔跑動畫頻率／擺幅／前傾；實際移動速度由 main 控制）。
float GetPlayerEnergyMultiplier(const Player *player);
// 雙倍分數生效中（gameplay 計分×2 用）。
bool IsPlayerScoreDoubled(const Player *player);
// 通行證剩餘抵擋次數（0 或 1）。
int GetPlayerPassCharges(const Player *player);
// 查詢某道具剩餘秒數（獎學金傳入回傳 0）。
float GetPlayerPowerUpTimeLeft(PlayerPowerUp type, const Player *player);
// 獎學金剛觸發（最近一次 UpdatePlayer 前經 Apply 觸發，下一幀更新時清除，同事件旗標慣例）。
bool WasPlayerScholarshipTriggered(const Player *player);
// 嘗試以保護（學生證優先，其次通行證）抵擋一次碰撞：抵擋成功回傳 true（通行證消耗並碎裂）。
// gameplay 可二擇一：呼叫本函式（成功則不要再呼叫 TriggerPlayerHit），或只呼叫 TriggerPlayerHit（內部同樣抵擋）。
bool PlayerAbsorbsHit(Player *player);
// 通知護盾已抵擋一次撞擊（gameplay 已消耗保護）：僅呈現彈開回穩（學生證）或受震後仰（通行證），不再次消耗。
void PlayerNotifyShieldBlock(Player *player);

// ---- 追逐女生（比照地鐵跑酷保安追逐機制；外型：白短袖＋黑長裙＋包子頭髮簪，
// 左手提塑膠袋、右手提貓籠，約 3000 圖元與學生同數；型別與函式名維持 ProfessorChaser 相容）----
//內建自動追逐者已直接掛進 UpdatePlayer／DrawPlayer（首次奔跑幀生成緊追），主程式無需額外呼叫；
// 若改用自管 ProfessorChaser 實例，先呼叫 SetProfessorAutoChaseEnabled(false) 避免雙重複繪製。
// 玩家擦撞／絆倒時呼叫 PlayerTriggerStumble（或按 K 測試）；IsPlayerCaught 為 true 時切至 GAME_OVER。
typedef struct {
    Vector3 position;          // 雙腳底部中心（Z 為相對玩家的後方距離軸，正值在玩家後方）
    float laneX;               // 跟隨的跑道 X＋0.35 右偏（0.15 秒平滑延遲，避開學生背影）
    float verticalVelocity;    // 追逐者跳躍垂直速度
    float runCycle;            // 奔跑相位
    float chaseTimeLeft;       // 緊追剩餘秒數（開局 4.5 秒；絆倒重追 5.5 秒）
    float chaseDistance;       // 緊追目標距離（開局 +0.82（0.75~0.90）；絆倒/K 重追 +0.80）
    float slideTimeLeft;       // 低頭閃避剩餘時間
    float grabTimeLeft;        // 撲抓動作剩餘時間
    float runInTimeLeft;       // 畫面外跑入剩餘時間（>0 時追逐者從玩家後方遠處跑近）
    bool runInCatch;           // 跑入到達行為：true 撲抓並設定 IsPlayerCaught；false 僅進入緊追（危機召回）
    float groundY;             // 最近一次合法接受的地面高度（違法側牆/正面牆不更新，見斜坡規則）
    float slopePitchDeg;       // 斜坡傾斜反應（平滑後坡度角：上坡正、下坡負，繪製時套用小幅傾斜）
    float retreatSpeed;        // 無緊追時退後加速值
    bool started;              // 是否已生成（首次 Update 時出現在玩家後方 +1.25）
    bool active;               // 追逐流程是否進行中
    bool visible;              // 是否在鏡頭範圍（退後至 +6.0 後隱藏）
    bool prevPlayerHit;        // 偵測玩家碰撞上升沿用
    bool prevPlayerJumping;    // 偵測玩家跳躍上升沿用（教授同步起跳閃避）
} ProfessorChaser;

// 初始化／重置追逐者（首次 UpdateProfessorChaser 時生成於玩家後方 Z = +0.82、X 右偏 +0.35 緊追 4.5 秒）。
void InitProfessorChaser(ProfessorChaser *chaser);
void ResetProfessorChaser(ProfessorChaser *chaser);
// 手動觸發緊追：立即回到玩家後方 Z = +0.80 並緊追 5.5 秒。
void TriggerProfessorChase(ProfessorChaser *chaser, const Player *player);
// 每幀更新：開局緊追／無失誤退後隱藏、絆倒重追、跑道平滑跟隨、同步跳躍／低頭閃避、撲抓。
// 緊追期間再次絆倒（且無學生證／通行證保護）時追逐者撲抓並設定 IsPlayerCaught；
// 致命撞擊（HIT 上升沿）時追逐者立即衝向玩家：已在畫面內近身旁才直接撲抓，
// 在畫面外（退後隱藏）時不瞬移，先從鏡頭後方跑入畫面、到達身後才撲抓並設定 IsPlayerCaught。
void UpdateProfessorChaser(ProfessorChaser *chaser, const Player *player, float dt);
// 繪製追逐女生（未生成或已退後隱藏時不畫）；影子為四層柔邊漸層。
void DrawProfessorChaser(const ProfessorChaser *chaser);
// 追逐者目前是否緊追中（chaseTimeLeft > 0 且可見）。
bool IsProfessorChasing(const ProfessorChaser *chaser);
// 內建自動追逐者開關（預設開啟，由 UpdatePlayer／DrawPlayer 直接驅動）；自管實例時先設 false 避免雙繪製。
void SetProfessorAutoChaseEnabled(bool enabled);
// 玩家擦撞／絆倒通知：緊追中再次失誤且無保護 → 被撲抓（IsPlayerCaught）；
// 否則追逐者（重新）衝回玩家後方緊追 5.5 秒；有通行證時消耗次數抵擋（學生證優先不消耗）。
void PlayerTriggerStumble(Player *player);
// 追逐者已撲抓玩家（gameplay／main 據此切換 GAME_OVER）。
bool IsPlayerCaught(const Player *player);

// ---- 危機狀態（Danger / Stumble，《地鐵跑酷》式：輕擦不死、危機中再碰才被抓）----
// 保護優先序：學生證免疫（完全不進入危機）＞ 校園通行證（抵擋一次並碎裂，不死也不被抓）。
typedef enum {
    PLAYER_HIT_LIGHT = 0, // 輕擦：進入危機（換道側擦／跳躍擦頂／穿透比 <=55% 的邊緣），不直接死亡
    PLAYER_HIT_FATAL      // 狠撞：正面深撞實心物、斜坡側壁以外的正面高牆，直接死亡判定
} PlayerHitClass;

// 依進入面別分類本次碰撞（供 gameplay／main 在結算前查詢，避免輕擦被直接判死）：
// currentBox／previousBox／obstacleBox 須同座標系（gameplay 里程座標：Z 向前為里程遞增方向）。
// 狠撞 = 由前臉正面撞入（上一幀尚在障礙前、本幀已重疊且 X 重疊 >=0.30、Y 重疊 >0.30）；
// 側面切入（換道進入側臉）與跳躍擦頂（縱向淺重疊）為輕擦；無上一幀資訊時以穿透比 55% 備援判定。
PlayerHitClass PlayerClassifyObstacleHit(const Player *player, const BoundingBox *currentBox,
                                         const BoundingBox *previousBox, const BoundingBox *obstacleBox);
// 輕擦通知：無保護時進入危機 5.5 秒（踉蹌視覺不鎖操作、教授由畫面外跑入緊追、紅色暗角脈衝）；
// 危機中再次輕擦 → 撲抓並判定致命（WasPlayerFatalHit 供 main 補結算）；有保護時僅抵擋不入危機。
// 斜坡側壁擦撞與鍵盤 K 測試亦走此入口。
void PlayerTriggerStumbleDanger(Player *player);
// 目前是否處於危機狀態（dangerTimer > 0 且教授緊追流程中）。
bool IsPlayerInDanger(const Player *player);
// 追逐者目前是否在畫面中（已生成、可見且位於玩家後方 6 公尺內）：
// 在畫面中時任何輕擦都直接被抓（不需兩次）；不在畫面中時輕擦才進入危機並由她跑入。
bool PlayerIsChaserOnScreen(const Player *player);
// 危機剩餘秒數（0 表示非危機）。
float GetPlayerDangerTimeLeft(const Player *player);
// 進入危機瞬間的相機微晃偏移（世界單位，振幅約 ±0.07／0.10 公尺、約 0.5 秒衰減至 0；非危機回傳零向量）。
// main 依此同時偏移 camera.position 與 camera.target（僅位置平移，不改視角、不干擾操作）。
Vector2 PlayerGetDangerShakeOffset(const Player *player);
// 輕擦後短暫脫離寬限中（gameplay 據此避免同一個障礙物連續幀重複觸發）。
bool PlayerIsInScrapeGrace(const Player *player);
// 本幀是否發生玩家端判定的致命撞擊（正面牆／危機二次失誤），供 main 在 gameplay 未結算時補 GameOver。
bool WasPlayerFatalHit(const Player *player);

// 紅色受傷暗角（純 2D 視覺，不影響操作）：256x256 徑向漸層只生成一次，PlayerUnload 時釋放。
// 應於 EndMode3D() 之後、DrawUI() 之前呼叫（UI 文字在上層不被遮擋）；暫停時依凍結的剩餘時間定格。
void PlayerDrawDangerOverlay(const Player *player);
// 釋放紅色暗角貼圖等本模組 GPU 資源（CloseWindow 前呼叫一次）。
void PlayerUnload(void);

#endif
