# 師大跑酷 UI 預覽

在專案根目錄執行 `.\src\ui\preview.bat`，會編譯並開啟獨立預覽。下列模擬事件僅供 `preview.c` 使用。正式遊戲請執行 `.\build.bat run`，HUD 會顯示實際遊戲資料。

| 按鍵 | 預覽效果 |
| --- | --- |
| M | 靜音／恢復，保留兩項音量 |
| F5 | 重新載入[自訂背景音樂](../../assets/audio/README.md) |
| F6 | 在選單切換白天／夕陽背景，切換時重新讀取圖片 |
| P | 暫停／繼續，暫停時也能調整音量 |
| J、S、H | 跳躍、滑行、碰撞音效 |
| F、C、空白鍵 | 加分、撿金幣、同時增加兩者 |
| I | 取得道具，顯示 8 秒進度條 |
| R | 跑酷中打破紀錄 |
| G、N | 以當前成績結算、模擬破紀錄並結算 |
| Esc | 離開程式 |

## 替換選單背景

替換 `assets/ui/backgrounds/campus_01.png`（預設）或 `campus_02.png`。建議使用 1280 × 720 或其他 16:9 PNG，標題與按鈕由 UI 繪製。視窗比例不同時會等比例置中裁切。按 F6 切到另一張再切回即可更新；兩張都無法載入時會使用原本的程式插畫。

## 接入正式遊戲

- 開窗後呼叫 `InitUI()`，初始狀態設為 `GAME_MENU`。每幀先呼叫 `UpdateUI(&game, dt)`，依回傳值處理狀態。倒數期間維持原狀態，直到收到 `UI_START` 或 `UI_RESTART` 才重設該局並開始跑酷。
- 核心只在跑酷時更新距離及玩法。跳躍、滑行、拾取道具和碰撞成立時，分別呼叫一次 `NotifyUI(UI_JUMP)`、`NotifyUI(UI_SLIDE)`、`NotifyUI(UI_PICKUP)`、`NotifyUI(UI_HIT)`。
- 更新玩法後呼叫 `SetUIStats()`。分數、金幣與紀錄由玩法提供；取得金幣以數量上升判定。`newRecord` 首次變真會播放慶祝音效，該局結束前保持為真，下局重設為假。最高分的保存由玩法負責。
- 呼叫 `SetUIItemTime(剩餘秒數, 總秒數)`，沒有道具時傳入兩個零。暫停時凍結剩餘秒數。
- `EndMode3D()` 之後呼叫 `DrawUI(&game)`，關窗前呼叫 `UnloadUI()`。若核心已開啟音訊裝置，請在釋放 UI 後再關閉裝置。

## 素材

內建兩首配樂及音效均由 `ui.c` 即時合成，可在 `assets/audio/` 放入自訂配樂。繁體中文字型使用 [justfont 粉圓 2.1](https://github.com/justfont/open-huninn-font/releases/tag/v2.1)，授權見 `assets/ui/LICENSE-huninn.txt`。缺少字型時切換英文。
