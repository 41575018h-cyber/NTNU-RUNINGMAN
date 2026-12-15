#ifndef NTNU_PLAYER_H
#define NTNU_PLAYER_H

#include "core/game.h"

#include <stdbool.h>

// 角色目前的動作狀態，供 UI、音效與 gameplay 模組查詢。
typedef enum {
    PLAYER_ACTION_IDLE,     // 尚未開始／非 GAME_RUNNING／無角色
    PLAYER_ACTION_RUNNING,  // 著地奔跑
    PLAYER_ACTION_JUMPING,  // 離地跳躍中
    PLAYER_ACTION_SLIDING,  // 滑行中
    PLAYER_ACTION_HIT       // 碰撞反應（後仰閃爍）中，優先權最高
} PlayerAction;

// 初始化角色：置於中間跑道、地面上，並重置跳躍、滑行、動畫與碰撞反應狀態。
void InitPlayer(Player *player);

// 更新角色（僅操作與移動，不負責判斷遊戲狀態）。
// 三跑道切換、跳躍重力、滑行計時、奔跑動畫計時與碰撞反應計時皆在此處理；
// 目前由 main.c 只在 GAME_RUNNING 時呼叫本函式，暫停或結束時不會被呼叫。
void UpdatePlayer(Player *player, float dt);

// 以 Game 取得角色並更新：僅在 GAME_RUNNING 時才接收操作輸入，
// 暫停（GAME_PAUSED）、選單或結束（GAME_OVER）時直接返回，不移動角色。
// 給日後直接持有 Game 的呼叫者使用；Game 為 NULL 時同樣直接返回。
void UpdatePlayerInGame(Game *game, float dt);

// 以 raylib 基本幾何組裝 3D 卡通學生角色（頭、頭髮、制服上衣與長褲、書包），
// 並依目前狀態切換奔跑、跳躍、滑行或碰撞反應姿勢。
// 跳躍高度與滑行變矮會自動反映在畫面；本函式不載入任何外部模型檔案。
void DrawPlayer(const Player *player);

// 依目前位置與大小即時計算碰撞盒，不快取結果，
// 因此角色移動、跳躍或滑行後呼叫都會得到更新後的 BoundingBox。
// 碰撞盒底部與腳底（position.y）對齊、不往下突出；前後深度僅包住身體核心
// （上限 0.44 公尺，以腳底中心為中心），不含書包與擺動腳跟，避免提前勾到箱子。
BoundingBox PlayerBounds(const Player *player);

// ---- 狀態查詢（NULL 傳入時一律回傳 false／PLAYER_ACTION_IDLE）----
// 是否正在跳躍（離地或剛跳離地面）。
bool IsPlayerJumping(const Player *player);
// 是否正在滑行（PlayerBounds 高度也會同步變矮）。
bool IsPlayerSliding(const Player *player);
// 是否著地。
bool IsPlayerGrounded(const Player *player);
// 是否處於碰撞反應中。
bool IsPlayerHit(const Player *player);
// 目前動作狀態：HIT > SLIDING > JUMPING > RUNNING。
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
