# 組長用：將六道具接上校園版

**目標是 `develop` 的 `cddfcb0` 介面。** `feature/gameplay` 的 `6f71706` 只有橘色角色、基本路面與三行 UI，沒有 `CampusSystem`、`UpdatePlayerInGame`、`UIAction`。單獨在骨架上加 `bridge.c` 會編譯失敗。請先用[隔離測試](experiments/integration/README.md)確認目標版本。此文件是修改建議；正式入口尚未變更。

## 需要組長處理的兩個檔案

1. `src/main.c`：引入 [bridge.h](bridge.h)。用 `GPResetRun`、`GPUpdateGame` 取代校園版的 `ResetRun`、`UpdateRun`、`UpdateGame` 區段。保留開窗、相機、UI、狀態持有和關窗；3D 區段整段交給 `GPScene`。若主線後續新增事件，先對照 [bridge.c](bridge.c) 保留差異。
2. `build.bat`：GCC 來源清單加 `bridge.c` 與六個渲染單元，保留 `-lopengl32`。不連結 `experiments/`、不定義 `GP_TEST`、不包含 `.c`。正式建置不需要測量工具的 `-lpsapi`。

### 完整最小入口範例

```c
#include "gameplay/bridge.h"
#include "ui/ui.h"
#include <math.h>
#include <stddef.h>

int main(void)
{
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(1280, 720, "NTNU-RUNINGMAN");
    if (!IsWindowReady()) return 1;
    SetTargetFPS(60);
    InitUI();
    Camera3D camera = {{0,4,7}, {0,1,-5}, {0,1,0}, 55, CAMERA_PERSPECTIVE};
    Game game;
    CampusSystem campus;
    GPResetRun(&game, &campus, GAME_MENU);
    if (GPOpenScene(LOW)) GPAutomatic(&game, &campus, camera);

    while (!WindowShouldClose()) {
        float dt = GetFrameTime();
        if (!GPUpdateGame(&game, &campus, fminf(dt, .05f))) break;
        GPPrepare(&game, dt);
        for (int i = 0; i < 4; i++)
            if (IsKeyPressed(KEY_F1 + i)) GPSelect((Quality)i);
        if (IsKeyPressed(KEY_F7)) GPAutomatic(&game, &campus, camera);
        BeginDrawing();
        GPScene(&game, &campus, camera, NULL);
        DrawUI(&game);
        EndDrawing();
    }
    GPCloseScene();
    UnloadUI();
    UnloadCampus();
    CloseWindow();
    return 0;
}
```

### GCC 命令（批次檔中，沿用原有 PATH、根目錄及 build 目錄）

```bat
gcc -std=c99 -O2 -Wall -Wextra -Wpedantic -Isrc ^
 src/main.c src/player/player.c src/campus/campus.c src/ui/ui.c ^
 src/gameplay/gameplay.c src/gameplay/bridge.c ^
 src/gameplay/render/renderer.c src/gameplay/render/models.c ^
 src/gameplay/render/items.c src/gameplay/render/skills.c ^
 src/gameplay/render/particles.c src/gameplay/render/pipeline.c ^
 -o build/NTNU-RUNINGMAN.exe -lraylib -lopengl32 -lgdi32 -lwinmm -lm
```

## 串接契約

- 校園版原先先加距離再呼叫 `GameplayProcessFrame`，骨架則用 `UpdateGameplay`。新版每步只用 `GameplayProcessRun`，**不可另加距離**。讀取前次 Campus 已補齊的有效障礙，保留正整數唯一 ID 和絕對里程盒，最遠 `max.z` 為保守已知範圍。更新 Player 前後各取一次 `PlayerBounds`，核心決定最終距離、速度、死亡時點，才以結果和 `elapsed` 同步 Campus。不得將盒轉成畫面 Z。此版本重設即補前方約 180 公尺，最多 48 個；若新 Campus 可能完全沒有障礙，須另提供可靠已知範圍。輸入被拒會記錄警告並退出，不提交下一步。
- `UpdateUI`、跳躍、滑行、拾取、撞擊通知與 `SetUIStats` 由接入層處理，金幣音效由 UI 差值觸發。現有 UI 僅一條倒數，顯示剩餘最長者；六技能效果由快照分別繪製。暫停不推進；死亡由核心結算，後續只播受擊；再玩重建角色與校園並 `ResetGameplay`，保留最高分，不重載 GPU。
- `InitWindow` 後 `GPOpenScene` 呼叫 `GPInit`，載入學生證、學分磁鐵、能量飲料、滿分考卷、校園通行證、獎學金、獎勵金幣、兩件 LOD 和所選檔位需要的 Shader。保留 `assets/gameplay/models/*.{glb,vs,fs}`、`assets/gameplay/powerups/*.png`、`src/gameplay/render/*.{vs,fs}` 相對位置，以及主線 UI 字體、背景與音訊。工作目錄為專案根。GLB 缺失時依物件改用低模、完整模型、PNG 或幾何。若卡片和對應備援都遺失，舊繪法也可能缺圖。
- `GPScene(...,NULL)` 內為 `GPBegin` → `BeginMode3D` → 校園與障礙 → 玩家 → `GameplaySnapshot`／`GPDraw` → `EndMode3D` → `GPEnd`。全場只做一次後處理；High／Ultra 的 `linear.fs` 同時取樣 `texture0` 及頂點色以保留招牌。`DrawUI` 必須在合成後。自訂材質若自行做 gamma 或換 Shader，須再確認色彩與繪圖狀態。最後一個參數只供測試快照使用。
- `GPSelect(LOW/MEDIUM/HIGH/ULTRA)` 固定檔位；`GPAutomatic` 開啟自動並同步校準，僅初始化或明確操作呼叫。以 `GPSceneReady()`、`GPUsesAuto()`、`GPQuality()` 查詢。`GPPrepare` 在繪圖前讀取視窗尺寸，尺寸改變後依原有效檔位重建，略過最小化及小於 16 的尺寸。不要傳入裁切過的 dt 給自動控制器。拖曳會多次重建，建議正式 UI 採確認解析度後套用。未驗證多螢幕 DPI。
- 進階 Shader／FBO 失敗自動退 Low；完整初始化失敗改走舊 `DrawGameplay` 與 `DrawStudentIdShield`。Low 仍需可用的 OpenGL 3.3 視窗。單一繪圖執行緒；不得另載入或釋放借用的卡片資源。關窗前 `GPCloseScene` 統一釋放模型、貼圖、Shader 和後處理，再卸載 UI、Campus。

## 如何復原

只排除後處理可先固定 `GPSelect(LOW)`。要恢復舊繪法，移除範例的 `GPOpenScene`、`GPAutomatic`、`GPPrepare` 和畫質快捷鍵，在開窗後改呼叫 `LoadStudentIdTextures(); LoadCampusPassTextures();`，保留 `GPScene(...,NULL)` 與 `GPCloseScene()`，此時 `ready` 為 false，走舊繪製及清理路徑。若要連更新方式也回復，成對還原組長原本 `main.c` 與 `build.bat` 的入口和清單，勿混用兩種更新方式。
