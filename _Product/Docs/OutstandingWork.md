# 尚未完成工作清單

更新日期：2026-10-23

主專案基準：`d501b38`

PlatformCore 基準：`80081ed`

本文件記錄目前尚未完成、已實作但仍待硬體驗證，以及明確保留給後續版本的工作。
主機單元測試通過不等同於目標板整合與產品驗證完成。

## 後續候選方案：取消更新暫存區，直接寫入 APP

2026-10-23：使用者要求先保存此方案，尚未決定採用、尚未實作。目前維持 104 KiB APP＋104 KiB 下載暫存區，詳見 [現行分區與遷移說明](功能類/FLASH_LAYOUT_104K.md)。

- [ ] 評估取消內部 Flash 暫存區，下載時由 Bootloader 直接分頁寫入 APP。
- [ ] 在 Bootloader 32 KiB、metadata 起點 `0x3C000` 不變的前提下，評估 APP 區 `0x8000..0x3BFFF`（208 KiB）；最終 payload 上限及映像格式另行定案。
- [ ] 定義下載前使舊 APP 啟動許可失效、下載狀態與 metadata 提交順序，避免斷電後啟動不完整映像。
- [ ] 定義下載中斷／斷電後停留 Bootloader，透過 USB／RS485 重新下載；原 APP 可能已被覆蓋，不承諾回復原版本。
- [ ] 完成全部分頁寫入、CRC／向量／target／認證政策驗證後，才提交可啟動狀態。
- [ ] 同步評估 Bootloader、APP linker、Windows／Python 更新工具及測試；需要另外驗證斷電恢復、Flash 邊界與安全輸出。

此項只列為下一個可能方案，不代表已取消暫存或開始更改更新流程。

## P0：目前優先處理

### MCU 編譯與版本同步

- [ ] 本機切換至 `branch2_ver1` 並更新主專案。
- [ ] 執行 `git submodule sync --recursive`。
- [ ] 執行 `git submodule update --init --recursive`。
- [ ] 確認 PlatformCore 位於 `21c06e7` 或其後續相容版本。
- [ ] 在 MCUXpresso 執行 Clean Project 與 Build Project。
- [ ] 確認以下欄位不再出現編譯錯誤：
  - `EventTemperatureInputConfiguration_t.cjc_offset_centi_c`
  - `SerialConfiguration_t.response_delay_us`

### MCUXpresso Config Tools 輸出路徑（已知問題）

- [x] 根因確認為 Unit Test mocks 與 Config Tools 正式產出同名；刪除同名 mock
  後，Config Tools 不再選擇 mocks 資料夾。
- [x] mocks 已改名為 `mock_pin_mux.h` 與 `mock_peripherals.h`，並透過
  `PRODUCT_HOST_TEST` wrapper 選擇；正式 MCU Build 固定引用 `board/` 產生檔。
- [x] Product Driver Host Unit Tests 已改用明確命名的 mocks，避免依賴 include
  path 的同名檔案遮蔽行為。
- [ ] 在 MCUXpresso 重新開啟 MEX 並執行 Update Code，確認預覽固定為
  `board/pin_mux.c`、`board/pin_mux.h`、`board/peripherals.c`、
  `board/peripherals.h`。
- [ ] 目標板執行 Clean/Rebuild，確認正式 Build 未定義 `PRODUCT_HOST_TEST`。

### Pt100／Profile 2 校正

- [x] RTD Profile 2 改用量程 10%／90% 校正點。
- [x] Pt100 目標值定義為 `27858 uV`／`176643 uV`。
- [x] 校正擷取使用未套用舊校正的 ADC microvolts，重校不會疊加舊係數。
- [ ] 燒錄最新版 MCU 韌體。
- [ ] 重新執行 CH0／Profile 2 校正，覆蓋舊 FRAM 校正資料。
- [ ] 讀取 `0x4720～0x4723`，確認韌體提供的 Profile target。
- [ ] 讀取 `0x4C10～0x4C15`，確認新的 measured zero/span 與狀態。
- [ ] 執行 Pt100 十點測試，核對 PV、Raw Code、ADC microvolts 與 Input Error。
- [ ] 確認實測誤差後，決定 Pt100／Profile 2 是否可關閉問題。

### 其他 RTD Profile

- [ ] 驗證 Ni120 與 Pt100 共用 Profile 2 是否適用相同前端與校正槽。
- [ ] 完成 JPt100／Profile 5 校正及十點驗證。
- [ ] 完成 Pt1000／Profile 8 校正及十點驗證。
  - CALYS 1500 Pt1000 模擬輸出範圍為 `-220～740°C`。
  - 校正點使用 CALYS 範圍的 10%／90%，即 `-124°C`／`644°C`。
- [ ] 完成 Cu50／Profile 9 校正及十點驗證。
- [ ] 重新確認 CALYS RTD 三線端與 DUT L1／L2／L3 的端子對映。
- [ ] 確認 RTD 外部參考、REFOUT 偏壓及 `4300 ohm` 等效係數與實際硬體一致。

### 電流輸入

- [x] 0–20 mA、4–20 mA Sensor Type 與換算路徑已建立。
- [x] 電流校正流程採用量程 10%／90% 點。
- [ ] 確認 49.9 ohm shunt、PGA gain 與實際硬體版本一致。
- [ ] 確認 CALYS current supply ON/OFF 與實際回路接法。
- [ ] 完成 0–20 mA 校正及十點驗證。
- [ ] 完成 4–20 mA 校正及十點驗證。
- [ ] 驗證物理輸入超出規格與超出可量測範圍的錯誤分類。

