#pragma once

#include <Arduino.h>
#include <math.h>
#include <time.h>
#include <mqtt_client.h>
#include <esp_crt_bundle.h>

#include "config.h"
#include "security.h"

// ============================================================================
// TuyaLink MQTT over TLS (Port 8883) Client
//
// Official TuyaLink Standard MQTT Protocol:
//   - Broker    : mqtts://<region-broker>:8883 (verified via ESP CRT bundle)
//   - Client ID : tuyalink_<DeviceID>
//   - Username  : <DeviceID>|signMethod=hmacSha256,timestamp=<10-digit>,secureMode=1,accessType=1
//   - Password  : HMAC-SHA256(DeviceSecret, "deviceId=<DeviceID>,timestamp=<10-digit>,secureMode=1,accessType=1")
//   - Report    : tylink/<DeviceID>/thing/property/report (QoS 1)
//   - Response  : tylink/<DeviceID>/thing/property/report_response (QoS 0)
// ============================================================================
class TuyaMqttClient {
public:
  void configure(bool enabled,
                 const char* broker,
                 const char* deviceId,
                 const char* deviceSecret,
                 const char* propCode,
                 uint32_t intervalSec) {
    bool changed = (_enabled != enabled) ||
                   (strcmp(_broker, broker ? broker : "") != 0) ||
                   (strcmp(_deviceId, deviceId ? deviceId : "") != 0) ||
                   (strcmp(_deviceSecret, deviceSecret ? deviceSecret : "") != 0) ||
                   (strcmp(_propCode, propCode ? propCode : "") != 0);

    _enabled = enabled;
    strlcpy(_broker, (broker && strlen(broker) > 0) ? broker : DEFAULT_TUYA_BROKER, sizeof(_broker));
    strlcpy(_deviceId, deviceId ? deviceId : "", sizeof(_deviceId));
    strlcpy(_deviceSecret, deviceSecret ? deviceSecret : "", sizeof(_deviceSecret));
    strlcpy(_propCode, (propCode && strlen(propCode) > 0) ? propCode : DEFAULT_TUYA_PROP, sizeof(_propCode));
    _intervalSec = (intervalSec >= MIN_PUSH_INTERVAL && intervalSec <= MAX_PUSH_INTERVAL)
                     ? intervalSec
                     : DEFAULT_TUYA_INTERVAL;

    if (changed) {
      stop();
      _lastAttemptMs = 0;
      _lastReportMs = 0;
      _reportedSinceConnect = false;
      _lastReportedPm25 = -1;
      if (!_enabled) {
        setStatus("disabled", 0);
      } else if (!hasCredentials()) {
        setStatus("not_cfg", 0);
      } else {
        setStatus("connecting", 0);
      }
    }
  }

  void stop() {
    if (_client != nullptr) {
      esp_mqtt_client_handle_t h = _client;
      _client = nullptr;
      esp_mqtt_client_stop(h);
      esp_mqtt_client_destroy(h);
    }
    portENTER_CRITICAL(&_mux);
    _connected = false;
    _needsCleanup = false;
    _reportedSinceConnect = false;
    _lastReportedPm25 = -1;
    portEXIT_CRITICAL(&_mux);
  }

  bool isEnabled() const { return _enabled; }
  bool hasCredentials() const { return strlen(_deviceId) > 0 && strlen(_deviceSecret) > 0; }

  bool isConnected() const {
    portENTER_CRITICAL(&_mux);
    bool c = _connected;
    portEXIT_CRITICAL(&_mux);
    return c;
  }

  String getStatusCode() const {
    portENTER_CRITICAL(&_mux);
    String s(_statusCode);
    portEXIT_CRITICAL(&_mux);
    return s;
  }

  int getDetailCode() const {
    portENTER_CRITICAL(&_mux);
    int c = _detailCode;
    portEXIT_CRITICAL(&_mux);
    return c;
  }

