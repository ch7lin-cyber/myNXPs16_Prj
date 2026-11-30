# DTX 燒錄後自動測試

## 摘要

在 `branch10_DTX` 燒錄完成並重開機後，執行 `dtx_hardware_test.py`。
預設為 921600 baud、Modbus RTU／8N1，自動探測站號 1／2。
測試預設會切換感測器設定及實際 PWM／DAC／DO 輸出，結束或按一次 Ctrl+C 時還原
執行前讀到的 Active 設定。請在獨立測試板上執行，輸出端勿連接正在工作的負載。

此工具只用於 DTX，不套用其他分支的 register map。
韌體至少需包含 `576b5f7` 的 `1100h..1103h` 即時 Sensor Type 功能。

## 執行

在專案根目錄開啟命令列，安裝一次相依套件：

```powershell
python -m pip install pyserial
```

四個類比輸入接頭短接、開機後執行：

```powershell
python _Product\Tools\dtx_hardware_test.py --port COM23
```

若已量到接頭附近環境／冷端參考溫度，例如 25.0°C：

```powershell
python _Product\Tools\dtx_hardware_test.py --port COM23 --ambient 25.0
```

同一條 RS-485 線上有站號 1、2 兩台時，須指定其中一台：

```powershell
python _Product\Tools\dtx_hardware_test.py --port COM23 --slave 2
```

只讀診斷、不切換任何設定及輸出：

```powershell
python _Product\Tools\dtx_hardware_test.py --port COM23 --read-only
```

## 測試項目

| 項目 | 實際檢查 | 判定範圍 |
|---|---|---|
| 通訊 | 探測站號、版本、FC03／04，FC06／10 寫保留 RAM | CRC／LRC、回應長度、echo 由現有 client 驗證 |
| 站號腳位 | `1540h..1543h`，PIN85 低=1、高=2，PIN86 不影響站號 | 腳位讀值解碼；不自動改變實體跳線 |
| Register map | 逐列讀取 CSV 中所有非 W 項目 | 不因單一位址錯誤停止其他讀取；原始資料保留於報告 |
| Sensor Type | 每個選定通道測試全部 24 種代碼，交替用 FC06／FC10 寫 `1100h..1103h` | Active 回讀、免 Apply；RTD／電流在 TC 短路接線下不判定量測精度 |
| Pending 隔離 | 標準 Sensor Type 寫入不立刻生效；暫存濾波後用即時 Sensor Type 入口 | 即時指令不偷套用 Pending 濾波，後續 Apply 不恢復舊 Sensor Type |
| 短路 TC-K／CJC | 設 TC-K、CJC=內部 TMP20、CJC offset=0；收集新樣本 | 無獨立參考時僅驗證 -20..85°C 合理範圍；有 `--ambient` 才比較參考誤差 |
| CJC 關閉 | 同一短路輸入設 CJC=0 | PV 應接近 0°C，預設容差 ±3°C；完成後再開啟 CJC |
| 通道一致性 | 四通道短路且內部 CJC 開啟的平均 PV | 預設最大差異 5°C；依接頭溫差調整 |
| PV 相容區 | `4908h..490Bh` 對照 Float32 濾波 PV | int16 ×0.1、飽和及相鄰採樣差異；容許一個 0.1 單位步距 |
| ADC | `4E00h..4EFFh`，initialized、active faults、成功取樣計數 | 計數必須前進，記錄歷史 CRC／transport counters |
| PWM 週期 | `4918h..491Bh` 寫 10／1000／10000 ms | 免 Apply 的 Active 回讀；不得改變 DAC |
| MV→PWM／DAC | `4910h..4913h` 寫 0／250／500／750／1000 | PWM duty 及依 endpoint 計算的 DAC raw code 回讀 |
| 四通道 FC10 | 同時設定四路不同 MV／period | 通道隔離及批次對映 |
| DO | `4914h` 寫單 bit、全開、交錯、全關 | 邏輯 mask 回讀；實體腳位需量測 |
| 標準輸出 Apply | `1300h`、`1400h`、`1510h` 分別暫存再送 Apply | Active 不提前改變，Apply 後與相容位址一致 |
| 非法請求 | MV>1000、period=0/>10000、DI／DO 高位、無效 Sensor Type、跨界、舊 ADC 位址、唯讀寫入 | 預期 02／03；含非法值的 FC10 不得部分套用 |
| 系統健康 | Fault count、Safety inhibit、低電壓狀態 | 不自動清除 fault 或解除安全抑制 |
| 通訊負載 | 預設連續讀相容區 10 秒 | 不可失聯且 ADC 計數繼續前進 |
| 還原 | 原始 Sensor Type／CJC／offset／filter、PWM／DAC／DO、保留 RAM | 各還原項目獨立記錄；單一還原失敗仍繼續其他還原 |