## P1：類比輸入完整驗證

### 四通道驗證

- [ ] 將 CH0 已完成的測試流程重複於 CH1。
- [ ] 將 CH0 已完成的測試流程重複於 CH2。
- [ ] 將 CH0 已完成的測試流程重複於 CH3。
- [ ] 確認每個通道使用正確 AD7124、Chip Select、CV_SEL 與 CJC 來源。
- [ ] 確認四通道校正槽互不覆寫。

### 熱電偶與 CJC

- [x] TC Profile 使用量程 10%／90% 電氣校正點。
- [x] 每通道 CJC Offset Register、Pending／Apply 與 NVM 保存已實作。
- [ ] 使用最新版韌體重新驗證 K 型完整量程。
- [ ] 檢查 K 型 1300°C 端點是否被錯誤判定為超量程。
- [ ] 驗證 CH0／CH1 使用 CJC_0，CH2／CH3 使用 CJC_1。
- [ ] 建立可信的 TMP20 CJC Offset 校正方式。
- [ ] 在沒有標準溫度計的情況下，標註 CJC Offset 只能做系統比對，不能宣稱可追溯溫度校正。
- [ ] 驗證 B、C、D、E、J、K、N、R、S、T、L、U、TXK 的代表 Profile 與量程端點。

### 電壓與 mV

- [x] 電壓與 mV 校正改為量程 10%／90% 點。
- [x] 0–5 V、0–10 V、0–50 mV 已建立 Sensor Type 與 PV 換算。
- [ ] 保存正式十點測試結果與合格判定。
- [ ] 將電壓／mV 測試擴展到 CH1～CH3。

### 輸入 Filter

- [x] 已實作一次低通 Filter：`y += alpha * (x - y)`。
- [x] Filter Time Constant 範圍為 `0.0～60.0 s`，預設 `0.5 s`。
- [x] CH0 Register：
  - 未濾波 PV：`0x1000～0x1001`
  - Filter Time Constant：`0x1003～0x1004`
  - 濾波後 PV：`0x1005～0x1006`
- [ ] 使用階躍輸入驗證實際時間常數。
- [ ] 驗證 Filter 關閉、Sensor 切換及錯誤恢復時的初始化行為。
- [ ] 確認不同 AD7124 ODR／RTD Filter 設定下使用的 sample period 是否正確。

## P1：工廠校正工具

- [x] 校正選單依接線類別與 Profile 分組。
- [x] TC、RTD、電壓／mV、電流皆使用 10%／90% 校正點。
- [x] 重新進入 Profile 選擇時會再次顯示可用 Profile 清單。
- [x] Apply 確認字串使用 `APPLY_CHn_PROFILE_p`，降低誤操作。
- [x] 重複校正同一 Profile 已允許。
- [ ] 驗證每個 Profile 的 CALYS mode、輸出點、端子與 DUT Sensor code。
- [ ] 確認共用 Profile 的 Sensor 使用相同 ADC 前端及實體接線。
- [ ] 依 Profile 建立允許 Apply／僅允許 Dry-run 的明確清單。
- [ ] Apply 完成後自動執行低／中／高點驗證。
- [ ] 將十點測試結果加入自動 PASS／FAIL 公差判定。
- [ ] 完成四通道、所有 Profile 的工廠校正報告格式。

## P1：硬體功能驗證

### FRAM／NVM

- [x] FRAM Driver、NVM Service、CRC、A/B bank 與校正槽已實作。
- [x] FRAM checkerboard bank test 已實作。
- [ ] 在正式校正前執行目標板 checkerboard bank test。
- [ ] 驗證寫入、重開機、掉電及 CRC 損壞回復。
- [ ] 驗證 NVM 寫入失敗能正確進入 FaultService。
- [ ] 校正資料存在後不得再執行破壞性全晶片 FRAM 測試。

### DAC／PWM／DI／DO

- [ ] 完成四通道 DAC：Modbus Write → Apply → DAC8562 硬體輸出驗證。
- [ ] 驗證 DAC 輸出失敗及 rollback 狀態。
- [ ] 完成四通道 PWM：Modbus Write → Apply → 實體波形驗證。
- [ ] 驗證 PWM immediate／next-cycle 更新模式。
- [ ] 驗證四路 DI bit-packed Register 與實體輸入。
- [ ] 驗證四路 DO bit-packed Register 與實體輸出。
- [ ] 驗證 Safety inhibit 時 PWM／DO 的安全狀態。

### 板上輸入與 Safety

- [x] 2026-10-24：固定 PlatformCore `843cc36`，只將 TC-B／C／D 六組執行期表格移至 SRAMX，以解決 SafetyTest 主 SRAM 溢位。
- [ ] 更新子模組後 Clean／Build SafetyTest，確認主 SRAM 不超過 64 KiB，SRAMX 表格約 8640 bytes 且未碰到末端 Bootloader mailbox。

- [x] 2026-10-24：新增 SafetyTest 專用 Modbus 過溫注入入口及 [Python 自動測試循環](測試類/SAFETY_PYTHON_TEST.md)，改由正常主迴圈處理，避免 debugger call／暫停 MCU。
- [x] 命令原子寫入、確認碼、廣播拒絕、忙碌、正常三次計數及 Python 成敗判定／失敗清理的 Host 測試。
- [ ] 更新並燒錄 SafetyTest BIN，執行 `python _Product/Tools/safety_modbus_test.py`，保存真實上板 JSONL 結果。
- [ ] 量測過溫觸發時 PWM／DO 的實際安全電位；Register 成功不代替此項。

