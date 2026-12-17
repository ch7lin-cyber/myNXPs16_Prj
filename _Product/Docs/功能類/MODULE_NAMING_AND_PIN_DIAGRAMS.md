# 系統模組命名、運算接腳與 L05 接線

更新：2026-12-17。程式基準：`branch2_ver2_directUpdate`／`7f282aa`；PlatformCore `73adb19`。

## 圖面規則

1. **接腳只表示運算期間的資料／控制訊號輸入輸出**，包括PV、SV、MV、有效性、Reset與實際時間間隔。PB／TI／TD、Alarm門檻、Mode、路由等配置，全部放在各圖下方的參數表，不畫成訊號接腳。
2. `SVC_`＝L03服務；`FB_`＝L04共用運算；`APP_`＝L05產品組裝。這是文件顯示名稱，未重命名C symbol。
3. 類比輸入採向上層提供資料的視圖，只有右側輸出。PWM／DO採命令終點視圖，只有左側輸入；底層Service／HAL／Driver在方塊內向下委派。診斷回讀另列。
4. Snapshot量程、品質、時間與世代是隨樣本來源取得的中繼資料，可在**L05應用視圖**畫為資料接腳；不能因此宣稱 `FbPidInput_t`／`FbAlarmInput_t` 已增加min／max欄位。
5. `APP_PWM_OUTPUT`／`APP_DO_OUTPUT`目前仍共用 `ProductChannelAssembly` 仲裁，圖面拆分不代表程式或故障域已分離。`FbMovingAverage`預設停用，不接在本例PV鏈中。

## 1. SVC_ANALOG_INPUT：類比輸入服務

![SVC_ANALOG_INPUT接腳圖](images/module_pins/01_svc_analog_input.svg)

**參數設定與用途：**

| 參數／配置 | 用途 | 目前對應 |
|---|---|---|
| Sensor Type | 選擇TC／RTD／電壓／電流轉換與硬體量測條件 | Active temperature input配置；量測服務解析 |
| 名目量程 | 由型別定義合法工程範圍，不任意覆寫 | `nominal_min／max` → Snapshot `configuration_minimum／maximum` |
| CJC來源／補償 | 熱電偶冷接點補償 | 產品CJC配置及SensorConversionService |
| 輸入濾波 | 抑制尖峰與量測雜訊 | L03既有median／IIR配置；不是L05 MovingAverage |
| 校正資料 | 將ADC量測校正後再做工程轉換 | FactoryCalibration profile |
| 過期／恢復條件 | 防止沿用舊資料，恢復時等待連續有效新樣本 | ProductSensorMeasurementConfig |

PV溫度刻度為0.001°C；例如25123代表25.123°C。Snapshot也提供`valid`、品質／錯誤、sequence、首次處理時間、量程與世代。下游應合併檢查，不能只讀PV數字或單一valid旗標。電壓／電流不是本例溫度控制的可直接相容來源。

## 2. FB_PID：L04 Controller核心

![FB_PID接腳圖](images/module_pins/02_fb_pid.svg)

**參數設定與用途：**

| 參數 | 用途 | 設定介面 |
|---|---|---|
| `mode` | AUTO_TUNE／ON_OFF／PID／PID_FB | `FbPid_Init()`配置 |
| `control_action` | 加熱／冷卻／雙向 | Init配置 |
| `auto_tune_target_mode` | AT完成後採用的控制器 | Init配置 |
| AT period／tolerance | AT呼叫週期與可接受誤差 | Init配置；須符合實際排程 |
| PB／TI／TD、冷卻側參數 | 控制器增益與動態 | `FbPid_SetParameter()` |
| MV1／MV2 High／Low | Controller的功率界限 | SetParameter；不是PV溫度量程 |
| Deadband、Alpha／Beta／Gamma、I-preload、PDOF | 控制特性與預載等 | SetParameter；各自單位依後端契約 |
| AT ratios／MV limits／外亂補償 | 整定行為與可用輸出 | SetParameter |

運算函式為`FbPid_Execute(instance, input, output)`。PV／SV為0.001°C；MV為0～1000（0～100%）。`sequence`與來源量程由L05 Adapter處理，不是L04 PID接腳。Debug固定MV後端只驗證資料鏈，不代表正式PID／AT算法已完成驗證。

## 3. FB_ALARM：L04溫度警報

![FB_ALARM接腳圖](images/module_pins/03_fb_alarm.svg)

