# 系統模組命名與輸入／輸出接腳圖

日期：2026-12-17。原始碼基準：`branch2_ver2_directUpdate`／`7f282aa`，PlatformCore `73adb19`。

## 1. 命名規則

| 前綴 | 性質／層級 | 圖面名稱 | 現有程式對應 |
|---|---|---|---|
| `SVC_` | L03 系統服務 | `SVC_ANALOG_INPUT` | `ProductSensorMeasurementService`、`SensorConversionService` 等量測服務 |
| `FB_` | L04 共用運算功能塊 | `FB_PID`、`FB_ALARM`、`FB_LOGIC` | `FbPid`、`FbAlarm`、`FbLogic` |
| `APP_` | L05 產品組裝／政策 | `APP_CONTROL_LOOP`、`APP_ALARM_LOGIC` | L05 的獨立 Control 與 Alarm／Logic 排程、Adapter |
| `APP_` | L05 輸出端點 | `APP_PWM_OUTPUT`、`APP_DO_OUTPUT` | `ProductChannelAssembly` 的兩個功能視圖 |
| `SVC_` | L03 輸出服務 | `SVC_PWM_OUTPUT`、`SVC_DIGITAL_OUTPUT` | `PwmOutputService`、`DigitalOutputService` |

`FB_` 保留給 L04 具明確運算契約與可重用狀態的功能塊。類比量測服務不稱 `FB_ANALOG_INPUT`，產品輸出組裝也不稱 `FB_OUTPUT_MODULE`。

本次採用的是**架構圖／文件顯示名稱**，保留既有 C symbol 與檔名，不宣稱已新增同名 C class 或重構程式。舊文件中的 `FB_CONTROLLER` 對照 `APP_CONTROL_LOOP`（組裝）／`FB_PID`（運算核心）；`FB_OUTPUT_MODULE` 對照 `APP_PWM_OUTPUT`／`APP_DO_OUTPUT`。

## 2. 圖面邊界與並行關係

- **類比輸入只畫輸出**：這是「L05 如何取用量測服務」的上層視圖；ADC、CJC、Sensor Type 設定仍存在，屬內部硬體／設定面，不畫成上層使用接腳。
- **PWM／DO 輸出模組只畫輸入**：這是「L05 如何下達輸出命令」的端點視圖；向下呼叫 Service／HAL／Driver 表示在模組內。診斷回讀另外列，不畫成命令輸出腳。
- **L04 FB 畫雙向接腳**：左側為運算輸入與配置／命令，右側為運算結果。配置透過 Init／SetParameter／SetAlarm 等設定，不表示每輪 Execute 都是相同參數列表。
- **接腳不是 MCU package pin**，實體 GPIO／CTIMER／極性另由硬體路由文件定義。

```mermaid
flowchart TD
    AI["SVC_ANALOG_INPUT：PV／品質／時間／世代"]
    C["APP_CONTROL_LOOP：FB_PID"]
    A["APP_ALARM_LOGIC：FB_ALARM → FB_LOGIC"]
    P["APP_PWM_OUTPUT：MV 命令端點"]
    D["APP_DO_OUTPUT：布林命令端點"]
    S["系統 Safety／品質／設定變更狀態"]
    AI --> C
    AI --> A
    C --> P
    A --> D
    A -. 選配 Trip .-> P
    S --> P
    S --> D
```

Control 與 Alarm／Logic 在單核心主迴圈依序釋出、邏輯上獨立，不是多執行緒同時執行。一般 Logic 結果不作為 Controller 的 enable；有需要時，產品明確選配 Trip，於輸出仲裁決定是否停機。`FbMovingAverage` 預設停用。

## 3. SVC_ANALOG_INPUT：只有輸出接腳

![SVC_ANALOG_INPUT 接腳圖](images/module_pins/01_svc_analog_input.svg)

