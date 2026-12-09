# IKEA E2104 VINDRIKTNING → SuperMini ESP32-C3 → WeeWX

[繁體中文](README.md) | **English**

Read real-time PM2.5 air quality measurements from an **IKEA E2104 VINDRIKTNING** sensor (Cubic PM1006) using a **SuperMini ESP32-C3**, and push the readings to a **WeeWX** weather station for logging and graphing.

## Features

- **Real-Time PM2.5 Monitoring**: Listen-only UART (9600 8N1) parser for Cubic PM1006 20-byte frames with checksum verification and 5-sample moving average (µg/m³).
- **Zero-Modification 3-Wire Hookup**: Only requires `+5V`, `GND`, and `REST` — IKEA's original front 3-color air quality LEDs continue working untouched.
- **Initial SoftAP Captive Portal**: Automatically broadcasts `VINDRIKTNING-Setup-XXXX` (WPA2-PSK default password `Vindriktning1234`) when Wi-Fi is not configured or unreachable.
- **Bilingual Web UI (Traditional Chinese / English)**:
  - Live PM2.5 dashboard, Wi-Fi scanner & setup, WeeWX server & Bearer token setup, password management, and one-click language switch (`繁體中文 | English`).
  - Default login: `admin` / `Vindriktning@2026` (prompts to change on first login).
  - Custom DHCP / mDNS hostname: `VINDRIKTNING-XXXX` (last 4 hex digits of MAC, reachable via `http://vindriktning-xxxx.local/`).
- **Hardware Button Password Reset**: Using the onboard **`BOOT` button (`GPIO 9`)**:
  - Hold **5 seconds**: Reset Web UI login password to default (blue LED blinks 6×).
  - Hold **10 seconds**: Full factory reset — clears Wi-Fi, WeeWX settings, and password (blue LED blinks 12×).
- **Web OTA Updates & One-Click GitHub Update**:
  - Dual `1.9 MB × 2` OTA partition layout (`partitions.csv`).
  - Automatically checks GitHub Releases every 6 hours; when a newer version is found, displays a **One-Click Update (GitHub)** button with a live **0% → 100%** progress bar, plus manual `.ino.bin` upload.
- **Security Hardening**: Salted PBKDF2-HMAC-SHA256 password hashing, constant-time comparison, `HttpOnly; SameSite=Strict` session cookies, CSRF token enforcement, login brute-force lockout, CSP headers, and strict OTA URL/magic-byte validation. See [Security Audit](docs/SECURITY_AUDIT.md).
- **Native WeeWX Integration (Multi-Sensor Ready)**: `VindriktningService` (`StdService`) supports WeeWX 4 & 5, SQLite & MySQL, Seasons & Belchertown skins, and multiple VINDRIKTNING sensors via `device_id` mapping.
- **Native Tuya Cloud Integration (TuyaLink)**: Built-in persistent **MQTT over TLS (Port 8883)** client with ESP-IDF CRT bundle verification, NTP sync, and HMAC-SHA256 authentication to report PM2.5 directly to the **Tuya Smart / Smart Life App** for live display and smart-home automations. See [Tuya Setup Guide](docs/TUYA_SETUP.md).

---

## Repository Structure

```text
.
├── README.md                       # Traditional Chinese documentation
├── README.en.md                    # English documentation
├── docs/
│   ├── wiring-diagram.svg          # 3-wire SuperMini ESP32-C3 <-> VINDRIKTNING diagram
│   ├── WIRING.md                   # Detailed wiring & safety guide
│   ├── TUYA_SETUP.md               # TuyaLink cloud setup & App pairing guide
│   └── SECURITY_AUDIT.md           # Firmware & WeeWX security audit report
├── firmware/
│   ├── vindriktning_weewx/         # Arduino ESP32-C3 source & 1.9MB dual-OTA partitions.csv
│   ├── build/
│   │   ├── vindriktning_weewx.ino.merged.bin  # First-time USB flash binary (offset 0x0)
│   │   └── vindriktning_weewx.ino.bin         # Web OTA upload binary
│   ├── flash_com3.bat              # Windows COM3 flasher script (auto-checks Python/esptool)
│   └── platformio.ini              # Optional PlatformIO config
└── weewx/
    ├── vindriktning_service.py     # WeeWX StdService (HTTP JSON receiver, multi-sensor)
    ├── install.sh                  # Automated Ubuntu WeeWX installer
    └── weewx_snippet.conf          # Reference weewx.conf snippet
```

---

## Quick Start

### 1. Hardware Wiring (3 Wires Only)
See [docs/WIRING.md](docs/WIRING.md) and the diagram below:

![Wiring Diagram](docs/wiring-diagram.svg)

| IKEA VINDRIKTNING Pad | SuperMini ESP32-C3 (Front View, USB-C Top) | Notes |
| :--- | :--- | :--- |
| **`+5V`** | **`5V`** (Right Pin 1) | 5V power (**disconnect before USB flashing**) |
| **`GND`** | **`GND`** (Right Pin 2) | Common ground |
| **`REST`** | **`GPIO 4`** (Right Pin 4, `UART1 RX`) | PM1006 3.3V UART TX (9600 8N1) |