**參數設定與用途：**

| 參數 | 用途 | 目前欄位 |
|---|---|---|
| Alarm Mode | 絕對／相對／遲滯等判斷 | `mode` |
| Alarm High／Low | 絕對門檻或相對SV偏差；0.001°C | `alarm_high／alarm_low` |
| Reset Mode | 自動解除或手動鎖存 | `reset_mode` |
| Assertion Delay | 條件持續成立多久才生效 | `delay_ms` |
| Standby Band | 待機解除條件 | `standby_band` |
| Options | 待機、反向與峰值紀錄 | `options` |

運算函式為`FbAlarm_Execute(instance, config, input, output)`。圖上Reset／Clear Peak是運行中的命令訊號，不是固定配置。L05的目標政策改為：**有效門檻越界時，自動修正為 MAX／MIN（高於 MAX 修正為 MAX，低於 MIN 修正為 MIN）**。此為待實作的設計變更，目前程式仍採越界阻擋；`valid=false`不代表正常無警報，須看status。Control STOP不是Alarm輸入，因此兩條應用迴路可獨立運行。

## 4. FB_LOGIC：L04布林邏輯

![FB_LOGIC接腳圖](images/module_pins/04_fb_logic.svg)

**參數設定與用途：**

| 參數 | 用途 | 目前欄位 |
|---|---|---|
| Operator | OFF／AND／OR／XOR | `operator_type` |
| Input Inversions | 各輸入是否反向 | `input_inversions[4]` |
| Output Inversion | 運算結果是否反向 | `output_inverted` |
| ON Delay | 0→1延遲 | `on_delay_ms` |
| OFF Delay | 1→0延遲 | `off_delay_ms` |

運算函式為`FbLogic_Execute(instance, config, input, output)`。四個inputs只使用bit0，value輸出0／1。**L04沒有valid輸入腳**；L05解析來源有效性，決定enable及下游可用性。來源選擇配置屬下一節的L05應用。

## 5. APP_CONTROL_LOOP：L05控制應用

![APP_CONTROL_LOOP接腳圖](images/module_pins/07_app_control_loop.svg)

**參數設定與用途：**

| 配置 | 用途 | 目前狀態 |
|---|---|---|
| PV來源 | 決定控制哪個量測通道 | 本版CH0，讀L03原始溫度Snapshot；不是L05 MA結果 |
| Controller綁定 | 指定使用的Controller adapter | `BindCh0Controller()`；預設Debug為固定MV測試adapter |
| Provider | 交付本輪PV／SV／enable／valid | `ReadCh0ControlInput()` |
| 排程週期 | 決定Controller運算釋出 | 目前20ms；實際elapsed_ms送入L04 |
| 新鮮度／型別規則 | 拒絕過期與非溫度輸入 | 產品整合檢查，含200ms年齡門檻 |
| 設定／品質變更政策 | 停機、清控制狀態、要求確認後再Run | L05組裝管理，不是L04參數自動縮放 |

L05讀PV及其`configuration_minimum／maximum`，驗證SV／來源；再產生L04的`pv`、`sv`、`valid`、`enable`等。圖中的量程／時間／世代引腳表示現有資料依賴，不是新增C函式參數。統一SV入口仍是`SetChannelSv()`，可同時驗證相對Alarm門檻。

## 6. APP_ALARM_LOGIC：L05警報與邏輯應用

![APP_ALARM_LOGIC接腳圖](images/module_pins/08_app_alarm_logic.svg)

**參數設定與用途：**

| 配置 | 用途 | 目前介面 |
|---|---|---|
| Alarm slot／enable | 哪個通道的哪個Alarm參與運算 | `SetAlarm()` |
| Alarm參數 | Mode／High／Low／Options等 | 傳入`FbAlarmConfig_t`，見FB_ALARM參數表 |
| CH0 Alarm PV來源 | 選raw或processed PV | `SetCh0AlarmPvSource()`；預設raw |
| Logic來源映射 | 四輸入分別取Alarm／Logic／DI／常數 | `SetLogic()`的sources[] |
| Logic參數 | Operator／反向／ON／OFF Delay | 傳入`FbLogicConfig_t` |
| 量程與相容性政策 | **有效門檻越界時自動修正為 MAX／MIN**；目前越界阻擋邏輯待配合修改 | `NotifyChannelConfigurationChanged()`、`AlarmFitsRange()` |