| 接腳 | 實際 Snapshot 欄位 | 單位／語意 |
|---|---|---|
| PV | `engineering_value` | 溫度為 `int32_t`／0.001°C；本圖用途是溫度 Control／Alarm |
| VALID | `valid` | 必須合併品質、錯誤、型別與時間檢查，不能只看此旗標 |
| QUALITY | `quality_flags`、`input_error` | 過期、來源故障、恢復中等狀態 |
| CONVERSION | `conversion_flags` | 轉換異常 |
| SAMPLE_ID | `sample_sequence` | 新樣本判定 |
| TIME | `processed_timestamp_ms`、`processed_timestamp_valid` | 首次處理時間，不是精確 ADC 擷取時間 |
| AGE | `sample_age_ms` | ms；無有效計時樣本時可能為 UINT32_MAX |
| SENSOR_TYPE | `sensor_type` | 已接受的型別 |
| RANGE／RANGE_VALID | `configuration_minimum／maximum`、`configuration_range_valid` | 名目量程及可用性；溫度採0.001°C |
| CONFIG_REV | `configuration_revision` | 設定世代，通知下游重驗／清狀態 |
| QUALITY_REV | `quality_revision` | 品質失效世代，可捕捉排程錯過的 invalid 區間 |

本服務同時支援電壓／電流轉換，但現有 CH0 Control／溫度 Alarm 會拒絕非溫度型別，不能把其他工程單位的數字直接當 °C 使用。

## 4. FB_PID：Controller 的 L04 核心

![FB_PID 接腳圖](images/module_pins/02_fb_pid.svg)

- 實際函式：`FbPid_Execute(instance, input, output)`；L05 外層為 `ProductPidControllerAdapter`。
- PV／SV：0.001°C；MV：0～1000，代表0～100%。`mv_count` 決定可使用哪幾個輸出。
- `CONFIG` 對應 `FbPidConfig_t`：`mode`、`auto_tune_target_mode`、`control_action`、AT period／tolerance。
- `PARAMETERS` 由 `FbPid_SetParameter()` 配置：PID／冷卻PID參數、MV界限、Deadband、Alpha／Beta／Gamma、I-preload、PDOF與AT相關設定。各參數單位依後端契約，不因PV／SV改採0.001°C而全部改刻度。
- `sample_sequence` 屬 L05 Adapter 的資料年齡管理，沒有額外發明為 L04 的運算引腳。
- Debug 目前固定 MV 後端只驗證串接，不代表正式 PID／AT 數值控制完成。

## 5. FB_ALARM：雙向接腳

![FB_ALARM 接腳圖](images/module_pins/03_fb_alarm.svg)

- 實際函式：`FbAlarm_Execute(instance, config, input, output)`。
- `LIMITS`、`MODE／OPTIONS`、`DELAY／STANDBY` 屬 `FbAlarmConfig_t`；其餘左側為運算輸入。
- PV／SV／Alarm門檻／峰值溫度皆以0.001°C表示。
- `alarm_active` 是延遲、手動鎖存及反向後的結果。判讀時同時看 `status`，不能以 invalid 時的 false 當成正常無警報。
- Sensor Type 改變時由 L05 保留參數、清歷史並檢查有效門檻；不由 L04 自動縮放門檻。

## 6. FB_LOGIC：獨立列圖

![FB_LOGIC 接腳圖](images/module_pins/04_fb_logic.svg)

- 實際函式：`FbLogic_Execute(instance, config, input, output)`。
- 四個 `inputs[]` 只使用 bit0；不是把PV溫度直接當邏輯輸入。
- 接腳順序為輸入反向 → AND／OR／XOR → 輸出反向 → ON／OFF Delay。
- L04 沒有 `input.valid` 接腳；來源有效性與 `logic_blocked` 由 L05 管理，再決定 `enable`，不能在圖上誤加已存在的 L04 valid 腳。
- `value` 為0／1；可接 DO，或作為產品選配的 Trip 來源。

## 7. APP_PWM_OUTPUT：只有輸入接腳

![APP_PWM_OUTPUT 接腳圖](images/module_pins/05_app_pwm_output.svg)

| 接腳／配置 | 現有對應 | 語意 |
|---|---|---|
| CONTROL_MV／VALID | `control` 的 MV、valid、status、mv_count | 取 Controller 結果，不接受無效 MV |
| PV_VALID | `pv_valid` | 來源資料可用性 |
| RUN_STOP | `SetCh0Run()`／組裝 `run` | 命令面，停止時PWM零 |
| SAFETY_INHIBIT | `inhibited` | 系統安全禁止 |
| TRIP／VALID | `trip`、`trip_valid` | 產品明確選配的保護條件 |
| PWM_ROUTE | `config.pwm[2]` | MV1／MV2對應PWM；255表示未綁定 |
| OUTPUT_RANGE | `config.low[2]／high[2]` | 正MV的範圍映射；MV=0直接零 |
| TRIP_POLICY | `trip_enabled`、`trip_only_when_heating` | 是否Trip、是否要求MV1>0 |
| INVALIDATE | `Invalidate(reason)` | 設定變更／品質失效等管理命令 |

