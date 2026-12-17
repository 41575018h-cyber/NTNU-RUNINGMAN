# 六道具校園 VFX｜實機對照

基準 `a8352ce`，校園模組沿用整合測試的 `cddfcb0`。以下每組左舊、右新。第一排學生證、磁鐵；第二排飲料、考卷；第三排通行證、獎學金。合圖僅裁切並等比放大，連結為原始 1280×720 High，包含中文 HUD 與正式鏡頭。

![同一時點的局部對照](comparison.png)

## 正常生成與拾取

測試駕駛指定 `player.lane`，由既有 Player 移動，Campus 提供障礙，Gameplay 自行生成、拾取、計分、抵擋與消耗。每步 1/60 秒；`GPScene` 的預覽參數一律 NULL。High 前後及新版四檔共用[相同事件表](route.csv)；152 筆取樣的 tick、里程、X、速度、分數、金幣完全相同。截圖不取自 F8。部分技能自然重疊，例如拾取學生證時磁鐵尚未結束、獎學金期間考卷仍有效。

|道具與拾取里程|拾取後 0.1 秒|持續／獎勵中段|結束／消耗後 7 步|強化後動態|
|---|---|---|---|---|
|師大學生證 365.51 m|[前](before/0-pickup.png)／[後](after/0-pickup.png)|[前](before/0-active.png)／[後](after/0-active.png)|[前](before/0-end.png)／[後](after/0-end.png)|[動圖](0-motion.png)|
|學分磁鐵 304.46 m|[前](before/1-pickup.png)／[後](after/1-pickup.png)|[前](before/1-active.png)／[後](after/1-active.png)|[前](before/1-end.png)／[後](after/1-end.png)|[動圖](1-motion.png)|
|能量飲料 118.49 m|[前](before/2-pickup.png)／[後](after/2-pickup.png)|[前](before/2-active.png)／[後](after/2-active.png)|[前](before/2-end.png)／[後](after/2-end.png)|[動圖](2-motion.png)|
|滿分考卷 177.40 m|[前](before/3-pickup.png)／[後](after/3-pickup.png)|[前](before/3-active.png)／[後](after/3-active.png)|[前](before/3-end.png)／[後](after/3-end.png)|[動圖](3-motion.png)|
|校園通行證 56.40 m|[前](before/4-pickup.png)／[後](after/4-pickup.png)|[前](before/4-active.png)／[後](after/4-active.png)|[前](before/4-end.png)／[後](after/4-end.png)|[動圖](4-motion.png)|
|幸運獎學金 246.39 m|[前](before/5-pickup.png)／[後](after/5-pickup.png)|[前](before/5-active.png)／[後](after/5-active.png)|[前](before/5-end.png)／[後](after/5-end.png)|[動圖](5-motion.png)|

學生證抵擋：[原始](before/0-hit.png)／[強化](after/0-hit.png)，接觸後 10 步。一般中段取拾取後 45 步；獎學金是一次性獎勵，以演出第 31 步為中段。動圖為 APNG，請用支援的瀏覽器開啟。每 6 步取一張，播放前 1.6 秒，再跳接收尾；不是全長影片。要看不中斷的實際速度，執行 `.\src\gameplay\experiments\integration\run.bat tour 720 2`。

## 視認問題與對策

