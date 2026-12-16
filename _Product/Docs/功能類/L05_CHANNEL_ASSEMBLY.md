# L05 CH0 組裝 v1：Control 與 Alarm／Logic 併行

基準：`branch2_ver2_directUpdate`，APP `cd99fa7`，PlatformCore `73adb19`。本次只修改 APP；不變更 L04 算法或 submodule 指標。

## 1. 本版責任

Control 與 Alarm／Logic 是共用感測資料的兩條應用迴路，**Logic 不作為 Controller 的一般 enable 輸入**。單核心 bare-metal 採合作式依序執行，這裡的「併行」指邏輯上獨立，並非執行緒或 ISR 同時運算。

```mermaid
flowchart TD
  S["L03 Sensor Snapshot：PV／品質／時間／世代"]
  C["Control 分支：PV＋SV＋Run → Controller → MV1／MV2"]
  A["Alarm 分支：PV＋SV＋配置 → FbAlarm"]
  L["FbLogic：Alarm／DI／Logic → 布林結果"]
  E["L05 事件與輸出仲裁：品質／Safety／選配 Trip／MV 範圍"]
  P["PwmOutputService → HAL → PWM driver"]
  D["DigitalOutputService → HAL → DO driver"]
  S --> C
  S --> A
  A --> L
  C --> E
  L --> E
  A --> E
  E --> P
  E --> D
```

每次主迴圈先做PV／Safety／品質世代檢查，避免短暫禁止在20ms間隙解除而重新套用舊PWM。此防護不重複執行FB。每20ms的預設釋出順序：既有 processed-PV（唯讀）→ **Control** → **Alarm／全部 Logic** → **輸出仲裁**。輸出仲裁讀取本輪 Alarm／Logic，避免隔一輪才停 PWM。Control 不再註冊於 Alarm adapter 的 `pid_step`。舊 API 保留相容，但產品組裝不得再另註冊同一個 Controller，避免重複執行。

`FbMovingAverage` 以 `PRODUCT_FB_CH0_MOVING_AVERAGE_ENABLED=0` **預設停用**；不接到 Control 或 Alarm。既有 MA 測試明確用 `=1` 驗證選配功能。此處 raw PV 指 L03 Snapshot 的 `engineering_value`，不是 ADC 原始碼；L03 既有 median／IIR 不因此移除。

## 2. 啟動與硬體控制權

- 啟動為 STOP、沒有輸出綁定；不自動執行 AT，也不自動產生非零 PWM。
- `ProductApplication_Init()` 註冊 PWM／DO／Safety／保留控制權的 IO callbacks；尚未 Configure 時不碰實體輸出。
- 由產品程式明確 `ConfigureCh0Assembly()` 選 PWM 與 DO。兩個 MV 可分別映射 PWM；`PRODUCT_ASSEMBLY_UNBOUND` 表示不使用。第一版只組裝 CH0，不代表其他三通道已建立完整控制迴路。
- 綁定採零基索引。例 PWM 0 是第一個 PWM，DO 0 是第一個 DO；不假設第二個 MV 一定是風扇。
- `ReserveAssemblyOutputs()` 由 L03 實作；保留後，Modbus FC06／10 對該 PWM 的 Stage／Apply 回 Illegal Data Value（03）。未保留通道照常使用。
- DO 為整體 mask 交易：可修改未保留位元，但必須保留 L05 擁有位元的當前值。Stage 與 Apply 都檢查，禁止以舊 Pending 覆蓋新 Alarm 狀態。
- 有衝突 Pending 時拒絕接管，不靜默丟棄交易；有尚未提交的 DO mask 時拒絕釋放其控制權。重複 Init 先寫零並釋放控制權，失敗就回 false，不遺忘仍擁有的路由。
- IO 寫入失敗鎖定 `io_fault`，對所有已綁定輸出嘗試寫零。命令零不等於已量到零，硬體或匯流排故障仍需查服務狀態／量測。

本版的組裝 Run／Stop、路由及 Controller 配置是 **C API**；沒有新增 Modbus 位址、NVM schema 或 Python 實板命令，不應把既有 PWM 手動設定寄存器當成 Controller MV 的即時回讀。運行觀察使用 `GetCh0Assembly()`、Controller 診斷及 `PwmOutputService_GetState()`。

## 3. API 與生命週期

