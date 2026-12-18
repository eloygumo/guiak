#include "wifi_manager.h"
#include "config.h"
#include "ntp_sync.h"
#include "utils.h"

#if defined(ESP32)
#include <WiFi.h>
#include <esp_wifi.h>
#elif defined(ARDUINO_UNOR4_WIFI)
#include <WiFiS3.h>
#else
#include <WiFi.h>
#endif
#include <time.h>

static unsigned long lastScheduleCheck = 0;
static unsigned long lastReconnectAttempt = 0;
static unsigned long lastNtpAttempt = 0;
static bool ntpSyncedThisSession = false;
static bool wifiLoggedConnected = false;

const unsigned long SCHEDULE_CHECK_INTERVAL  = 15000; // Comprobar horario cada 15s
const unsigned long RECONNECT_INTERVAL_MS    = 30000; // Reintentar Wi-Fi cada 30s si cae
const unsigned long NTP_RETRY_INTERVAL_MS    = 15000; // Reintentar NTP cada 15s si falla

bool isWithinWifiSchedule() {
  if (!nodeConfig.wifiScheduleEnabled) return true;

#if defined(ESP32)
  struct tm timeinfo;
  if (!getLocalTime(&timeinfo, 100)) {
    return true;
  }
  int curMin = timeinfo.tm_hour * 60 + timeinfo.tm_min;
#elif defined(ARDUINO_UNOR4_WIFI)
  unsigned long epoch = WiFi.getTime();
  if (epoch == 0) return true;
  epoch += 3600; // GMT+1 (España)
  time_t t = (time_t)epoch;
  struct tm* timeinfo = gmtime(&t);
  if (!timeinfo) return true;
  int curMin = timeinfo->tm_hour * 60 + timeinfo->tm_min;
#else
  int curMin = 12 * 60;
#endif

  int startMin = nodeConfig.wifiStartHour * 60 + nodeConfig.wifiStartMin;
  int endMin   = nodeConfig.wifiEndHour * 60 + nodeConfig.wifiEndMin;

  return (curMin >= startMin && curMin <= endMin);
}

void startWifiService(bool isManual) {
  if (isWifiActive) return;

  if (strlen(nodeConfig.wifiSSID) == 0) {
    addLog("WIFI", "SSID Wi-Fi vacio. Operando en modo autonomo BLE.", LOG_WARN);
    return;
  }

  addLog("WIFI", isManual ? "Iniciando Wi-Fi STA (Manual)..." : "Iniciando Wi-Fi STA (Horario escolar)...");

#if defined(ESP32)
  WiFi.mode(WIFI_STA);
  WiFi.begin(nodeConfig.wifiSSID, nodeConfig.wifiPassword);
  esp_wifi_set_ps(WIFI_PS_MIN_MODEM);
#elif defined(ARDUINO_UNOR4_WIFI)
  addLog("WIFI", "Firmware ESP32-S3 UNO R4: " + String(WiFi.firmwareVersion()));
  WiFi.begin(nodeConfig.wifiSSID, nodeConfig.wifiPassword);
  unsigned long dhcpStart = millis();
  while (WiFi.status() == WL_CONNECTED && WiFi.localIP() == IPAddress(0, 0, 0, 0) && millis() - dhcpStart < 5000) {
    delay(200);
  }
#else
  WiFi.begin(nodeConfig.wifiSSID, nodeConfig.wifiPassword);
#endif

  isWifiActive = true;
  ntpSyncedThisSession = false;
  wifiLoggedConnected = false;
  lastNtpAttempt = 0;
  lastReconnectAttempt = millis();

  if (WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0)) {
    wifiLoggedConnected = true;
    addLog("WIFI", "Conectado a " + String(nodeConfig.wifiSSID) +
                   " | IP: " + WiFi.localIP().toString() +
                   " | RSSI: " + String(WiFi.RSSI()) + " dBm");
  } else {
    addLog("WIFI", "Wi-Fi aun esperando DHCP/conexion (status=" + String(WiFi.status()) +
                   ", IP=" + WiFi.localIP().toString() + ")", LOG_WARN);
  }

  if (isManual) {
    isManualWifiOverride = true;
    manualOverrideStart = millis();
  }
}

void stopWifiService() {
  if (!isWifiActive) return;

  addLog("WIFI", "Apagando Wi-Fi para ahorro de energia.");

#if defined(ESP32)
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
#elif defined(ARDUINO_UNOR4_WIFI)
  WiFi.disconnect();
#endif

  isWifiActive = false;
  isManualWifiOverride = false;
  ntpSyncedThisSession = false;
}

void wifiServiceInit() {
  if (isWithinWifiSchedule()) {
    startWifiService(false);
  } else {
    stopWifiService();
  }
}

void handleWifiService() {
  bool hasValidIp = (WiFi.status() == WL_CONNECTED && WiFi.localIP() != IPAddress(0, 0, 0, 0));

  // Registrar IP al obtener direccion DHCP valida en esta sesion
  if (isWifiActive && hasValidIp && !wifiLoggedConnected) {
    wifiLoggedConnected = true;
    addLog("WIFI", "Conectado a " + String(nodeConfig.wifiSSID) +
                   " | IP: " + WiFi.localIP().toString() +
                   " | RSSI: " + String(WiFi.RSSI()) + " dBm");
  }

  // Sincronizar hora NTP una vez que ya tengamos IP valida
  if (isWifiActive && hasValidIp && !ntpSyncedThisSession) {
    if (lastNtpAttempt == 0 || millis() - lastNtpAttempt > NTP_RETRY_INTERVAL_MS) {
      lastNtpAttempt = millis();
      ntpSyncedThisSession = ntpSync();
    }
  }

  // Reconexión automática si la red Wi-Fi se pierde durante el día
  if (isWifiActive && WiFi.status() != WL_CONNECTED) {
    wifiLoggedConnected = false;
    if (millis() - lastReconnectAttempt > RECONNECT_INTERVAL_MS) {
      lastReconnectAttempt = millis();
      if (strlen(nodeConfig.wifiSSID) > 0) {
        addLog("WIFI", "Reconectando a Wi-Fi " + String(nodeConfig.wifiSSID) + "...", LOG_WARN);
        WiFi.begin(nodeConfig.wifiSSID, nodeConfig.wifiPassword);
      }
    }
  }

  // Gestión de horario escolar y timeout de activación manual
  if (millis() - lastScheduleCheck > SCHEDULE_CHECK_INTERVAL) {
    lastScheduleCheck = millis();

    if (isManualWifiOverride) {
      unsigned long timeoutMs = (unsigned long)nodeConfig.configTimeoutSec * 1000UL;
      if (millis() - manualOverrideStart > timeoutMs) {
        isManualWifiOverride = false;
        if (!isWithinWifiSchedule()) {
          stopWifiService();
        }
      }
    } else if (nodeConfig.wifiScheduleEnabled) {
      bool shouldBeOn = isWithinWifiSchedule();
      if (shouldBeOn && !isWifiActive) {
        startWifiService(false);
      } else if (!shouldBeOn && isWifiActive) {
        stopWifiService();
      }
    }
  }
}
