# 正式整合前驗收紀錄

分支 `feature/gameplay`，HEAD `cd1ca13`。Windows GCC、C99、raylib 6.2、OpenGL 3.3、NVIDIA RTX 3060 Ti。未接入正式 main。低階筆電、Intel／AMD 內顯、其他驅動及整套校園場景未實測。

## 1. 記憶體與故障處理

**找到並修正一條可重現的初始化洩漏。** 隔離副本中將 `shield.fs` 換成無法編譯的內容。原 raylib 成對載入在頂點編譯成功、片段失敗時，未走到兩段一起清除的路徑；失敗回傳的非共用位置表也未被舊清理條件涵蓋。相對 Low 基準 644,076 bytes／184 筆，第一次失敗後為 644,204 bytes／185 筆，另有 1 個未刪除的 Shader。[修正前](broken-before.csv)

`GameplayLoadShader` 分別持有頂點和片段，成功或失敗都送出刪除，連結成功後才建立位置表。單階段失敗只釋放非預設的私有位置表。修正版在隔離目錄分別測試 [損壞片段](road-invalid.csv)、[損壞頂點](road-invalid-vertex.csv)、[損壞單階段](road-invalid-single.csv)、[缺失進階 Shader](road-no-shaders.csv)，每組連續 8 次低階回退，無追蹤差額。這條故障路徑不能解釋正常繪製時所有工作集變動。

另測 [24 輪部分初始化失敗與重新初始化](road-check-4.csv)，涵蓋 Medium／High／Ultra、HDR 配置前已建立 FBO、部分 Bloom 目標建立後失敗，以及成功重建後卸載。`rlUnloadFramebuffer` 管理掛載深度，色彩附件另行釋放。模型卸載依紋理 ID 去重，學生證為借用，球面及進階模型由對應畫質持有。隔離副本只放 PNG 與進階 Shader、移除 GLB 的[原版備援測試](no-models.csv)亦通過。故障注入不等同於真正耗盡 VRAM 或驅動當機。

### 取樣範圍

- `ws` 是 Windows 實體工作集，`private` 為 `PROCESS_MEMORY_COUNTERS_EX.PrivateUsage`（私有提交量），`crt_busy` 以 `HeapWalk` 合計 CRT 堆的忙碌區塊，均為 bytes。工作集可含共用頁面；CRT 堆不含所有行程堆。
- 靜態連結 raylib，GNU ld 包裝 `malloc/calloc/realloc/free`，固定表記錄 `live_bytes`、`blocks`、累計配置及釋放。`realloc` 成功視為歸還舊區塊再取得新區塊。從視窗初始化之後開始，涵蓋連結到這些入口的程式及靜態庫；不涵蓋 DLL 內部、直接 VirtualAlloc 或顯示驅動私有配置。
- GLAD 攔截紋理、Buffer、VAO、FBO、RBO、Program、Shader 建立與刪除。`vbo` 包含索引等 Buffer；VAO 是 Mesh 的佐證，並非 Model 本身。數值為收到建立／刪除操作的物件名，非 VRAM 位元組或驅動實體回收時間。Shader 刪除指令可能在程式解綁或卸載後才完成實體回收。
- `draws`／`tris` 是當次取樣最後一幀；舊展示對照為整批累計。`ms` 在長測是區間平均，在切換等未量測列填 0。

### 30 分鐘與中斷紀錄

先前[第一輪](road-soak-1.csv)跑完 1,800 秒，但早於 Shader 修正。[第二輪](road-soak-2.csv)在 900.011 秒發現 5 筆新配置、3 筆釋放，淨增 512 bytes／2 筆，GL 數量未變，原檢查立即中止，沒有卸載樣本。該次沒有呼叫來源資料，無法確認歸屬。診斷器現會保留配置階段與呼叫點，長測遇差額先記錄，繼續追到關窗並檢查；切換及故障測試仍嚴格比對。

修正版另起程序[完整連續重跑](road-soak-3.csv)，沒有拼接兩次時間。High，1280×720，20.8 m/s 循環跑道、動態出現與消失的最多 24 件物品、金幣、障礙物與六技能反覆開關。每次用固定場景步長重播，實際牆鐘 1,800.001 秒、2,134,495 幀，平均 0.8433 ms，包含隱藏視窗交換及 `glFinish`。受測階段沒有新追蹤配置，退出碼 0。每 30 秒取樣，含起點共 61 筆。

