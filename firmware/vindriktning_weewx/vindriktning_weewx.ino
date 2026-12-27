/*
 * IKEA E2104 VINDRIKTNING -> SuperMini ESP32-C3 -> WeeWX Bridge
 *
 * Features:
 *  - Reads Cubic PM1006 UART frames (9600 8N1) from IKEA VINDRIKTNING REST pad
 *  - Initial SoftAP captive portal with unique SSID & WPA2-PSK default password
 *  - Authenticated Web UI (PBKDF2-HMAC-SHA256, HttpOnly session cookie, CSRF,
 *    login rate limiting) for real-time PM2.5, Wi-Fi setup, and WeeWX setup
 *  - Hardware BOOT button (GPIO 9):
 *      Hold 5s  -> Reset Web UI password to default
 *      Hold 10s -> Full factory reset (clears Wi-Fi, WeeWX, and password)
 *  - Periodic HTTP POST JSON push to WeeWX with Bearer token authentication
 */

#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Update.h>
#include <Preferences.h>
#include <esp_task_wdt.h>
#include <esp_timer.h>
#include <time.h>

#include "config.h"
#include "pm1006.h"
#include "security.h"
#include "tuya_mqtt.h"
#include "web_ui.h"

// ============================================================================
// Global State
// ============================================================================
Preferences prefs;
PM1006Sensor sensor;
Security::AuthManager auth;
TuyaMqttClient tuyaClient;
WebServer server(WEB_SERVER_PORT);
DNSServer dnsServer;

struct DeviceConfig {
  char     wifiSsid[33]     = {0};
  char     wifiPass[65]     = {0};
  char     weewxHost[129]   = {0};
  uint16_t weewxPort        = DEFAULT_WEEWX_PORT;
  char     weewxPath[129]   = {0};
  char     weewxToken[129]  = {0};
  uint32_t pushIntervalSec  = DEFAULT_PUSH_INTERVAL;
  bool     tuyaEnabled      = false;
  char     tuyaBroker[129]  = {0};
  char     tuyaDeviceId[65] = {0};
  char     tuyaSecret[65]   = {0};
  char     tuyaPropCode[65] = {0};
  uint32_t tuyaIntervalSec  = DEFAULT_TUYA_INTERVAL;
} cfg;

char apSsid[33] = {0};
char deviceHostname[33] = {0};
bool apModeActive = false;
bool mdnsStarted = false;
bool ntpStarted = false;

unsigned long lastPushMs = 0;
float lastWeewxReportedPm25 = -1.0f;
bool weewxHasReported = false;
unsigned long lastWifiRetryMs = 0;
unsigned long wifiDisconnectedSinceMs = 0;
unsigned long lastWifiTxCheckMs = 0;
unsigned long lastLedToggleMs = 0;

// Ordered adaptive Wi-Fi TX power steps (2 dBm .. 15 dBm; avoids 19.5 dBm 100% power)
static constexpr wifi_power_t WIFI_TX_LEVELS[] = {
  WIFI_POWER_2dBm,
  WIFI_POWER_5dBm,
  WIFI_POWER_7dBm,
  WIFI_POWER_8_5dBm,
  WIFI_POWER_11dBm,
  WIFI_POWER_13dBm,
  WIFI_POWER_15dBm
};
static constexpr size_t WIFI_TX_LEVEL_COUNT = sizeof(WIFI_TX_LEVELS) / sizeof(WIFI_TX_LEVELS[0]);
static constexpr size_t WIFI_TX_DEFAULT_IDX = 4;  // 11 dBm safe connect default
size_t currentWifiTxIdx = WIFI_TX_DEFAULT_IDX;
unsigned long lastUpdateCheckMs = 0;
bool initialUpdateCheckDone = false;
bool ledState = false;

bool updateAvailable = false;
String latestFirmwareVer = "";
String latestFirmwareBinUrl = "";
String updateCheckStatus = "尚未檢查";

// Web OTA upload state
bool otaAuthorized = false;
bool otaStarted = false;
bool otaFirstChunk = true;
String otaError = "";

// Async One-Click GitHub OTA job state (polled by /api/ota_progress)
volatile bool   otaJobRunning    = false;
volatile int    otaJobProgress   = 0;
volatile size_t otaJobDownloaded = 0;
volatile size_t otaJobTotal      = 0;
String otaJobState               = "idle";  // idle | running | done | error
String otaJobMessage             = "";
String otaJobUrl                 = "";
String otaJobTargetVer           = "";

String lastWeewxCode = "none";  // none | ok | fail | no_wifi | no_sensor | bad_cfg
int    lastWeewxHttp = 0;

// Hardware reset button tracking
bool buttonPressed = false;
unsigned long buttonPressStartMs = 0;
bool passwordResetTriggered = false;
bool factoryResetTriggered = false;

// ============================================================================
// Status LED Helpers — Onboard SuperMini LED only (GPIO 8, Active LOW)
//   Normal connected   -> OFF
//   Offline / AP mode  -> Slow blink (500ms)
//   Reset button ack   -> Rapid blink
// ============================================================================
void setStatusLed(bool on) {
  ledState = on;
  digitalWrite(PIN_STATUS_LED, on ? LOW : HIGH);
}

void blinkLed(int count, int onMs, int offMs) {
  for (int i = 0; i < count; i++) {
    setStatusLed(true);
    delay(onMs);
    setStatusLed(false);
    delay(offMs);
  }
}

void updateIndicatorLeds(unsigned long now) {
  if (WiFi.status() != WL_CONNECTED) {
    if (now - lastLedToggleMs >= 500) {
      lastLedToggleMs = now;
      setStatusLed(!ledState);
    }
  } else {
    setStatusLed(false);
  }
}

// ============================================================================
// Semantic Version Comparison & GitHub Release Update Check
// ============================================================================
bool isVersionNewer(const String& candidate, const char* current) {
  int cMaj = 0, cMin = 0, cPat = 0;
  int rMaj = 0, rMin = 0, rPat = 0;
  sscanf(current, "%d.%d.%d", &cMaj, &cMin, &cPat);
  String clean = candidate;
  if (clean.startsWith("v") || clean.startsWith("V")) {
    clean = clean.substring(1);
  }
  if (sscanf(clean.c_str(), "%d.%d.%d", &rMaj, &rMin, &rPat) < 2) {
    return false;
  }
  if (rMaj != cMaj) return rMaj > cMaj;
  if (rMin != cMin) return rMin > cMin;
  return rPat > cPat;
}