- [x] 建立不需實際加熱 MCU 或降低整板電壓的 Safety 驗證方法：[`SystemSafetyVerification.md`](測試類/SystemSafetyVerification.md)。
- [x] 加入 MCU 溫度測試注入介面與 ADC driver 門檻 Host test；API 受 `PRODUCT_SAFETY_TEST_BUILD` 保護，且需同時定義 `PRODUCT_HOST_TEST` 或專用 `PRODUCT_SAFETY_TEST_TARGET`。Host 測試已驗證 production 編譯不帶測試 macro 時不會生成注入介面。
- [ ] 驗證 DIP Switch bit-packed Register。
- [ ] 驗證 SW2 Rotary Switch Register。
- [ ] 驗證 Low Voltage Detect 門檻、去抖、恢復及輸出禁止。
- [ ] 驗證 MCU 溫度超過 85°C 且連續三次成立的保護流程。
  - [x] Host ADC driver 邊界測試：84.99°C、85.00°C 連續三次、低溫重置、無效樣本不計數。
  - [ ] 在 MCUXpresso 複製 Debug 建立獨立 `SafetyTest` 組態；僅此組態定義 `PRODUCT_SAFETY_TEST_BUILD=1` 與 `PRODUCT_SAFETY_TEST_TARGET=1`。
  - [ ] Clean/Rebuild/燒錄 `SafetyTest`，確認一般 Debug／Release 未定義 safety test macro，正式 Release 不含注入 API。
  - [ ] 目標板注入 85.00°C 三次，驗證完整 SystemRoutine → Fault `0x0201` → Safety inhibit → Event/Snapshot → PWM／DO 安全輸出流程。
  - [ ] 目標板注入 84.99°C，確認不觸發過溫 Fault；降回門檻以下後驗證 Fault Reset 與解除流程。
- [ ] 目標板以安全方式模擬 Low Voltage detector 的 `PIO1_31` 輸入，不降低 MCU 電源；驗證 3 次 assert、100 次 release、Fault `0x0202`、Safety inhibit 與 reset 條件。
- [ ] 執行 Fault／Event／Warning／Snapshot 故障注入測試。
  - [x] Host 整合測試：告警觸發、Fault/Safety trip、輸出抑制、恢復與 reset；涵蓋 monitor 失敗及安全輸出動作失敗後重試。
  - [ ] 目標板注入 MCU 過溫、低電壓、感測器與輸出故障，確認實際安全狀態及事件紀錄。
- [ ] 執行長時間運行與錯誤恢復測試。
  - [x] Host 壓力測試：連續 1,000 次 Fault/Safety trip 與 recovery/reset，確認輸出可反覆恢復，Event/Snapshot ring buffer 滿載後仍保留最新完整記錄。
  - [ ] 目標板長時間運行，記錄故障注入、恢復時間、輸出狀態與資源穩定性。

## P2：通訊完整驗證

- [ ] 規劃多機台內部 CAN 資料交換：節點身分／拓樸、Run/Stop 與通道狀態、Alarm/Fault/Safety 摘要、PV/SV、DI/DO 能力及資料有效性。
- [ ] 定義 CAN 資料來源、方向、更新期限／優先級、逾時與節點失聯行為；新設計需依目前產品架構定義，不直接沿用舊位址與語意。
- [ ] CAN PDO／訊息與正式 Register Map 定案後，更新通訊規格及 Register Map CSV。

- [x] 加入 LPC55S16 MCAN Classic CAN 初始化、標準 11-bit frame TX/RX 軟體佇列、error warning/passive／Bus-off 診斷與事件計數；已預留 4 KiB SRAMX Message RAM。
- [ ] 以兩個實體節點驗證 CAN 連線、ACK、接收佇列、錯誤計數與 Bus-off 恢復。
- [ ] 在低階 frame transport 上加入 CANopen NMT、Heartbeat、PDO／SDO／EMCY 與節點狀態管理。

- [ ] 完成 FC0 Modbus RTU 的 FC03／FC04／FC06／FC10 測試矩陣。
- [ ] 完成 FC0 Modbus ASCII 的 FC03／FC04／FC06／FC10 測試矩陣。
- [ ] 驗證 4800～921600 baud 支援範圍。
- [ ] 驗證 7／8 data bits、N／E／O parity、1／2 stop bits 的合法組合。
- [ ] 驗證 FC0 Response Delay `0x120B` 能解決上位機 RS-485 轉向過慢問題。
- [ ] 驗證 RS-485 DE／RE 在 TX complete 後切回 RX。
- [ ] 驗證 CRC、timeout、frame error、overflow 與錯誤後恢復。
- [ ] 完成 FC1 Modbus Master polling、timeout、retry 與離線恢復測試。
- [ ] FC1 Response Delay 目前只保存設定；待 FC1 支援 Slave 角色時才啟用。

### USB CDC

- [ ] 使用 FRO USB clock 執行目標板 Clean/Rebuild。
- [ ] 驗證冷開機 USB COM Port 列舉。
- [ ] 驗證直接接主機 USB Port 時的拔插與重新列舉。
- [ ] 驗證經 USB Hub 時的 Hub 重新斷電／列舉行為並記錄限制。
- [ ] 驗證 USB CDC Modbus 通訊。
- [ ] MCUXpresso Config Tools 重生設定後，確認 CDC class 設定未被覆蓋。

## P2：L04 Function Block 與 L05 Application

### L04 尚未完成的預留 FB