感測器測試代碼：11、15、23、26、46、48、58、62、80、84、93、100、101、102、
113、114、115、116、117、120、121、122、123、124。

切換 Sensor Type 會沿用韌體的 ADC／Alarm／Safety／NVM 事件流程。
因此僅回讀 Active 類型的步驟，不表示該感測器電氣精度已驗證。
TC-K 的後續短路測試另外要求成功取樣計數前進及 input_error=61。

## 短接輸入與 CJC 的意義

TC 接頭短接時差動輸入接近 0 mV，啟用 CJC 後 PV 應接近冷端溫度。
目前韌體沒有對外提供獨立的 raw CJC 溫度 register，因此工具不會虛構一個 CJC 位址。
`--ambient` 應填入接頭／冷端附近的獨立參考溫度，並考慮 TMP20 與接頭之間的熱梯度。
不填參考值時，報告明確標示這只是短路合理性測試，不能當作 CJC 絕對精度驗證。

預設每階段先等待 4 秒，再取得 5 筆有新成功 ADC 計數的資料。
記錄未濾波與濾波 PV；CJC 與 0°C 判定使用未濾波 PV，避免既有 IIR 歷史延遲造成誤判。
取樣計數與 PV 是不同請求，不能當成同一時刻的原子 snapshot。

## 參數

完整清單：`python _Product\Tools\dtx_hardware_test.py --help`。

| 參數 | 預設／用途 |
|---|---|
| `--port COM23` | 必填 DUT port |
| `--slave 1` / `--slave 2` | 不填時探測 1／2；兩台都有回應會停止並要求明確指定 |
| `--baud 921600` | DUT 鮑率 |
| `--mode rtu` / `--mode ascii` | 必須與韌體目前模式一致；ASCII 使用 7E1，不會自動切換韌體 |
| `--channels 0,1,2,3` | 類比測試通道；四通道輸出批次測試仍涵蓋全部輸出 |
| `--read-only` | 不送任何寫入命令 |
| `--all-sensors` | 全 24 種，預設已啟用 |
| `--quick-sensors` | 改測七種代表型別以縮短時間 |
| `--ambient 25.0` | 獨立溫度參考 |
| `--cjc-tolerance 5` | CJC 與參考的允差 °C |
| `--zero-tolerance 3` | 關閉 CJC 後短路 PV 的零點允差 °C |
| `--channel-tolerance 5` | 短路通道均溫最大差異 °C |
| `--samples 5` | 每個測量階段筆數 |
| `--sample-interval 0.2` | 採樣間隔秒數；另有傳輸 request pacing |
| `--sample-timeout 20` | 新樣本／設定等待逾時秒數 |
| `--settle 4` | 切換 CJC 後等待秒數 |
| `--duration 10` | 通訊負載測試秒數 |
| `--timeout 1` | 單筆通訊逾時秒數 |
| `--dac-min 0,0,0,0` | 必須與韌體 `PRODUCT_DAC_MV_MIN_CODES` 相符 |
| `--dac-max 65535,65535,65535,65535` | 必須與韌體 `PRODUCT_DAC_MV_MAX_CODES` 相符 |
| `--trace` | 額外列印 TX／RX frames |
| `--output-dir dtx_test_reports` | 報告根目錄，每次建立時間戳子目錄 |

## 報告與退出碼

身分檢查會分段讀取 `1200h..1207h`、`1209h..120Bh`，跳過只能寫入的
`1208h` Apply Key。報告 serial 陣列的第 8 個 offset 以 `null` 表示未讀取。
溫度還原使用 Sensor Type／CJC 的個別 FC06 暫存寫入，再送該通道 Apply；
不使用韌體不支援的 `1007h` 起兩個 registers 的 FC10。