bool checkForFirmwareUpdate(String& outMsg) {
  if (WiFi.status() != WL_CONNECTED) {
    outMsg = "Wi-Fi 未連線，無法檢查更新";
    updateCheckStatus = outMsg;
    return false;
  }

  WiFiClientSecure client;
  client.setInsecure();  // Read-only release version metadata check (no auto-flash)

  HTTPClient http;
  http.setTimeout(6000);
  http.setUserAgent(String("VINDRIKTNING-ESP32C3/") + FIRMWARE_VERSION);
  if (!http.begin(client, GITHUB_RELEASE_API_URL)) {
    outMsg = "無法連線至 GitHub API";
    updateCheckStatus = outMsg;
    return false;
  }

  int code = http.GET();
  if (code == 404) {
    http.end();
    updateAvailable = false;
    latestFirmwareVer = "";
    outMsg = "尚無已發佈的 GitHub Release";
    updateCheckStatus = outMsg;
    return true;
  }
  if (code != 200) {
    http.end();
    outMsg = String("檢查失敗 (HTTP ") + code + ")";
    updateCheckStatus = outMsg;
    return false;
  }

  String body = http.getString();
  http.end();

  int idx = body.indexOf("\"tag_name\"");
  if (idx < 0) {
    outMsg = "無法解析版本資訊";
    updateCheckStatus = outMsg;
    return false;
  }
  int q1 = body.indexOf('"', idx + 10);
  int q2 = (q1 > 0) ? body.indexOf('"', q1 + 1) : -1;
  if (q1 < 0 || q2 < 0) {
    outMsg = "版本格式異常";
    updateCheckStatus = outMsg;
    return false;
  }

  String tag = body.substring(q1 + 1, q2);
  if (tag.startsWith("v") || tag.startsWith("V")) {
    tag = tag.substring(1);
  }
  latestFirmwareVer = tag;

  // Locate browser_download_url for vindriktning_weewx.ino.bin (ignore merged.bin)
  latestFirmwareBinUrl = "";
  int searchPos = 0;
  while (true) {
    int urlKey = body.indexOf("\"browser_download_url\"", searchPos);
    if (urlKey < 0) break;
    int uq1 = body.indexOf('"', urlKey + 22);
    int uq2 = (uq1 > 0) ? body.indexOf('"', uq1 + 1) : -1;
    if (uq1 < 0 || uq2 < 0) break;
    String candidateUrl = body.substring(uq1 + 1, uq2);
    if (candidateUrl.startsWith(GITHUB_DOWNLOAD_PREFIX) &&
        candidateUrl.endsWith("/vindriktning_weewx.ino.bin")) {
      latestFirmwareBinUrl = candidateUrl;
      break;
    }
    searchPos = uq2 + 1;
  }

  updateAvailable = isVersionNewer(tag, FIRMWARE_VERSION);
  outMsg = updateAvailable
             ? (String("發現新版韌體 v") + tag)
             : (String("已是最新版本 (v") + FIRMWARE_VERSION + ")");
  updateCheckStatus = outMsg;
  Serial.printf("[OTA] Version check: current=%s latest=%s updateAvailable=%d binUrl=%s\n",
                FIRMWARE_VERSION, latestFirmwareVer.c_str(), updateAvailable ? 1 : 0,
                latestFirmwareBinUrl.c_str());
  return true;
}

// ============================================================================
// Configuration Persistence (NVS)
// ============================================================================
void applyTuyaConfig() {
  tuyaClient.configure(cfg.tuyaEnabled,
                       cfg.tuyaBroker,
                       cfg.tuyaDeviceId,
                       cfg.tuyaSecret,
                       cfg.tuyaPropCode,
                       cfg.tuyaIntervalSec);
}

void loadConfig() {
  strlcpy(cfg.wifiSsid,  prefs.getString("wifi_ssid", "").c_str(), sizeof(cfg.wifiSsid));
  strlcpy(cfg.wifiPass,  prefs.getString("wifi_pass", "").c_str(), sizeof(cfg.wifiPass));
  strlcpy(cfg.weewxHost, prefs.getString("wx_host", DEFAULT_WEEWX_HOST).c_str(), sizeof(cfg.weewxHost));
  cfg.weewxPort = prefs.getUShort("wx_port", DEFAULT_WEEWX_PORT);
  strlcpy(cfg.weewxPath, prefs.getString("wx_path", DEFAULT_WEEWX_PATH).c_str(), sizeof(cfg.weewxPath));
  strlcpy(cfg.weewxToken, prefs.getString("wx_token", "").c_str(), sizeof(cfg.weewxToken));
  cfg.pushIntervalSec = prefs.getUInt("wx_int", DEFAULT_PUSH_INTERVAL);

  if (cfg.pushIntervalSec < MIN_PUSH_INTERVAL || cfg.pushIntervalSec > MAX_PUSH_INTERVAL) {
    cfg.pushIntervalSec = DEFAULT_PUSH_INTERVAL;
  }
  if (cfg.weewxPort == 0) {
    cfg.weewxPort = DEFAULT_WEEWX_PORT;
  }

  cfg.tuyaEnabled = prefs.getBool("tuya_en", false);
  strlcpy(cfg.tuyaBroker, prefs.getString("tuya_host", DEFAULT_TUYA_BROKER).c_str(), sizeof(cfg.tuyaBroker));
  strlcpy(cfg.tuyaDeviceId, prefs.getString("tuya_id", "").c_str(), sizeof(cfg.tuyaDeviceId));
  strlcpy(cfg.tuyaSecret, prefs.getString("tuya_sec", "").c_str(), sizeof(cfg.tuyaSecret));
  strlcpy(cfg.tuyaPropCode, prefs.getString("tuya_prop", DEFAULT_TUYA_PROP).c_str(), sizeof(cfg.tuyaPropCode));
  cfg.tuyaIntervalSec = prefs.getUInt("tuya_int", DEFAULT_TUYA_INTERVAL);

  if (cfg.tuyaIntervalSec < MIN_PUSH_INTERVAL || cfg.tuyaIntervalSec > MAX_PUSH_INTERVAL) {
    cfg.tuyaIntervalSec = DEFAULT_TUYA_INTERVAL;
  }
  if (strlen(cfg.tuyaBroker) == 0) {
    strlcpy(cfg.tuyaBroker, DEFAULT_TUYA_BROKER, sizeof(cfg.tuyaBroker));
  }
  if (strlen(cfg.tuyaPropCode) == 0) {
    strlcpy(cfg.tuyaPropCode, DEFAULT_TUYA_PROP, sizeof(cfg.tuyaPropCode));
  }
  applyTuyaConfig();
}

void buildDeviceIds() {
  uint8_t mac[6];
  WiFi.macAddress(mac);
  snprintf(deviceHostname, sizeof(deviceHostname), "%s%02X%02X", HOSTNAME_PREFIX, mac[4], mac[5]);
  snprintf(apSsid, sizeof(apSsid), "%s%02X%02X", AP_SSID_PREFIX, mac[4], mac[5]);
}

// ============================================================================
// Wi-Fi Management (STA + Fallback SoftAP + Adaptive TX Power & Modem Sleep)
// ============================================================================
float getCurrentTxPowerDbm() {
  return static_cast<float>(WIFI_TX_LEVELS[currentWifiTxIdx]) * 0.25f;
}

void applyWifiTxPower(size_t idx) {
  if (idx >= WIFI_TX_LEVEL_COUNT) idx = WIFI_TX_DEFAULT_IDX;
  currentWifiTxIdx = idx;
  WiFi.setTxPower(WIFI_TX_LEVELS[currentWifiTxIdx]);
}

