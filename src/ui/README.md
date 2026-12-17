# 師大跑酷 UI 預覽

在專案根目錄執行 `.\src\ui\preview.bat`，會編譯並開啟獨立預覽。下列模擬事件僅供 `preview.c` 使用。正式遊戲請執行 `.\build.bat run`，HUD 會顯示實際遊戲資料。

| 按鍵 | 預覽效果 |
| --- | --- |
| M | 靜音／恢復，保留兩項音量 |
| F5 | 重新載入[自訂背景音樂](../../assets/audio/README.md) |
| F6 | 在首頁切到下一組校園風景，重新計時 |
| P | 暫停／繼續，暫停時也能調整音量 |
| J、S、H | 跳躍、滑行、碰撞音效 |
| F、C、空白鍵 | 加分、撿金幣、同時增加兩者 |
| I | 依序模擬六種拾取，可連按查看多個同時生效的道具 |
| B | 模擬消耗已取得的校園通行證 |
| R | 跑酷中打破紀錄 |
| G、N | 以當前成績結算、模擬破紀錄並結算 |
| 1、2、3 | 跑酷中以 5200、8910、11030 分及 37 枚金幣結算 |
| Esc | 離開程式 |

預覽初始最高紀錄為 8910 分。依序按 `1`、再玩一次、`2`、再玩一次、`3`，只有第三次會看到金色標題、獎盃和彩帶。再玩一次後按 `1` 可檢查慶祝效果是否已清除。預覽會保留新的最高分，重開預覽才會回到 8910。

## 首頁校園輪播

`InitUI()` 一次載入 `assets/ui/backgrounds/campus_01.png` 至 `campus_16.png`，依編號兩兩配對，奇數在左、偶數在右。`assets/ui/campus_blend.fs` 依視窗比例分別裁切兩張圖，融合中央 20% 的重疊區。更換素材後請重啟預覽；可在 `ui.c` 的 `DrawPair()` 調整各景的水平焦點。

每組 10 秒，最後 1.5 秒淡入下一組，八組共 80 秒。點擊底部圓點可直接選組，金色代表目前組別。左下角暫以圖片編號標示景點。離開首頁時凍結輪播，返回後接續播放。

缺一張時以另一張填滿，整組缺圖時跳過且圓點停用，全部缺圖時改用程式插畫。若著色器無法載入，則每組只顯示第一張可用圖片。

## 道具與音量

操作說明分「基本操作」與「六大道具與技能」。學生證無敵 5 秒、磁鐵吸金 8 秒、飲料加速 5 秒、考卷雙倍得分 10 秒，通行證在 10 秒內可抵擋一次碰撞。學生證優先保護，重複取得同類道具會刷新時間。獎學金立即入帳 10 枚金幣，只有提示動畫。

設定和暫停頁都能點選或拖曳音量，放開音效滑桿時試聽一次。`M` 保留兩個滑桿數值；設定只保留到程式關閉。`ui.c` 的 `duckLevel`、`duckIn`、`duckOut`、`windGain` 控制衝刺混音；只調整播放增益，配樂音檔與內建串流使用相同比例。

## 接入正式遊戲

- 開窗後呼叫 `InitUI()`，初始狀態設為 `GAME_MENU`。每幀先呼叫 `UpdateUI(&game, dt)`，依回傳值處理狀態。倒數期間維持原狀態，直到收到 `UI_START` 或 `UI_RESTART` 才重設該局並開始跑酷。
- 核心只在跑酷時更新距離及玩法。跳躍、滑行開始及致命碰撞時，分別呼叫一次 `NotifyUI(UI_JUMP)`、`NotifyUI(UI_SLIDE)`、`NotifyUI(UI_HIT)`。
- 在首頁或開局時先用 `SetUIStats()` 傳入本局開始前的 `best`。玩法負責計分與保存紀錄，以「分數嚴格大於本局開始前的最高分」設定 `newRecord`，平手為假。`best` 可顯示更新後的最高分；新局清除 `newRecord`。
- 每幀更新玩法後呼叫 `SetUIStats()`，包含導致遊戲結束的最後一幀。首次以 `GAME_OVER` 呼叫 `UpdateUI()` 前須已送出最終成績。UI 會固定這份成績，只在進入結算時播放一次一般結束音或破紀錄音效。跑酷途中保留新紀錄文字提示。
- 每幀在 `SetUIStats()` 前呼叫 `SetUIItems(state, &items, events, dt)`。`items` 取自 `GetGameplayItemStats()`，重設時傳 `NULL`。`events` 只傳本步的 `GameplayRunResult`，未推進時傳 `NULL`。UI 依 `pickups` 和 `passConsumed` 觸發單次回饋，時間條讀取 `remaining` / `duration`，衝刺看 `speedMultiplier` 與飲料有效狀態。暫停時凍結演出、停止風聲。
- `EndMode3D()` 之後呼叫 `DrawUI(&game)`，關窗前呼叫 `UnloadUI()`。若核心已開啟音訊裝置，請在釋放 UI 後再關閉裝置。

## 素材

`assets/ui/powerups.png` 是從 `assets/gameplay/*_preview.png` 的正面展示擷取、去背後組成的透明圖集。每格 256×256，依 `GameplayItemType` 排成三欄兩列。`InitUI()` 載入一次並產生 mipmap，`ItemIcon()` 共用於道具欄、拾取提示及教學，`UnloadUI()` 釋放。

內建兩首配樂及音效均由 `ui.c` 即時合成，可在 `assets/audio/` 放入自訂配樂。繁體中文字型使用 [justfont 粉圓 2.1](https://github.com/justfont/open-huninn-font/releases/tag/v2.1)，授權見 `assets/ui/LICENSE-huninn.txt`。缺少字型時切換英文。
