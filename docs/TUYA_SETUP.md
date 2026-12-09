# 塗鴉雲端整合指南（TuyaLink / 塗鴉智能 App）

本韌體自 **`v1.5.0`** 起內建 **TuyaLink MQTT over TLS (Port 8883)** 客戶端（使用 ESP-IDF 內建憑證套件驗證 TLS、NTP 自動校時與 HMAC-SHA256 動態簽章），無需額外主機轉發，ESP32-C3 可同時將即時 PM2.5 數值推送至 **WeeWX** 與 **塗鴉智能（Tuya Smart）／Smart Life App**，並於 App 中檢視數值與設定智慧場景聯動（例如 PM2.5 > 35 自動開啟空氣清淨機）。

---

## 步驟 1：註冊並登入塗鴉開發者平台

1. 開啟塗鴉開發者平台：https://platform.tuya.com/
2. 註冊或登入開發者帳號（個人免費帳號即可，免費提供 TuyaLink 開發測試裝置授權碼）。
3. **確認您的資料中心（Data Center）**：
   - 請記下帳號右上角或裝置授權頁對應的區域，稍後需於 ESP32-C3 網頁選擇對應的 MQTT Broker：

| 資料中心區域 | MQTT Broker 網域（Port 8883） | 備註 |
| :--- | :--- | :--- |
| **美西資料中心（Western America）** | `m1.tuyaus.com` | 台灣／北美地區最常使用 |
| **美東資料中心（Eastern America）** | `m1-ueaz.tuyaus.com` | — |
| **中歐資料中心（Central Europe）** | `m1.tuyaeu.com` | 歐洲地區常用 |
| **西歐資料中心（Western Europe）** | `m1-weaz.tuyaeu.com` | — |
| **中國資料中心（China）** | `m1.tuyacn.com` | 中國大陸帳號 |
| **印度資料中心（India）** | `m1.tuyain.com` | — |

> [!TIP]
> **塗鴉智能 / Smart Life App 的帳號所屬區域必須與您在塗鴉開發者平台建立測試裝置時所選的資料中心一致**，掃碼綁定才能成功；若台灣註冊的 App 帳號預設屬於「美西資料中心」，請選擇 `m1.tuyaus.com`。

---

## 步驟 2：建立 TuyaLink 空氣偵測器產品

1. 進入左側選單 **「產品（Product）」→「產品開發（Development）」→「建立產品（Create）」**。
2. 選擇品類：
   - 搜尋並選擇 **「空氣檢測儀（Air Quality Detector）」** 或 **「環境感測器」**（找不到時可選「感測」→「空氣檢測儀」）。
3. 選擇開發方式：
   - 選擇 **「自訂開發（Custom Solution）」→「TuyaLink」**（部分介面稱為 **「TuyaLink OS / TuyaLink 協議開發」**）。
   - 通訊協定選擇 **Wi-Fi**，輸入產品名稱（例如 `IKEA VINDRIKTNING PM2.5`）後建立。
4. **設定功能（物模型 / Thing Model）**：
   - 進入產品的 **「功能定義（Function Definition）」** 頁籤。
   - 確認或新增一個 **屬性（Property）**：
     - **識別碼（Identifier / Code）**：建議設為 **`pm25_value`**（與本韌體預設值一致；若系統預設名稱不同，記下該識別碼並填入 ESP32-C3 網頁即可）。
     - **資料型態（Data Type）**：**數值型（Integer / Value）**
     - **數值範圍**：`0` ~ `999`
     - **間距（Step）**：`1`、**倍數（Scale）**：`0`
     - **單位（Unit）**：`µg/m³`
     - **傳輸類型**：**只上報（Report Only）**
5. **設定 App 面板（Device Interaction）**：
   - 進入 **「裝置互動（Device Interaction）」** → 選擇一款「公版面板（All-in-One Panel）」或 TuyaLink 預設面板，確保畫面上能顯示 `pm25_value` 數值。

---

## 步驟 3：取得免費測試裝置憑證（Device ID / Device Secret）