void updateAdaptiveWifiTxPower(unsigned long now) {
  if (WiFi.status() != WL_CONNECTED || apModeActive || otaJobRunning) return;
  if (now - lastWifiTxCheckMs < WIFI_TX_CHECK_INTERVAL_MS) return;
  lastWifiTxCheckMs = now;

  int rssi = WiFi.RSSI();
  if (rssi == 0 || rssi < -120) return;

  size_t nextIdx = currentWifiTxIdx;
  if (rssi > WIFI_RSSI_STEP_DOWN_DBM && currentWifiTxIdx > 0) {
    nextIdx = currentWifiTxIdx - 1;
  } else if (rssi < WIFI_RSSI_STEP_UP_DBM && (currentWifiTxIdx + 1) < WIFI_TX_LEVEL_COUNT) {
    nextIdx = currentWifiTxIdx + 1;
  }

  if (nextIdx != currentWifiTxIdx) {
    applyWifiTxPower(nextIdx);
    Serial.printf("[WiFi] Adaptive TX power: RSSI=%d dBm -> %.1f dBm\n",
                  rssi, getCurrentTxPowerDbm());
  }
}

void startApMode() {
  if (apModeActive) return;
  WiFi.mode(WIFI_AP_STA);
  WiFi.setSleep(WIFI_PS_NONE);
  // Balanced TX power for SuperMini ESP32-C3 (stable RF without 19.5 dBm brownout)
  applyWifiTxPower(WIFI_TX_DEFAULT_IDX);
  bool apOk = WiFi.softAP(apSsid, AP_DEFAULT_PASS, 1, 0, 4);
  delay(200);
  dnsServer.start(DNS_PORT, "*", WiFi.softAPIP());
  apModeActive = true;
  Serial.printf("[WiFi] SoftAP started (ok=%d): SSID=%s PASS=%s IP=%s\n",
                apOk ? 1 : 0, apSsid, AP_DEFAULT_PASS, WiFi.softAPIP().toString().c_str());
}

void stopApMode() {
  if (!apModeActive) return;
  dnsServer.stop();
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
  applyWifiTxPower(currentWifiTxIdx);
  apModeActive = false;
  Serial.println("[WiFi] SoftAP stopped (STA connected).");
}

void beginWifiStaAttempt() {
  if (strlen(cfg.wifiSsid) == 0) return;
  Serial.printf("[WiFi] Connecting to SSID: %s (hostname=%s)\n", cfg.wifiSsid, deviceHostname);
  WiFi.persistent(false);
  WiFi.mode(apModeActive ? WIFI_AP_STA : WIFI_STA);
  WiFi.setHostname(deviceHostname);
  applyWifiTxPower(WIFI_TX_DEFAULT_IDX);
  WiFi.setSleep(WIFI_PS_NONE);
  WiFi.setAutoReconnect(true);
  WiFi.disconnect(false);
  delay(50);
  WiFi.begin(cfg.wifiSsid, cfg.wifiPass);
}

void onWifiConnected() {
  wifiDisconnectedSinceMs = 0;
  if (!mdnsStarted) {
    if (MDNS.begin(deviceHostname)) {
      MDNS.addService("http", "tcp", WEB_SERVER_PORT);
      mdnsStarted = true;
    }
  }
  if (!ntpStarted) {
    configTime(0, 0, "pool.ntp.org", "time.google.com", "time.cloudflare.com");
    ntpStarted = true;
  }
  stopApMode();
  // Enable Wi-Fi Modem Sleep (DTIM) in STA mode to reduce power consumption
  WiFi.setSleep(WIFI_PS_MIN_MODEM);
  applyWifiTxPower(currentWifiTxIdx);
  lastWifiTxCheckMs = millis();
  setStatusLed(false);
  Serial.printf("[WiFi] Connected! Hostname=%s IP=%s RSSI=%d dBm TX=%.1f dBm (Modem Sleep ON)\n",
                deviceHostname, WiFi.localIP().toString().c_str(), WiFi.RSSI(), getCurrentTxPowerDbm());
}

bool connectWifiSta(unsigned long timeoutMs = WIFI_CONNECT_TIMEOUT) {
  if (strlen(cfg.wifiSsid) == 0) {
    startApMode();
    return false;
  }

  beginWifiStaAttempt();

  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
    esp_task_wdt_reset();
    yield();
    delay(200);
    setStatusLed(!ledState);
  }

  if (WiFi.status() == WL_CONNECTED) {
    onWifiConnected();
    return true;
  }

  // Record offline start; SoftAP will auto-open after 1 minute if still disconnected
  if (wifiDisconnectedSinceMs == 0) {
    wifiDisconnectedSinceMs = millis();
  }
  lastWifiRetryMs = millis();
  Serial.println("[WiFi] Initial STA attempt timed out; will keep retrying and open SoftAP if offline for 60s.");
  return false;
}

// ============================================================================
// WeeWX HTTP JSON Push
// ============================================================================
bool pushToWeewx(String& outMessage) {
  if (WiFi.status() != WL_CONNECTED) {
    lastWeewxCode = "no_wifi";
    lastWeewxHttp = 0;
    outMessage = "Wi-Fi not connected";
    return false;
  }
  if (!sensor.isValid()) {
    lastWeewxCode = "no_sensor";
    lastWeewxHttp = 0;
    outMessage = "No valid sensor reading";
    return false;
  }
  if (!Security::isValidHost(String(cfg.weewxHost)) ||
      !Security::isValidUrlPath(String(cfg.weewxPath))) {
    lastWeewxCode = "bad_cfg";
    lastWeewxHttp = 0;
    outMessage = "Invalid WeeWX host/path";
    return false;
  }

  HTTPClient http;
  String url = String("http://") + cfg.weewxHost + ":" + String(cfg.weewxPort) + cfg.weewxPath;
  http.setTimeout(5000);
  http.begin(url);
  http.addHeader("Content-Type", "application/json");
  if (strlen(cfg.weewxToken) > 0) {
    http.addHeader("Authorization", String("Bearer ") + cfg.weewxToken);
  }

  char payload[256];
  snprintf(payload, sizeof(payload),
           "{\"device_id\":\"%s\",\"pm2_5\":%.1f,\"pm2_5_raw\":%u,\"rssi\":%d,\"fw\":\"%s\"}",
           deviceHostname,
           sensor.getAverage(),
           static_cast<unsigned>(sensor.getLatestRaw()),
           WiFi.RSSI(),
           FIRMWARE_VERSION);

  int code = http.POST(reinterpret_cast<uint8_t*>(payload), strlen(payload));
  http.end();
  lastWeewxHttp = code;

  if (code >= 200 && code < 300) {
    lastWeewxCode = "ok";
    outMessage = String("HTTP ") + code;
    Serial.printf("[WeeWX] Push OK (%d): %s\n", code, payload);
    return true;
  }

  lastWeewxCode = "fail";
  outMessage = String("HTTP ") + code;
  Serial.printf("[WeeWX] Push failed (%d) -> %s\n", code, url.c_str());
  return false;
}

// ============================================================================
// HTTP Security Headers & Helpers
// ============================================================================
void sendSecurityHeaders(bool isApi) {
  server.sendHeader("X-Frame-Options", "DENY");
  server.sendHeader("X-Content-Type-Options", "nosniff");
  server.sendHeader("Referrer-Policy", "no-referrer");
  server.sendHeader("Content-Security-Policy",
                    "default-src 'self'; script-src 'self' 'unsafe-inline'; "
                    "style-src 'self' 'unsafe-inline'; form-action 'self'; frame-ancestors 'none'");
  if (isApi) {
    server.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
    server.sendHeader("Pragma", "no-cache");
  }
}

