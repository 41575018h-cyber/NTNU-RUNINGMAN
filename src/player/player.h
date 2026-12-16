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
// 站姿總高約 1.75 公尺、腳底踩在 Y = 0.0f；以成人解剖比例為基準塑形：
// 約 7.5 頭身鏈長（頭高約 0.235 公尺、骨盆直立約 0.98），肩寬 ±0.225、髖距 ±0.12；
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
// 隨高度與動作變形的四層柔邊接地陰影（跳高縮小變淡、滑行拉長加深、換道微幅偏移）。
void DrawPlayer(const Player *player);

// 依目前位置與大小即時計算碰撞盒，不快取結果，
// 因此角色移動、跳躍或滑行後呼叫都會得到更新後的 BoundingBox。
// 碰撞盒底部與腳底（position.y）對齊、不往下突出；前後深度僅包住身體核心
// （上限 0.44 公尺，以腳底中心為中心），不含背上書包與擺動腳跟，避免提前勾到箱子。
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

#endif
