#pragma once

#include <Arduino.h>
#include "config.h"

// ============================================================================
// IKEA E2104 VINDRIKTNING (Cubic PM1006) UART Protocol Parser
// Frame format: 20 bytes at 9600 baud, 8N1
//   Byte 0..2  : Header 0x16, 0x11, 0x0B
//   Byte 5..6  : PM2.5 value (uint16 big-endian, ug/m^3)
//   Byte 0..19 : Checksum -> (sum of all 20 bytes) & 0xFF == 0x00
// ============================================================================
class PM1006Sensor {
public:
  void begin(HardwareSerial& serial, int rxPin, int txPin) {
    _serial = &serial;
    _serial->begin(9600, SERIAL_8N1, rxPin, txPin);
    _idx = 0;
    _sampleCount = 0;
    _samplePos = 0;
    _valid = false;
    _latestRaw = 0;
    _lastFrameMs = 0;
    _frameCount = 0;
    _checksumErrors = 0;
  }

  // Call frequently inside loop()
  bool poll() {
    if (!_serial) return false;
    bool gotNewReading = false;

    while (_serial->available() > 0) {
      uint8_t b = static_cast<uint8_t>(_serial->read());

      // Synchronize on 3-byte frame header: 0x16 0x11 0x0B
      if (_idx == 0) {
        if (b == 0x16) {
          _buf[_idx++] = b;
        }
      } else if (_idx == 1) {
        if (b == 0x11) {
          _buf[_idx++] = b;
        } else {
          _idx = (b == 0x16) ? 1 : 0;
          if (_idx == 1) _buf[0] = 0x16;
        }
      } else if (_idx == 2) {
        if (b == 0x0B) {
          _buf[_idx++] = b;
        } else {
          _idx = (b == 0x16) ? 1 : 0;
          if (_idx == 1) _buf[0] = 0x16;
        }
      } else {
        _buf[_idx++] = b;
        if (_idx >= FRAME_LEN) {
          _idx = 0;
          if (verifyChecksum()) {
            uint16_t pm25 = (static_cast<uint16_t>(_buf[5]) << 8) | _buf[6];
            // Sanity range check (PM1006 rated 0..1000 ug/m^3)
            if (pm25 <= 2000) {
              recordSample(pm25);
              gotNewReading = true;
            }
          } else {
            _checksumErrors++;
          }
        }
      }
    }
    return gotNewReading;
  }

  bool isValid() const {
    return _valid && (millis() - _lastFrameMs <= SENSOR_STALE_MS);
  }

  uint16_t getLatestRaw() const { return _latestRaw; }

  float getAverage() const {
    if (_sampleCount == 0) return 0.0f;
    uint32_t sum = 0;
    for (size_t i = 0; i < _sampleCount; i++) {
      sum += _samples[i];
    }
    return static_cast<float>(sum) / static_cast<float>(_sampleCount);
  }

  unsigned long getLastFrameAgeSec() const {
    if (!_valid) return 0;
    return (millis() - _lastFrameMs) / 1000UL;
  }

  uint32_t getFrameCount() const { return _frameCount; }
  uint32_t getChecksumErrors() const { return _checksumErrors; }

  static const char* getQualityLabel(float pm25) {
    if (pm25 <= 12.0f) return "Good";
    if (pm25 <= 35.4f) return "Moderate";
    if (pm25 <= 55.4f) return "Unhealthy (Sensitive)";
    if (pm25 <= 150.4f) return "Unhealthy";
    return "Hazardous";
  }

private:
  static constexpr size_t FRAME_LEN = 20;

  bool verifyChecksum() const {
    uint8_t sum = 0;
    for (size_t i = 0; i < FRAME_LEN; i++) {
      sum = static_cast<uint8_t>(sum + _buf[i]);
    }
    return (sum == 0);
  }

  void recordSample(uint16_t pm25) {
    _latestRaw = pm25;
    _samples[_samplePos] = pm25;
    _samplePos = (_samplePos + 1) % PM25_AVG_WINDOW;
    if (_sampleCount < PM25_AVG_WINDOW) {
      _sampleCount++;
    }
    _valid = true;
    _lastFrameMs = millis();
    _frameCount++;
  }

  HardwareSerial* _serial = nullptr;
  uint8_t  _buf[FRAME_LEN] = {0};
  size_t   _idx = 0;
  uint16_t _samples[PM25_AVG_WINDOW] = {0};
  size_t   _sampleCount = 0;
  size_t   _samplePos = 0;
  uint16_t _latestRaw = 0;
  bool     _valid = false;
  unsigned long _lastFrameMs = 0;
  uint32_t _frameCount = 0;
  uint32_t _checksumErrors = 0;
};
