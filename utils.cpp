#include "utils.h"

#if defined(ESP32)
#include <esp_system.h>
#elif defined(ARDUINO_UNOR4_WIFI)
#include <WiFiS3.h>
#endif

void addLog(const String& type, const String& msg, uint8_t level) {
  unsigned long ms = millis();
  unsigned long s = ms / 1000;
  char ts[16];
  snprintf(ts, sizeof(ts), "%02lu:%02lu:%02lu", (s / 3600), (s % 3600) / 60, s % 60);

  const char* lvlStr = "INFO";
  if (level == LOG_DEBUG) lvlStr = "DEBUG";
  else if (level == LOG_WARN)  lvlStr = "WARN";
  else if (level == LOG_ERROR) lvlStr = "ERROR";

  Serial.print("[");
  Serial.print(ts);
  Serial.print("][");
  Serial.print(lvlStr);
  Serial.print("][");
  Serial.print(type);
  Serial.print("] ");
  Serial.println(msg);
}

String uptimeFormatted() {
  unsigned long s = millis() / 1000;
  char buf[16];
  snprintf(buf, sizeof(buf), "%02lu:%02lu:%02lu", s / 3600, (s % 3600) / 60, s % 60);
  return String(buf);
}

uint32_t getFreeHeapBytes() {
#if defined(ESP32)
  return ESP.getFreeHeap();
#else
  return 32768;
#endif
}

uint32_t getFreePsramBytes() {
#if defined(ESP32)
  return ESP.getFreePsram();
#else
  return 0;
#endif
}

static String cachedDeviceId = "";
static String cachedShortMac = "";

static void ensureDeviceIds() {
  if (cachedDeviceId.length() > 0) return;

  uint8_t mac[6] = {0, 0, 0, 0, 0, 0};
  bool valid = false;

#if defined(ESP32)
  uint64_t efuse = ESP.getEfuseMac();
  for (int i = 0; i < 6; i++) {
    mac[i] = (uint8_t)((efuse >> (8 * i)) & 0xFF);
    if (mac[i] != 0) valid = true;
  }
#elif defined(ARDUINO_UNOR4_WIFI)
  WiFi.macAddress(mac);
  for (int i = 0; i < 6; i++) {
    if (mac[i] != 0) valid = true;
  }
#endif

  if (valid) {
    char fullBuf[24];
    snprintf(fullBuf, sizeof(fullBuf), "guiak-%02x%02x%02x%02x%02x%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    char shortBuf[8];
    snprintf(shortBuf, sizeof(shortBuf), "%02x%02x", mac[4], mac[5]);
    cachedDeviceId = String(fullBuf);
    cachedShortMac = String(shortBuf);
  }
}

String getUniqueDeviceId() {
  ensureDeviceIds();
  if (cachedDeviceId.length() > 0) return cachedDeviceId;
  return "guiak-unconfigured";
}

String getShortMacSuffix() {
  ensureDeviceIds();
  if (cachedShortMac.length() > 0) return cachedShortMac;
  return "0000";
}

uint32_t getDeviceJitterMs() {
  String id = getUniqueDeviceId();
  uint32_t h = 2166136261UL;
  for (size_t i = 0; i < id.length(); i++) {
    h ^= (uint8_t)id[i];
    h *= 16777619UL;
  }
  return h % 6000UL;
}
