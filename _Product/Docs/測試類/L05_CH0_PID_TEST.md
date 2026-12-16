# CH0 PID 固定 MV 串接測試

> 2026-12-16：舊固定MV測試API保持相容，但排程改為獨立Control分支。新增CH0組裝可在明確綁定後把測試MV交給PWM；未Configure仍無實體輸出。固定MV依然不是正式PID。詳見 [組裝說明](../功能類/L05_CHANNEL_ASSEMBLY.md) 與 [驗證紀錄](L05_CHANNEL_ASSEMBLY_TEST_REPORT.md)。

## 摘要

2026-11-02 容量設定修正：使用者啟用 PID 測試後出現 `APP payload exceeds OTA1 capacity`。其連結命令含 GCC `-flto -O0`，而 `-Os`／`-flto` 另以 `-Xlinker` 傳給 ld。本次將 Debug／Release 的 MCU C Linker「Link-time optimization level」明確設為 Optimize for size（GCC `-Os`），並移除誤放在 ld 參數中的兩項旗標；Debug C Compiler 也明確選擇 Optimize for size。這是修正 LTO 設定，尚無重建後映像可證明容量已通過。

原 APP 分區仍為 104 KiB（106496 bytes），OTA1 的 48-byte 標頭限制保留，最大 payload 為 106448 bytes。以目前 8000h 起址計算，`_image_end` 須不超過 21FD0h；記憶體表的 100.00% 不能用來推算精確超出多少。未調大分區、未移除斷言或停用其他功能。

MCUXpresso 本機手動修正位置：Project Properties → C/C++ Build → Settings → MCU Linker → Link-time optimization，保留 Enable LTO，將 Link-time optimization level 設為 Optimize for size（-Os）；MCU C Compiler → Optimization 也設為 -Os。Other linker options 中移除以 `-Xlinker` 傳入的 `-Os`／`-flto`，但保留 OTA linker script。Clean／Build 後確認最終 GCC 命令使用 `-flto -Os`，而非 `-flto -O0`。最佳化可能使 Debugger 的區域變數或單步位置難以觀察；先以可查詢的診斷資料判定鏈是否運作。