| 指標 | 預熱後 | 30 分鐘 | 卸載後 |
|---|---:|---:|---:|
| Working Set MiB | 105.47 | 87.12 | 85.62 |
| Private Bytes MiB | 173.09 | 155.30 | 154.08 |
| CRT busy MiB | 5.501 | 5.457 | 4.139 |
| 追蹤存活 bytes／筆 | 1,381,596／247 | 1,381,596／247 | 0／0 |
| 配置／釋放 | 766／519 | 766／519 | 766／766 |
| 紋理／Buffer／VAO | 14／136／33 | 14／136／33 | 0／0／0 |
| FBO／RBO／Program／Shader | 6／1／6／0 | 6／1／6／0 | 0／0／0／0 |

全程 GL 追蹤值不變。粒子池為固定 96 格，Medium／High／Ultra 上限 16／48／96；生成與消失只改單幀清單，不載入模型。這是渲染重播，不是正式遊戲持續 30 分鐘的完整模擬。

### 1,000 次切換

[修正版紀錄](road-switch-3.csv)：Low → Medium → High → Ultra → Low 共 250 輪，實際 1,000 次，5.008 秒。每次回 Low 都與基準比對。Low／Medium／High／Ultra 的 FBO 分別 0／4／6／8，深度 RBO 0／1／1／1；Low 沒有 HDR 或 Bloom。第 1,000 次回到 Low 仍為 644,076 bytes、184 筆、7 紋理、105 Buffer、25 VAO、1 Program。卸載後 58,828 次配置及釋放相抵，七類 GL 計數歸零。

**仍有未歸因的私有提交。** 第 100 次約 457.2 MiB，第 500 和 1,000 次均約 411.6 MiB，關窗後仍約 348.4 MiB，高於初始約 69.3 MiB。沒有隨次數等比例成長的跡象，但不能據此證明驅動沒有保留或洩漏。另見[先前切換樣本](road-switch-2.csv)。

### 舊展示對照

[舊攝影棚診斷](gallery-audit.csv)分別跑 High、High 關閉計時查詢、Ultra 各 20 萬幀。第一批到末批 High 工作集 94.34 → 104.75 MiB，Ultra 105.91 → 119.87 MiB，Ultra 私有提交僅 258.19 → 258.23 MiB。各段存活配置與 GL 追蹤數固定。High 關計時查詢時工作集 109.95 → 109.40 MiB；同程序依序測量，不能單憑此結果把變動歸因於查詢或驅動。先前 512 bytes 差額未再重現，仍列為未確定問題。

## 2. 同場效能與辨識度

[基準測量](road-bench-1.csv)：相同 1280×720、固定里程序列，每組預熱 60 幀、量測 1,200 幀，含交換及同步。`full` 關閉本次模型簡化、遠距金幣批次與卡套省略；`lod` 啟用，依 Low 至 Ultra 排列。下表 Draw Call 與三角形為整批逐幀累計平均，CSV 中為末幀。測量於 Shader 故障修補前，修補後 12 張圖逐位元組相同。非舊攝影棚與新跑道跨場景比較。

| 畫質 | 平均 ms 前 → 後 | Draw Call 前 → 後 | 三角形前 → 後 |
|---|---:|---:|---:|
| Low | .6762 → .6697 | 125.59 → 100.20 | 121,242 → 65,300 |
| Medium | .7982 → .7727 | 130.59 → 105.85 | 121,636 → 65,806 |
| High | .9020 → .8500 | 138.34 → 115.84 | 130,665 → 83,074 |
| Ultra | 1.0479 → 1.0049 | 140.34 → 117.84 | 149,437 → 101,846 |

僅簡化模型的第一輪 Low／Medium 平均時間未改善，因此再將遠距金幣合批。飲料 6,840 → 2,337 三角形，獎學金 11,048 → 2,981；兩份低模共 182,224 bytes，由 `models/lod.py` 生成。Low／Medium 不載入這兩件完整模型（簡化檔缺失時例外）；High／Ultra 近距保留完整網格，相機前向深度超過 18 單位用簡化版。Low 的 CPU 追蹤存活量 933,128 → 644,076 bytes。單次短測的微小時間差不能視為跨機器的可靠加速幅度。

![四檔跑道 GPU 比較](comparison.png)

| 畫質 | 同時啟用 | 高速接近 | 關閉技能對照 |
|---|---|---|---|
| Low | [圖](Low-0.png) | [圖](Low-1.png) | [圖](Low-2.png) |
| Medium | [圖](Medium-0.png) | [圖](Medium-1.png) | [圖](Medium-2.png) |
| High | [圖](High-0.png) | [圖](High-1.png) | [圖](High-2.png) |
| Ultra | [圖](Ultra-0.png) | [圖](Ultra-1.png) | [圖](Ultra-2.png) |