每次測試前會記錄 `health.baseline_observation`，並在 `health_observations` 保存
FaultService 記錄及當下 ADC active fault categories。一般測試可用 `4801h` selector
列舉 fault（讀完會還原 selector）；`--read-only` 僅讀目前選定項目。
FaultService 的 retained/active 記錄與 ADC 即時異常是不同狀態；即時 ADC 恢復為 0
不表示 FaultService 的記錄已清除。有 retained fault 時仍判定 health FAIL，
並顯示 baseline 數量，不自動清除或把 FAIL 改成 PASS。

- `results.csv`：Excel 可讀的 UTF-8 BOM 測項表，PASS／FAIL／ERROR／SKIP 與量測值。
- `report.json`：參數、站號、原設定、測試細節、完整 register inventory 與摘要。
- `transactions.jsonl`：每筆 request PDU、response 或 error 與 UTC 時間，逐筆 flush。

退出碼：0＝已執行項目全通過；1＝有 FAIL／ERROR（包含還原失敗）；
2＝連線或執行環境錯誤；130＝使用者 Ctrl+C 中斷。
退出碼 0 不代表 SKIP 項目已通過。
即使找不到 DUT，也會留下報告。遇到 timeout 不會把它當作預期 Modbus exception，
也不會盲目重送不確定是否成功的寫入；只有明確的設定忙碌 exception 04 才有限次等待重試。

## 自動測試的界限

報告會列出下列 SKIP，避免以 register 回讀冒充硬體驗證：

- PWM 實際週期／duty、DAC 電壓／電流精度、DO 腳位電位：需示波器／電表／回授。
- DI 實體跳變：需外接訊號或已知接線的 loopback。
- 站號腳位切換：需修改 PIN85／PIN86 並重開機驗證。
- WDT reset：需 MCU 前景故意卡住；韌體目前沒有遠端注入入口。
- NVM 斷電保存：需斷電重啟後比較；還原時的 Active 回讀不等於已驗證掉電保存。
- FRAM 破壞性 checkerboard、Factory Calibration Apply：不自動執行，避免覆寫出廠資料。
- 自動切鮑率／parity／station／protocol：本次只測選定的連線格式。
- FC1／USB／CAN／DipSW：本 DTX 板不使用。
- 有效 PV／DI 覆寫：實際量測可能在下一筆通訊前覆蓋，不以短暫覆寫回讀作必過測項；Host 測試已有覆蓋。

原始 Pending 值沒有完整對外讀取介面，所以請在剛燒錄／重開機後執行，勿與其他主站同時修改設定。
工具可以還原原始 Active 值，但無法還原外部主站執行前未公開的 Pending 暫存內容。
正常例外或一次 Ctrl+C 會進入還原；拔線、斷電、強制結束程序或第二次中斷可能使還原未完成，
此時請依 `report.json` 的原始設定與 cleanup 結果處理。預設會保留測試後的 fault/event 記錄供除錯。

## 從舊報告補做設定還原

若舊工具的還原失敗，可使用原本報告中的 `original_settings` 補做還原，
不用重新跑完整測試。例如：

```powershell
python _Product\Tools\dtx_hardware_test.py --port COM8 --slave 1 --restore-report "dtx_test_reports\原測試時間資料夾\report.json"
```

這個模式會驗證報告數值、固定 register 範圍與站號，再還原輸出及指定通道的設定，
建立新報告。請選擇正確裝置的報告；站號相同並不能證明是同一塊實體板。
它不清除 fault，也不判定還原後接線是否符合原始 Sensor Type。
例如原 CH0=113（Pt100），還原後保持 TC 接頭短接可能再次出現量測錯誤，
這不代表設定還原失敗。`--restore-report` 不可與 `--read-only` 同時使用。

## 離線回歸

```powershell
python -m unittest discover -s _Product\Tests -p test_dtx_hardware_test.py
```

離線測試驗證端點換算、Modbus exception／timeout 區分、忙碌重試、FC04 解碼、
還原失敗隔離、Ctrl+C 還原、read-only 無寫入、連線失敗報告及站號歧義處理。
離線通過不代表已在實板通過。
