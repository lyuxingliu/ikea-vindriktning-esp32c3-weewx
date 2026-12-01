#pragma once

#include <Arduino.h>

// ============================================================================
// Hardware Pin Definitions — SuperMini ESP32-C3
// ============================================================================
// IKEA VINDRIKTNING (PM1006 REST pad) -> ESP32-C3 GPIO 4 (UART1 RX)
constexpr int PIN_PM1006_RX = 4;
constexpr int PIN_PM1006_TX = 5;  // Unused (listen-only), reserved for UART1

// Onboard BOOT button on SuperMini ESP32-C3 (Active LOW with internal pull-up)
constexpr int PIN_RESET_BUTTON = 9;

// Onboard blue status LED on SuperMini ESP32-C3 (Active LOW)
constexpr int PIN_STATUS_LED = 8;

// IKEA VINDRIKTNING front panel LEDs (wired via 330 ohm resistor; isolate IKEA MCU LED traces)
//   Normal state        : OFF
//   No Wi-Fi / Offline  : Blink Green LED (GPIO 6)
//   New firmware ready  : Blink Yellow LED (GPIO 7)
constexpr int  PIN_LED_GREEN    = 6;
constexpr int  PIN_LED_YELLOW   = 7;
constexpr bool EXT_LED_ACTIVE_HIGH = true;

// ============================================================================
// Hardware Button Reset Timings (milliseconds)
// ============================================================================
constexpr unsigned long RESET_PASSWORD_HOLD_MS = 5000;   // Hold 5s: reset Web UI password to default
constexpr unsigned long FACTORY_RESET_HOLD_MS  = 10000;  // Hold 10s: full factory reset (Wi-Fi + WeeWX + password)

// ============================================================================
// Default Credentials & SoftAP Configuration
// ============================================================================
constexpr const char* DEFAULT_WEB_USER = "admin";
constexpr const char* DEFAULT_WEB_PASS = "Vindriktning@2026";

constexpr const char* HOSTNAME_PREFIX  = "VINDRIKTNING-";
constexpr const char* AP_SSID_PREFIX   = "VINDRIKTNING-Setup-";
constexpr const char* AP_DEFAULT_PASS  = "Vindriktning1234";  // WPA2-PSK (min 8 chars)

// ============================================================================
// Default WeeWX Endpoint Configuration
// ============================================================================
constexpr const char* DEFAULT_WEEWX_HOST     = "192.168.1.100";
constexpr uint16_t    DEFAULT_WEEWX_PORT     = 8088;
constexpr const char* DEFAULT_WEEWX_PATH     = "/api/v1/airquality";
constexpr uint32_t    DEFAULT_PUSH_INTERVAL  = 60;   // seconds
constexpr uint32_t    MIN_PUSH_INTERVAL      = 10;   // seconds
constexpr uint32_t    MAX_PUSH_INTERVAL      = 3600; // seconds

// ============================================================================
// Security Constants
// ============================================================================
constexpr size_t      PBKDF2_ITERATIONS      = 4000;
constexpr size_t      PBKDF2_SALT_LEN        = 16;
constexpr size_t      PBKDF2_HASH_LEN        = 32;
constexpr size_t      SESSION_TOKEN_BYTES    = 32;
constexpr size_t      CSRF_TOKEN_BYTES       = 16;
constexpr unsigned long SESSION_TIMEOUT_MS   = 30UL * 60UL * 1000UL; // 30 minutes
constexpr uint8_t     MAX_LOGIN_ATTEMPTS     = 5;
constexpr unsigned long LOGIN_LOCKOUT_MS     = 60UL * 1000UL;        // 60 seconds
constexpr size_t      MIN_PASSWORD_LEN       = 8;
constexpr size_t      MAX_PASSWORD_LEN       = 64;

// ============================================================================
// Sensor & Network Timing Constants
// ============================================================================
constexpr size_t      PM25_AVG_WINDOW        = 5;
constexpr unsigned long SENSOR_STALE_MS      = 60UL * 1000UL;
constexpr unsigned long WIFI_CONNECT_TIMEOUT = 20UL * 1000UL;
constexpr unsigned long WIFI_RETRY_INTERVAL  = 60UL * 1000UL;
constexpr uint16_t    WEB_SERVER_PORT        = 80;
constexpr uint16_t    DNS_PORT               = 53;

// Firmware version & GitHub Release update check
constexpr const char* FIRMWARE_VERSION       = "1.1.1";
constexpr const char* GITHUB_RELEASE_API_URL = "https://api.github.com/repos/lyuxingliu/ikea-vindriktning-esp32c3-weewx/releases/latest";
constexpr unsigned long UPDATE_CHECK_INTERVAL_MS = 6UL * 60UL * 60UL * 1000UL; // 6 hours