  void loop(bool wifiConnected, bool sensorValid, float pm25Avg, bool otaRunning) {
    if (!_enabled) {
      if (_client != nullptr) stop();
      setStatus("disabled", 0);
      return;
    }

    if (otaRunning) {
      // Free mbedTLS heap cleanly while GitHub OTA download is active
      if (_client != nullptr) {
        Serial.println("[Tuya] Pausing MQTT during OTA update...");
        stop();
      }
      return;
    }

    if (!wifiConnected) {
      if (_client != nullptr) stop();
      setStatus("no_wifi", 0);
      return;
    }

    if (!hasCredentials()) {
      if (_client != nullptr) stop();
      setStatus("not_cfg", 0);
      return;
    }

    // Cleanup disconnected handle safely outside the MQTT FreeRTOS callback
    bool doCleanup = false;
    portENTER_CRITICAL(&_mux);
    if (_needsCleanup) {
      doCleanup = true;
      _needsCleanup = false;
    }
    portEXIT_CRITICAL(&_mux);
    if (doCleanup && _client != nullptr) {
      esp_mqtt_client_handle_t h = _client;
      _client = nullptr;
      esp_mqtt_client_stop(h);
      esp_mqtt_client_destroy(h);
    }

    // TuyaLink HMAC-SHA256 authentication requires synced Unix epoch timestamp
    time_t nowEpoch = time(nullptr);
    if (nowEpoch < MIN_VALID_EPOCH) {
      setStatus("ntp_wait", 0);
      return;
    }

    unsigned long nowMs = millis();

    // Start (or reconnect with a fresh timestamp & signature)
    if (_client == nullptr) {
      if (_lastAttemptMs == 0 || (nowMs - _lastAttemptMs >= TUYA_RECONNECT_MS)) {
        _lastAttemptMs = nowMs;
        startClient(nowEpoch);
      }
      return;
    }

    // Periodic + fast-change PM2.5 property reporting when connected
    if (isConnected() && sensorValid) {
      int currentInt = static_cast<int>(lroundf(pm25Avg));
      if (currentInt < 0) currentInt = 0;
      bool intervalDue = !_reportedSinceConnect || (nowMs - _lastReportMs >= _intervalSec * 1000UL);
      bool deltaDue = _reportedSinceConnect &&
                      (_lastReportedPm25 >= 0) &&
                      (abs(currentInt - _lastReportedPm25) >= PM25_CHANGE_THRESHOLD) &&
                      (nowMs - _lastReportMs >= PM25_FAST_REPORT_MIN_MS);
      if (intervalDue || deltaDue) {
        _lastReportMs = nowMs;
        String dummy;
        if (publishPm25(pm25Avg, dummy)) {
          _reportedSinceConnect = true;
        }
      }
    }
  }

  bool publishNow(bool wifiConnected, bool sensorValid, float pm25Avg, String& outMsg) {
    if (!_enabled) {
      outMsg = "Tuya 上報尚未啟用";
      return false;
    }
    if (!hasCredentials()) {
      outMsg = "請先設定 Tuya Device ID 與 Device Secret";
      return false;
    }
    if (!wifiConnected) {
      outMsg = "Wi-Fi 尚未連線";
      return false;
    }
    if (time(nullptr) < MIN_VALID_EPOCH) {
      outMsg = "尚未完成 NTP 校時，請稍候再試";
      return false;
    }
    if (!isConnected()) {
      // Trigger immediate reconnect attempt on next loop tick
      _lastAttemptMs = 0;
      outMsg = "尚未連線至 Tuya MQTT 伺服器（請檢查區域、Device ID 與 Secret）";
      return false;
    }
    if (!sensorValid) {
      outMsg = "尚無有效 PM2.5 感測器數值";
      return false;
    }
    bool ok = publishPm25(pm25Avg, outMsg);
    if (ok) {
      _lastReportMs = millis();
      _reportedSinceConnect = true;
    }
    return ok;
  }

private:
  void setStatus(const char* code, int detail) {
    portENTER_CRITICAL(&_mux);
    strlcpy(_statusCode, code, sizeof(_statusCode));
    _detailCode = detail;
    portEXIT_CRITICAL(&_mux);
  }