PWM period 仍由 L03 `PwmOutputService_SetPeriod()` 配置，**不在目前 `ProductChannelAssemblyConfig` 中**，因此沒有把它畫成現有組裝引腳。L04 `FbOutputLimiter` 尚未接入，不把 rise/fall rate 畫成已實作的輸入。

## 8. APP_DO_OUTPUT：只有輸入接腳

![APP_DO_OUTPUT 接腳圖](images/module_pins/06_app_do_output.svg)

| 接腳／配置 | 現有對應 | 語意 |
|---|---|---|
| BOOL_COMMAND | `digital` | 經解析的Alarm／Logic／常數 |
| COMMAND_VALID | `do_valid` | 布林來源是否可用 |
| PV_VALID | `pv_valid` | 目前量測資料是否可用 |
| SAFETY_INHIBIT | `inhibited` | 系統安全禁止 |
| DO_ROUTE | `config.digital_output` | 實體DO通道；255表示未綁定 |
| DO_SOURCE | `config.do_source` | L05解析的來源選擇 |
| INVALIDATE | `Invalidate(reason)` | 共用組裝狀態與失效管理 |

DO 不需要 MV／PID比例限制／PWM週期；**一般 Control STOP 不應關閉有效的 Alarm／Logic DO**，因此圖面沒有一般的 Control Run 接腳。

## 9. 為什麼 PWM／DO 分開畫？程式目前拆到哪裡？

| 項目 | PWM | DO |
|---|---|---|
| 命令型態 | 連續量MV，0～1000 | 布林0／1 |
| 主要來源 | Controller MV1／MV2 | Alarm／Logic／常數 |
| 輸出處理 | MV合法性、範圍映射、Control Run、選配Trip | 來源選擇與布林有效性 |
| 一般Control STOP | PWM零 | 合法Alarm／Logic仍可運作 |
| L03服務 | PwmOutputService | DigitalOutputService |
| 實體途徑 | HAL PWM → driver → CTIMER | HAL GPIO → driver → DO |

**本版是「圖面責任拆分」，不是「程式或故障域已完全拆分」。**目前兩者仍共用 `ProductChannelAssembly`。IO fault、configuration review、無效的選配Trip來源等共用仲裁會使DO下零命令；不能因圖上拆開就宣稱兩者故障完全隔離。

若未來要求「PWM driver故障時，Alarm DO仍必須保持警報」，需另外修改共享仲裁及IO失敗政策並補實測；本次不改變運行行為。

## 10. 診斷回讀是另一個介面

| 回讀介面 | 用途 |
|---|---|
| `GetCh0Assembly()` | state、run、io_fault、configuration_review與命令診斷 |
| `PwmOutputService_GetState()` | requested／applied duty、inhibited及period |
| `DigitalOutputService_GetState()` | DO狀態、valid mask與driver錯誤 |
| 實體量測 | 確認GPIO電位／PWM波形，不能由命令值取代 |

不把這些查詢畫成 PWM／DO 命令端點的輸出引腳，符合「類比只有輸出、輸出模組只有輸入」的上層接線視圖。

## 原始碼對照

- APP：`_Product/Source/L03_System/product_sensor_measurement_service.h`
- APP：`_Product/Source/L05_Application/product_channel_assembly.h` 與 `product_fb_schedule_integration.c`
- PlatformCore：`L04_FunctionBlock/Control/FbPid.h`
- PlatformCore：`L04_FunctionBlock/Alarm/FbAlarm.h`
- PlatformCore：`L04_FunctionBlock/Utility/FbLogic.h`
- 既有組裝說明：[L05_CHANNEL_ASSEMBLY.md](L05_CHANNEL_ASSEMBLY.md)

本次僅調整命名規範、架構圖與說明；未變更C API、MCU建置配置或執行邏輯。