- [ ] FbSetpointRamp
- [ ] FbProfileSequencer
- [ ] FbInBandTimer
- [ ] FbPid
- [ ] FbOutputLimiter
- [ ] FbWeightedSum
- [ ] FbDivide
- [ ] FbSelector
- [ ] FbMovingAverage
- [ ] FbLinearization
- [ ] FbLeadLag
- [ ] FbDeadTime
- [ ] FbPowerVoltageCompensation
- [ ] FbHeaterResistance
- [ ] FbBatchMetrics
- [ ] FbProcessResponse
- [ ] FbRecordTrigger
- [ ] FbCascadeCoordinator

以上項目目前是明確標示的空架構，不可視為已實作或已驗證。

### L05 串接

- [x] 固定記憶體週期排程器及主機單元測試已完成。
- [ ] 依 L04 FbAlarm／L05 Alarm adapter 契約設計正式 Alarm Register、設定套用／保存、狀態讀回與 Reset／清峰值命令；DTDM04 舊表只供參考，不直接沿用位址或語意。
- [ ] 建立正式產品 task table。
- [ ] 建立 L05 callback adapter。
- [ ] 實作新樣本、資料有效性及重複樣本判斷。
- [ ] 串接 L03 Input → L04 FB → Product Output。
- [ ] 串接 ProductApplication 初始化及主迴圈。
- [ ] 量測 MCU 執行時間、最壞延遲與排程抖動。
- [ ] 驗證資料過期、超長 dt 與安全輸出處置。

## P3：後續版本預留

- [ ] CJC source 2／3 外部來源。
  - 目前只能保存與讀回設定。
  - 尚未提供外部 CJC 溫度 Register。
  - 尚未實作由其他通道提供 CJC。
- [ ] FC1 Slave 角色及其 Response Delay 實際套用。
- [ ] IAP／線上韌體更新與 APP 專案整合。
- [ ] Bootloader A/B bank、映像驗證、rollback 與產品相容版本管理。

## 文件與簡報

- [ ] 第一份：全部系統架構與 System Service／System Routine。
- [ ] 第二份：類比輸入、UART、NVM 流程與時序。
- [ ] 第三份：Register 規劃、L04 FB、L05 APP、Driver／HAL。
- [ ] 第四份：工廠校正流程與 K 型 PV 三位小數驗證。
- [ ] 第五份：維護手冊。
- [ ] 維護手冊加入由大到小的系統方塊堆疊章節。
- [ ] 先完成 Markdown 內容審查，再產生不同風格的投影片。

## 建議執行順序

1. 更新 submodule 並確認 MCU Clean Build 通過。
2. 燒錄最新版韌體，重新完成 CH0／Pt100／Profile 2 校正。
3. 完成 Pt100 十點驗證並關閉 RTD 主要問題。
4. 完成 0–20 mA、4–20 mA 校正與十點驗證。
5. 將驗證流程擴展到 CH1～CH3。
6. 完成通訊、FRAM、DAC、PWM、DI、DO 的硬體驗收。
7. 串接 L04／L05 應用功能。
8. 完成五份簡報與維護文件。
# EVK 過溫驗證補充（2026-10-24）


## 本階段暫停與一般開發恢復（2026-10-24）

- [ ] **待測、未完成：實體 PWM／DO 安全輸出。** 使用者確認目前沒有示波器或邏輯分析儀，因此暫停量測；不得將現有 Register／HAL 套用值及 Python PASS 視為實體波形通過。待有儀器後確認正常 PWM、故障／鎖存期間停止、Reset 後恢復、最終歸零與短暫脈衝；DO 電位及正式板輸出另行驗證。僅為此項不需重跑已通過的軟體循環。
- [ ] **使用者本機恢復一般 Debug 組態／韌體，尚未回報完成。** 不退版、不移除本次功能。選擇一般 Debug，從整個專案及各來源檔的 Defined symbols 移除 `PRODUCT_SAFETY_TEST_BUILD`、`PRODUCT_SAFETY_TEST_TARGET`、`PRODUCT_SAFETY_TEST_EVK`，確認未定義 `PRODUCT_HOST_TEST`。不要只把 BUILD／TARGET 設為 0：部分 ADC 注入程式使用 `#if defined(PRODUCT_SAFETY_TEST_BUILD)`。Clean／Build Debug 後，用更新工具下載同次 Debug BIN 才會替換目前 MCU 上的 SafetyTestEVK；只切換 IDE 組態不會更換已燒錄韌體。
- [x] 測試程式保留策略已確認：保留 `product_safety_test.c/.h`、ADC 注入的既有條件編譯區、測試專用 Modbus 診斷、Python 工具與 Host 測試，供後續正式板／儀器回歸。不手動刪除或整段註解；一般組態透過既有編譯條件停用測試入口。一般 Debug／Release 的入口封鎖及具名 AXF 符號已在本次測試回報通過，仍須維持正確巨集設定。
- 一般 Debug 會恢復 FRAM／DAC／外部 AD7124 等正式硬體路徑，EVK 缺少產品周邊時可能回報相應 Fault。EVK 需繼續做隔離測試時，改用獨立 SafetyTestEVK；不將 EVK 繞過設定帶入一般 Debug／Release。此文件不聲稱已替使用者變更 IDE 或板上韌體。


