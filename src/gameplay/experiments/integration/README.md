# 校園整合測試與低階筆電量測

## 校園 VFX 驗收

```powershell
.\src\gameplay\experiments\integration\run.bat live 720
.\src\gameplay\experiments\integration\run.bat tour 720 2
.\src\gameplay\experiments\integration\run.bat vfx 720 2
```

`live` 手動遊玩。`tour` 以每秒 60 步自動換道，約 44 秒看完六次拾取、護盾抵擋及收尾；不要同時按方向鍵或暫停，Esc 可退出。`vfx` 以同一路線在隱藏視窗取樣，於印出的測試目錄 `vfx/` 產生完整 PNG、640×360 連續畫面、`route.csv` 和 `timing.csv`。兩個重播模式使用第三參數 `0` Low、`1` Medium、`2` High（預設）、`3` Ultra；要求的檔位不可用時不以較低畫質冒充。免編譯包解壓後改用 `.\integration.exe tour 720 2`。重播針對指定校園快照與種子，沒有寫入道具、技能、障礙或分數。

[六道具前後圖、動畫與實測](../../../../assets/gameplay/experiments/vfx/REPORT.md)

## 組員：使用免編譯包

解壓整個 `GameplayTest.zip` 到可寫入的目錄，開啟該資料夾的 PowerShell。Windows x64、UCRT、OpenGL 3.3；不用 Git、GCC 或 Blender。雙擊 `integration.exe` 可以玩。效能測試使用隱藏視窗，請等待程式返回。

```powershell
.\integration.exe live 720
.\integration.exe quick 720
.\integration.exe quick 1080
.\integration.exe soak 720
```

每次測試後先將 `report.txt`、`results.csv`、`events.csv` 複製到另一個資料夾，再跑下一次，避免同目錄覆寫。只回傳這三個檔案即可。檔案包含 CPU、GPU、OpenGL、實體 RAM、測試參數和量測結果，不存帳號、電腦名稱、完整路徑或原始系統日誌。沒有網路傳輸。若 `status` 不是 `completed`，請保留現有檔案並註明中斷。

## 開發端：從根目錄執行

需 Git 物件 `cddfcb08522546090e9bcead5124cac3cf9e9d49`、Windows tar、PowerShell、MSYS2 UCRT64 GCC 與 raylib。可設 `UCRT64_DIR`，預設 `C:\msys64\ucrt64`。避免在沒有該提交的淺層副本執行，改用測試包。

```powershell
.\src\gameplay\experiments\integration\run.bat live 720
.\src\gameplay\experiments\integration\run.bat pictures 720
.\src\gameplay\experiments\integration\run.bat quick 1080
.\src\gameplay\experiments\integration\run.bat soak 720
.\src\gameplay\experiments\integration\run.bat package
```

腳本用 `git archive` 取出指定版本的 Campus、Core、Player、UI 和 UI／音訊素材，搭配工作目錄中的 Gameplay。每次新建 `%TEMP%\opencode\integration-<GUID>`，實際位置印在終端。`package` 將執行檔、本機 UCRT64 的 `libraylib.dll` 和 `glfw3.dll`、必要資源與 Shader 打成 ZIP，請傳整包。若工具鏈 DLL 相依性不同須另驗證。腳本不會取得遠端檔案或切換分支。

## 操作及量測

- `live`：滑鼠操作選單，A/D 或左右換道，W／上／Space 跳，S／下滑行，P 暫停，M 靜音，Esc 離開。F1～F4 固定畫質、F7 Auto、F8 顯示／關閉六道具壓力快照。標題有 PREVIEW 時，畫面刻意集中六道具，碰撞仍按核心物件計算；正常遊玩請關閉。
- `pictures`：自動測試選單、奔跑、四檔快照、暫停、目標換道、通行證、死亡、重新開始、縮放與超時降級。請勿操作。此模式要求四檔都可用；不適合作為低階筆電的通過標準。
- `quick`：每檔預熱 30 幀，再各量至少 5 秒，最後校準 Auto 並量 5 秒。`soak`：同樣先測四檔，Auto 階段改為連續 30 個至少 30 秒的區段。兩者都可用 `720` 或 `1080`。固定每幀模擬 1/60 秒，死亡自動重開，採實際 Campus、Player、UI、金幣與六道具壓力快照，沒有 60 FPS 上限。每檔有不同幀數，跨檔小差異不代表可靠排名。
- `results.csv`：請求／實際起迄檔位、解析度、幀數、秒數及平均 FPS。1% Low = 1000 ÷ 最慢 1% 幀的平均毫秒（筆數向上取整）；P95／P99 使用最近秩。CPU 是繪製與批次提交的牆鐘時間，含可能的驅動等待；GPU 用 `GL_TIME_ELAPSED`，無有效樣本為 -1。同步讀回會影響吞吐量，兩者不可相加。總幀時間另含更新、同步和交換。每 60 幀取樣行程 Working Set 及 Private Bytes，顯示區間取樣峰值，不是 VRAM。
- `events.csv`：初始化、素材缺件、警告類別、要求與實際檔位、Auto 選擇、降級及完成狀態。起始視窗建立失敗時可能無 GPU 資訊；原生程式或驅動直接終止可能缺末列。若要求 High 而實際 Low，請按 Low 解讀。

[本機驗收報告](../../../../assets/gameplay/experiments/integration/REPORT.md) · [組長整合範例](../../INTEGRATION.md)
