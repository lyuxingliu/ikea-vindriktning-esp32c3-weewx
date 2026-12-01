# ESP32-C3 韌體資訊安全檢查報告 (Security Audit)

針對本專案之 SuperMini ESP32-C3 韌體（`firmware/vindriktning_weewx/`），依據 **OWASP IoT Top 10** 與嵌入式 C/C++ 安全規範進行靜態程式碼審查與設計驗證。

## 1. 檢查結果總覽

| 檢查項目 | 狀態 | 實作機制與程式碼位置 |
| :--- | :---: | :--- |
| **密碼雜湊儲存（非明文）** | PASS | `security.h` 透過 `mbedtls_md` 實作標準 RFC 2104 HMAC-SHA256 與 RFC 2898 PBKDF2-HMAC-SHA256（4,000 次迭代 + 16-byte 硬體真亂數 Salt `esp_fill_random()`）儲存於 NVS，不保存明文密碼。 |
| **時序攻擊防護（Constant-Time Compare）** | PASS | `Security::secureCompareBytes()` 與 `secureCompareStr()` 以固定時間位元 XOR 比對密碼雜湊、Session Token 與 CSRF Token。 |
| **Session 管理與 Cookie 安全屬性** | PASS | 登入成功後以 `esp_fill_random()` 產生 256-bit（32 bytes）隨機 Session ID，設定 `HttpOnly; SameSite=Strict`，具 30 分鐘閒置逾時；登出或變更密碼時立即作廢/輪換。 |
| **跨站請求偽造防護（CSRF）** | PASS | 所有變更狀態之 `POST` API（`/api/wifi`, `/api/weewx`, `/api/password`, `/api/push`, `/api/reboot`, `/api/logout`）皆強制驗證 `X-CSRF-Token` Header。 |
| **暴力破解防護（Rate Limiting）** | PASS | `AuthManager::verifyCredentials()` 連續登入失敗 5 次即鎖定 60 秒（回應 HTTP `429`）。 |
| **預設密碼警示與強制改密引導** | PASS | 初始帳號 `admin` / 預設密碼 `Vindriktning@2026`（符合複雜度）；若尚未變更，Web UI 頂部持續顯示資安警告橫幅。 |
| **硬體按鈕安全重置** | PASS | 僅能透過實體接觸開發板長按 `BOOT`（`GPIO 9`）5 秒重置密碼（同時清除所有現有 Session 與鎖定狀態），避免遠端未授權重置。 |
| **XSS 與注入攻擊防護** | PASS | Web UI 完全使用 `textContent` 渲染動態資料（無 `innerHTML`）；後端輸出經 `Security::jsonEscape()` 跳脫；已設定嚴格 `Content-Security-Policy`、`X-Frame-Options: DENY`、`X-Content-Type-Options: nosniff`。 |
| **輸入驗證與 SSRF / Header 注入防護** | PASS | `isValidHost()` 與 `isValidUrlPath()` 嚴格限制合法字元（拒絕 CR/LF、空白、協定前綴與異常字元）；SSID、密碼、Port（1–65535）與推送間隔（10–3600s）皆於伺服器端驗證。 |
| **敏感資訊遮罩** | PASS | `/api/status` 絕不回傳已儲存的 Wi-Fi 密碼、WeeWX API Token 或密碼雜湊。 |
| **記憶體與系統穩定性** | PASS | 使用固定長度緩衝區、`strlcpy`/`snprintf` 與 `memset` 清除堆疊上的臨時密鑰材料；啟用 ESP32 Task Watchdog Timer（30 秒）防止當機卡死。 |
| **SoftAP 熱點安全** | PASS | 初始熱點強制啟用 WPA2-PSK 加密（預設密碼 `Vindriktning1234`），且連上正式 Wi-Fi 後自動關閉 SoftAP，減少攻擊面。 |
| **Web OTA 線上更新安全** | PASS | `/api/ota`（手動上傳）、`/api/ota_github`（一鍵更新）與 `/api/ota_progress`（進度查詢）皆強制驗證 Session Cookie（寫入端點另驗證 `X-CSRF-Token`），並具並發鎖定（`otaJobRunning` 防重入競爭）、嚴格限定官方 GitHub Releases 下載路徑前綴與 ESP32 檔頭 Magic Byte (`0xE9`) 驗證。 |
| **WeeWX 接收端安全** | PASS | `vindriktning_service.py` 使用 `hmac.compare_digest` 固定時間比對 Bearer Token、限制 Payload ≤ 2048 bytes、驗證數值範圍（0–2000）並以白名單正則驗證多裝置欄位名稱，防止注入與異常資料寫入。 |

## 2. 已知風險與部署強化建議

1. **區域網路 HTTP 明文傳輸（中低風險）**
   - **說明**：由於 ESP32-C3 的 Captive Portal（熱點配網頁）與區域網路 IP 無法申請公信 CA 憑證，Web 管理介面與區域網路推送至 WeeWX 採用 HTTP 協定。
   - **緩解措施**：
     - WeeWX 推送 API 支援 `Authorization: Bearer <token>` 驗證，請務必於 ESP32-C3 與 WeeWX 兩端設定隨機產生的長 Token。
     - 建議將 ESP32-C3 與 WeeWX 置於受信任之區域網路或獨立 IoT VLAN，切勿將 ESP32-C3 Port 80 或 WeeWX Port 8088 透過路由器 Port Forwarding 暴露至網際網路。
2. **NVS 明文儲存 Wi-Fi 密碼與 WeeWX Token（實體攻擊面）**
   - **說明**：若攻擊者取得實體裝置並以 `esptool` 讀取 Flash，可傾印 NVS 分區。
   - **建議**：在高度敏感環境中，可於燒錄時啟用 ESP32-C3 的 **Flash Encryption** 與 **NVS Encryption**（需燒斷 eFuse，請確認無須再頻繁開發除錯後再啟用）。
3. **首次啟用必做檢查清單**
   - [ ] 首次登入 Web UI 後，立即變更預設管理密碼。
   - [ ] 於 WeeWX 端與 ESP32-C3 設定一致的隨機 Bearer API Token。
   - [ ] 確認 ESP32-C3 連上家用 Wi-Fi 後，初始熱點 `VINDRIKTNING-Setup-XXXX` 已自動關閉。