1. 進入該產品的 **「裝置開發（Device Development）」**（或「硬體開發 / 裝置除錯」）頁籤。
2. 點擊 **「新增裝置（Add Device）」** 或 **「領取免費授權碼（Get Free License）」**（每個開發者帳號通常提供數組免費 TuyaLink 開發測試用憑證）。
3. 建立後點開該裝置詳情，抄下以下兩個欄位：
   - **`Device ID`**（例如 `26b4xxxxxxxxxxxx`）
   - **`Device Secret`**（16 碼或 32 碼金鑰）
4. 同時留著該頁面的 **裝置綁定 QR Code**（步驟 5 會用手機掃描）。

---

## 步驟 4：於 ESP32-C3 網頁介面設定並測試連線

1. 開啟 ESP32-C3 管理介面（例如 `http://vindriktning-xxxx.local/`）並登入。
2. 捲動至 **「塗鴉雲端設定 (TuyaLink)」** 區塊：
   - 勾選 **「啟用塗鴉 PM2.5 上報（MQTT over TLS 8883）」**。
   - **塗鴉資料中心**：選擇與步驟 1 一致的 Broker（台灣帳號通常選 `Western America — m1.tuyaus.com`）。
   - **Device ID**：貼上步驟 3 的 `Device ID`。
   - **Device Secret**：貼上步驟 3 的 `Device Secret`。
   - **PM2.5 屬性識別碼**：預設 `pm25_value`（若步驟 2 自訂其他名稱請對應修改）。
   - **上報間隔**：預設 `60` 秒（可設 `10`–`3600` 秒）。
3. 點擊 **「儲存 Tuya 設定」**。
4. 等待約 3–10 秒（系統會完成 NTP 校時並以 TLS 8883 連線至塗鴉伺服器），查看上方 **「Tuya 塗鴉狀態」**：
   - 顯示 **`已連線 (PM2.5=XX)`** 即表示連線與上報成功！
   - 也可點擊 **「立即上報測試」** 手動觸發一次上報確認。

---

## 步驟 5：綁定至塗鴉智能 / Smart Life App

1. 在手機開啟 **塗鴉智能（Tuya Smart）** 或 **Smart Life** App。
2. 點擊右上角 **`+`** → 選擇 **「掃一掃（Scan）」**。
3. 掃描步驟 3 在塗鴉開發者平台上的 **裝置綁定 QR Code**。
4. 綁定完成後，App 內就會出現這台 `IKEA VINDRIKTNING PM2.5` 裝置：
   - 因 ESP32-C3 維持 MQTT 長連線（Keep-Alive 60 秒），App 會持續顯示 **在線** 並定期更新即時 PM2.5 數值。
   - 您可在 App 的 **「場景（Scene）」** 中將此裝置的 PM2.5 數值設為觸發條件，例如「當 PM2.5 > 35 時，自動開啟塗鴉空氣清淨機或發送手機通知」。

---

## 常見排錯說明

| 網頁「Tuya 塗鴉狀態」 | 可能原因與處理方式 |
| :--- | :--- |
| **`等待 NTP 校時`** | ESP32-C3 尚未取得網際網路時間（Tuya HMAC-SHA256 簽章需要正確 Unix 時間戳）。請確認路由器允許 UDP Port 123（`pool.ntp.org` / `time.google.com`）連線。 |
| **`認證失敗 (rc=4 或 rc=5)`** | `Device ID`、`Device Secret` 填錯，或選擇的 **塗鴉資料中心區域** 與平台建立裝置的區域不符。 |
| **`連線失敗（重試中）`** | 網路暫時不通或防火牆阻擋外部 TCP Port `8883`（MQTTS）。裝置每 15 秒會自動以新時間戳重試。 |
| **`上報失敗 (code=...)`** | MQTT 已連上，但塗鴉雲端拒絕該次屬性上報；請檢查 **PM2.5 屬性識別碼**（例如 `pm25_value`）與資料型態（整數數值型）是否與平台物模型完全一致。 |
| **執行一鍵線上更新 (OTA) 時暫時離線** | 正常現象。系統在啟動 GitHub OTA 下載前會主動暫停 Tuya MQTT 連線以釋放 TLS 記憶體，更新重啟後會自動恢復上線。 |