- **透視與像素**：攝影機 `(0,4,7)` 朝 `(0,1,-5)`、垂直視角 55°，720p 焦距約 692 px。角色中心前向深度約 7.5 m，每公尺約 92 px；深度 18 m 時只剩約 38 px/m。舊星點半徑 .046 m，近身全長約 8.5 px，但 `.013 m` 半寬配合 `exp(-95d²)` 的亮芯半高全寬僅約 .20 px（估算，未含柔光）。新版近身星芒半徑約 .077～.168 m，長約 14～31 px，四向漸尖、有色外緣與亮芯分開。近距道具裝飾也放大，原有 18 m LOD、95 m 遠裁與視錐判斷不變。
- **路面對比**：飲料持續幀的路面為 RGB(233,226,208)。在原圖左拖尾 `x=510..619` 橫切，任一通道與路面差至少 25 的像素，`y=581/600/620` 由 1／1／1 變為 49／19／8。這是局部對比樣本，包含火星及多條線，不等於單條線寬。
- **材質**：加色混合在米白地面會沖淡紅、藍、橘等色相。High 的亮部擷取從 1.12 起、合成保留 34% 光暈，超過 .68 的色彩會壓縮。未提高全場 Bloom，改用透明混合讓彩邊保留色相，局部亮芯仍能觸發 HDR。Medium 走既有 LDR；Low 使用無特效 Shader 的幾何弧線、星形與速度條，無額外 FBO。
- **位置與遮擋**：保留深度測試，近景箱子仍能擋住身體與部分碎片。電弧、雙色磁場、星光與破盾碎片往左右展開；腳底效果貼近路面，尾焰朝鏡頭延伸。高畫質學生證增加六角流光及擴散衝擊波，通行證用翠綠旋轉帶和碎片。UI 最後繪製。沒有全螢幕閃光。
- **速度與時間**：實際飲料段為 11.7 m/s，0.1 秒就前進 1.17 m；舊 1.42 m 細尾線辨識時間短。主尾長度改為約 2.02±.19 m，另有流動火星。磁鐵用 0.38 秒吸附軌跡中前約 .11 秒的位置拉尾。考卷 ×2 上下浮動，獎學金沿兩側拋出金幣，落下後縮小。原本多數技能到期即停止繪製，非遠裁誤判；現有 .48 秒拾取爆發、.42 秒收束，通行證消耗沿用核心 .48 秒破裂訊號。這些只影響畫面，沒有延長技能。
- **成本**：保留固定 96 格池、每批 0／16／48／96 星點上限。弧線與碎片為有界的批次幾何，不以新增貼圖、模型或逐幀配置製造效果。High／Ultra 使用原有護盾球體，Ultra 加細曲線、拖尾、星光及金幣雨。

## 效能與核心回歸

RTX 3060 Ti，i7-12700K，OpenGL 3.3，Windows GCC。隱藏視窗，固定路線各 2,614 幀，每步繪製及同步，另行截圖和寫檔不計時。先舊後新，再新舊、舊新，取各三輪中位數。CPU 為提交牆鐘，GPU 為 `GL_TIME_ELAPSED`，不可相加。

|High 同一路線|[原始](before.csv)|[新版](after.csv)|差額|
|---|---:|---:|---:|
|每幀 ms|3.28742|3.29721|+0.00979|
|CPU 提交 ms|2.81277|2.82430|+0.01153|
|GPU ms|2.41638|2.41287|−0.00351|

差距小於輪間波動。其他檔位路線單次紀錄：[Low](low.csv)、[Medium](medium.csv)、[Ultra](ultra.csv)。另測既有 `quick 720` 六道具同屏壓力快照：[前](stress-before.csv)／[後](stress-after.csv)。平均 FPS：Low 318.86 → 319.29、Medium 303.27 → 305.13、High 288.98 → 280.12、Ultra 267.98 → 253.77；Ultra 的 GPU 時間 2.871 → 3.225 ms。單次短測不能外推其他硬體。Auto 兩次皆選 Ultra。

`experiments/six/replay.c` 以 `-DGPU_REPLAY`、C99、`-Werror` 重新執行，52,637 行，SHA-256 `4C5497DD1986AF4B5D6A3F1EA4E559AF5B227C3EA03AACE00DD91AB3A1B24DBC`，與原基準相同。拾取 15／15／15／28／29／14，死亡 53、學生證抵擋 15、通行證消耗 20。`gameplay.c` 僅在只讀快照補充拖尾取樣。未重跑 30 分鐘壓測或低階硬體測試。
