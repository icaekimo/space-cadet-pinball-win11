# 3D Space Cadet Pinball — Windows 11 64-Bit 原生單檔版

致敬經典 Windows XP「3D 太空彈珠台 (Space Cadet)」的純原生 **Windows 11 64-bit** 單檔可執行檔（`.exe`），使用 C++17 與 Windows 原生 Win32 / GDI+ / WinMM 開發，**完全零外部 DLL 相依套件**，免安裝、點兩下即可遊玩。

## 執行方式（Windows 11 64-Bit）

1. 直接下載或複製 [`dist/SpaceCadetPinball.exe`](dist/SpaceCadetPinball.exe) 到 Windows 11 電腦上。
2. 點兩下執行即可開始遊戲（不需安裝任何執行環境或 DLL）。
3. 最高分紀錄會自動儲存於 `%LOCALAPPDATA%\SpaceCadetPinball\highscore.txt`。

> 若 Windows SmartScreen 因未簽署憑證顯示提示，點選「其他資訊」→「仍要執行」即可（完整原始碼皆附於 `src/` 目錄中，亦可自行重新編譯）。

## 操作按鍵

| 按鍵 | 功能 |
| :--- | :--- |
| `Z` / `←` / `左 Shift` | 左側檔板（同時向左輪換頂部 A/B/C 燈號） |
| `/` / `→` / `右 Shift` | 右側檔板（同時向右輪換頂部 A/B/C 燈號） |
| `空白鍵 (Space)` / `↓` | 按住蓄力拉桿、放開發射（亦可直接用滑鼠拖曳右側拉桿） |
| `X` / `.` / `↑` | 晃動機台（右／左／上，過度晃動會觸發警告與 TILT 鎖定） |
| `P` | 暫停／繼續遊戲 |
| `M` | 靜音／開啟復古合成音效 |
| `F2` / `R` | 重新開始新局 |
| `F11` | 切換全螢幕／視窗模式 |
| `Esc` | 退出全螢幕或暫停 |

## 完整彈珠台機關

- **拉桿蓄力發射與單向活門**：按住蓄力控制力道並透過頂部圓弧滑道進入主戰場，單向活門防止球倒流回發射道。
- **左右機械檔板**：480–720Hz 高精度子步進（12 substeps）剛體旋轉碰撞，支援接球（Cradling）與精準瞄準射擊。
- **4 顆星際能量彈跳菇（Bumpers）**：撞擊反彈並閃爍能量衝擊波，每累積 10 次撞擊自動升級反應爐等級（最高 Lv.4）提高得分。
- **頂部 A / B / C 穿梭燈道（Rollovers）**：全部點亮即可提升得分倍率（`2X` → `3X` → `4X` → `5X` → `8X` → `10X`）。
- **超空間彈射軌道（Hyperspace Ramp）**：從右檔板高速射入左上發光入口，彈珠將沿高架軌道滑行並精準送回左內道接續連擊（Combo）！
- **右側黑洞彈射槽（Wormhole）**：吸入充能後強力彈射回彈跳菇群，同時補充左側 Kickback 或延長中央回球護盾。
- **左側能量靶標群（Drop Targets）**：擊倒全部 3 個靶標可獲得大量分數，並同時啟動「左側雷射防掉護欄」與「中央重力護柱」。
- **雙重防掉球機制（Kickback & Re-Entry Shield）**：
  - **左側雷射彈射護欄（Left Kickback）**：每球預設啟動，掉入左外道時自動將球彈回場內。
  - **中央回球護盾（Re-Entry Shield）**：每球開局 12 秒內若掉球將自動重新發射救球。
  - **中央重力護柱（Gravity Post）**：清除左側 3 顆靶標後短暫升起於兩檔板中央，直接物理彈回中路漏球。

## 專案結構與自行編譯

```text
space-cadet-pinball/
├── dist/
│   └── SpaceCadetPinball.exe   # Windows 11 64-bit 靜態單檔執行檔
├── src/
│   ├── physics.h / physics.cpp # 獨立可攜式 C++17 物理引擎與遊戲狀態機
│   ├── renderer.h / renderer.cpp # Win32 GDI+ 雙緩衝太空繪圖與 HUD 儀表板
│   ├── audio.h / audio.cpp     # WinMM 多聲道即時復古合成音效引擎
│   ├── main.cpp                # Windows 11 深色標題列、Per-Monitor V2 HiDPI 主視窗
│   ├── app.manifest            # Windows 11 64-bit DPI 宣告清單
│   ├── resource.rc             # 應用程式圖示與版本資訊資源
│   └── pinball.ico             # 客製太空彈珠圖示
└── build.sh                    # MinGW-w64 交叉編譯腳本
```

### 重新編譯（Linux / WSL / MSYS2 + MinGW-w64）

```bash
./build.sh
```