  bool startClient(time_t nowEpoch) {
    char uri[160];
    char clientId[80];
    char username[160];
    char signContent[160];
    char passwordHex[65];

    long long ts = static_cast<long long>(nowEpoch);
    snprintf(uri, sizeof(uri), "mqtts://%s:%u", _broker, static_cast<unsigned>(TUYA_MQTT_PORT));
    snprintf(clientId, sizeof(clientId), "tuyalink_%s", _deviceId);
    snprintf(username, sizeof(username),
             "%s|signMethod=hmacSha256,timestamp=%lld,secureMode=1,accessType=1",
             _deviceId, ts);
    snprintf(signContent, sizeof(signContent),
             "deviceId=%s,timestamp=%lld,secureMode=1,accessType=1",
             _deviceId, ts);

    if (!Security::hmacSha256Hex(_deviceSecret, signContent, passwordHex)) {
      setStatus("auth_err", -1);
      return false;
    }

    esp_mqtt_client_config_t mqttCfg = {};
    mqttCfg.broker.address.uri = uri;
    mqttCfg.broker.verification.crt_bundle_attach = esp_crt_bundle_attach;
    mqttCfg.credentials.client_id = clientId;
    mqttCfg.credentials.username = username;
    mqttCfg.credentials.authentication.password = passwordHex;
    mqttCfg.session.keepalive = 60;
    mqttCfg.session.protocol_ver = MQTT_PROTOCOL_V_3_1_1;
    mqttCfg.network.disable_auto_reconnect = true;
    mqttCfg.network.timeout_ms = 10000;
    mqttCfg.task.stack_size = 6144;
    mqttCfg.buffer.size = 1024;
    mqttCfg.buffer.out_size = 1024;

    Serial.printf("[Tuya] Connecting to %s (clientId=%s, prop=%s)\n", uri, clientId, _propCode);
    setStatus("connecting", 0);

    esp_mqtt_client_handle_t h = esp_mqtt_client_init(&mqttCfg);
    memset(passwordHex, 0, sizeof(passwordHex));
    memset(signContent, 0, sizeof(signContent));

    if (!h) {
      Serial.println("[Tuya] Failed to initialize esp_mqtt_client.");
      setStatus("tls_err", -1);
      return false;
    }

    esp_mqtt_client_register_event(h, MQTT_EVENT_ANY, &TuyaMqttClient::eventThunk, this);
    if (esp_mqtt_client_start(h) != ESP_OK) {
      Serial.println("[Tuya] Failed to start esp_mqtt_client.");
      esp_mqtt_client_destroy(h);
      setStatus("tls_err", -2);
      return false;
    }

    _client = h;
    return true;
  }

  bool publishPm25(float pm25Avg, String& outMsg) {
    if (_client == nullptr || !isConnected()) {
      outMsg = "Tuya MQTT 未連線";
      return false;
    }

    time_t nowSec = time(nullptr);
    long long nowMs = static_cast<long long>(nowSec) * 1000LL;
    int pm25Int = static_cast<int>(lroundf(pm25Avg));
    if (pm25Int < 0) pm25Int = 0;

    _msgSeq++;
    char topic[128];
    char payload[256];
    snprintf(topic, sizeof(topic), "tylink/%s/thing/property/report", _deviceId);
    snprintf(payload, sizeof(payload),
             "{\"msgId\":\"%lld%u\",\"time\":%lld,\"data\":{\"%s\":{\"value\":%d,\"time\":%lld}}}",
             static_cast<long long>(nowSec),
             static_cast<unsigned>(_msgSeq % 10000U),
             nowMs,
             _propCode,
             pm25Int,
             nowMs);

    int msgId = esp_mqtt_client_publish(_client, topic, payload, 0, 1, 0);
    if (msgId < 0) {
      setStatus("pub_err", msgId);
      outMsg = "MQTT 發佈失敗";
      Serial.printf("[Tuya] Publish failed (%d) -> %s\n", msgId, topic);
      return false;
    }

    _lastReportedPm25 = pm25Int;
    setStatus("ok", pm25Int);
    outMsg = String("已上報 ") + _propCode + "=" + pm25Int + " µg/m³";
    Serial.printf("[Tuya] Published (%d) %s -> %s\n", msgId, topic, payload);
    return true;
  }