void sendJson(int code, const String& body) {
  sendSecurityHeaders(true);
  server.send(code, "application/json; charset=utf-8", body);
}

bool requireAuth(bool checkCsrf) {
  String cookie = server.header("Cookie");
  if (!auth.isSessionValid(cookie)) {
    sendJson(401, "{\"ok\":false,\"error\":\"尚未登入或連線已逾時\"}");
    return false;
  }
  if (checkCsrf) {
    String csrf = server.header("X-CSRF-Token");
    if (!auth.isCsrfValid(csrf)) {
      sendJson(403, "{\"ok\":false,\"error\":\"CSRF 驗證失敗，請重新整理頁面\"}");
      return false;
    }
  }
  return true;
}

// ============================================================================
// Web Server Route Handlers
// ============================================================================
void handleRoot() {
  sendSecurityHeaders(false);
  server.send_P(200, "text/html; charset=utf-8", WEB_UI_HTML);
}

void handleLogin() {
  unsigned long remSec = 0;
  if (auth.isLockedOut(&remSec)) {
    String msg = String("{\"ok\":false,\"error\":\"登入失敗次數過多，請於 ") + remSec + " 秒後再試\"}";
    sendJson(429, msg);
    return;
  }

  String user = server.arg("username");
  String pass = server.arg("password");

  if (!auth.verifyCredentials(user.c_str(), pass.c_str())) {
    sendJson(401, "{\"ok\":false,\"error\":\"帳號或密碼錯誤\"}");
    return;
  }

  auth.createSession();
  String cookieVal = String("SID=") + auth.getSessionToken() + "; Path=/; HttpOnly; SameSite=Strict";
  server.sendHeader("Set-Cookie", cookieVal);
  sendJson(200, "{\"ok\":true}");
}

void handleLogout() {
  if (!requireAuth(true)) return;
  auth.clearSession();
  server.sendHeader("Set-Cookie", "SID=; Path=/; Max-Age=0; HttpOnly; SameSite=Strict");
  sendJson(200, "{\"ok\":true}");
}

void handleStatus() {
  if (!requireAuth(false)) return;

  bool wifiConn = (WiFi.status() == WL_CONNECTED);
  String out;
  out.reserve(960);
  out += "{";
  out += "\"ok\":true,";
  out += "\"csrf\":\"" + String(auth.getCsrfToken()) + "\",";
  out += "\"default_password\":" + String(auth.isDefaultPassword() ? "true" : "false") + ",";
  out += "\"sensor_valid\":" + String(sensor.isValid() ? "true" : "false") + ",";
  out += "\"pm25_avg\":" + String(sensor.getAverage(), 1) + ",";
  out += "\"pm25_raw\":" + String(sensor.getLatestRaw()) + ",";
  out += "\"quality\":\"" + Security::jsonEscape(PM1006Sensor::getQualityLabel(sensor.getAverage())) + "\",";
  out += "\"last_frame_age\":" + String(sensor.getLastFrameAgeSec()) + ",";
  out += "\"frames\":" + String(sensor.getFrameCount()) + ",";
  out += "\"crc_errors\":" + String(sensor.getChecksumErrors()) + ",";
  out += "\"wifi_connected\":" + String(wifiConn ? "true" : "false") + ",";
  out += "\"wifi_ssid\":\"" + Security::jsonEscape(wifiConn ? WiFi.SSID() : "") + "\",";
  out += "\"ip\":\"" + Security::jsonEscape(wifiConn ? WiFi.localIP().toString() : "") + "\",";
  out += "\"rssi\":" + String(wifiConn ? WiFi.RSSI() : 0) + ",";
  out += "\"tx_power_dbm\":" + String(getCurrentTxPowerDbm(), 1) + ",";
  out += "\"cpu_mhz\":" + String(getCpuFrequencyMhz()) + ",";
  out += "\"ap_ssid\":\"" + Security::jsonEscape(apSsid) + "\",";
  out += "\"hostname\":\"" + Security::jsonEscape(deviceHostname) + "\",";
  out += "\"ap_ip\":\"" + Security::jsonEscape(WiFi.softAPIP().toString()) + "\",";
  out += "\"cfg_wifi_ssid\":\"" + Security::jsonEscape(cfg.wifiSsid) + "\",";
  out += "\"wx_host\":\"" + Security::jsonEscape(cfg.weewxHost) + "\",";
  out += "\"wx_port\":" + String(cfg.weewxPort) + ",";
  out += "\"wx_path\":\"" + Security::jsonEscape(cfg.weewxPath) + "\",";
  out += "\"wx_interval\":" + String(cfg.pushIntervalSec) + ",";
  out += "\"weewx_code\":\"" + lastWeewxCode + "\",";
  out += "\"weewx_http\":" + String(lastWeewxHttp) + ",";
  out += "\"tuya_enabled\":" + String(cfg.tuyaEnabled ? "true" : "false") + ",";
  out += "\"tuya_broker\":\"" + Security::jsonEscape(cfg.tuyaBroker) + "\",";
  out += "\"tuya_dev_id\":\"" + Security::jsonEscape(cfg.tuyaDeviceId) + "\",";
  out += "\"tuya_has_secret\":" + String(strlen(cfg.tuyaSecret) > 0 ? "true" : "false") + ",";
  out += "\"tuya_prop\":\"" + Security::jsonEscape(cfg.tuyaPropCode) + "\",";
  out += "\"tuya_interval\":" + String(cfg.tuyaIntervalSec) + ",";
  out += "\"tuya_connected\":" + String(tuyaClient.isConnected() ? "true" : "false") + ",";
  out += "\"tuya_status\":\"" + Security::jsonEscape(tuyaClient.getStatusCode()) + "\",";
  out += "\"tuya_detail\":" + String(tuyaClient.getDetailCode()) + ",";
  out += "\"fw\":\"" + String(FIRMWARE_VERSION) + "\",";
  out += "\"latest_fw\":\"" + Security::jsonEscape(latestFirmwareVer) + "\",";
  out += "\"update_available\":" + String(updateAvailable ? "true" : "false") + ",";
  out += "\"update_status\":\"" + Security::jsonEscape(updateCheckStatus) + "\",";
  char uptimeBuf[24];
  snprintf(uptimeBuf, sizeof(uptimeBuf), "%llu",
           static_cast<unsigned long long>(esp_timer_get_time() / 1000000LL));
  out += "\"uptime_sec\":" + String(uptimeBuf);
  out += "}";
  sendJson(200, out);
}

void handleScan() {
  if (!requireAuth(false)) return;
  int n = WiFi.scanNetworks(false, false);
  String out = "{\"ok\":true,\"networks\":[";
  int emitted = 0;
  for (int i = 0; i < n && emitted < 20; i++) {
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) continue;
    if (emitted > 0) out += ",";
    out += "{\"ssid\":\"" + Security::jsonEscape(ssid) + "\",";
    out += "\"rssi\":" + String(WiFi.RSSI(i)) + ",";
    out += "\"enc\":" + String(WiFi.encryptionType(i) != WIFI_AUTH_OPEN ? "true" : "false") + "}";
    emitted++;
  }
  out += "]}";
  WiFi.scanDelete();
  sendJson(200, out);
}