來源品質／量程／時間先由L05判定；Alarm與Logic結果交給輸出組裝。一般結果不串到Controller enable。若產品需要「警報＋加熱中→停機」，在輸出仲裁明確啟用Trip。

## 7. APP_PWM_OUTPUT：L05 PWM命令端點

![APP_PWM_OUTPUT接腳圖](images/module_pins/05_app_pwm_output.svg)

**參數設定與用途：**

| 參數／配置 | 用途 | 目前欄位／介面 |
|---|---|---|
| PWM Route | MV1／MV2對應實體PWM通道 | `config.pwm[2]`；255=未綁定 |
| Output Low／High | 對正MV做輸出範圍映射 | `config.low[2]／high[2]`，0～1000 |
| Trip Enable | 是否使用保護條件停止PWM | `trip_enabled` |
| Trip Source | 哪個Alarm／Logic作為條件 | `trip_source`，由L05解析後送trip／trip_valid |
| Trip Only When Heating | 是否要求MV1>0才成立 | `trip_only_when_heating` |
| PWM Period | 實體PWM週期 | 由L03 `PwmOutputService_SetPeriod()`設定，不屬目前組裝config |
| IO綁定／資源控制權 | 委派Service，避免Modbus覆寫已保留輸出 | Assembly IO callbacks／ReserveAssemblyOutputs |

RUN、MV、valid、Safety與Trip是運行中訊號，保留為接腳。路由、Low／High等配置只列於本表。MV=0直接零，不讓Low迫使停止時仍加熱；MV>0按Low／High映射。L04 `FbOutputLimiter`尚未接入，不畫出未實作的rise／fall rate功能。

## 8. APP_DO_OUTPUT：L05 DO命令端點

![APP_DO_OUTPUT接腳圖](images/module_pins/06_app_do_output.svg)

**參數設定與用途：**

| 參數／配置 | 用途 | 目前欄位／介面 |
|---|---|---|
| DO Route | 選實體DO通道 | `config.digital_output`，255=未綁定 |
| DO Source | 取Alarm／Logic／常數 | `config.do_source` |
| IO綁定／資源控制權 | 委派DO Service及保留位元 | Assembly IO callbacks／ReserveAssemblyOutputs |
| 失效政策 | PV／Safety／IO fault／review時的共同處理 | 目前`ProductChannelAssembly`政策，不是新增可寫參數 |

DO不需要MV比例、PWM週期或一般Control Run輸入。合法的Alarm／Logic可以在Control STOP時繼續反映到DO；但現版共用的IO fault、configuration review、選配Trip來源無效等仲裁仍可能使DO零命令。這不是兩個已完全隔離的故障域。

## 9. L05實際接線圖：接腳如何連接

![L05引腳接線與範圍傳遞](images/module_pins/09_l05_pin_wiring.svg)

圖上只展開主要接線以保持可讀性；完整運算接腳見前八張圖。實線是運算資料，藍虛線是量程／時間／世代中繼資料，灰虛線為選配Trip。

| 起點 | 終點 | L05負責的轉接 |
|---|---|---|
| SVC_ANALOG_INPUT.PV | APP_CONTROL_LOOP → FB_PID.pv | ReadProcessingSample／ReadCh0ControlInput；維持0.001°C |
| 同一來源PV | APP_ALARM_LOGIC → FB_ALARM.process_value | ReadAlarmSample；本例採raw PV |
| Snapshot品質／時間／世代 | 兩個L05應用 | 按各應用實際欄位檢查型別、新鮮度、invalid與設定；不直接補成L04新接腳 |
| Snapshot.PV_MIN／PV_MAX | APP_CONTROL_LOOP量程檢查 | 驗證SV與來源，決定是否可Run／valid |
| Snapshot.PV_MIN／PV_MAX | APP_ALARM_LOGIC量程檢查 | **有效門檻越界時自動修正為 MAX／MIN**（目標設計；目前程式仍設定alarm_blocked） |
| FB_PID.mv[0／1] | APP_PWM_OUTPUT.CONTROL_MV | 連同valid／status／mv_count交付仲裁 |
| FB_ALARM.alarm_active | FB_LOGIC.inputs[n] | L05依sources[]解析並管理有效性 |
| FB_LOGIC.value | APP_DO_OUTPUT.BOOL_COMMAND | 連同L05 valid交付；也可以配置直接取Alarm |
| 選定Alarm／Logic | PWM的選配TRIP | 不作為Controller的一般enable串接 |

