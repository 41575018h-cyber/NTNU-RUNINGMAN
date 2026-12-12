# NTNU-RUNINGMAN 協作規則

- 使用 C99、raylib 與 Windows GCC。文件與必要註解使用繁體中文，優先採用初學者容易理解的函式與結構體。
- 先閱讀 `README.md` 的分工及座標規格。組員在所屬 `src/player/`、`src/campus/`、`src/gameplay/` 或 `src/ui/` 內開發。公開介面放 `.h`，實作放 `.c`。
- 修改 `src/core/game.h`、`src/main.c`、`build.bat` 或跨模組介面前先與隊長協調。沿用 `Game`、`LaneX()`、`BoundingBox` 和每幀秒數 `dt`，避免各模組重複累加距離。
- 在專案根目錄執行 `.\build.bat run`，確認無編譯警告、三條跑道與角色正常顯示、標線持續移動且 `Esc` 能結束。若缺工具，回報缺件和未完成的檢查。
- 不自行安裝軟體、修改 Windows 安全性設定、讀取專案外私人檔案或修改 Git 身分。不得自行建立分支、commit 或 push。