void handleSaveWifi() {
  if (!requireAuth(true)) return;
  String ssid = server.arg("ssid");
  String pass = server.arg("password");

  if (ssid.length() == 0 || ssid.length() > 32) {
    sendJson(400, "{\"ok\":false,\"error\":\"SSID 長度須介於 1 到 32 字元\"}");
    return;
  }
  if (pass.length() > 0 && (pass.length() < 8 || pass.length() > 63)) {
    sendJson(400, "{\"ok\":false,\"error\":\"WPA2 密碼長度須介於 8 到 63 字元\"}");
    return;
  }

  strlcpy(cfg.wifiSsid, ssid.c_str(), sizeof(cfg.wifiSsid));
  prefs.putString("wifi_ssid", cfg.wifiSsid);

  if (pass.length() > 0) {
    strlcpy(cfg.wifiPass, pass.c_str(), sizeof(cfg.wifiPass));
    prefs.putString("wifi_pass", cfg.wifiPass);
  }

  sendJson(200, "{\"ok\":true,\"message\":\"Wi-Fi 設定已儲存，正在嘗試連線...\"}");
  delay(300);
  connectWifiSta(12000);
}

void handleSaveWeewx() {
  if (!requireAuth(true)) return;
  String host = server.arg("host");
  int port = server.arg("port").toInt();
  String path = server.arg("path");
  String token = server.arg("token");
  long interval = server.arg("interval").toInt();

  if (!Security::isValidHost(host)) {
    sendJson(400, "{\"ok\":false,\"error\":\"WeeWX 主機 IP 或 Hostname 格式不合法\"}");
    return;
  }
  if (port < 1 || port > 65535) {
    sendJson(400, "{\"ok\":false,\"error\":\"Port 須介於 1 到 65535\"}");
    return;
  }
  if (!Security::isValidUrlPath(path)) {
    sendJson(400, "{\"ok\":false,\"error\":\"API 路徑格式不合法（須以 / 開頭）\"}");
    return;
  }
  if (interval < static_cast<long>(MIN_PUSH_INTERVAL) ||
      interval > static_cast<long>(MAX_PUSH_INTERVAL)) {
    sendJson(400, "{\"ok\":false,\"error\":\"推送間隔須介於 10 到 3600 秒\"}");
    return;
  }
  if (token.length() > 128) {
    sendJson(400, "{\"ok\":false,\"error\":\"API Token 過長\"}");
    return;
  }

  strlcpy(cfg.weewxHost, host.c_str(), sizeof(cfg.weewxHost));
  cfg.weewxPort = static_cast<uint16_t>(port);
  strlcpy(cfg.weewxPath, path.c_str(), sizeof(cfg.weewxPath));
  cfg.pushIntervalSec = static_cast<uint32_t>(interval);

  prefs.putString("wx_host", cfg.weewxHost);
  prefs.putUShort("wx_port", cfg.weewxPort);
  prefs.putString("wx_path", cfg.weewxPath);
  prefs.putUInt("wx_int", cfg.pushIntervalSec);

  if (token.length() > 0) {
    strlcpy(cfg.weewxToken, token.c_str(), sizeof(cfg.weewxToken));
    prefs.putString("wx_token", cfg.weewxToken);
  }

  sendJson(200, "{\"ok\":true,\"message\":\"WeeWX 設定已儲存\"}");
}

void handlePushNow() {
  if (!requireAuth(true)) return;
  String msg;
  bool ok = pushToWeewx(msg);
  String resp = String("{\"ok\":") + (ok ? "true" : "false") +
                ",\"message\":\"推送結果: " + Security::jsonEscape(msg) + "\"}";
  sendJson(ok ? 200 : 502, resp);
}

void handleSaveTuya() {
  if (!requireAuth(true)) return;
  String enStr    = server.arg("enabled");
  String broker   = server.arg("broker");
  String devId    = server.arg("device_id");
  String secret   = server.arg("device_secret");
  String propCode = server.arg("prop_code");
  long interval   = server.arg("interval").toInt();

  broker.trim();
  devId.trim();
  secret.trim();
  propCode.trim();

  bool enabled = (enStr == "1" || enStr == "true" || enStr == "on");

  if (!Security::isValidHost(broker)) {
    sendJson(400, "{\"ok\":false,\"error\":\"Tuya MQTT Broker 網域格式不合法\"}");
    return;
  }
  if ((enabled || devId.length() > 0) && !Security::isValidTuyaId(devId, 64)) {
    sendJson(400, "{\"ok\":false,\"error\":\"Device ID 格式不合法（僅允許英數字、底線與連字號）\"}");
    return;
  }
  if (secret.length() > 0 && !Security::isValidSecret(secret, 64)) {
    sendJson(400, "{\"ok\":false,\"error\":\"Device Secret 格式不合法\"}");
    return;
  }
  if (enabled && secret.length() == 0 && strlen(cfg.tuyaSecret) == 0) {
    sendJson(400, "{\"ok\":false,\"error\":\"啟用 Tuya 上報時須填寫 Device Secret\"}");
    return;
  }
  if (!Security::isValidPropertyCode(propCode, 64)) {
    sendJson(400, "{\"ok\":false,\"error\":\"屬性識別碼格式不合法（僅允許英數字與底線）\"}");
    return;
  }
  if (interval < static_cast<long>(MIN_PUSH_INTERVAL) ||
      interval > static_cast<long>(MAX_PUSH_INTERVAL)) {
    sendJson(400, "{\"ok\":false,\"error\":\"上報間隔須介於 10 到 3600 秒\"}");
    return;
  }

  cfg.tuyaEnabled = enabled;
  strlcpy(cfg.tuyaBroker, broker.c_str(), sizeof(cfg.tuyaBroker));
  strlcpy(cfg.tuyaDeviceId, devId.c_str(), sizeof(cfg.tuyaDeviceId));
  strlcpy(cfg.tuyaPropCode, propCode.c_str(), sizeof(cfg.tuyaPropCode));
  cfg.tuyaIntervalSec = static_cast<uint32_t>(interval);

  prefs.putBool("tuya_en", cfg.tuyaEnabled);
  prefs.putString("tuya_host", cfg.tuyaBroker);
  prefs.putString("tuya_id", cfg.tuyaDeviceId);
  prefs.putString("tuya_prop", cfg.tuyaPropCode);
  prefs.putUInt("tuya_int", cfg.tuyaIntervalSec);

  if (secret.length() > 0) {
    strlcpy(cfg.tuyaSecret, secret.c_str(), sizeof(cfg.tuyaSecret));
    prefs.putString("tuya_sec", cfg.tuyaSecret);
  }

  applyTuyaConfig();
  sendJson(200, "{\"ok\":true,\"message\":\"Tuya 設定已儲存\"}");
}

void handleTuyaPushNow() {
  if (!requireAuth(true)) return;
  String msg;
  bool ok = tuyaClient.publishNow(WiFi.status() == WL_CONNECTED,
                                  sensor.isValid(),
                                  sensor.getAverage(),
                                  msg);
  String resp = String("{\"ok\":") + (ok ? "true" : "false") +
                ",\"message\":\"" + Security::jsonEscape(msg) + "\"}";
  sendJson(ok ? 200 : 502, resp);
}

