# 硬體接線指南（IKEA E2104 VINDRIKTNING ↔ SuperMini ESP32-C3）

![Wiring Diagram](wiring-diagram.svg)

## 1. 所需材料
- **IKEA E2104 VINDRIKTNING** 空氣品質感測器（內建 Cubic PM1006 感測器）
- **SuperMini ESP32-C3** 開發板
- 細矽膠線／杜邦線（僅需 3 條：紅、黑、藍）
- 十字螺絲起子（拆開 VINDRIKTNING 背蓋的 4 顆螺絲）與烙鐵

## 2. 腳位對應表（僅需 3 條線，保留原廠三色燈號）

拆開 IKEA VINDRIKTNING 背蓋後，可在主電路板背面看到標示清楚的測試焊點（Test Pads）：

| IKEA VINDRIKTNING 焊點 | SuperMini ESP32-C3 腳位（正視 USB-C 朝上） | 線色建議 | 說明 |
| :--- | :--- | :--- | :--- |
| **`+5V`** | **`5V`**（右排第 1 腳） | 紅色 | 由 VINDRIKTNING 的 USB-C 供電給 ESP32-C3 |
| **`GND`** | **`GND`**（右排第 2 腳） | 黑色／灰色 | 共地（Common Ground） |
| **`REST`** | **`GPIO 4`**（右排第 4 腳，`UART1 RX`） | 藍色 | PM1006 感測器資料輸出（9600 bps, 8N1, 3.3V 邏輯電位） |

### 內建按鍵與板載指示燈（無須額外接線）
- **硬體密碼重置按鈕**：直接使用 SuperMini ESP32-C3 板載 **`BOOT` 按鈕（`GPIO 9`）**
  - 按住 **5 秒**：重置 Web 管理介面登入密碼回預設值（`Vindriktning@2026`），板載藍色 LED 快速閃爍 6 次確認。
  - 按住 **10 秒**：完整還原出廠設定（清除 Wi-Fi、WeeWX 設定與密碼並重新啟動進入 AP 配網模式），LED 快速閃爍 12 次。
- **板載狀態指示燈**：SuperMini 板載藍色 LED（`GPIO 8`）
  - 慢速閃爍（0.5 秒）：未連上 Wi-Fi／AP 配網熱點模式。
  - 熄滅：Wi-Fi 已連線正常運作中。

## 3. 安全注意事項
> [!WARNING]
> **切勿同時連接兩條 USB-C 電源線！**
> 當 VINDRIKTNING 的 `+5V` 與 ESP32-C3 的 `5V` 已焊接相連時，請**先拔除 VINDRIKTNING 的電源**，再將 ESP32-C3 接上電腦（`COM3`）進行燒錄；或先完成 ESP32-C3 韌體燒錄後，再焊接 `+5V` 供電線。

- `REST` 焊點為 PM1006 傳給 IKEA 主控晶片的 3.3V UART TX 訊號，ESP32-C3 以**唯讀監聽（Listen-only）**模式接收，**完全不影響 VINDRIKTNING 原廠正面三色空氣品質指示燈**的正常運作。
- SuperMini ESP32-C3 體積小巧，可直接以熱縮套管絕緣後固定於 VINDRIKTNING 內部風道旁的空位（避免遮擋進氣口與出氣口）。
