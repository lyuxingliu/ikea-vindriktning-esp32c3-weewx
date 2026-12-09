# IKEA E2104 VINDRIKTNING → SuperMini ESP32-C3 → WeeWX

**繁體中文** | [English](README.en.md)

將 **IKEA E2104 VINDRIKTNING** 空氣品質感測器（Cubic PM1006）透過 **SuperMini ESP32-C3** 讀取即時 PM2.5 數值，並推送至 **WeeWX** 氣象站顯示與記錄。

## 功能特色

- **即時空氣品質監測**：透過 UART（9600 8N1）唯讀監聽 PM1006 20-byte 封包與 Checksum 校驗，計算移動平均 PM2.5（µg/m³）。
- **初始 AP 熱點配網**：未設定 Wi-Fi（或連線逾時）時自動啟動 WPA2-PSK 熱點 `VINDRIKTNING-Setup-XXXX` 與 Captive Portal。
- **Web 管理介面與登入認證**：
  - 即時 PM2.5 儀表板、Wi-Fi 掃描與設定、WeeWX 伺服器與 Token 設定、密碼修改。
  - 預設帳號：`admin` / 預設密碼：`Vindriktning@2026`（首次登入會提示立即變更）。
- **硬體按鈕重置密碼**：長按 SuperMini ESP32-C3 板載 **`BOOT` 按鈕（GPIO 9）**
  - 按住 **5 秒**：重置登入密碼回預設值（LED 快閃 6 次）。
  - 按住 **10 秒**：完整還原出廠設定（清除 Wi-Fi、WeeWX 與密碼並重啟）。
- **線上韌體更新（Web OTA）與自動版本檢查**：
  - 採用 `1.9 MB × 2` 雙 OTA 分區（`partitions.csv`），可於 Web UI 直接上傳新版 `vindriktning_weewx.ino.bin` 進行安全 OTA 更新（具 Session + CSRF 驗證與 ESP32 檔頭檢查）。
  - 每 6 小時自動檢查 GitHub Releases 最新版本；有新版時於網頁頂部顯示提醒橫幅，不進行無人值守靜默刷機以確保安全與穩定。
- **保留原廠正面三色燈號**：ESP32-C3 僅需 3 條線（`+5V`、`GND`、`REST`）唯讀監聽 PM1006，完全不改動 IKEA 原廠 LED 線路。
- **資訊安全強化**：PBKDF2-HMAC-SHA256 密碼雜湊、固定時間比對、`HttpOnly; SameSite=Strict` Session Cookie、CSRF Token 防護、登入失敗鎖定、嚴格輸入驗證與 CSP 標頭。詳見 [資安檢查報告](docs/SECURITY_AUDIT.md)。
- **WeeWX 原生整合**：透過 `VindriktningService`（`StdService`）將 `pm2_5` 直接寫入 WeeWX LOOP/ARCHIVE 封包與資料庫（支援 SQLite 與 MySQL，以及 Seasons / Belchertown 佈景主題）。
- **塗鴉雲端原生整合（TuyaLink）**：內建 **MQTT over TLS (Port 8883)** 長連線（使用 ESP-IDF 內建憑證套件驗證與 HMAC-SHA256 動態簽章），可直接上報即時 PM2.5 至 **塗鴉智能（Tuya Smart）／Smart Life App** 與智慧場景聯動。詳見 [塗鴉雲端設定指南](docs/TUYA_SETUP.md)。

---

## 專案結構

```text
.
├── docs/
│   ├── wiring-diagram.svg          # SuperMini ESP32-C3 ↔ VINDRIKTNING 接線圖
│   ├── WIRING.md                   # 詳細接線與安全說明
│   ├── TUYA_SETUP.md               # 塗鴉雲端 (TuyaLink) 申請與 App 綁定指南
│   └── SECURITY_AUDIT.md           # ESP32-C3 韌體資訊安全檢查報告
├── firmware/
│   ├── vindriktning_weewx/         # Arduino ESP32-C3 韌體原始碼與 partitions.csv
│   ├── build/
│   │   ├── vindriktning_weewx.ino.merged.bin  # 初次 USB 燒錄用（位址 0x0）
│   │   └── vindriktning_weewx.ino.bin         # 線上 Web OTA 更新用
│   ├── flash_com3.bat              # Windows COM3 一鍵燒錄腳本（含自動檢查／安裝引導）
│   └── platformio.ini              # PlatformIO 設定檔（可選）
└── weewx/
    ├── vindriktning_service.py     # WeeWX StdService（HTTP JSON 接收端）
    ├── install.sh                  # Ubuntu WeeWX 自動部署腳本
    └── weewx_snippet.conf          # WeeWX 手動設定參考範例
```

---

## 完整安裝指南

### 步驟 1：硬體接線
詳細說明請參閱 [docs/WIRING.md](docs/WIRING.md)。

![Wiring Diagram](docs/wiring-diagram.svg)