  static void eventThunk(void* arg, esp_event_base_t /*base*/, int32_t eventId, void* eventData) {
    TuyaMqttClient* self = static_cast<TuyaMqttClient*>(arg);
    if (self) {
      self->onMqttEvent(static_cast<esp_mqtt_event_id_t>(eventId),
                        static_cast<esp_mqtt_event_handle_t>(eventData));
    }
  }

  void onMqttEvent(esp_mqtt_event_id_t eventId, esp_mqtt_event_handle_t event) {
    switch (eventId) {
      case MQTT_EVENT_CONNECTED: {
        portENTER_CRITICAL(&_mux);
        _connected = true;
        _reportedSinceConnect = false;
        strlcpy(_statusCode, "connected", sizeof(_statusCode));
        _detailCode = 0;
        portEXIT_CRITICAL(&_mux);

        char respTopic[128];
        snprintf(respTopic, sizeof(respTopic), "tylink/%s/thing/property/report_response", _deviceId);
        esp_mqtt_client_subscribe(event->client, respTopic, 0);
        Serial.printf("[Tuya] Connected! Subscribed to %s\n", respTopic);
        break;
      }

      case MQTT_EVENT_DISCONNECTED: {
        portENTER_CRITICAL(&_mux);
        _connected = false;
        _needsCleanup = true;
        if (strcmp(_statusCode, "auth_err") != 0 && strcmp(_statusCode, "tls_err") != 0) {
          strlcpy(_statusCode, "tls_err", sizeof(_statusCode));
        }
        portEXIT_CRITICAL(&_mux);
        Serial.println("[Tuya] Disconnected from broker; will retry with fresh signature.");
        break;
      }

      case MQTT_EVENT_DATA: {
        if (event->data && event->data_len > 0) {
          char buf[160];
          int copyLen = (event->data_len < static_cast<int>(sizeof(buf)) - 1)
                          ? event->data_len
                          : static_cast<int>(sizeof(buf)) - 1;
          memcpy(buf, event->data, copyLen);
          buf[copyLen] = '\0';
          Serial.printf("[Tuya] Cloud response: %s\n", buf);

          const char* codePos = strstr(buf, "\"code\":");
          if (codePos) {
            int cloudCode = atoi(codePos + 7);
            if (cloudCode != 0) {
              setStatus("pub_err", cloudCode);
            }
          }
        }
        break;
      }

      case MQTT_EVENT_ERROR: {
        if (event->error_handle) {
          if (event->error_handle->error_type == MQTT_ERROR_TYPE_CONNECTION_REFUSED) {
            int rc = static_cast<int>(event->error_handle->connect_return_code);
            Serial.printf("[Tuya] Connection refused (rc=%d)\n", rc);
            setStatus("auth_err", rc);
          } else {
            int err = static_cast<int>(event->error_handle->esp_tls_last_esp_err);
            Serial.printf("[Tuya] Transport/TLS error (esp_err=0x%x, sock=%d)\n",
                          err, event->error_handle->esp_transport_sock_errno);
            setStatus("tls_err", err);
          }
        }
        break;
      }

      default:
        break;
    }
  }

  mutable portMUX_TYPE _mux = portMUX_INITIALIZER_UNLOCKED;
  esp_mqtt_client_handle_t _client = nullptr;

  bool     _enabled = false;
  char     _broker[129] = {0};
  char     _deviceId[65] = {0};
  char     _deviceSecret[65] = {0};
  char     _propCode[65] = {0};
  uint32_t _intervalSec = DEFAULT_TUYA_INTERVAL;

  bool     _connected = false;
  bool     _needsCleanup = false;
  bool     _reportedSinceConnect = false;
  char     _statusCode[24] = "disabled";
  int      _detailCode = 0;

  unsigned long _lastAttemptMs = 0;
  unsigned long _lastReportMs = 0;
  int      _lastReportedPm25 = -1;
  uint32_t _msgSeq = 0;
};
