# L05 CH0 組裝 v1：Host 驗證紀錄

日期：2026-12-16（臺灣）。基準 APP `cd99fa7`，僅 APP 變更。平台 submodule 維持 `73adb19`。

## 方法與範圍

實際編譯 L05 排程／組裝／Alarm／Logic／Controller adapter 與 L04 FB，使用受控 Snapshot、固定 MV 測試後端及可注入失敗的 IO callbacks。測試不是只檢查純函式輸出，也檢查每次排程與路由寫入結果。此報告不視為 MCU、實體輸出、正式 PID／AT 或容量驗證。

執行：

```text
python _Product/Tests/run_channel_assembly_tests.py --sanitize
python _Product/Tests/run_alarm_logic_tests.py --sanitize
python _Product/Tests/run_ch0_pid_test.py --sanitize
python _Product/Tests/run_factory_calibration_tests.py
python _Product/Tests/MCU/run_host_checks.py
```

Windows 可用 `run_channel_assembly_tests.py --cc "C:/path/to/gcc.exe"`；Sanitizer 可用性依工具鏈，不支援時先移除 `--sanitize`。Python 啟動 Host C 編譯器，不連 COM、不改板子。測試 runner 的固定 MV 巨集不改正式 Release 編譯選項。

## 驗證條件

| 組別 | 案例／檢查 | 結果 |
|---|---|---|
| 預設 | 啟動 STOP、未綁 IO；MovingAverage 預設 sample_count=0 | PASS |
| 併行 | raw PV／SV送 Controller；Alarm→Logic獨立運行；本輪輸出仲裁讀本輪Logic | PASS |
| Controller 綁定 | 公開provider＋外部controller adapter；Alarm成立但未選trip時仍持續MV | PASS |
| DO獨立 | Control STOP、缺SV時，合法絕對Alarm仍可送DO | PASS |
| MV映射 | 0繞過low、1／1000邊界、兩MV、第二MV非法時整組停PWM | PASS |
| 非法Controller | NULL／invalid／負MV／超1000→停Control；有效DO不因數值Controller錯誤失效 | PASS |
| 選配Trip | Alarm→Logic＋MV1>0停機；保護來源invalid不當作正常false | PASS |
| 資料品質 | PV invalid、時間過期、品質世代改變、恢復後不自啟 | PASS |
| 設定切換 | revision變更、立即零、review阻止Run；重新Configure後才可Run | PASS |
| Safety | 20ms間隙的短inhibit也立即阻擋、恢復不自啟 | PASS |
| IO失敗 | 通道寫入失敗鎖定、全組嘗試零、禁止Run、Configure成功解鎖 | PASS |
| 交易／重啟 | 重複路由／錯誤界限拒絕；Init清輸出與釋放控制權 | PASS |
| Modbus控制權 | 已保留PWM的FC06／10拒絕且不留Pending；DO保留位元不可覆寫；未保留位元正常 | PASS |
| 既有回歸 | Alarm／Logic、PV processing、通知、SV、固定MV、Modbus Debug開關、Safety PWM、Trace分析 | PASS |

Sanitizer執行包含 AddressSanitizer／UndefinedBehaviorSanitizer。Host trace 的 timing 仍為 INCOMPLETE，是預期限制，不能改標 MCU 時序通過。

## 待板測

- 使用對應架構的正式 CKLIB 建置，檢查 Flash／SRAM／堆疊與20ms排程餘量。
- 確認實際產品 PWM／DO 路由與輸出極性，先以安全負載量測固定MV寫入與Stop／失效零命令。
- 量測 Snapshot失效／Safety成立到腳位關閉的最差延遲；模擬寫入失敗，確認實體失效輸出策略。
- 正式 PID、AT→PID、重新AT、參數保存／恢復與真實加熱系統閉迴路驗證另行記錄。