| IKEA VINDRIKTNING 焊點 | SuperMini ESP32-C3（正視 USB-C 朝上） | 說明 |
| :--- | :--- | :--- |
| **`+5V`** | **`5V`**（右排第 1 腳） | 5V 供電（**USB 燒錄時請務必先斷開**） |
| **`GND`** | **`GND`**（右排第 2 腳） | 共地 |
| **`REST`** | **`GPIO 4`**（右排第 4 腳，`UART1 RX`） | PM1006 3.3V UART TX（9600 bps, 8N1） |

> [!WARNING]
> **切勿同時插著 VINDRIKTNING 與 ESP32-C3 的兩條 USB-C 電源線**；燒錄前請先斷開 `+5V`。

---

### 步驟 2：初次燒錄 SuperMini ESP32-C3（USB / COM3）

- **方式 A：免安裝 Python（推薦，使用 Chrome / Edge 瀏覽器）**
  1. 開啟官方網頁燒錄工具：[Espressif ESP Tool JS](https://espressif.github.io/esptool-js/)
  2. 點擊 **Connect** 並選擇 `COM3`（若無法連線：按住板子上的 **BOOT** → 按一下 **RST** → 放開 **BOOT**）。
  3. Flash Address 填入 **`0x0`**，檔案選擇 `firmware/build/vindriktning_weewx.ino.merged.bin`。
  4. 點擊 **Program**，完成後按一下 **RST** 鍵（或重新插拔 USB）。

- **方式 B：Windows 一鍵燒錄腳本**
  - 雙擊執行 `firmware\flash_com3.bat`。
  - 若電腦尚未安裝 Python / `pip` / `esptool`，腳本會自動提示並詢問是否透過 `winget` 自動安裝 Python 3.12 與 `esptool`，或直接開啟免安裝網頁燒錄工具。

- **後續線上韌體更新（Web OTA）**
  - **一鍵線上更新**：登入 ESP32-C3 網頁介面 → **線上韌體更新 (Web OTA)** → 點擊 **「一鍵線上更新 (GitHub)」**，裝置會自動從官方 GitHub Releases 下載最新 `vindriktning_weewx.ino.bin` 並完成更新重啟。
  - **手動下載更新**：前往 https://github.com/lyuxingliu/ikea-vindriktning-esp32c3-weewx/releases/latest 下載最新版 `vindriktning_weewx.ino.bin`（**請勿下載 `merged.bin`**），於網頁介面選取檔案上傳即可。

---

### 步驟 3：部署 WeeWX 端接收服務（Ubuntu）

在您的 WeeWX 主機上執行自動安裝腳本：
```bash
git clone https://github.com/lyuxingliu/ikea-vindriktning-esp32c3-weewx.git
cd ikea-vindriktning-esp32c3-weewx/weewx
sudo bash install.sh
```
腳本會自動完成：
1. 安裝 `vindriktning_service.py` 至 WeeWX `user` 目錄（自動偵測 WeeWX 4 / 5）。
2. 確認 WeeWX 資料庫（SQLite / MySQL）已具備 `pm2_5` 欄位，若無則自動新增。
3. 產生隨機 **Bearer API Token** 並自動備份／更新 `/etc/weewx/weewx.conf`（註冊 `VindriktningService`）。
4. 若有安裝 Belchertown 佈景主題，自動將 `pm2_5` 加入 `station_observations`（Seasons 佈景主題原生已包含 `pm2_5`）。
5. 放行 UFW Port `8088`（若 UFW 已啟用）、重啟 `weewx` 服務並驗證 `/health` 端點。

安裝完成後請記下終端機顯示的 **`WeeWX API Endpoint`** 與 **`WeeWX Bearer Token`**。

#### 常見查詢與驗證方式
- **忘記抄下 `WeeWX Bearer Token` 怎麼辦？**
  在 WeeWX 主機上執行以下指令即可查回（`api_token` 欄位即為 Token）：
  ```bash
  sudo grep -A 5 '^\[Vindriktning\]' /etc/weewx/weewx.conf
  ```
  *(若要更換 Token，直接編輯 `/etc/weewx/weewx.conf` 的 `api_token` 後執行 `sudo systemctl restart weewx` 即可。)*
- **API Endpoint 與 `/health` 端點差異**：
  - `http://<WEEWX_SERVER_IP>:8088/api/v1/airquality`：僅供 ESP32-C3 以 **`POST`** 推送 JSON 資料使用（用途是拆成 IP、Port、路徑填入 ESP32-C3 網頁；若直接用瀏覽器 `GET` 開啟會顯示 `not found` 屬正常現象）。
  - `http://<WEEWX_SERVER_IP>:8088/health`：可直接用瀏覽器開啟，用來即時確認 WeeWX 目前收到的最新 `pm2_5` 數值與上次更新經過秒數（`age_sec`）。

---

### 步驟 4：初始熱點連線與設定

1. 通電啟動後，VINDRIKTNING 綠燈（及板載藍燈）會閃爍，表示進入 AP 配網模式。
2. 使用手機或電腦連上 Wi-Fi 熱點：`VINDRIKTNING-Setup-XXXX`（預設密碼：`Vindriktning1234`）。
3. 開啟瀏覽器前往 `http://192.168.4.1/`（或由 Captive Portal 自動彈出）。
4. 使用預設帳密登入：
   - 帳號：`admin`
   - 密碼：`Vindriktning@2026`（**登入後請立即修改密碼**）
5. 於介面中設定：
   - **Wi-Fi 網路設定**：點「掃描附近 Wi-Fi」選擇家中無線網路並輸入密碼。
   - **WeeWX 伺服器設定**：填入您的 WeeWX 主機 IP（`<WEEWX_SERVER_IP>`）、Port `8088`、路徑 `/api/v1/airquality`、與步驟 3 取得的 **Bearer Token**，點擊「儲存」並按「立即推送測試」。
6. 連上家中 Wi-Fi 後，初始熱點會自動關閉，正面 LED 熄滅進入正常監測運作；裝置主機名稱為 **`VINDRIKTNING-XXXX`**（MAC 末 4 碼），可透過 `http://vindriktning-xxxx.local/` 或路由器顯示的 IP 存取管理介面。

---

## 新增第 2 台以上 IKEA VINDRIKTNING 感測器

`vindriktning_service.py` 原生支援多台感測器透過 `device_id`（即 `VINDRIKTNING-XXXX`）對應到不同的 WeeWX 資料庫欄位：

1. **燒錄第 2 台 ESP32-C3**：刷入同一份韌體，開機後會自動取得獨立的 MAC 末 4 碼主機名稱（例如 `VINDRIKTNING-3C4D`），於網頁中填入相同的 WeeWX IP、Port `8088` 與 Bearer Token。
2. **在 WeeWX 資料庫新增欄位（例如 `pm2_5_2`）**：
   ```bash
   sudo weectl database add-column pm2_5_2 --type=REAL -y
   ```
3. **於 `/etc/weewx/weewx.conf` 設定裝置對應並註冊單位群組**：
   ```ini
   [Vindriktning]
       ...
       [[devices]]
           VINDRIKTNING-1A2B = pm2_5
           VINDRIKTNING-3C4D = pm2_5_2
   ```
   並於 `/etc/weewx/bin/user/extensions.py` 加入一行讓 WeeWX 知道 `pm2_5_2` 的單位為 `µg/m³`：
   ```python
   import weewx.units
   weewx.units.obs_group_dict['pm2_5_2'] = 'group_concentration'
   ```
4. **於 Belchertown 顯示第 2 台數據與折線圖**：
   - 在 `/etc/weewx/skins/Belchertown/skin.conf` 的 `station_observations` 加入 `pm2_5_2(data_binding=wx_binding)`，並在 `[Labels] -> [[Generic]]` 新增 `pm2_5_2 = "IKEA VINDRIKTNING PM2.5 (2)"`。
   - 在 `/etc/weewx/skins/Belchertown/graphs.conf` 的 `[[chart_pm25]]` 中新增 `[[[pm2_5_2]]]` 即可同圖或分圖顯示兩台折線。
5. **重啟 WeeWX 生效**：`sudo systemctl restart weewx`

---

## 板載 LED 與按鈕操作對照

| 狀態／操作 | SuperMini 板載藍燈 (GPIO 8) | 說明 |
| :--- | :--- | :--- |
| 正常運作（已連網） | **熄滅** | 靜默推送 PM2.5 至 WeeWX，IKEA 原廠三色燈正常顯示 |
| 無法連上網路／AP 配網模式 | **慢速閃爍**（0.5 秒） | 請連線至 `VINDRIKTNING-Setup-XXXX` 設定 Wi-Fi |
| 長按板載 `BOOT` 鍵 **5 秒** | 快閃 6 次 | 重置 Web 登入密碼回預設值（保留 Wi-Fi 設定） |
| 長按板載 `BOOT` 鍵 **10 秒** | 快閃 12 次 | 完整還原出廠設定並重啟進入 AP 模式 |

---

## 未來更新方向 (Roadmap)

1. **ESP32-C3 全接管模式（取代原廠 `ES7P001FGSA`）**
   - 移除或停用原廠 MCU 後，由 ESP32-C3 主動發送 UART 指令輪詢 PM1006，並透過 3 支 GPIO 直接驅動正面綠／黃／紅三色 LED：可同時保留三色空氣品質顯示、支援 **PWM 夜間調光／排程關燈**、自訂 PM2.5 燈色門檻、異常狀態閃燈提醒，並可控制風扇間歇靜音運轉。
2. **進階安全強化**
   - GitHub 一鍵線上更新加入 **SHA-256 雜湊校驗** 與 **TLS Root CA 憑證驗證**。
   - 支援 **MQTT over TLS** 推送，結合 Belchertown WebSocket 實現網頁秒級即時更新（免等待 5 分鐘 Archive 週期）。
   - 提供進階 **ESP32 Flash Encryption / NVS Encryption** 啟用指南。
3. **環境感測器擴充**
   - 利用 SuperMini ESP32-C3 閒置 I2C 腳位外接 **SHT40 / BME280 / SCD41**，同步上報室內溫度、濕度與 CO₂ 濃度至 WeeWX。
4. **WeeWX 標準擴充套件封裝**
   - 將 `weewx/` 封裝為標準 `weectl extension install` 安裝包，並自動處理 Belchertown / Seasons 標籤與多台感測器設定。