void handleChangePassword() {
  if (!requireAuth(true)) return;
  String curPass = server.arg("current_password");
  String newPass = server.arg("new_password");

  if (newPass.length() < MIN_PASSWORD_LEN || newPass.length() > MAX_PASSWORD_LEN) {
    sendJson(400, "{\"ok\":false,\"error\":\"新密碼長度須介於 8 到 64 字元\"}");
    return;
  }
  if (!auth.verifyCredentials(auth.getUsername(), curPass.c_str())) {
    sendJson(401, "{\"ok\":false,\"error\":\"目前密碼不正確\"}");
    return;
  }
  if (!auth.changePassword(newPass.c_str(), false)) {
    sendJson(500, "{\"ok\":false,\"error\":\"密碼更新失敗\"}");
    return;
  }

  // Rotate session token after password change
  auth.createSession();
  String cookieVal = String("SID=") + auth.getSessionToken() + "; Path=/; HttpOnly; SameSite=Strict";
  server.sendHeader("Set-Cookie", cookieVal);
  sendJson(200, "{\"ok\":true,\"message\":\"密碼已成功更新\"}");
}

void handleCheckUpdate() {
  if (!requireAuth(true)) return;
  String msg;
  bool ok = checkForFirmwareUpdate(msg);
  String resp = String("{\"ok\":") + (ok ? "true" : "false") +
                ",\"update_available\":" + (updateAvailable ? "true" : "false") +
                ",\"latest_fw\":\"" + Security::jsonEscape(latestFirmwareVer) + "\"" +
                ",\"message\":\"" + Security::jsonEscape(msg) + "\"}";
  sendJson(ok ? 200 : 502, resp);
}

void otaGithubTask(void* /*param*/) {
  otaJobState = "running";
  otaJobProgress = 0;
  otaJobDownloaded = 0;
  otaJobTotal = 0;
  otaJobMessage = "正在連線 GitHub 下載伺服器...";

  Serial.printf("[OTA] One-click downloading: %s\n", otaJobUrl.c_str());

  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient http;
  http.setTimeout(15000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  http.setUserAgent(String("VINDRIKTNING-ESP32C3/") + FIRMWARE_VERSION);

  if (!http.begin(client, otaJobUrl)) {
    otaJobState = "error";
    otaJobMessage = "無法連線至 GitHub 下載伺服器";
    otaJobRunning = false;
    vTaskDelete(NULL);
    return;
  }

  int code = http.GET();
  if (code != 200) {
    http.end();
    otaJobState = "error";
    otaJobMessage = String("下載失敗 (HTTP ") + code + ")";
    otaJobRunning = false;
    vTaskDelete(NULL);
    return;
  }

  int contentLen = http.getSize();
  if (contentLen <= 0 || contentLen > 1966080) {
    http.end();
    otaJobState = "error";
    otaJobMessage = "遠端韌體檔案大小異常";
    otaJobRunning = false;
    vTaskDelete(NULL);
    return;
  }

  otaJobTotal = static_cast<size_t>(contentLen);
  otaJobMessage = "正在下載並寫入韌體，切勿斷電...";

  WiFiClient* stream = http.getStreamPtr();
  uint8_t buf[1024];
  size_t written = 0;
  bool firstChunk = true;
  bool began = false;
  unsigned long lastDataMs = millis();

  while (http.connected() && written < otaJobTotal) {
    size_t avail = stream->available();
    if (avail > 0) {
      size_t toRead = (avail > sizeof(buf)) ? sizeof(buf) : avail;
      int n = stream->readBytes(buf, toRead);
      if (n <= 0) break;
      lastDataMs = millis();

      if (firstChunk) {
        firstChunk = false;
        if (buf[0] != 0xE9) {
          http.end();
          otaJobState = "error";
          otaJobMessage = "下載內容非有效 ESP32 韌體檔";
          otaJobRunning = false;
          vTaskDelete(NULL);
          return;
        }
        if (!Update.begin(otaJobTotal, U_FLASH)) {
          String err = Update.errorString();
          http.end();
          otaJobState = "error";
          otaJobMessage = String("無法初始化 OTA 分區: ") + err;
          otaJobRunning = false;
          vTaskDelete(NULL);
          return;
        }
        began = true;
      }

      if (Update.write(buf, static_cast<size_t>(n)) != static_cast<size_t>(n)) {
        String err = Update.errorString();
        Update.abort();
        http.end();
        otaJobState = "error";
        otaJobMessage = String("寫入失敗: ") + err;
        otaJobRunning = false;
        vTaskDelete(NULL);
        return;
      }
      written += static_cast<size_t>(n);
      otaJobDownloaded = written;
      otaJobProgress = static_cast<int>((written * 100UL) / otaJobTotal);
    } else {
      if (millis() - lastDataMs > 15000UL) {
        if (began) Update.abort();
        http.end();
        otaJobState = "error";
        otaJobMessage = "下載逾時，請稍後重試";
        otaJobRunning = false;
        vTaskDelete(NULL);
        return;
      }
      vTaskDelay(pdMS_TO_TICKS(5));
    }
  }

  http.end();

  if (!began || written != otaJobTotal || !Update.end(true)) {
    String err = Update.errorString();
    if (began) Update.abort();
    otaJobState = "error";
    otaJobMessage = String("韌體校驗或結束失敗: ") + err;
    otaJobRunning = false;
    vTaskDelete(NULL);
    return;
  }

  otaJobProgress = 100;
  otaJobState = "done";
  otaJobMessage = String("已成功更新至 v") + otaJobTargetVer + "，裝置正在重新啟動...";
  Serial.printf("[OTA] One-click GitHub update to v%s succeeded (%u bytes)! Rebooting...\n",
                otaJobTargetVer.c_str(), static_cast<unsigned>(written));
  vTaskDelay(pdMS_TO_TICKS(1500));
  ESP.restart();
  vTaskDelete(NULL);
}

void handleOtaGithub() {
  if (!requireAuth(true)) return;
  if (otaJobRunning) {
    sendJson(409, "{\"ok\":false,\"error\":\"已有韌體更新正在進行中\"}");
    return;
  }
  if (WiFi.status() != WL_CONNECTED) {
    sendJson(503, "{\"ok\":false,\"error\":\"Wi-Fi 尚未連線，無法從 GitHub 下載\"}");
    return;
  }

  String checkMsg;
  if (!checkForFirmwareUpdate(checkMsg)) {
    sendJson(502, "{\"ok\":false,\"error\":\"" + Security::jsonEscape(checkMsg) + "\"}");
    return;
  }
  if (!latestFirmwareBinUrl.startsWith(GITHUB_DOWNLOAD_PREFIX) ||
      !latestFirmwareBinUrl.endsWith("/vindriktning_weewx.ino.bin")) {
    sendJson(404, "{\"ok\":false,\"error\":\"GitHub Release 尚未提供 vindriktning_weewx.ino.bin 檔案\"}");
    return;
  }

  otaJobUrl = latestFirmwareBinUrl;
  otaJobTargetVer = latestFirmwareVer;
  otaJobRunning = true;
  otaJobProgress = 0;
  otaJobDownloaded = 0;
  otaJobTotal = 0;
  otaJobState = "running";
  otaJobMessage = "正在啟動線上更新...";

  // Pause Tuya MQTT TLS session and boost CPU/Wi-Fi temporarily during GitHub OTA download
  tuyaClient.stop();
  setCpuFrequencyMhz(CPU_FREQ_OTA_MHZ);
  WiFi.setSleep(WIFI_PS_NONE);

  BaseType_t created = xTaskCreate(otaGithubTask, "ota_gh", 8192, NULL, 1, NULL);
  if (created != pdPASS) {
    otaJobRunning = false;
    setCpuFrequencyMhz(CPU_FREQ_NORMAL_MHZ);
    if (WiFi.status() == WL_CONNECTED && !apModeActive) WiFi.setSleep(WIFI_PS_MIN_MODEM);
    otaJobState = "error";
    otaJobMessage = "系統記憶體不足，無法啟動更新工作";
    sendJson(500, "{\"ok\":false,\"error\":\"無法啟動背景更新工作\"}");
    return;
  }

  sendJson(202, "{\"ok\":true,\"started\":true,\"target_fw\":\"" + Security::jsonEscape(otaJobTargetVer) + "\"}");
}

void handleOtaProgress() {
  if (!requireAuth(false)) return;
  String out;
  out.reserve(256);
  out += "{";
  out += "\"ok\":true,";
  out += "\"state\":\"" + Security::jsonEscape(otaJobState) + "\",";
  out += "\"progress\":" + String(otaJobProgress) + ",";
  out += "\"downloaded\":" + String(static_cast<unsigned long>(otaJobDownloaded)) + ",";
  out += "\"total\":" + String(static_cast<unsigned long>(otaJobTotal)) + ",";
  out += "\"message\":\"" + Security::jsonEscape(otaJobMessage) + "\"";
  out += "}";
  sendJson(200, out);
}

void handleOtaUpload() {
  esp_task_wdt_reset();
  HTTPUpload& upload = server.upload();

  if (upload.status == UPLOAD_FILE_START) {
    otaAuthorized = false;
    otaStarted = false;
    otaFirstChunk = true;
    otaError = "";

    String cookie = server.header("Cookie");
    String csrf = server.header("X-CSRF-Token");
    if (!auth.isSessionValid(cookie)) {
      otaError = "尚未登入或連線已逾時";
      return;
    }
    if (!auth.isCsrfValid(csrf)) {
      otaError = "CSRF 驗證失敗，請重新整理頁面";
      return;
    }
    if (otaJobRunning) {
      otaError = "已有線上更新正在進行中";
      return;
    }
    otaAuthorized = true;
    Serial.printf("[OTA] Starting upload: %s\n", upload.filename.c_str());
  } else if (upload.status == UPLOAD_FILE_WRITE) {
    if (!otaAuthorized || otaError.length() > 0) return;

    if (otaFirstChunk) {
      otaFirstChunk = false;
      // Validate ESP32 app image magic byte (0xE9) to reject non-app / merged.bin files
      if (upload.currentSize < 1 || upload.buf[0] != 0xE9) {
        otaError = "無效的 ESP32 韌體檔（請上傳 vindriktning_weewx.ino.bin，勿上傳 merged.bin）";
        return;
      }
      if (!Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH)) {
        otaError = String("無法初始化 OTA 分區: ") + Update.errorString();
        return;
      }
      otaStarted = true;
    }

    if (otaStarted) {
      if (Update.write(upload.buf, upload.currentSize) != upload.currentSize) {
        otaError = String("寫入失敗: ") + Update.errorString();
        Update.abort();
        otaStarted = false;
      }
    }
  } else if (upload.status == UPLOAD_FILE_END) {
    if (otaAuthorized && otaStarted && otaError.length() == 0) {
      if (Update.end(true)) {
        Serial.printf("[OTA] Update success (%u bytes)\n", upload.totalSize);
      } else {
        otaError = String("驗證失敗: ") + Update.errorString();
      }
    }
  } else if (upload.status == UPLOAD_FILE_ABORTED) {
    if (otaStarted) {
      Update.abort();
      otaStarted = false;
    }
    otaError = "上傳已中斷";
  }
}