- [x] SafetyTestEVK USB CDC 雙重故障四路 PWM 互鎖（COM8）：2026-10-24 21:41:45～21:41:57（台灣時間），使用者執行 `pwm-multi-fault-cycle` 回報 PASS；先清過溫／先清低電壓兩輪均確認雙故障及第一項 Reset 後四路套用 Duty=0，最後 Reset 後才恢復最新要求值 200／300／400／500 permille。結束 Duty=0、原週期／模式還原、兩項注入 disabled。站號 2，JSONL 檔名 `20261024_214145_808261.jsonl`；證據為終端輸出，完整 JSONL 未取得，實體波形仍待量測。
- 目前 10 組既有 EVK Python 安全循環均已在 COM3 與 USB CDC COM8 取得 PASS（USB 過溫／低電壓／雙故障／重置由 repeat-cycle 覆蓋），不需為了補齊此清單重跑。APP → USB Updater → APP 回歸亦已通過；仍待目標板 busy 時序、正式板／實體輸出與建置及原始紀錄歸檔；本階段完成不代表整機安全驗收完成。

- [x] SafetyTestEVK USB CDC 四路 PWM 服務抑制（COM8）：2026-10-24 21:35:53～21:35:59（台灣時間），使用者執行 `pwm-inhibit-cycle` 回報 PASS；過溫 0x0201／低電壓 0x0202 各自使四路套用 Duty=0，抑制期間改寫僅更新要求值，正確 Reset 後恢復最後要求值 200／300／400／500 permille。結束四路 Duty=0、原週期／模式還原、兩項注入 disabled。站號 2，JSONL 檔名 `20261024_213553_546318.jsonl`；證據為終端輸出，完整 JSONL 未取得。套用值為服務取得 HAL 成功回覆，實體波形仍待量測，USB 雙重故障 PWM 案例仍待補測。

- [x] SafetyTestEVK USB CDC 廣播注入防護（COM8）：2026-10-24 21:32:07～21:32:21（台灣時間），使用者執行 `broadcast-guard-cycle`，6 種站號 0 FC06／FC10 命令各觀察 2 秒無回覆，站號 2 讀回檢查通過，兩項注入 disabled，最終 PASS。依腳本判定注入參數與 Fault／Safety／Event／Snapshot 不變。JSONL 檔名 `20261024_213207_065904.jsonl`；證據為終端輸出，完整 JSONL 未取得；目標板忙碌時序、USB PWM 單／雙故障案例及實體輸出仍待測。

- [x] SafetyTestEVK USB CDC 注入命令防誤寫（COM8）：2026-10-24 21:27:46～21:27:53（台灣時間），使用者執行 `injection-guard-cycle`，26 項拒絕全部通過（10 項錯誤 key／非法參數 exception=3，16 項長度／FC06／唯讀／跨界誤寫 exception=2），最終 PASS；依腳本判定注入參數與 Fault／Safety／Event／Snapshot 不變，兩項注入 disabled。站號 2，JSONL 檔名 `20261024_212746_156073.jsonl`；證據為終端輸出，完整 JSONL 未取得，實體 PWM／DO 仍待量測。

- [x] SafetyTestEVK USB CDC 無效 MCU 溫度樣本（COM8）：2026-10-24 21:22:29～21:22:43（台灣時間），使用者執行 `invalid-sample-cycle` 回報 PASS；無效 8500 實際 valid=false、count=0、trip=false；已過溫後無效 8499 實際 valid=false、count=3、trip=true，兩段各保持至少 3.2 秒。依腳本判定有效降溫／Reset 恢復正常，最後注入 disabled。站號 2，JSONL 檔名 `20261024_212229_960208.jsonl`；證據為貼出的終端輸出，完整 JSONL 未取得，實際 PWM／DO 仍待量測。

- [x] SafetyTestEVK USB CDC 連續循環與紀錄覆寫（COM8）：2026-10-24 21:11:59～21:14:17（台灣時間），使用者執行 `repeat-cycle --cycles 3`，3 輪／12 案例、66 次重置拒絕與 18 次注入清理通過，無 cleanup_failed。各輪 Safety live／latch／state／inhibit=0，Event／Snapshot 保留 32／16 筆，最新序號 40／16、80／32、120／48，最終 PASS。站號 2，JSONL 檔名 `20261024_211159_588246.jsonl`；證據為上傳終端輸出，完整 JSONL 未取得，實際 PWM／DO 仍待量測。

- [x] Debug USB CDC 測試入口封鎖（COM8）：2026-10-24 21:07:58～21:08:02（台灣時間），使用者依一般 Debug BIN 下載步驟回傳 COM8 紀錄，64 筆 FC03＋4 筆 FC06＋5 筆 FC10 共 73 項全部 exception=2，最終 PASS；依腳本判定前後 Fault／Safety／紀錄不變。JSONL 檔名 `20261024_210758_624886.jsonl`；已審核終端輸出，完整 JSONL 未取得。依本次操作流程，Debug／Release 在 COM3 與 USB CDC COM8 四組入口封鎖結果均已取得。

- [x] Release USB CDC 測試入口封鎖（COM8）：2026-10-24 21:04:03～21:04:07（台灣時間），使用者選擇清單第 2 項 COM8「USB 序列裝置」，64 筆 FC03＋4 筆 FC06＋5 筆 FC10 共 73 項全部 exception=2，最終 PASS；依腳本判定前後 Fault／Safety／紀錄不變。站號 2，JSONL 檔名 `20261024_210403_620501.jsonl`；終端輸出已審核，完整 JSONL 未取得。先前 21:00:56 的重跑仍選 COM3，不能計入 USB CDC。Debug 在 USB CDC 上的封鎖結果仍未取得。

