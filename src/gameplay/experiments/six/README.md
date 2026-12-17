# 六道具獨立展示與效能測試

從專案根目錄啟動，保留 `src` 和 `assets` 的相對位置。Windows 需要專案既有的 GCC、raylib、OpenGL 3.3，**不需要 Blender 或 Python**。批次檔使用 MSYS2 UCRT64 或 PATH 中的 GCC，不安裝套件。

```powershell
.\src\gameplay\experiments\six\run.bat
```

預設編譯後開啟 Auto。按 `Esc` 關閉再重新編譯。也可在專案根目錄直接執行：

```powershell
$env:Path = 'C:\msys64\ucrt64\bin;' + $env:Path
.\build\six.exe live Low
.\build\six.exe probe Medium
.\build\six.exe bench
.\build\six.exe soak
.\build\six.exe endurance
.\build\six.exe pictures
```

每個參數也能直接接在 `run.bat` 後。首次在未知筆電執行建議用 `live Low`；`probe` 接 `Low`、`Medium`、`High` 或 `Ultra`，每次啟動獨立程序。若畫質不可用，以主控台實際選擇為準。

| 操作 | 功能 |
|---|---|
| 左／右 | 切換六種單品 |
| 1／2／3／4 | 單品、6、12、24 件 |
| 5／6／7／8 | 六技能、拾取爆發、通行證抵擋、24 件混合壓力 |
| B／Space | 新舊切換／暫停 |
| F1～F4／A | 固定畫質／重新校準並開啟自動降級 |

`bench` 每組 200 幀、每檔另有 100 次畫質重設；`soak` 每檔新舊各 12,000 幀；`endurance` 每檔新版至少兩分鐘，慢機每批 20,000 幀可能需要更久。測試跑完再關閉。`build/` 會產生帶序號的 CSV 或 `six-previews-N/`，不覆寫驗收圖。故障測試會刻意印出 `unavailable, using Low`，確認後續 `PASS` 及實際量測的檔位。僅靜態 raylib + GLFW3 且能取得 GLAD 繪製函式時才有 Draw Call／三角形計數；動態連結備援填 NA。

請組員回傳 CSV、各 `probe` 輸出、顯示晶片與驅動、電源模式和是否接電。測試期間避免同時執行其他 GPU 工作。參見[驗收報告](../../../../assets/gameplay/experiments/six/REPORT.md)。

## 程式與資產

- `six.c` 啟用 `SIX`，沿用 `../student_id/lab.c` 的單一畫質、配置、後處理、計時和 Auto；`gallery.inc` 負責模型、場景和粒子，`measure.inc` 負責畫面與測試。實驗直接包含既有 `gameplay.c`，不要另外連結它，也不要將這些測試入口加入正式建置。
- 五種新模型各有同名 Python 腳本，依賴同目錄 `workshop.py`。只有重新建模才需要 Blender 5.3.1。例：`& 'C:\Program Files\Blender Foundation\Blender 5.3\blender.exe' -b --factory-startup --python-exit-code 1 --python assets/gameplay/models/energy_drink.py`。會重建同名 `.blend`、`.glb` 及 Blender PNG；獎學金也會輸出 `reward_coin.glb`。手工調整過的檔案先另存。
- GLB 的材質順序對應 `finishes`，更新模型時一併檢查；本機 raylib 載入後金屬度和粗糙度讀值為零，所以使用與建模腳本相同的設定。貼圖使用第一個 UV 通道。

## 重現補充核心回放

在專案根目錄使用 **cmd.exe**，GCC 須已位於 PATH。以下只把基準版原始碼輸出至 `build`，不切換分支。

```bat
if not exist build mkdir build
git show cd1ca13:src/gameplay/gameplay.c > build\gameplay-baseline.c
set "flags=-std=c99 -Wall -Wextra -Werror -O2 -isystem src -Ibuild -Isrc/gameplay"
gcc %flags% -DBASELINE src/gameplay/experiments/six/replay.c -o build/baseline.exe -lraylib -lm
gcc %flags% src/gameplay/experiments/six/replay.c -o build/now.exe -lraylib -lm
build\baseline.exe > build\baseline.log
build\now.exe > build\now.log
fc /b build\baseline.log build\now.log
```