依據：[GCC 10 最佳化與 LTO 說明](https://gcc.gnu.org/onlinedocs/gcc-10.1.0/gcc/Optimize-Options.html)。XML 設定已檢查，目標 ARM 工具鏈不在本環境，實際 Flash 餘量仍待使用者重建；若仍失敗，需以最新 map 的 `_image_end`、各 section 及符號大小決定下一步裁剪，不繞過 OTA 容量保護。

2026-11-02 Redlib 連結修正：PV adapter、折線核心／包裝及斜率／限幅改用不依賴 Redlib 分類符號的有限值檢查，處理 `undefined reference to __isfinitef／__isfinited`。Host 單元與整合回歸通過；更新後需 Clean／Build，ARM 最終連結與 MCU 尚待確認。詳細見 [相容處理與測試紀錄](../../../_Modules/PlatformCore/L04_FunctionBlock/Utility/FbFinite.md)。

2026-10-30：已建立 CH0 Sensor Snapshot → L05 既有 Alarm／Logic 鏈內 PID callback → ProductPidControllerAdapter → L04 FbPid 固定 MV 測試後端 → L05 診斷查詢。Host 整合與 ASan／UBSan 通過；原 CKLIB 封裝 mock 測試、Alarm／Logic／PV 串接回歸通過。本輪尚未執行 MCU 編譯或目標板實測。

這是資料與呼叫鏈的測試，沒有 PID 算法，也不連結 CKLIB archive，不會自動呼叫 PWM／DAC／DO。實體 CKLIB 的架構相容性仍須另外解決。本版只接 CH0 原始溫度快照，不沿用 Alarm 的 RAW／PROCESSED 選擇，不修改原始量測值。

## 編譯與預設狀態

2026-11-02：目前 **Debug 組態明確用於固定 MV 串接測試**，C／C++ 編譯器已加入下列兩個巨集，且 linker Libraries 已移除 `cklib`。不再要求使用者每次更新 `.cproject` 後手動移除。Release 未變更，保留正式 CKLIB 路徑；目前 archive 不相容 Cortex-M33，Release 仍須等相容庫才能連結驗證。

Header 的兩個巨集預設值仍為 0；Debug 組態透過專案編譯參數一致指定為 1：

```text
FB_PID_TEST_BACKEND=1
PRODUCT_PID_CH0_TEST_ENABLED=1
```

第一個選擇 L04 固定 MV 後端，第二個註冊 CH0 L05 測試鏈。不能只在單一 `.c` 定義，因為 FbPid_t 的測試欄位依編譯巨集決定；修改設定後須 Clean／Rebuild。僅啟用 L05 而未選擇 L04 測試後端會編譯失敗。本次修改現有 Debug，沒有新增組態，也沒有變更 Release 或其他本機自建組態。

重新載入 IDE 的專案設定，確認目前 Active Configuration=Debug，再執行 Clean／Build。編譯命令須有兩個 `-D...=1`，最終連結命令須有 `-flto -Os` 且沒有 `-lcklib` 或直接指定 `libcklib.a`。`-L.../CKLIB/Lib` 僅是搜尋路徑，本身不會讀取 archive，不需因此刪除目錄或庫檔。若 Console 仍有 `-lcklib`，確認 IDE 未快取舊設定或另有手動加入的 linker 選項。

測試後端只接受 PID＋HEAT、AT target=PID 的設定；不模擬 AUTO_TUNE／ON_OFF／PID_FB，亦拒絕一般 SetParameter，避免把固定 MV 誤認為算法或整定結果。預設固定 MV=0、enable=false；不因編譯測試後端就開始發出有效 MV。

## 呼叫位置與週期

目前20ms產品順序為 **Control callback（CH0 PID adapter）** → Alarm／Logic callback → 輸出仲裁callback。Controller不註冊為Alarm adapter的pid_step，不在其他位置重複運算；每次接收Control callback提供的實際elapsed_ms。未ConfigureCh0Assembly時，本頁測試仍只產生診斷、不寫PWM。

PV 來源為 CH0 的原始 Sensor Snapshot。L05 檢查溫度型別、valid、input_error、conversion_flags、處理時間戳有效性及 200ms 資料年齡；來源取得失敗不補假 PV。原始時間戳與序號共同保留，重複發布不能刷新有效期限。此時間戳沿用「樣本首次處理時間」，不是 ADC 精確擷取時間。

PV／SV 公開刻度均為 0.001°C；固定 MV 使用 0.1%。測試後端不使用 PV／SV 進行數值控制，因此改變 PV／SV 不會改變固定 MV；資料品質仍決定輸出是否有效。

## 設定與查詢 API

### SWD／Expressions 觀察（保留 Os／LTO）

2026-11-02：內部 adapter／Input 在最佳化後可能顯示 optimized out，不能以其中 `_Bool` 顯示 235 就判定記憶體損壞或有效 true。新增下列 volatile 控制值與快照，避免直接觀察或改寫最佳化的內部物件。尚待目標板實測。

| 運算式 | 用途 |
|---|---|
| `g_ch0_pid_test_enable` | uint32，只有寫 1 才啟用；0 或其他數值停用；預設 0 |
| `g_ch0_pid_test_sv` | int32，0.001°C；SV 請求影子值，初始 0 但尚未接受設定；主迴圈經統一入口驗證，拒絕時回復舊目標 |
| `g_ch0_pid_test_sv_result` | 最近一次 SWD SV 請求的 `ProductChannelSvResult` |
| `g_ch0_pid_test_mv` | int32，0.1%；預設 0，合法 0～1000；超範圍輸出無效 |
| `g_ch0_pid_test_reset` | uint32，寫 1 送出一次重置，取樣後清回 0 |
| `g_ch0_pid_test_watch.input` | 最後一次 provider 的 PV／SV／序號／有效性 |
| `g_ch0_pid_test_watch.controller.output` | MV、valid、status 及錯誤 |
| `g_ch0_pid_test_watch.controller.callback_count` | 執行次數 |
| `g_ch0_pid_test_watch.controller.last_elapsed_ms` | 本次週期 |

先等待 L03 發佈有效的溫度設定量程，並以 Configure 完成設定通知要求的明確確認。之後可在暫停時設定 enable=1、sv=30000、mv=100，再 Resume 約 1 秒後 Suspend。快照應顯示真實 PV、SV=30000、有效時 MV=100。不要修改 watch，它是每次 callback 完成後更新的結果副本；setter 後的立即狀態以 Get API 為準，watch 要等下一 callback。volatile 不提供跨執行中多欄位讀取的一致性，應暫停後讀取／修改，不以 Live Watch 的混合時間資料判斷。

Host 已補測 SWD 控制值、單次重置、非法 MV／enable 與快照更新；ASan／UBSan 通過，另以 Host LTO 編譯並確認五個 SWD 全域符號保留。這不代表已驗證 ARM Debugger 的載入、符號顯示或目標板時序。

所有 API 在主迴圈中序列呼叫，不從 ISR 或多個執行者同時呼叫。

| API | 用途與限制 |
|---|---|
| `ConfigureCh0PidTest(enable, sv, mv)` | 設定測試 SV、固定 MV 及開關；完整名稱為 `ProductFbScheduleIntegration_ConfigureCh0PidTest`。SV 先經統一 SetChannelSv 驗證目前名義量程及相對警報有效界限，另受原有 -200000～3000000 限制；MV 0～1000；非法設定不變更現況。有效設定立即清空舊輸出，下一排程才運算 |
| `ResetCh0PidTest()` | 完整名稱同前綴；立即清空舊輸出，並在下一排程送出一次 RESET。該次不產生有效 MV，後續有效週期恢復固定值 |
| `GetCh0PidTest(&diagnostics)` | 完整名稱同前綴；取得最後 provider 輸入、adapter 診斷及 `fixed_mv_test_backend=true`。輸入是最後一次取樣的診斷，不是 setter 的立即回讀 |

在 `ProductFbScheduleIntegration_Init()` 後，等待 L03 已發佈設定量程、L05 Process 已消費設定通知，再由主迴圈的單次測試入口加入（不要每輪重複 Configure）：

```c
#if PRODUCT_PID_CH0_TEST_ENABLED
/* SV=30.000 C; fixed MV=10.0%; no physical output in this test chain. */
if (!ProductFbScheduleIntegration_ConfigureCh0PidTest(true, 30000, 100)) {
    /* 交由既有應用程式錯誤處理；不要忽略設定失敗。 */
}
#endif
```

上例為測試入口的使用方法，未自動插入產品啟動流程。產品既有排程初始化仍會把測試 enable 設為 false；重複 Init 也會重新停用並清除歷史。

透過 `GetCh0PidTest()` 觀察 `input.pv`／`input.sv`、`controller.last_elapsed_ms`、`callback_count`、`output.mv[0]`、`mv_count`、`output.valid` 及 `last_status`。有效運算時 MV1=100、mv_count=1、valid=true；MV2=0、auto_tune_completed=false。

## Host 測試摘要與細則

在專案根目錄執行（需要 C99 編譯器；CC 環境變數可指定）：

```text
python _Product/Tests/run_ch0_pid_test.py
python _Product/Tests/run_ch0_pid_test.py --sanitize
```

腳本只對這次編譯加入測試巨集，不修改 IDE 組態。測試以可控制的 Sensor Snapshot 替身驗證完整資料鏈；MCU 才會使用真正 Sensor 服務。測試程式為 `_Product/Tests/Integration/test_product_ch0_pid_test.c`。

### Windows 找不到編譯器（WinError 2）

若錯誤發生在 `subprocess.run(cmd)` 啟動階段，表示編譯命令無法啟動，尚未執行 FB 測試。Python 本身不包含 C 編譯器。可在 PowerShell 先檢查：

```powershell
Get-Command cc, gcc, clang -ErrorAction SilentlyContinue
```

2026-11-02：腳本新增自動尋找 PATH 中 gcc／clang／cc（Windows 順序），也檢查 C:/msys64 下標準 UCRT64／MINGW64 GCC 路徑；不會自行安裝工具。可明確指定已存在的 Host 編譯器：

```powershell
python _Product/Tests/run_ch0_pid_test.py --cc "C:\msys64\ucrt64\bin\gcc.exe"
```

上述為範例路徑，請以實際安裝位置為準。`--cc` 接受單一執行檔路徑；優先順序為 --cc → CC 環境變數 → 自動尋找，明確指定無效時會報錯，不靜默換另一個編譯器。CC 可保留編譯器旗標，完整路徑與空白需正確引用。找不到編譯器時提供簡短錯誤說明，不再只有 WinError traceback。

MCUXpresso 的 `arm-none-eabi-gcc` 編譯的是 MCU 程式，不能用來產生 Windows 可執行的 Host 測試。腳本會拒絕明確指定該交叉編譯器。如果 Windows 編譯器不支援 ASan／UBSan，先不加 `--sanitize`；未啟用的 sanitizer 不列為通過。此輪腳本回歸在 Linux 執行，Windows 實際環境仍待確認。

| 測項 | 預期結果／本次結果 |
|---|---|
| 未初始化與預設停用 | 設定被拒絕或輸出無效；通過 |
| PV／SV 刻度與固定 MV | 25123／30000 原值傳遞，MV=100；通過 |
| 週期與重複排程 | 20ms 呼叫一次，41ms 不額外執行；通過 |
| MV 合法範圍 | 0 與 1000 可用，1001 拒絕並保留現況；通過 |
| 設定變更／停用 | 立即清空舊有效輸出，按下一排程更新；通過 |
| RESET | 下一排程輸出無效，之後恢復；通過 |
| 來源取得失敗／無效與恢復 | 無效時不產生有效 MV，恢復後可運算；通過 |
| Sensor 型別／錯誤／轉換旗標 | 非溫度或錯誤資料不能通過；通過 |
| 時間戳無效與資料過期 | age=200ms 接受，220ms 拒絕；通過 |
| 重新初始化 | 停用測試、清除舊狀態；通過 |
| uint32 時間回繞 | 回繞後的小時間差仍正確執行；通過 |
| 後端模式／數值參數 | 不支援 AT 或 PID 參數，明確拒絕；通過 |

本次以 C99、Wall／Wextra／Werror／pedantic 與 ASan／UBSan 執行；LeakSanitizer 使用 detect_leaks=0，不宣稱已做漏記憶體檢查。測試後端無 heap 配置。

## 後續階段

1. MCU 測試組態編譯、CH0 實際量測與 SWD 觀察 MV；確認週期、有效性與恢復。
2. 接入產品輸出限制、既有 SYSTEM／Safety／輸出服務，再測 PWM CH0。不能直接把此測試 MV 繞過既有輸出權責寫到硬體。
3. 取得相容 CKLIB，移除測試組態巨集，沿用 L05 provider／callback 並完成參數映射與真正閉迴路測試。固定 MV 通過不等同 PID 控制效果已驗證。


## 一般調整 SV（2026-11-27）

日常只改目標，使用 `ProductFbScheduleIntegration_SetChannelSv(0U, sv)`；保留固定 MV、enable 與既有輸出，下一 callback 取得新目標。Configure 仍是會 Reset 的完整設定／確認入口。非法 SWD SV 請求回復舊值，不會使有效舊目標瞬間 invalid；MV 越界的既有失效規則不變。AT 拒絕規則與 Ramp 擴充見[統一 SV 契約](../功能類/CHANNEL_SV_UPDATE.md)。