| API（前綴 `ProductFbScheduleIntegration_`） | 責任 |
|---|---|
| `SetCh0AssemblyIo(&io)` | 僅未配置時綁 IO；一般由 ProductApplication 自動完成 |
| `BindCh0Controller(&controller)` | 綁已初始化、長期存在的 Controller adapter；僅停止時允許，禁止 AT 運行時替換；重置舊／新 controller |
| `ReadCh0ControlInput(context, &input)` | Controller provider；由 L05 每輪準備 raw PV、SV、序號、valid、enable |
| `ConfigureCh0Assembly(&config)` | 檢查路由／範圍、清舊輸出、接管新輸出、清 IO fault 與設定 review；仍保持 STOP |
| `SetChannelSv(0, sv)` | 沿用既有統一 SV 交易，仍驗證相對警報有效門檻，AT 中拒絕變更 |
| `SetCh0Run(true/false)` | Run 前檢查 PV、新世代、SV、Controller、Safety、review；Stop 立即寫零 PWM 並重置 Controller；重複 Run 不重新清歷史 |
| `GetCh0Assembly(&state)` | 組裝狀態、Run、review、IO fault、PWM／DO 命令與週期數；主迴圈讀取 |

所有 API、FB 與 IO callbacks 在同一主迴圈序列呼叫，不從 ISR／多執行者並行修改。禁止直接改組裝物件；Controller 由呼叫端持有且必須存活到解除／重新 Init，不可綁定後自行 Deinit 或換 provider。

## 4. Controller 的兩種後端

### Debug 既有固定 MV 測試

目前 Debug 的 `FB_PID_TEST_BACKEND=1`、`PRODUCT_PID_CH0_TEST_ENABLED=1` 沿用。初始化預設綁定 CH0 測試 adapter。`ConfigureCh0PidTest()` 設定固定 MV；輸出已綁定時 `ResetCh0PidTest()` 轉為 Stop並立即清PWM，未綁定時維持舊測試的單次RESET行為。在組裝已配置後只可於 STOP 且使用該預設後端時設定。

**它不是 PID 算法**：更改 PV／SV 不會產生數值 PID 響應。新增的鏈路測試能證明 PV／品質／Run／MV／PWM 寫入路徑與防護，不能證明 CKLIB、AT 整定或閉迴路穩定度。

### 正式 Controller 接口

產品程式可用既有 `ProductPidControllerAdapter_Init()` 建立 Controller，sample provider 指定 `ProductFbScheduleIntegration_ReadCh0ControlInput`，再呼叫 `BindCh0Controller()`。輸出使用 `FbPidOutput_t`：MV 0～1000、`valid`、`mv_count`、`status`。

正式 CKLIB 的相容性、參數、控制週期／AT 週期仍需目標建置與實測。本組裝不解決 archive ABI 相容問題，也不把測試後端換成自製 PID。若使用 AUTO_TUNE，必須使 adapter／L04 的時序契約與本版 20ms 排程一致；完成後的模式轉換沿用 L04，未新增另一套 RK `stage` 狀態機。

## 5. 最小使用範例（主迴圈單次設定）

先等待 L03 發布合法溫度量程、L05 已消費設定通知。`ProductApplication_Init()` 已綁 IO。範例配置 CH0 MV1→PWM0，MV2 不接；Alarm0→Logic0→DO0，**不讓 Alarm 自動干涉 Control**。以下設定不是每輪重複執行。

```c
ProductAlarmLogicAdapter_t *al = ProductFbScheduleIntegration_GetAlarmLogicAdapter();
FbAlarmConfig_t alarm;
FbLogicConfig_t logic;
ProductAlSource_t sources[FB_LOGIC_INPUT_COUNT] = {
    {PRODUCT_AL_SOURCE_ALARM,0,0}, {PRODUCT_AL_SOURCE_ONE,0,0},
    {PRODUCT_AL_SOURCE_ONE,0,0}, {PRODUCT_AL_SOURCE_ONE,0,0}
};
ProductChannelAssemblyConfig route = {0};
FbAlarm_DefaultConfig(&alarm);
alarm.mode = FB_ALARM_MODE_ABSOLUTE_HIGH;
alarm.alarm_high = 85000; /* 85.000°C，僅示範門檻，不取代系統 MCU 過溫保護 */
if (!ProductAlarmLogicAdapter_SetAlarm(al,0,0,&alarm,true)) return false;
FbLogic_DefaultConfig(&logic);
logic.operator_type = FB_LOGIC_OPERATOR_AND;
if (!ProductAlarmLogicAdapter_SetLogic(al,0,&logic,sources,true)) return false;
if (ProductFbScheduleIntegration_SetChannelSv(0,60000) != PRODUCT_CHANNEL_SV_OK)
    return false; /* 首次接受60.000°C；重複設定也可接受 UNCHANGED */
#if PRODUCT_PID_CH0_TEST_ENABLED
if (!ProductFbScheduleIntegration_ConfigureCh0PidTest(false,60000,100)) return false;
/* 固定10.0%測試後端；正式產品改成初始化／Bind 真正 Controller。 */
#endif
route.pwm[0] = 0;
route.pwm[1] = PRODUCT_ASSEMBLY_UNBOUND;
route.low[0] = route.low[1] = 0;
route.high[0] = route.high[1] = 1000;
route.digital_output = 0;
route.do_source = (ProductAlSource_t){PRODUCT_AL_SOURCE_LOGIC,0,0};
route.trip_enabled = false;
if (!ProductFbScheduleIntegration_ConfigureCh0Assembly(&route)) return false;
/* 設定完成仍STOP；操作員的獨立Run請求才呼叫： */
if (!ProductFbScheduleIntegration_SetCh0Run(true)) return false;
```