中繼資料總線包含來源欄位，但不代表每個應用消費全部欄位：Control目前明確追蹤quality_revision；Alarm／Logic的設定通知以configuration_revision為主，另依樣本品質判定有效性。

實際週期為合作式主迴圈：先觀察PV／Safety／世代變更，20ms到期時分別執行Control、Alarm／Logic，再做共用輸出仲裁。圖面不代表硬體多執行緒並行。

## 10. MAX／MINIMUM應如何跟著資料走？

**來源量程應與PV一起被L05追蹤，但不同物理量不能共用一組MAX／MIN一路原值傳到底。**目前應分成以下範圍：

| 範圍 | 單位 | 來源／使用位置 | 現況 |
|---|---|---|---|
| PV_MIN／PV_MAX | 0.001°C | Sensor Type → Snapshot → L05 Control／Alarm量程檢查 | 已存在並使用 |
| SV合法範圍 | 0.001°C | 目前以Snapshot名目量程驗證目標，並檢查相對Alarm門檻 | 已存在；未另發明一組User SV Limit欄位 |
| Alarm High／Low | 0.001°C或相對溫度偏差 | Alarm配置；由L05驗證有效門檻 | **目標：越界時自動修正為 MAX／MIN**；目前程式尚未實作 |
| Controller MV1／MV2 Low／High | 功率／百分比域 | Controller參數設定 | 與PV量程獨立；正式後端契約另驗證 |
| PWM Output Low／High | 0～1000＝0～100% | ProductChannelAssembly配置，正MV輸出映射 | 單獨配置，未由Controller結果自動同步 |
| DO | 0／1 | 布林命令 | 不使用溫度或功率上下限 |

### 現況與設計方向的界線

- `ProductSensorMeasurementSnapshot_t`已有PV最小／最大值、range_valid與revision，因此L05可追蹤K→T後的新量程。
- `FbPidInput_t`、`FbAlarmInput_t`沒有PV_MIN／MAX腳；目前由L05檢查，不能把圖改成L04自己接收範圍卻不修改程式。
- `FbPidOutput_t`只有MV、valid、mv_count等，**沒有MV min／max欄位**。Controller的輸出限制與PWM映射限制目前分開設定，尚未建立自動傳遞／同步交易。
- 若下一步要把MV有效範圍也封裝交付，應由L05建立「值＋單位＋有效範圍＋有效性＋設定世代」的資料契約，再明訂是clamp、mapping或僅驗證；本次只有文件／圖面修改，未將此提案當成已實作功能。

### K→T的具體例子

1. Snapshot的PV_MAX由1300000變400000（1300°C→400°C），隨設定世代交給L05。
2. SV=600000（600°C）超出新範圍，不能直接恢復Control。Alarm High=900000（900°C）依新政策應**自動修正為 MAX=400000（400°C）**；低於 MIN 的有效門檻則**自動修正為 MIN**。相對警報須先由SV換算有效門檻，修正後再反算偏差參數；不可直接把偏差值當作絕對溫度截限。目前程式仍採blocked，此自動修正政策尚待實作。
3. Controller MV的百分比域仍為0～1000；不會因400°C就改成0～400。
4. PWM的Low=100、High=900仍是10%～90%的正值映射範圍；MV=500時輸出500，MV=0仍為0。

## 11. 診斷回讀與原始碼

`GetCh0Assembly()`、`PwmOutputService_GetState()`、`DigitalOutputService_GetState()`是獨立查詢介面，不畫成命令端點的輸出引腳。命令／軟體applied狀態不等於已量到實體波形。

原始碼對照：

- APP：`_Product/Source/L03_System/product_sensor_measurement_service.h`
- APP：`_Product/Source/L05_Application/product_fb_schedule_integration.c`
- APP：`_Product/Source/L05_Application/product_channel_assembly.h／.c`
- PlatformCore：`L04_FunctionBlock/Control/FbPid.h`
- PlatformCore：`L04_FunctionBlock/Alarm/FbAlarm.h`
- PlatformCore：`L04_FunctionBlock/Utility/FbLogic.h`
- [既有L05組裝說明](L05_CHANNEL_ASSEMBLY.md)

本版含八張模組接腳圖及一張L05接線圖；僅更新文件與SVG，沒有修改韌體行為、L04 ABI或寄存器配置。