- [x] Release 測試入口封鎖與 AXF 具名符號（本次 COM3）：2026-10-24 20:57:25～20:57:40（台灣時間），使用者依 Release 測試步驟上傳終端紀錄；64 筆 FC03＋4 筆 FC06＋5 筆 FC10 共 73 項均 exception=2，AXF 已定義符號 1847 個、禁止符號空陣列，兩項最終 PASS。Release AXF 為 1495256 bytes、入口 0x00008171、SHA-256=`06bfdab1eb4ea9c783f0679f9d0d8796ce46ff032029669ee6b690ed952e9904`。JSONL 檔名 `20261024_205725_863328.jsonl`／`20261024_205740_363674.jsonl`；已審核終端輸出，完整 JSONL／AXF 本體未取得。

- [x] 本次 Debug AXF 具名測試符號檢查：2026-10-24 20:52:37（台灣時間），使用者執行 `production-symbol-check` 回報 PASS；檔案 2674720 bytes、入口 0x00008171、已定義符號 1928 個，指定禁止符號為空。SHA-256=`79a4308ac6a77eb51a494cad2a219a947f879afd2ab70779d02f307093fbfe42`，紀錄檔名 `20261024_205237_149509.jsonl`。證據為終端輸出，AXF／完整 JSONL 尚未取得；LTO 內嵌及匿名狀態仍須搭配建置巨集審核與同次映像 Register 封鎖。

- [x] 本次韌體映像的測試入口封鎖（COM3）：2026-10-24 20:45:13～20:45:18（台灣時間），使用者上傳 `production-guard-cycle` 終端紀錄，64 筆 FC03＋4 筆 FC06＋5 筆 FC10 共 73 項均 exception=2，最終 PASS；依腳本判定 Fault／Safety／紀錄前後不變。115200／8N1、站號 2，JSONL 檔名 `20261024_204513_967980.jsonl`；已審核上傳終端輸出，完整 JSONL 尚未取得。
- [ ] 正式組態封鎖補驗：Debug／Release 路徑 AXF 的具名符號檢查及 SHA-256、兩次 COM3 Register 封鎖均已回報 PASS；仍待建置報表、三個巨集排除審核與各次下載 BIN 對應確認。Debug／Release 的 USB CDC COM8 亦已回報 PASS，四組通訊封鎖結果已補齊。LTO 內嵌及匿名狀態不能僅由符號掃描排除。

- [x] SafetyTestEVK 雙重故障四路 PWM 互鎖：2026-10-24 20:34:29～20:34:41（台灣時間），使用者執行 `pwm-multi-fault-cycle` 回報 PASS；先清過溫／先清低電壓兩種順序均通過，雙故障及第一項 Reset 後四路套用 Duty=0，剩餘故障及最後鎖存保持抑制，最後 Reset 才恢復最新要求值 200／300／400／500 permille。結束四路 Duty=0、原週期／模式還原、兩項注入關閉。COM3、115200／8N1、站號 2，JSONL 檔名 `20261024_203429_623912.jsonl`；證據為終端輸出，完整 JSONL 尚未取得。實體波形與正式板仍待測。

