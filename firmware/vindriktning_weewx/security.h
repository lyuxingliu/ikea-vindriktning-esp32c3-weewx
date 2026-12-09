#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include <esp_random.h>
#include <mbedtls/md.h>
#include "config.h"

// ============================================================================
// Security Utilities: PBKDF2-HMAC-SHA256, Constant-Time Compare,
// Session & CSRF Management, Login Rate Limiting, Input Validation
// ============================================================================
namespace Security {

inline void bytesToHex(const uint8_t* in, size_t len, char* outHex) {
  static const char HEX_CHARS[] = "0123456789abcdef";
  for (size_t i = 0; i < len; i++) {
    outHex[i * 2]     = HEX_CHARS[(in[i] >> 4) & 0x0F];
    outHex[i * 2 + 1] = HEX_CHARS[in[i] & 0x0F];
  }
  outHex[len * 2] = '\0';
}

inline bool hexToBytes(const char* hex, uint8_t* out, size_t outLen) {
  if (!hex || strlen(hex) != outLen * 2) return false;
  for (size_t i = 0; i < outLen; i++) {
    auto decodeNibble = [](char c) -> int {
      if (c >= '0' && c <= '9') return c - '0';
      if (c >= 'a' && c <= 'f') return c - 'a' + 10;
      if (c >= 'A' && c <= 'F') return c - 'A' + 10;
      return -1;
    };
    int hi = decodeNibble(hex[i * 2]);
    int lo = decodeNibble(hex[i * 2 + 1]);
    if (hi < 0 || lo < 0) return false;
    out[i] = static_cast<uint8_t>((hi << 4) | lo);
  }
  return true;
}

// Constant-time byte comparison to prevent timing side-channel attacks
inline bool secureCompareBytes(const uint8_t* a, const uint8_t* b, size_t len) {
  uint8_t diff = 0;
  for (size_t i = 0; i < len; i++) {
    diff |= static_cast<uint8_t>(a[i] ^ b[i]);
  }
  return diff == 0;
}

inline bool secureCompareStr(const char* a, const char* b) {
  if (!a || !b) return false;
  size_t lenA = strlen(a);
  size_t lenB = strlen(b);
  size_t maxLen = (lenA > lenB) ? lenA : lenB;
  uint8_t diff = static_cast<uint8_t>(lenA != lenB);
  for (size_t i = 0; i < maxLen; i++) {
    uint8_t ca = (i < lenA) ? static_cast<uint8_t>(a[i]) : 0;
    uint8_t cb = (i < lenB) ? static_cast<uint8_t>(b[i]) : 0;
    diff |= static_cast<uint8_t>(ca ^ cb);
  }
  return diff == 0;
}

inline void randomHex(char* outHex, size_t byteLen) {
  uint8_t buf[64];
  size_t clamped = (byteLen > sizeof(buf)) ? sizeof(buf) : byteLen;
  esp_fill_random(buf, clamped);
  bytesToHex(buf, clamped, outHex);
  memset(buf, 0, sizeof(buf));
}

// RFC 2104 HMAC-SHA256 reusing an initialized mbedtls_md_context_t (zero heap alloc in loop)
inline bool hmacSha256Ctx(mbedtls_md_context_t* ctx,
                          const uint8_t iPad[64],
                          const uint8_t oPad[64],
                          const uint8_t* msg, size_t msgLen,
                          uint8_t out[32]) {
  uint8_t innerHash[32] = {0};
  bool ok = (mbedtls_md_starts(ctx) == 0) &&
            (mbedtls_md_update(ctx, iPad, 64) == 0) &&
            (mbedtls_md_update(ctx, msg, msgLen) == 0) &&
            (mbedtls_md_finish(ctx, innerHash) == 0) &&
            (mbedtls_md_starts(ctx) == 0) &&
            (mbedtls_md_update(ctx, oPad, 64) == 0) &&
            (mbedtls_md_update(ctx, innerHash, sizeof(innerHash)) == 0) &&
            (mbedtls_md_finish(ctx, out) == 0);
  memset(innerHash, 0, sizeof(innerHash));
  return ok;
}

// Standalone RFC 2104 HMAC-SHA256 -> 64-char lowercase hex (for TuyaLink MQTT auth)
inline bool hmacSha256Hex(const char* key, const char* msg, char outHex[65]) {
  if (!key || !msg || !outHex) return false;
  const mbedtls_md_info_t* mdInfo = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if (!mdInfo) return false;

  const size_t keyLen = strlen(key);
  const uint8_t* keyBytes = reinterpret_cast<const uint8_t*>(key);
  constexpr size_t BLOCK_SIZE = 64;
  uint8_t kPad[BLOCK_SIZE] = {0};
  if (keyLen > BLOCK_SIZE) {
    if (mbedtls_md(mdInfo, keyBytes, keyLen, kPad) != 0) return false;
  } else {
    memcpy(kPad, keyBytes, keyLen);
  }

  uint8_t iPad[BLOCK_SIZE];
  uint8_t oPad[BLOCK_SIZE];
  for (size_t i = 0; i < BLOCK_SIZE; i++) {
    iPad[i] = kPad[i] ^ 0x36;
    oPad[i] = kPad[i] ^ 0x5C;
  }
  memset(kPad, 0, sizeof(kPad));

  mbedtls_md_context_t ctx;
  mbedtls_md_init(&ctx);
  bool ok = false;
  uint8_t digest[32] = {0};
  if (mbedtls_md_setup(&ctx, mdInfo, 0) == 0) {
    ok = hmacSha256Ctx(&ctx, iPad, oPad,
                       reinterpret_cast<const uint8_t*>(msg), strlen(msg),
                       digest);
  }
  mbedtls_md_free(&ctx);
  if (ok) {
    bytesToHex(digest, sizeof(digest), outHex);
  }
  memset(digest, 0, sizeof(digest));
  memset(iPad, 0, sizeof(iPad));
  memset(oPad, 0, sizeof(oPad));
  return ok;
}

// RFC 2898 PBKDF2-HMAC-SHA256 (compatible with ESP32 Arduino Core 2.x / 3.x / 4.x)
inline bool derivePasswordHash(const char* password,
                               const uint8_t* salt,
                               size_t saltLen,
                               uint8_t* outHash,
                               size_t hashLen) {
  if (!password || !salt || !outHash || hashLen == 0 || hashLen > 32 || saltLen > 32) {
    return false;
  }

  const mbedtls_md_info_t* mdInfo = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if (!mdInfo) return false;

  const size_t passLen = strlen(password);
  const uint8_t* passBytes = reinterpret_cast<const uint8_t*>(password);

  constexpr size_t BLOCK_SIZE = 64;
  uint8_t kPad[BLOCK_SIZE] = {0};
  if (passLen > BLOCK_SIZE) {
    if (mbedtls_md(mdInfo, passBytes, passLen, kPad) != 0) return false;
  } else {
    memcpy(kPad, passBytes, passLen);
  }

  uint8_t iPad[BLOCK_SIZE];
  uint8_t oPad[BLOCK_SIZE];
  for (size_t i = 0; i < BLOCK_SIZE; i++) {
    iPad[i] = kPad[i] ^ 0x36;
    oPad[i] = kPad[i] ^ 0x5C;
  }
  memset(kPad, 0, sizeof(kPad));

  mbedtls_md_context_t ctx;
  mbedtls_md_init(&ctx);
  if (mbedtls_md_setup(&ctx, mdInfo, 0) != 0) {
    mbedtls_md_free(&ctx);
    memset(iPad, 0, sizeof(iPad));
    memset(oPad, 0, sizeof(oPad));
    return false;
  }

  // Block 1 (32-byte SHA-256 output covers hashLen <= 32)
  uint8_t saltBlock[36];
  memcpy(saltBlock, salt, saltLen);
  saltBlock[saltLen + 0] = 0x00;
  saltBlock[saltLen + 1] = 0x00;
  saltBlock[saltLen + 2] = 0x00;
  saltBlock[saltLen + 3] = 0x01;

  uint8_t u[32] = {0};
  uint8_t t[32] = {0};
  bool ok = hmacSha256Ctx(&ctx, iPad, oPad, saltBlock, saltLen + 4, u);
  if (ok) {
    memcpy(t, u, sizeof(t));
    for (size_t iter = 1; iter < PBKDF2_ITERATIONS; iter++) {
      if ((iter & 0xFF) == 0) {
        yield();  // Feed RTOS idle task & watchdog during key derivation
      }
      uint8_t nextU[32] = {0};
      if (!hmacSha256Ctx(&ctx, iPad, oPad, u, sizeof(u), nextU)) {
        ok = false;
        break;
      }
      memcpy(u, nextU, sizeof(u));
      for (size_t j = 0; j < sizeof(t); j++) {
        t[j] ^= u[j];
      }
    }
  }

  if (ok) {
    memcpy(outHash, t, hashLen);
  }

  mbedtls_md_free(&ctx);
  memset(u, 0, sizeof(u));
  memset(t, 0, sizeof(t));
  memset(saltBlock, 0, sizeof(saltBlock));
  memset(iPad, 0, sizeof(iPad));
  memset(oPad, 0, sizeof(oPad));
  return ok;
}

// Strict hostname / IPv4 validation (blocks CR/LF, spaces, schemes, path injection)
inline bool isValidHost(const String& host) {
  size_t len = host.length();
  if (len == 0 || len > 128) return false;
  for (size_t i = 0; i < len; i++) {
    char c = host.charAt(i);
    bool ok = (c >= 'a' && c <= 'z') ||
              (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') ||
              c == '.' || c == '-';
    if (!ok) return false;
  }
  if (host.charAt(0) == '-' || host.charAt(0) == '.' ||
      host.charAt(len - 1) == '-' || host.charAt(len - 1) == '.') {
    return false;
  }
  return true;
}

inline bool isValidUrlPath(const String& path) {
  size_t len = path.length();
  if (len == 0 || len > 128 || path.charAt(0) != '/') return false;
  for (size_t i = 0; i < len; i++) {
    char c = path.charAt(i);
    bool ok = (c >= 'a' && c <= 'z') ||
              (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') ||
              c == '/' || c == '-' || c == '_' || c == '.';
    if (!ok) return false;
  }
  return true;
}

inline bool isValidTuyaId(const String& s, size_t maxLen = 64) {
  size_t len = s.length();
  if (len == 0 || len > maxLen) return false;
  for (size_t i = 0; i < len; i++) {
    char c = s.charAt(i);
    bool ok = (c >= 'a' && c <= 'z') ||
              (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') ||
              c == '_' || c == '-';
    if (!ok) return false;
  }
  return true;
}

inline bool isValidPropertyCode(const String& s, size_t maxLen = 64) {
  size_t len = s.length();
  if (len == 0 || len > maxLen) return false;
  for (size_t i = 0; i < len; i++) {
    char c = s.charAt(i);
    bool ok = (c >= 'a' && c <= 'z') ||
              (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') ||
              c == '_';
    if (!ok) return false;
  }
  return true;
}

inline bool isValidSecret(const String& s, size_t maxLen = 64) {
  size_t len = s.length();
  if (len == 0 || len > maxLen) return false;
  for (size_t i = 0; i < len; i++) {
    uint8_t c = static_cast<uint8_t>(s.charAt(i));
    if (c < 0x21 || c > 0x7E) return false;
  }
  return true;
}

// JSON string escaping for safe output
inline String jsonEscape(const String& input) {
  String out;
  out.reserve(input.length() + 8);
  for (size_t i = 0; i < input.length(); i++) {
    char c = input.charAt(i);
    switch (c) {
      case '"':  out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b";  break;
      case '\f': out += "\\f";  break;
      case '\n': out += "\\n";  break;
      case '\r': out += "\\r";  break;
      case '\t': out += "\\t";  break;
      default:
        if (static_cast<uint8_t>(c) < 0x20) {
          char esc[8];
          snprintf(esc, sizeof(esc), "\\u%04x", static_cast<uint8_t>(c));
          out += esc;
        } else {
          out += c;
        }
        break;
    }
  }
  return out;
}

// ============================================================================
// AuthManager: Handles NVS-persisted PBKDF2 credentials, single active session,
// CSRF token, and login brute-force lockout.
// ============================================================================
class AuthManager {
public:
  void begin(Preferences& prefs) {
    _prefs = &prefs;
    loadOrInitCredentials();
    clearSession();
    resetLockout();
  }

  bool isDefaultPassword() const { return _isDefaultPass; }

  bool isLockedOut(unsigned long* remainingSec = nullptr) {
    if (_lockoutUntilMs == 0) return false;
    unsigned long now = millis();
    // Handle wrap-safe comparison
    if (static_cast<long>(_lockoutUntilMs - now) > 0) {
      if (remainingSec) {
        *remainingSec = (_lockoutUntilMs - now + 999UL) / 1000UL;
      }
      return true;
    }
    _lockoutUntilMs = 0;
    _failedAttempts = 0;
    return false;
  }

  bool verifyCredentials(const char* username, const char* password) {
    if (isLockedOut()) return false;
    if (!username || !password) return false;

    uint8_t derived[PBKDF2_HASH_LEN] = {0};
    bool derivedOk = derivePasswordHash(password, _salt, PBKDF2_SALT_LEN, derived, PBKDF2_HASH_LEN);

    bool userMatch = secureCompareStr(username, _username);
    bool passMatch = derivedOk && secureCompareBytes(derived, _hash, PBKDF2_HASH_LEN);
    memset(derived, 0, sizeof(derived));

    if (userMatch && passMatch) {
      resetLockout();
      return true;
    }

    _failedAttempts++;
    if (_failedAttempts >= MAX_LOGIN_ATTEMPTS) {
      _lockoutUntilMs = millis() + LOGIN_LOCKOUT_MS;
    }
    return false;
  }

  // Create a fresh session + CSRF token after successful login
  void createSession() {
    randomHex(_sessionToken, SESSION_TOKEN_BYTES);
    randomHex(_csrfToken, CSRF_TOKEN_BYTES);
    _sessionActive = true;
    _sessionLastActivityMs = millis();
  }

  void clearSession() {
    memset(_sessionToken, 0, sizeof(_sessionToken));
    memset(_csrfToken, 0, sizeof(_csrfToken));
    _sessionActive = false;
    _sessionLastActivityMs = 0;
  }

  bool isSessionValid(const String& cookieHeader) {
    if (!_sessionActive) return false;
    if (millis() - _sessionLastActivityMs > SESSION_TIMEOUT_MS) {
      clearSession();
      return false;
    }

    String token = extractCookie(cookieHeader, "SID");
    if (token.length() != SESSION_TOKEN_BYTES * 2) return false;
    if (!secureCompareStr(token.c_str(), _sessionToken)) return false;

    // Refresh sliding idle timeout
    _sessionLastActivityMs = millis();
    return true;
  }

  bool isCsrfValid(const String& headerToken) const {
    if (!_sessionActive) return false;
    if (headerToken.length() != CSRF_TOKEN_BYTES * 2) return false;
    return secureCompareStr(headerToken.c_str(), _csrfToken);
  }

  const char* getSessionToken() const { return _sessionToken; }
  const char* getCsrfToken() const { return _csrfToken; }
  const char* getUsername() const { return _username; }

  bool changePassword(const char* newPassword, bool markAsDefault = false) {
    if (!newPassword) return false;
    size_t len = strlen(newPassword);
    if (len < MIN_PASSWORD_LEN || len > MAX_PASSWORD_LEN) return false;

    uint8_t newSalt[PBKDF2_SALT_LEN];
    uint8_t newHash[PBKDF2_HASH_LEN];
    esp_fill_random(newSalt, PBKDF2_SALT_LEN);

    if (!derivePasswordHash(newPassword, newSalt, PBKDF2_SALT_LEN, newHash, PBKDF2_HASH_LEN)) {
      memset(newSalt, 0, sizeof(newSalt));
      memset(newHash, 0, sizeof(newHash));
      return false;
    }

    memcpy(_salt, newSalt, PBKDF2_SALT_LEN);
    memcpy(_hash, newHash, PBKDF2_HASH_LEN);
    _isDefaultPass = markAsDefault;

    char saltHex[PBKDF2_SALT_LEN * 2 + 1];
    char hashHex[PBKDF2_HASH_LEN * 2 + 1];
    bytesToHex(_salt, PBKDF2_SALT_LEN, saltHex);
    bytesToHex(_hash, PBKDF2_HASH_LEN, hashHex);

    if (_prefs) {
      _prefs->putString("auth_user", _username);
      _prefs->putString("auth_salt", saltHex);
      _prefs->putString("auth_hash", hashHex);
      _prefs->putBool("auth_def", _isDefaultPass);
    }

    memset(newSalt, 0, sizeof(newSalt));
    memset(newHash, 0, sizeof(newHash));
    memset(saltHex, 0, sizeof(saltHex));
    memset(hashHex, 0, sizeof(hashHex));
    return true;
  }

  // Triggered by holding hardware BOOT button (GPIO 9) for 5 seconds
  void resetPasswordToDefault() {
    strlcpy(_username, DEFAULT_WEB_USER, sizeof(_username));
    changePassword(DEFAULT_WEB_PASS, true);
    clearSession();
    resetLockout();
  }

  void resetLockout() {
    _failedAttempts = 0;
    _lockoutUntilMs = 0;
  }

private:
  void loadOrInitCredentials() {
    String user = _prefs ? _prefs->getString("auth_user", "") : "";
    String saltHex = _prefs ? _prefs->getString("auth_salt", "") : "";
    String hashHex = _prefs ? _prefs->getString("auth_hash", "") : "";

    if (user.length() > 0 &&
        hexToBytes(saltHex.c_str(), _salt, PBKDF2_SALT_LEN) &&
        hexToBytes(hashHex.c_str(), _hash, PBKDF2_HASH_LEN)) {
      strlcpy(_username, user.c_str(), sizeof(_username));
      _isDefaultPass = _prefs->getBool("auth_def", false);
    } else {
      resetPasswordToDefault();
    }
  }

  static String extractCookie(const String& cookieHeader, const char* name) {
    String prefix = String(name) + "=";
    int pos = 0;
    while (pos < static_cast<int>(cookieHeader.length())) {
      while (pos < static_cast<int>(cookieHeader.length()) &&
             (cookieHeader.charAt(pos) == ' ' || cookieHeader.charAt(pos) == ';')) {
        pos++;
      }
      int end = cookieHeader.indexOf(';', pos);
      if (end < 0) end = cookieHeader.length();
      String pair = cookieHeader.substring(pos, end);
      if (pair.startsWith(prefix)) {
        return pair.substring(prefix.length());
      }
      pos = end + 1;
    }
    return "";
  }

  Preferences* _prefs = nullptr;
  char    _username[32] = {0};
  uint8_t _salt[PBKDF2_SALT_LEN] = {0};
  uint8_t _hash[PBKDF2_HASH_LEN] = {0};
  bool    _isDefaultPass = true;

  char    _sessionToken[SESSION_TOKEN_BYTES * 2 + 1] = {0};
  char    _csrfToken[CSRF_TOKEN_BYTES * 2 + 1] = {0};
  bool    _sessionActive = false;
  unsigned long _sessionLastActivityMs = 0;

  uint8_t _failedAttempts = 0;
  unsigned long _lockoutUntilMs = 0;
};

}  // namespace Security