實際呼叫 `DrawCampus`、`DrawPlayer`，跑道測試自行安排紅白路障、金幣和循環事件。四檔皆能看到近端路障、分道線與玩家輪廓。Low／Medium 改雙輪廓，High／Ultra 雙盾時降低亮度，拖尾限制在腳後，亮部合成減弱，無底座。遠方的卡片文字不適合閱讀，應依輪廓與配色判斷。此為畫面目視檢查，並非真人反應或正式碰撞驗收。

## 3. 操作與回歸

專案根目錄執行 `.\src\gameplay\experiments\road\run.bat live`。需 MSYS2 UCRT64 GCC、本機相容的靜態 raylib、GLFW3、OpenGL 3.3，無需 Blender。左右換道，F1～F4 固定畫質、A 重新校準、E 技能、M 壓力、Space 暫停、R 重播、Esc 離開。實際送出快捷鍵序列、視窗正常結束。`live` 可替換為 `pictures`、`bench`、`check`、`switch`、`soak`、`wgl`。輸出至 `build/`；`fallback` 僅供故意移除或破壞進階 Shader 的隔離副本使用。

核心比較使用 `experiments/six/replay.c`，基準原始碼的 Git blob 與 `cd1ca13:src/gameplay/gameplay.c` 相同。基準、目前版與 `-DGPU_REPLAY` 版各 52,637 行，SHA-256 均為 `4C5497DD1986AF4B5D6A3F1EA4E559AF5B227C3EA03AACE00DD91AB3A1B24DBC`。共用相同輸入，逐步比對速度、距離、碰撞、計分、獎勵、技能剩餘、活躍道具／金幣與亂數種子；難度依距離及速度間接核對，沒有另外輸出內部 difficulty 欄。拾取次數 15／15／15／28／29／14，死亡 53、盾擋 15、通行證 20。GPU 版在固定間隔與事件上比較完整 `Game`、`GameplayState`，加測暫停、切換及重新開始。

`build.bat` 正式編譯成功。[正式執行紀錄](official.txt)與[20 次獨立 WGL 啟動](wgl.txt)均辨識 RTX 3060 Ti。直接重啟正式執行檔另 3 次皆正常退出。批次啟動曾超過首次視窗查找時間，稍後取得視窗並送 Esc 成功。前一階段 WGL 錯誤這次未重現；圖形環境尚未就緒、桌面工作階段或驅動初始化時序是待查假設，沒有證據證明成因或已修復。

## 4. 架構與資源清單

[正式 API、繪製順序、最小串接範例](../../../../src/gameplay/render/README.md)。本輪新增 `render/`、`experiments/road/`，修改 `gameplay.c` 的只讀快照、共用 Shader 載入及舊繪製介面。共用畫質標頭與七份 Shader 從學生證實驗移到 `render/`，實驗入口改用新路徑。舊實驗另更新 `lab.c`、`measure.inc`、`replay.c`；新增 `assets/gameplay/models/lod.py`、兩份 `_lod.glb`、本目錄驗收圖及紀錄。`gameplay.h` 是前階段已有修改。

統計 `src/gameplay`、`assets/gameplay` 實體文字行，含空白及註解；依檔案主用途分類，舊 `lab.c` 內嵌量測計入展示。檔案數含文件與未追蹤成果，不含 `build/`。

| 項目 | 整理前 | 整理後 |
|---|---:|---:|
| Gameplay `.c/.h` 含原版備援 | 2,536 | 2,624 |
| 可獨立連結渲染 `.c/.h` | 0 | 736 |
| 實驗展示 `.c/.h/.inc` | 1,171 | 1,276 |
| 測試、回歸與量測 | 344 | 820 |
| GLSL | 254 | 258 |
| Blender Python | 644 | 675 |
| 原始碼樹／資源樹檔案 | 19／82 | 36／118 |
| 六道具執行包 bytes，含備援 | 6,589,505 | 6,771,873 |
| 開發 `.blend` bytes | 2,576,601 | 2,576,601 |
| 預覽 PNG bytes，不含原始貼圖 | 75,503,438 | 77,140,783 |

執行包按各版本所需 GLB、原始備援 PNG、學生證 Shader 和七份共用 Shader 計，不含攝影棚、程式庫與執行檔。正式 main 目前尚未使用此包。建議未來精選執行包、模組原始碼、建模腳本及短報告；可編輯模型和大批預覽循團隊素材政策另存。避免整目錄 `git add`；本機設定、執行檔、逐步日誌及壓測輸出不應混入正式提交。未修改 Git 忽略規則或暫存區。