- [x] SafetyTestEVK 四路 PWM 服務抑制：2026-10-24 20:22:59～20:23:06（台灣時間），使用者執行 `pwm-inhibit-cycle` 回報 PASS；過溫 0x0201／低電壓 0x0202 各自使四路套用 Duty 歸零，保護期間改寫僅更新要求值，條件恢復後鎖存仍抑制，正確 Reset 後恢復最後要求值。結束四路 Duty=0、原週期／模式還原、兩項注入關閉。COM3、115200／8N1、站號 2，JSONL 檔名 `20261024_202259_516547.jsonl`；證據為終端輸出，完整 JSONL 尚未取得。套用值表示服務獲 HAL 成功回覆，實體波形與正式板仍待測。
- [x] SafetyTestEVK 廣播注入防護（本次 COM3 路徑）：2026-10-24 20:04:28～20:04:43（台灣時間），使用者執行 `broadcast-guard-cycle` 回報 PASS。站號 0 的 6 種 FC06／FC10 注入命令各觀察 2 秒無回覆，站號 2 讀回參數與 Fault／Safety／Event／Snapshot 不變，兩項注入關閉。115200／8N1，JSONL 檔名 `20261024_200428_761420.jsonl`；證據為終端輸出，完整 JSONL 尚未取得。另一傳輸介面及目標板 busy 時序、實體輸出仍待測。
- [x] SafetyTestEVK 注入命令防誤寫：2026-10-24 19:44:00～19:44:08（台灣時間），使用者執行 `injection-guard-cycle` 回報 PASS，26 種錯誤 key／參數／FC06／部分寫入／唯讀與跨界誤寫全部正確拒絕；依腳本判定注入參數與 Fault／Safety／Event／Snapshot 不變，兩項注入已關閉。COM3、115200／8N1、站號 2，JSONL 檔名 `20261024_194400_196361.jsonl`；證據為終端輸出，完整 JSONL 尚未取得，目標板廣播／忙碌時序及實體輸出仍未驗證。
- [x] SafetyTestEVK 無效 MCU 溫度樣本：2026-10-24 19:36:44～19:36:57（台灣時間），使用者執行 `invalid-sample-cycle` 回報 PASS；無效 85°C 實際 valid=false、count=0、trip=false，既有過溫後無效 84.99°C 實際 valid=false、count=3、trip=true，兩段各觀察至少 3.2 秒；有效低溫及正確 Reset 後恢復，注入關閉。COM3、115200／8N1、站號 2，紀錄檔名 `20261024_193644_508652.jsonl`；證據為終端輸出，完整 JSONL 尚未取得，實體輸出仍待量測。
- [x] SafetyTestEVK 連續循環與紀錄覆寫：2026-10-24 19:20:44～19:23:08（台灣時間），使用者上傳 `repeat-cycle` 終端紀錄，3 輪／12 案例全部 PASS；每項結束無殘留 Fault／Safety／注入，每輪 Event／Snapshot 保留 32／16 筆，最新序號依序 75／30、115／46、155／62，覆寫及全部保留紀錄索引／序號讀取檢查通過。COM3、115200／8N1、站號 2，JSONL 檔名 `20261024_192044_582132.jsonl`；已取得終端輸出，尚未取得含原始 TX／RX 與 retained_record 的完整 JSONL。實體 PWM／DO 仍待量測。
- [x] SafetyTestEVK 重置命令防護：2026-10-24 18:58～18:59（台灣時間），使用者執行 `reset-guard-cycle` 回報 PASS。過溫／低電壓共 22 次預期拒絕與 2 次正確重置通過，拒絕時 Fault／Safety／Event／Snapshot 不變，兩項注入均關閉。COM3、115200／8N1、站號 2，紀錄檔名 `20261024_185848_987746.jsonl`；證據為終端輸出，完整 JSONL 尚未取得，實體 PWM／DO 仍待量測。
- [x] SafetyTestEVK 雙重故障互鎖：2026-10-24 18:45（台灣時間），使用者執行 Python `multi-fault-cycle` 回報 PASS。兩項 Fault 同時成立時 live／latch=3；先清過溫後剩低電壓 live／latch=2，先清低電壓後剩過溫 live／latch=1，兩者 state／inhibit 均保持 1；兩輪重置與兩項注入清理通過。COM3、115200／8N1、站號 2，紀錄檔名 `20261024_184509_797979.jsonl`；依據使用者終端輸出，完整 JSONL 尚未取得。實體 PWM／DO 仍待正式板量測。
- [x] EVK APP → USB Updater → APP 回歸（COM8）：2026-10-24 22:15:51～22:15:54（台灣時間），使用者執行 `updater-cycle` 回報 PASS。APP 識別 0xA016／mode=1，收到進入更新 ACK 後確認 Updater 0xB016／mode=2、Boot 00.01.11、Idle 無錯誤；收到 RUN ACK 後返回原 APP 01.00.00，前後識別及版本一致。依腳本判定重啟後 Fault／Safety 正常、兩項注入關閉、四路 PWM 要求／套用值為零。未下載映像，JSONL 檔名 `20261024_221551_789606.jsonl`；證據為貼出的終端輸出，完整 JSONL 未取得。此項驗證 EVK／USB 路徑，正式板 DAC 停機及實體安全電位仍待測。
- [x] SafetyTestEVK 低電壓：2026-10-24 18:36（台灣時間），使用者於 EVK 執行 Python `low-voltage-cycle` 回報 PASS；1／2 次短脈衝不成立、3 次成立、100 次正常恢復、Fault／Safety／Event／Snapshot 及重置檢查通過，注入成功關閉。COM3、115200／8N1、站號 2，紀錄檔名 `20261024_183653_570297.jsonl`；依據使用者貼出的終端輸出，完整 JSONL 尚未取得。
- [x] SafetyTestEVK：2026-10-24 17:57（台灣時間），使用者於 EVK 執行 Python MCU 過溫循環回報 PASS；三次判定、Fault／Event／Snapshot／Safety 鎖定與重置通過，注入成功關閉。COM3、115200／8N1、站號 2。紀錄檔名 `20261024_175725_721874.jsonl`；依據使用者貼出的終端輸出，完整 JSONL 尚未取得。
- [ ] 正式板：關閉 `PRODUCT_SAFETY_TEST_EVK`，驗證 FRAM／NVM、四顆 AD7124、低電壓實體輸入、PV Alarm／L05 FB，以及實際 PWM／DO 安全輸出，尚未完成。
- EVK 模式的隔離範圍與三個編譯定義見 `SAFETY_PYTHON_TEST.md`。EVK 軟體流程通過不得取代正式板硬體驗證。


## 2026-11-26 感測器失效與恢復

軟體已接入來源健康、500 ms過期、3筆新有效樣本恢復、各級濾波清除與品質寄存器；Host結果與規則見[功能說明](功能類/SENSOR_DISCONNECT_RECOVERY.md)。

- [ ] **待測、未完成**：正式板CH0～CH3實際拔線／接回，覆蓋TC／RTD／電壓／電流及CJC條件。
- [ ] **待測、未完成**：49A0h～49BFh品質、PV、錯誤碼、恢復1／2／3筆與500ms門檻同步觀察。
- [ ] **待測、未完成**：主迴圈負載下的實際反應延遲與實體輸出；本次未新增自動恢復加熱策略。
- [ ] **待確認**：合理數值的實體開路偵測、CJC快取年齡及必要硬體burnout／診斷政策。


## 通道設定變更通知（2026-11-27）

- [x] L03 設定世代與量程 metadata、Apply revision 的 A→B→A 偵測、L05 排程前通知。
- [x] 相依 MA／Alarm／Logic／PV／選用 PID 測試實例清歷史，參數保留、驗證及明確確認門檻；Host 測試通過，見[功能契約](功能類/CHANNEL_CONFIGURATION_NOTIFICATION.md)。
- [ ] MCUXpresso Debug／Release／SafetyTest 完整建置與 Flash／RAM 容量確認（本環境未執行 MCU 交叉建置）。
- [ ] 正式板切換 TC-K→TC-T／Pt100／類比輸入，確認參數越界持續封鎖、修正參數後才恢復，以及 3 筆新有效樣本條件。
- [ ] 正式板量測切換與恢復期間 PWM／DO；驗證 PV 折線／雙來源確認流程與無關通道隔離。
- [ ] 日後新增正式 PID 或其他 FB 時補上實際相依與參數驗證，不以目前固定 MV 測試作為正式 PID 的通過證據。


