# 校園整合模擬與相容性驗收

測試基線：`feature/gameplay` 的 `6f71706`，與本機 `origin/feature/gameplay` 相同。純提交驗證和跨模組模擬分開執行。沒有更新遠端參照。整合版採本機 `origin/develop` 的 `cddfcb0`，不代表各組員分支最新進度。正式主程式尚未接入。

## 實際畫面

[選單](menu.png) → [奔跑與金幣](run.png) → [接近道具](approach.png) → [通行證護盾與 UI](pickup.png) → [結算](over.png)。另見[暫停](pause.png)、[重開與 960×540 縮放](restart.png)。

![實際拾取](pickup.png)

在目前分支只存在基本道路、方塊角色與文字 UI。獨立入口直接編譯校園版模組，使用該版本校園、三道障礙、學生角色、中文字體、選單、HUD、音效和核心。截圖測試只設定 Player 的目標跑道，移動、生成、收集、死亡走既有邏輯。第一件為類型 4，拾取畫面 1,070 分、10 枚金幣。暫停與重開狀態由測試驅動；未逐一驗證所有選單按鈕。

六道具同屏是**渲染壓力快照**，並非改變生成機率：[Low](stress-Low.png)／[Medium](stress-Medium.png)／[High](stress-High.png)／[Ultra](stress-Ultra.png)。快照可有模型、角色與金幣重疊，不作為實際碰撞物。[截圖與模擬降級紀錄](pictures.txt)

## 同機效能

Windows x64、i7-12700K、RTX 3060 Ti、31.75 GiB RAM、OpenGL 3.3 NVIDIA 621.47。隱藏視窗同步量測，固定檔每檔約五秒。下表每格為平均 FPS／1% Low FPS；右欄毫秒是 1080p 數據。

|畫質|720p|1080p|1080p P95／P99|1080p CPU 提交／GPU|
|---|---:|---:|---:|---:|
|Low|325.06／173.85|336.00／281.98|3.26／3.46|2.76／2.21|
|Medium|315.62／218.97|324.54／256.59|3.38／3.63|2.86／2.25|
|High|307.13／190.33|305.40／253.71|3.60／3.82|2.97／2.44|
|Ultra|294.28／200.01|284.95／238.38|3.89／4.08|3.07／2.64|

兩解析度 Auto 都選 Ultra。720p 在四檔量測後，單一程序完成 30 段 Auto，合計 **900.0502 秒、271,616 幀**。無切換。各段平均 294.52～308.08 FPS，最高區間 P99 為 4.273 ms。區間工作集峰值 108.79～117.39 MiB、私有提交峰值 236.27～371.93 MiB。這些是抽樣值，不足以排除所有資源洩漏。較早一輪可見視窗僅完成三段，[中止原因不明](incomplete-before.txt)，不計入本次長測。後續版本增加中止原因紀錄，效能模式改用隱藏視窗。

- 720p：[文字](soak720-report.txt)／[各區間 CSV](soak720-results.csv)／[事件](soak720-events.csv)
- 1080p：[文字](quick1080-report.txt)／[各區間 CSV](quick1080-results.csv)／[事件](quick1080-events.csv)

**尚未取得低階筆電實測。** 短測受負載與時序影響，720p 部分 1% Low 低於 1080p，不能據此推論提高解析度能改善效能。計時方法及回報方式見[工具說明](../../../../src/gameplay/experiments/integration/README.md)。

## 資源與降級

- [純提交追蹤](clean-check.csv)中，Low／Medium／High／Ultra 的 Gameplay FBO 分別為 0／4／6／8，深度 RBO 0／1／1／1。Low 無 HDR、Bloom、進階球體或高細節副本；保留必要 GLB 和學生證基礎材質。Medium 採 RGBA8、單層四分之一寬高 Bloom，1080p GPU 2.25 ms，Low 2.21 ms。這些 FBO 數為獨立跑道診斷，非全校園物件總數。
- 飲料、獎學金優先讀 LOD，缺檔才以完整模型替代。High／Ultra 前向深度 18 內可用完整模型，超過 95 或離開視錐的道具跳過，金幣 Z 在 -65 至 3 之間才畫。粒子每批上限 0／16／48／96；道具、技能分批，並非全幀上限。
- Auto 初次校準，遊玩時兩個連續超時觀察窗才降一檔，冷卻五秒，僅手動重校能自動升檔。注入 50 ms 連續幀，實測 Ultra → High → Medium → Low；恢復 10 ms 後維持 Low。另在解壓測試包中移走飲料 LOD 與 `shield.fs`，記錄到兩個缺件、High／Ultra 退 Low、Auto 選 Low，[故障事件](missing-events.csv)。

## 乾淨版本與回歸

用 `git archive 6f71706` 匯出至新的暫存目錄，無工作樹未追蹤圖檔、日誌或建置產物。使用現有 UCRT64 工具鏈。

|檢查|結果|
|---|---|
|原 `build.bat`、正式 exe|編譯成功；直接啟動後 Esc，raylib 記錄正常關窗。這是原骨架。|
|`six/run.bat probe High`、`six.exe pictures`|六件 GLB 與金幣均 OK，High HDR 啟用，輸出 29 PNG。|
|`road/run.bat check`、`pictures`|四檔、24 輪初始化錯誤注入與短測完成；輸出 12 PNG。Low 644,076 bytes／105 Buffer，High 1,381,596 bytes／136 Buffer，卸載後追蹤 33,443 次配置及釋放相抵。|
|獨立缺件目錄|[進階 Shader 缺失](clean-missing-shaders.csv)退 Low 八次；[整個 models 缺失](clean-missing-models.csv)保留 PNG、程式化模型與進階 Shader，均正常清理。|
|52,637 步|純提交 CPU、純提交 GPU、目前 GPU 三個輸出 SHA-256 相同。六種拾取 15／15／15／28／29／14，死亡 53、抵擋 15、通行證消耗 20。|

回歸 SHA-256：`4C5497DD1986AF4B5D6A3F1EA4E559AF5B227C3EA03AACE00DD91AB3A1B24DBC`。工作目錄與基準 `gameplay.c` 正規化 Git blob 均為 `85214702b2530130ba2bdc1a51ed1ef7a457b9bf`。回歸驗證核心與繪圖狀態隔離；校園接入另由截圖及長測覆蓋。

已試編[組長範例](../../../../src/gameplay/INTEGRATION.md)，GCC `-Werror` 通過。MSYS2 本機靜態 raylib 仍需要 GLFW DLL，故免編譯包採動態連結，含兩個 DLL；在僅保留 Windows 系統 PATH 的隔離解壓目錄完成 720p 快測。未在第二台 Windows 電腦、不同 DPI 或驅動環境驗證。