如果產品要採 RK 的「Alarm＋加熱中 → 停機」規則，明確設定 `trip_enabled=true`、`trip_source` 指向 Alarm 或 Logic、`trip_only_when_heating=true`。此判斷在輸出仲裁使用本輪 **MV1>0** 與本輪布林結果，並非拿 Logic 來串住 Controller 的一般 enable。

## 6. 輸出與異常策略

| 條件 | Control／PWM | Alarm／Logic／DO |
|---|---|---|
| 正常 RUN | Controller 計算 MV；有效才映射輸出 | 另外計算；DO 可選 Alarm／Logic／常數 |
| 正常 STOP | PWM 立即零；Controller reset | PV 合法時仍可運行 DO，不跟著 Control STOP 停用 |
| 無 SV 或 Controller 無效 | 不能 Run／控制失效停機 | 絕對值 Alarm 可獨立運行，不因缺 SV 而停 DO |
| PV 無效、過期、缺資料 | 停機，輸出零；恢復後不自啟 | 無效資料不當成正常 false；DO 零 |
| `quality_revision` 改變但錯過 invalid | 清控制狀態／停機，需新 Run | 既有 Alarm／Logic 的品質處理由各 adapter 保留 |
| Sensor Type／configuration_revision 改變 | 立即零、reset、review；重新 Configure 確認後再 Run | 既有通知清歷史／驗證量程；組裝 DO 在 review 期間零 |
| 選配 Trip 成立 | 停機鎖在 STOP，下一次新 Run 才能啟動；條件未解除又會停機 | 有效 Alarm／Logic 可繼續反映事件 |
| 選配 Trip 來源無效／未啟用 | 阻止控制、零輸出 | DO 零，不把無效保護當成 false |
| Safety 禁止 | PWM／DO 零；L03 PWM service 仍保留最終 inhibit | 不跨過系統 Safety |
| IO callback 失敗 | `OUTPUT_ERROR`、io_fault、嘗試全部零；Configure 成功才解鎖 | 同左；失敗不能宣稱已達實體安全電位 |

MV 輸入必須是0～1000；非法值阻止輸出，不偷偷截斷。對 MV>0，輸出為 `low + round(MV*(high-low)/1000)`；MV=0 無條件輸出0，避免下限造成停止時仍加熱。`low≤high≤1000`，兩個 MV 不得映射同一 PWM。

## 7. 本版未移植／仍待驗證

- RK 範例的 FF、C-test、風扇冷卻到35°C、完整 Re-AT 參數保存／重新整定流程。本版不硬編35°C或假設風扇腳位。
- 正式 CKLIB／AT 數值與穩定度、實體 PWM／DO 波形、斷線實板恢復、下載／重啟、Flash／SRAM／堆疊餘量、最差執行時間。
- CH1～CH3 的多控制迴路、輸出資源分配、組裝配置的 NVM／Register Map／Python 實板操作。
- 若要修改「停機後自動恢復」或「保留／清除 AT 結果」，應另訂產品政策及測試，不把目前 STOP 策略默默改成自啟。

## 圖面命名補充（2026-12-17）

採用 `SVC_`（L03服務）、`FB_`（L04共用運算）、`APP_`（L05產品組裝）前綴。PWM／DO 的上層命令視圖分別稱 `APP_PWM_OUTPUT`／`APP_DO_OUTPUT`，僅畫輸入接腳；兩者目前仍由本頁的 `ProductChannelAssembly` 共用仲裁，未拆成獨立故障域。詳見 [模組命名與接腳圖](MODULE_NAMING_AND_PIN_DIAGRAMS.md)。

## 執行接腳與參數表（2026-12-17）

[模組接腳／L05接線文件](MODULE_NAMING_AND_PIN_DIAGRAMS.md) 已將設定參數移至各圖下表格，另列L05 Control／Alarm應用。PV量程隨Snapshot供L05驗證；Controller MV界限與PWM映射Low／High目前分開設定，尚未包在MV結果中自動傳遞。此為現況說明，不改L04接腳或執行邏輯。