## L05 統一 SV 更新（2026-11-27）

- [x] SetChannelSv 目標／相對與遲滯界限驗證、PID／Ramp 兩階段交付、一般變更保留歷史、AT 執行中拒絕新目標。
- [x] 整合 Alarm 舊 setter 與 CH0 固定 MV PID 測試入口；Host／sanitizer 與實際 L04 Ramp 介面測試，見[功能契約](功能類/CHANNEL_SV_UPDATE.md)。
- [ ] MCUXpresso Debug／Release／SafetyTest 完整建置及 Flash／RAM 容量確認。
- [ ] 後續正式 SV Modbus／UI／NVM 恢復入口接入統一 API，並處理拒絕結果；目前未新增寫入寄存器。
- [ ] 正式 PID／AT 與 Ramp 排程接入後，驗證 AT 拒絕時序、運行 SV 路由及目標改變時的實際控制響應。
- [ ] 正式板量測調整 SV、警報轉換與 Safety 封鎖期間的 PWM／DO 實體輸出。


## 通道容量與拓樸擴充缺口（2026-11-27，程式檢查）

本次僅記錄設計缺口；目前產品仍維持既有四通道配置。

- [ ] 統一產品容量來源：L05 的 PRODUCT_AL_CHANNEL_COUNT 可調，但 L03 量測／設定 consumer 的 PRODUCT_SENSOR_INPUT_COUNT、Modbus 的 PRODUCT_MODBUS_TEMPERATURE_INPUT_COUNT、ADC／HAL 容量與校正儲存 CAL_CHANNELS 仍各自定義。應由產品設定統一描述並在層與層的契約邊界做編譯檢查。
- [ ] 區分量測通道數、控制迴路數及 AI／AO／DI／DO／PWM 數量，避免用一個 CHANNEL_COUNT 強迫所有功能同數量。ADC 裝置數與邏輯量測通道數也應由 route table 映射，不直接等同。
- [ ] 區分最大編譯容量、啟用通道與實際在線來源。Sensor OFF、未配置或模組離線，不應縮短陣列或重新編號。純 DIO／零 AI 產品還須移除 CH0 必需的初始化及任務假設，不能直接把目前通道數改為零。
- [ ] 將 CH0 固定的 MovingAverage、PV 處理鏈及選用 PID 測試組裝改為顯式的每迴路實例／來源綁定。新增一個量測通道不代表自動新增 PID、Ramp 或實體輸出。
- [ ] 處理通知容量限制：alarm_channels_reset 是 32 位元，現行 Alarm/Logic 容量檢查可允許至 255。若擴充超過 32 通道，應改用 bitset／列表或明確限制整合層上限，避免 MCU 的 1UL << channel 越界；此項不代表現行四通道會觸發。
- [ ] 建立安全的通道停用／移除流程：封鎖相依控制及輸出 → 標記來源 unavailable／disabled → 依相依圖清歷史與取消命令 → 停止任務／解除消費端 → 清除或保留明確標記的設定。不得把被移除來源靜默改綁另一通道；有備援時僅依已配置的切換策略處理。
- [ ] 建立通道新增／恢復流程：驗證容量與路由 → 建立實例及合法設定 → 綁定來源／SV 消費端 → 驗證相依參數 → 收足新有效樣本 → 滿足既有安全重啟條件後啟用。未驗證前不得自動恢復輸出。
- [ ] 保持通道識別、Modbus 位址及 NVM 設定的穩定映射。縮減通道保留原編號，不把 CH3 資料改名為 CH2；針對未實作位址或已實作但停用的通道，分別定義 exception／狀態回報。增加通道需核對寄存器區段及校正／NVM 版本遷移，避免覆蓋其他資料。
- [ ] CAN 模組的遠端通道以來源識別（節點＋通道）和本機控制迴路分開，離線不重排來源 ID；明確配置品質、時間戳與逾時策略後，才能接入 FB。
- [ ] 增減容量的產品整鏈測試：至少 1／2／4 及規劃新增容量、非法引用、停用／離線、重連、SV 與 AT 拒絕、設定遷移、Flash／RAM、20 ms 排程最差時間及正式板輸出。現有 2 通道容量測試只驗證 Alarm/Logic adapter，不代表兩通道整機驗證完成。

既有缺口另見上方待辦：SV Modbus／UI／NVM 入口、正式 PID／AT、Ramp 排程與實際運行 SV 路由、MCU 完整建置及實體 PWM／DO 驗證。

建議先完成「產品容量與來源／迴路描述表＋編譯檢查」，再一般化 L05 的 CH0 組裝；動態拓樸變更另設狀態機，不以 realloc 或更動迴圈上限直接處理。

## L05 CH0 組裝 v1 待辦（2026-12-16）

- [ ] 正式CKLIB目標建置、容量與20ms最差執行時間；目前Host固定MV證據不能視為正式PID完成。
- [ ] PWM／DO路由、極性、Stop／失效時腳位及延遲上板量測。
- [ ] 正式AT→PID、Re-AT參數保存／重啟政策與閉迴路驗證。
- [ ] RK範例的FF、C-test、風扇冷卻／恢復政策；不可直接套用35°C與未定義腳位。
- [ ] CH1～CH3控制組裝、路由資源分配、組裝參數Register Map／NVM／Python實板入口。

已完成的Host組裝與證據見 `功能類/L05_CHANNEL_ASSEMBLY.md`、`測試類/L05_CHANNEL_ASSEMBLY_TEST_REPORT.md`。