void handleOtaDone() {
  if (!otaAuthorized) {
    sendJson(401, "{\"ok\":false,\"error\":\"" + Security::jsonEscape(otaError.length() ? otaError : "未授權") + "\"}");
    return;
  }
  if (otaError.length() > 0 || !otaStarted) {
    sendJson(400, "{\"ok\":false,\"error\":\"" + Security::jsonEscape(otaError.length() ? otaError : "未收到有效韌體") + "\"}");
    return;
  }
  sendJson(200, "{\"ok\":true,\"message\":\"更新完成，正在重新啟動...\"}");
  delay(400);
  ESP.restart();
}

void handleReboot() {
  if (!requireAuth(true)) return;
  sendJson(200, "{\"ok\":true,\"message\":\"Rebooting...\"}");
  delay(300);
  ESP.restart();
}

void handleNotFound() {
  // Captive portal redirect when in AP mode
  if (apModeActive) {
    server.sendHeader("Location", String("http://") + WiFi.softAPIP().toString() + "/", true);
    server.send(302, "text/plain", "");
    return;
  }
  sendJson(404, "{\"ok\":false,\"error\":\"Not Found\"}");
}

void setupWebServer() {
  const char* headerKeys[] = {"Cookie", "X-CSRF-Token"};
  server.collectHeaders(headerKeys, 2);

  server.on("/", HTTP_GET, handleRoot);
  server.on("/api/login", HTTP_POST, handleLogin);
  server.on("/api/logout", HTTP_POST, handleLogout);
  server.on("/api/status", HTTP_GET, handleStatus);
  server.on("/api/scan", HTTP_GET, handleScan);
  server.on("/api/wifi", HTTP_POST, handleSaveWifi);
  server.on("/api/weewx", HTTP_POST, handleSaveWeewx);
  server.on("/api/push", HTTP_POST, handlePushNow);
  server.on("/api/tuya", HTTP_POST, handleSaveTuya);
  server.on("/api/tuya_push", HTTP_POST, handleTuyaPushNow);
  server.on("/api/check_update", HTTP_POST, handleCheckUpdate);
  server.on("/api/ota_github", HTTP_POST, handleOtaGithub);
  server.on("/api/ota_progress", HTTP_GET, handleOtaProgress);
  server.on("/api/ota", HTTP_POST, handleOtaDone, handleOtaUpload);
  server.on("/api/password", HTTP_POST, handleChangePassword);
  server.on("/api/reboot", HTTP_POST, handleReboot);
  server.onNotFound(handleNotFound);

  server.begin();
  Serial.println("[HTTP] Web server started on port 80.");
}

