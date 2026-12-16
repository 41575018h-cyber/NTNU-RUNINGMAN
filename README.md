# NTNU-RUNINGMAN

以國立臺灣師範大學和平校區為背景的第三人稱 3D 無限跑酷期末專題。使用 C99、raylib、Windows、GCC 與 VS Code。

啟動後點選「開始遊戲」，倒數結束後在三條跑道上收集金幣、避開障礙物。每跑完 1 公尺得 10 分，每枚金幣得 50 分。每 100 公尺加速 1 公尺／秒，上限為 16 公尺／秒。撞到障礙物後結算，最高分保留到程式關閉。道具欄目前為預留介面。

- `A` / `D` 或左右鍵換道，`W` / 空白鍵 / 上鍵跳躍，`S` / 下鍵滑行或快速落地。
- `P` 暫停或繼續，也可使用畫面按鈕。暫停與結算時可重新開始或返回首頁。
- `F6` 切換首頁背景，`M` 靜音，`F5` 重載配樂，`Esc` 離開遊戲。

## Windows 開發環境

建議全組使用同一套 MSYS2 UCRT64 工具鏈，避免混用不同版本的 GCC 和 raylib。

1. 從 [MSYS2 官方網站](https://www.msys2.org/) 下載並依指示安裝，預設位置為 `C:\msys64`。
2. 開啟 **MSYS2 UCRT64** 終端機，執行 `pacman -Syu`。若提示關閉終端機，重新開啟 UCRT64 再跑一次，直到更新完成。
3. 在同一種終端機安裝 [GCC](https://packages.msys2.org/package/mingw-w64-ucrt-x86_64-gcc) 和 [raylib](https://packages.msys2.org/package/mingw-w64-ucrt-x86_64-raylib)，並檢查版本：

```sh
pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-raylib
gcc --version
pacman -Q mingw-w64-ucrt-x86_64-raylib
```

## 編譯與啟動

在 VS Code 開啟專案根目錄，用 **PowerShell** 執行：

```powershell
.\build.bat run
```

只編譯請用 `.\build.bat`，成功後產生 `build\NTNU-RUNINGMAN.exe`。腳本只在執行期間將 UCRT64 的 `bin` 加入 PATH，讓遊戲找到 raylib 等 DLL。直接雙擊 exe 若缺少 DLL，請用上述 `run` 指令啟動。此版本供開發使用，尚未打包成獨立發行版。

若 MSYS2 安裝在其他位置，請先在同一個 PowerShell 視窗指定路徑，例如：

```powershell
$env:UCRT64_DIR = 'D:\msys64\ucrt64'
.\build.bat run
```

若出現 `raylib.h` 或 `-lraylib` 找不到，確認 GCC 和 raylib 都安裝在同一個 UCRT64 環境。腳本不需要 Make。

## 四人分工

| 分支 | 負責目錄 | 後續工作 |
| --- | --- | --- |
| `feature/player` | `src/player/` | 學生模型、動畫、換道、跳躍、下滑 |
| `feature/campus` | `src/campus/` | 地圖、障礙物、行政大樓、禮堂、普字樓、日光大道、圖書館 |
| `feature/gameplay` | `src/gameplay/` | 碰撞反應、分數、金幣、道具 |
| `feature/ui` | `src/ui/` | 選單、介面、音效、特效 |

隊長維護 `src/main.c`、`src/core/game.h` 與 `build.bat`。組員從各自分支提出 Pull Request 到 `main`，附上編譯結果與操作方式。新增 `.c` 檔要同步通知隊長加入編譯清單。

## 共用規格

- **座標**：一單位約一公尺。朝畫面右方為 +X、向上為 +Y、前進為 -Z，地面 Y = 0。三道編號 `0、1、2`，用 `LaneX()` 取得中心 X 座標 `-3、0、3`。
- **移動**：角色腳底中心起點為 `(0, 0, 0)`，固定 Z = 0。`main` 每幀以 `distance += speed * dt` 累積距離，初速 8 公尺／秒，`dt` 單位為秒。場景物件若起初在前方 20 公尺，目前 Z 即 `game.distance - 20.0f`，繪圖和碰撞都用這個位置。
- **狀態**：`Game` 集中存放狀態、角色、速度及距離。從 `GAME_MENU` 開始，僅在 `GAME_RUNNING` 更新玩法。`GAME_PAUSED` 凍結進度，`GAME_OVER` 顯示結算。
- **碰撞**：`PlayerBounds()` 回傳世界座標盒，`CampusGetObstacleBounds()` 回傳 Z 軸為絕對里程的盒，交由 `GameplaySweepHit()` 判斷幀間碰撞。Campus 內部跑道編號為 `-1、0、1`，對應共用編號減一，間距皆為 `LANE_WIDTH`。
- **畫面**：`main` 負責開窗、相機和繪圖順序。校園與角色在 3D 模式內繪製，UI 在離開 3D 模式後繪製。