> [!WARNING]
> **Never plug USB-C cables into BOTH VINDRIKTNING and ESP32-C3 at the same time** when `+5V` is connected.

### 2. First-Time USB Flashing (`COM3`)
- **Option A — Browser Web Flasher (No Python required, Recommended)**:
  1. Open [Espressif ESP Tool JS](https://espressif.github.io/esptool-js/) in Chrome or Edge.
  2. Click **Connect** and choose `COM3` (if needed: hold **BOOT**, tap **RST**, release **BOOT**).
  3. Set Flash Address to **`0x0`**, select `firmware/build/vindriktning_weewx.ino.merged.bin`, and click **Program**.
  4. Press **RST** (or re-plug USB) after flashing completes.
- **Option B — Windows Script**:
  - Run `firmware\flash_com3.bat` (automatically detects missing Python/`esptool` and offers `winget` installation or browser flasher).
- **Future Updates (Web OTA)**:
  - Open the ESP32-C3 Web UI → **Firmware Update (Web OTA)** → click **Check for Updates** → click **One-Click Update (GitHub)** (or download `vindriktning_weewx.ino.bin` from [Latest Release](https://github.com/lyuxingliu/ikea-vindriktning-esp32c3-weewx/releases/latest) and upload manually).

### 3. Install WeeWX Service (Ubuntu)
```bash
git clone https://github.com/lyuxingliu/ikea-vindriktning-esp32c3-weewx.git
cd ikea-vindriktning-esp32c3-weewx/weewx
sudo bash install.sh
```
The installer prints your **`WeeWX API Endpoint`** and **`WeeWX Bearer Token`**.
- **Forgot your Bearer Token?** Run:
  ```bash
  sudo grep -A 5 '^\[Vindriktning\]' /etc/weewx/weewx.conf
  ```
- **Endpoints**:
  - `http://<WEEWX_SERVER_IP>:8088/api/v1/airquality` — `POST`-only endpoint configured in the ESP32-C3 Web UI (opening via browser `GET` returns `404 not found` by design).
  - `http://<WEEWX_SERVER_IP>:8088/health` — browser-accessible `GET` endpoint returning the latest received `pm2_5` value and `age_sec`.

### 4. Initial Wi-Fi & WeeWX Setup
1. Connect to Wi-Fi hotspot **`VINDRIKTNING-Setup-XXXX`** (password: `Vindriktning1234`) and open `http://192.168.4.1/`.
2. Sign in with `admin` / `Vindriktning@2026` (switch language at the top right with **繁體中文 | English**, and change the default password).
3. Configure your Wi-Fi network and WeeWX server (`<WEEWX_SERVER_IP>`, Port `8088`, Path `/api/v1/airquality`, Bearer Token).

---

## Adding a 2nd IKEA VINDRIKTNING Sensor

`vindriktning_service.py` supports multiple sensors mapped by `device_id` (`VINDRIKTNING-XXXX`):
1. Flash a 2nd ESP32-C3 with the same firmware (it automatically gets a unique `VINDRIKTNING-YYYY` hostname) and point it to the same WeeWX IP, Port `8088`, and Bearer Token.
2. Add a column in WeeWX: `sudo weectl database add-column pm2_5_2 --type=REAL -y`
3. Map devices in `/etc/weewx/weewx.conf` under `[Vindriktning]`:
   ```ini
   [[devices]]
       VINDRIKTNING-1A2B = pm2_5
       VINDRIKTNING-3C4D = pm2_5_2
   ```
   and register the unit group in `/etc/weewx/bin/user/extensions.py`:
   ```python
   import weewx.units
   weewx.units.obs_group_dict['pm2_5_2'] = 'group_concentration'
   ```
4. Add `pm2_5_2(data_binding=wx_binding)` to Belchertown `skin.conf` (`station_observations` & `[Labels]`) and `[[[pm2_5_2]]]` to `graphs.conf`, then run `sudo systemctl restart weewx`.

---

## Roadmap

1. **Full ESP32-C3 Takeover Mode (Replacing Stock `ES7P001FGSA`)**
   - Remove/disable the stock MCU so ESP32-C3 actively polls PM1006 and directly drives the 3 front LEDs (Green/Yellow/Red) via GPIO: enables custom PM2.5 thresholds, **PWM night dimming / scheduled off**, status blink alerts alongside air-quality colors, and quiet intermittent fan control.
2. **Enhanced Security & Real-Time Streaming**
   - Add **SHA-256 checksum verification** and **TLS Root CA pinning** for one-click GitHub OTA updates.
   - Add **MQTT over TLS** publishing for live real-time updates in Belchertown (no 5-minute archive delay).
   - Provide an optional **ESP32 Flash / NVS Encryption** guide.
3. **Additional I2C Sensors**
   - Support optional **SHT40 / BME280 / SCD41** sensors on spare SuperMini ESP32-C3 I2C pins to report indoor temperature, humidity, and CO₂ to WeeWX.
4. **Standard WeeWX Extension Packaging**
   - Package `weewx/` as a standard `weectl extension install` archive with automated Belchertown/Seasons labels and multi-sensor setup.
