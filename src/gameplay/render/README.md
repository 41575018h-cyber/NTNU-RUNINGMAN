# Gameplay 渲染串接契約（尚未接入正式遊戲）

公開入口：[renderer.h](renderer.h) 與 [frame.h](frame.h)。單視窗、單一繪圖執行緒，固定解析度、透視相機。遊戲與測試分別編譯，正式入口不需要實驗目錄，也不包含 `.c`。未來經隊長確認後，除原有 `gameplay.c` 外，將 `renderer.c`、`pipeline.c`、`models.c`、`items.c`、`skills.c`、`particles.c` 各連結一次，Windows 加 `-lopengl32`。正式建置不要定義 `GP_TEST`。目前仍以專案根目錄為資源根目錄。

## 生命週期

1. `InitWindow` 成功後呼叫 `GPInit(width,height,requested)`。回傳值表示渲染器能否使用；進階初始化失敗會退 Low，必須用 `GPQuality()` 確認實際檔位。必要原圖和替代模型同時缺失時，初始化可能回傳 false。成功後由渲染器管理舊版卡片資源，外部勿重複載入或卸載。重設遊戲只需 `ResetGameplay`。
2. `GPSetQuality(LOW/MEDIUM/HIGH/ULTRA)` 僅在幀外切換。失敗時檢查回傳值與實際畫質。解析度變更後在幀外重新 `GPInit`。`GPShutdown()` 在 `CloseWindow` 前執行，不得在 `GPBegin` 和 `GPEnd` 之間呼叫。
3. 自動模式由呼叫者保存開關。`GPAutoCalibrate(drawSample)` 同步呼叫只繪圖的負載回放，每檔預熱 4 幀、量測 16 幀；回呼負責 `GPBegin` 到 `GPEnd`，不可更新遊戲、交換畫面、改變相機狀態或消耗核心亂數。超過 8 ms 停升，超過 12 ms 退一檔。沒有代表性場景時先手動指定 Low。每幀 `GPAutoStep(dt,running)` 連續兩窗不足才降級，冷卻 5 秒。手動固定時不要呼叫。
4. `GameplaySnapshot` 複製核心的道具、金幣、技能、飛行及剩餘演出狀態。`GPFrame` 是單幀資料，`pickupAge` 和 `hitAge` 預設 -1；若已有正式事件來源，可把最近一次拾取／學生證抵擋的經過秒數填進副本。事件時鐘只在遊戲運行時更新，重開時重設，不回寫核心。此 API 不建立或更新道具。
5. 全場只進入一次 `GPBegin`／`GPEnd`。High／Ultra 在 HDR 場景內對未貼圖的 Campus 與 Player 頂點色做線性轉換；其他組員未來若改用自訂 Shader 或貼圖，需自行輸出線性色彩並先驗證相容性。`GPDraw` 只在 `BeginMode3D` 內調用，角色之後繪製，UI 在合成後。不要再呼叫舊版 `DrawGameplay` 或 `DrawStudentIdShield`，以免重畫。

## 未來 main.c 最小串接示意

下例只替換繪製區段，沿用現有 `game`、`camera`、`dt` 和物件更新入口。接入渲染器不會讓目前 `UpdateGameplay` 自動改用 `GameplayProcessRun`，兩個更新入口也不可在同一幀並用。

```c
#include "gameplay/render/renderer.h"

// InitWindow 完成後，迴圈外。
bool ready = GPInit(GetScreenWidth(), GetScreenHeight(), HIGH);
bool automatic = false;  // 若有回放函式，先 GPAutoCalibrate(drawSample) 再設 true

// 每幀，原有玩法更新完成後。
if (ready && automatic)
    GPAutoStep(dt, game.state == GAME_RUNNING && IsWindowFocused());
GPFrame frame;
GameplaySnapshot(&game, &frame);
BeginDrawing();
if (ready) GPBegin(SKYBLUE);
else ClearBackground(SKYBLUE);
BeginMode3D(camera);
DrawCampus(game.distance);
DrawPlayer(&game.player);
if (ready) GPDraw(&frame, camera);
else {
    DrawGameplay(&game);
    DrawStudentIdShield(&game, PlayerBounds(&game.player), camera.position);
}
EndMode3D();
if (ready) GPEnd();
DrawUI(&game);
EndDrawing();

// 離開迴圈後。
GPShutdown();
CloseWindow();
```

## 檔案分工

- `gameplay.c`：原玩法、既有程式化備援、快照與舊資源借用介面。保留舊建置可單獨連結的能力。`legacy.h` 是同模組內部邊界。
- `models.c`：GLB、材質、低模及共用金幣；`items.c`：裁切、LOD、遠距金幣批次；`skills.c`：技能與爆發；`particles.c`：固定池、光帶。
- `quality.h` 與 `renderer.c`：畫質、校準及生命週期；`pipeline.c` 與七份 GLSL：唯一場景管線。`internal.h` 不供外部引用。
- `../experiments/road`：獨立跑道與量測；`../experiments/six` 和 `../experiments/student_id` 保留舊版展示及白箱回歸。舊程式使用的 `.c` 包含方式僅限實驗，正式模組沒有反向依賴。