// ============================================================================
// Hardware Button Handler (GPIO 9 BOOT button on SuperMini ESP32-C3)
//   Hold 5s  -> Reset login password to default (blinks LED rapidly 6x)
//   Hold 10s -> Full factory reset & reboot
// ============================================================================
void pollResetButton() {
  bool pressed = (digitalRead(PIN_RESET_BUTTON) == LOW);
  unsigned long now = millis();

  if (pressed) {
    if (!buttonPressed) {
      buttonPressed = true;
      buttonPressStartMs = now;
      passwordResetTriggered = false;
      factoryResetTriggered = false;
    } else {
      unsigned long heldMs = now - buttonPressStartMs;
      if (!passwordResetTriggered && heldMs >= RESET_PASSWORD_HOLD_MS) {
        passwordResetTriggered = true;
        Serial.println("[Button] Held 5s -> Resetting Web UI password to default!");
        auth.resetPasswordToDefault();
        blinkLed(6, 80, 80);
      }
      if (!factoryResetTriggered && heldMs >= FACTORY_RESET_HOLD_MS) {
        factoryResetTriggered = true;
        Serial.println("[Button] Held 10s -> Performing FULL factory reset!");
        prefs.clear();
        blinkLed(12, 50, 50);
        delay(200);
        ESP.restart();
      }
    }
  } else {
    buttonPressed = false;
  }
}

// ============================================================================
// Arduino Setup & Loop
// ============================================================================
void setup() {
  Serial.begin(115200);
  // Lower CPU clock from 160 MHz to 80 MHz for lower power & heat (Wi-Fi/TLS/UART remain stable)
  setCpuFrequencyMhz(CPU_FREQ_NORMAL_MHZ);
  // Wait for VINDRIKTNING +5V rail & PM1006 fan inrush to stabilize on cold power-up
  delay(1200);
  Serial.println("\n=== IKEA VINDRIKTNING ESP32-C3 WeeWX Bridge ===");

  pinMode(PIN_RESET_BUTTON, INPUT_PULLUP);
  pinMode(PIN_STATUS_LED, OUTPUT);
  setStatusLed(true);  // Brief solid ON during boot

  // Configure task watchdog cleanly (works whether Arduino core already initialized WDT or not)
  esp_task_wdt_config_t wdtCfg = {
    .timeout_ms = 30000,
    .idle_core_mask = 0,
    .trigger_panic = true
  };
  if (esp_task_wdt_reconfigure(&wdtCfg) != ESP_OK) {
    esp_task_wdt_init(&wdtCfg);
  }
  esp_task_wdt_add(NULL);

  prefs.begin("vindrikt", false);
  loadConfig();
  auth.begin(prefs);

  sensor.begin(Serial1, PIN_PM1006_RX, PIN_PM1006_TX);

  // Initialize Wi-Fi cleanly in STA mode (no redundant AP_STA -> STA switch on boot)
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  applyWifiTxPower(WIFI_TX_DEFAULT_IDX);
  WiFi.setSleep(WIFI_PS_NONE);
  buildDeviceIds();
  WiFi.setHostname(deviceHostname);
  connectWifiSta();
  setupWebServer();
}

void loop() {
  esp_task_wdt_reset();

  // 1. Poll PM1006 sensor UART
  sensor.poll();

  // 2. Poll hardware BOOT reset button
  pollResetButton();

  // 3. Handle captive portal DNS & HTTP server
  if (apModeActive) {
    dnsServer.processNextRequest();
  }
  server.handleClient();

  // 4. Wi-Fi connection monitor: non-blocking retries + auto-reopen SoftAP after 1 min offline
  unsigned long now = millis();
  if (WiFi.status() == WL_CONNECTED) {
    if (wifiDisconnectedSinceMs != 0 || apModeActive || !mdnsStarted) {
      onWifiConnected();
    }
  } else if (strlen(cfg.wifiSsid) == 0) {
    startApMode();
  } else {
    if (wifiDisconnectedSinceMs == 0) {
      wifiDisconnectedSinceMs = now;
      lastWifiRetryMs = now;
      Serial.println("[WiFi] Connection lost; starting 60s offline countdown...");
    }

    // Re-open SoftAP if offline continuously for >= 1 minute
    if (!apModeActive && (now - wifiDisconnectedSinceMs >= WIFI_OFFLINE_AP_MS)) {
      Serial.println("[WiFi] Offline for >= 60s -> Re-opening SoftAP setup hotspot!");
      startApMode();
    }

    // Non-blocking STA reconnect attempts (skip if a user is actively connected to SoftAP)
    unsigned long retryGap = apModeActive ? 60000UL : WIFI_RETRY_INTERVAL;
    if ((!apModeActive || WiFi.softAPgetStationNum() == 0) &&
        (now - lastWifiRetryMs >= retryGap)) {
      lastWifiRetryMs = now;
      beginWifiStaAttempt();
    }
  }

  // 4b. Periodically adjust Wi-Fi TX power based on RSSI (keep stable without 100% power)
  updateAdaptiveWifiTxPower(now);

  // 4c. Restore normal low-power clock/modem sleep if an OTA job ended with an error
  if (!otaJobRunning && !otaStarted && getCpuFrequencyMhz() != CPU_FREQ_NORMAL_MHZ) {
    setCpuFrequencyMhz(CPU_FREQ_NORMAL_MHZ);
    if (WiFi.status() == WL_CONNECTED && !apModeActive) {
      WiFi.setSleep(WIFI_PS_MIN_MODEM);
    }
  }

  // 5. Periodically (or immediately on sudden PM2.5 change) push PM2.5 reading to WeeWX
  if (WiFi.status() == WL_CONNECTED && sensor.isValid()) {
    float curAvg = sensor.getAverage();
    bool intervalDue = !weewxHasReported || (now - lastPushMs >= cfg.pushIntervalSec * 1000UL);
    bool deltaDue = weewxHasReported &&
                    (fabsf(curAvg - lastWeewxReportedPm25) >= static_cast<float>(PM25_CHANGE_THRESHOLD)) &&
                    (now - lastPushMs >= PM25_FAST_REPORT_MIN_MS);
    if (intervalDue || deltaDue) {
      lastPushMs = now;
      String msg;
      if (pushToWeewx(msg)) {
        lastWeewxReportedPm25 = curAvg;
        weewxHasReported = true;
      }
    }
  }

  // 5b. Maintain TuyaLink MQTT TLS session & report PM2.5 periodically
  tuyaClient.loop(WiFi.status() == WL_CONNECTED,
                  sensor.isValid(),
                  sensor.getAverage(),
                  otaJobRunning);

  // 6. Periodic GitHub Release check (30s after first Wi-Fi connect, then every 6h)
  if (WiFi.status() == WL_CONNECTED) {
    if ((!initialUpdateCheckDone && now >= 30000UL) ||
        (initialUpdateCheckDone && (now - lastUpdateCheckMs >= UPDATE_CHECK_INTERVAL_MS))) {
      initialUpdateCheckDone = true;
      lastUpdateCheckMs = now;
      String msg;
      checkForFirmwareUpdate(msg);
    }
  }

  // 7. Update VINDRIKTNING front LEDs (Normal: OFF, Offline: Blink Green, Update: Blink Yellow)
  updateIndicatorLeds(now);

  // 8. Yield to FreeRTOS Idle Task (CPU WFI + Wi-Fi Modem Sleep) to reduce power draw
  if (!otaJobRunning && !otaStarted && Serial1.available() == 0) {
    delay(LOOP_IDLE_DELAY_MS);
  }
}
