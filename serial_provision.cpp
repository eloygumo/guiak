#include "serial_provision.h"
#include "config.h"
#include "database.h"
#include "wifi_manager.h"
#include "firebase_client.h"
#include "ble_beacon.h"
#include "utils.h"
#include <math.h>
#include <stdlib.h>

#if defined(ESP32)
#include <WiFi.h>
#elif defined(ARDUINO_UNOR4_WIFI)
#include <WiFiS3.h>
#endif

static String serialCmdBuf = "";

static String escJson(const String& s) {
  String out = s;
  out.replace("\\", "\\\\");
  out.replace("\"", "\\\"");
  return out;
}

static void copyToBuf(char* dst, size_t dstSize, const String& src) {
  if (!dst || dstSize == 0) return;
  src.toCharArray(dst, dstSize);
  dst[dstSize - 1] = '\0';
}

static int splitPipe(const String& input, String* parts, int maxParts) {
  int count = 0;
  int start = 0;
  while (count < maxParts) {
    int idx = input.indexOf('|', start);
    if (idx == -1) {
      parts[count++] = input.substring(start);
      break;
    }
    parts[count++] = input.substring(start, idx);
    start = idx + 1;
  }
  return count;
}

static void sendPongJson() {
  bool connected = (WiFi.status() == WL_CONNECTED);
  String ipStr = connected ? WiFi.localIP().toString() : "0.0.0.0";
  int rssi = connected ? WiFi.RSSI() : 0;

#if defined(ARDUINO_UNOR4_WIFI)
  const char* boardName = "Arduino UNO R4 WiFi";
#elif defined(ESP32)
  const char* boardName = "ESP32-S3";
#else
  const char* boardName = "Arduino";
#endif

  String json = "{";
  json += "\"fw\":\"" + String(FW_VERSION) + "\",";
  json += "\"board\":\"" + String(boardName) + "\",";
  json += "\"deviceId\":\"" + getUniqueDeviceId() + "\",";
  json += "\"nodeKey\":\"" + firebaseGetEffectiveNodeKey() + "\",";
  json += "\"collisionFallback\":" + String(firebaseHasCollisionFallback() ? "true" : "false") + ",";
  json += "\"roomCode\":\"" + escJson(String(nodeConfig.roomCode)) + "\",";
  json += "\"roomName\":\"" + escJson(String(nodeConfig.roomName)) + "\",";
  json += "\"floor\":" + String(nodeConfig.floor) + ",";
  json += "\"building\":\"" + escJson(String(nodeConfig.building)) + "\",";
  json += "\"roomType\":" + String(nodeConfig.roomType) + ",";
  json += "\"wifiSSID\":\"" + escJson(String(nodeConfig.wifiSSID)) + "\",";
  json += "\"wifiConnected\":" + String(connected ? "true" : "false") + ",";
  json += "\"ip\":\"" + ipStr + "\",";
  json += "\"rssi\":" + String(rssi) + ",";
  json += "\"wifiScheduleEnabled\":" + String(nodeConfig.wifiScheduleEnabled ? "true" : "false") + ",";
  json += "\"firebaseHost\":\"" + escJson(String(nodeConfig.firebaseHost)) + "\",";
  json += "\"firebaseEnabled\":" + String(nodeConfig.firebaseEnabled ? "true" : "false") + ",";
  json += "\"hasFirebaseAuth\":" + String(strlen(nodeConfig.firebaseAuth) > 0 ? "true" : "false") + ",";
  json += "\"hasCoords\":" + String(nodeConfig.hasCoordinates ? "true" : "false") + ",";
  json += "\"lat\":" + String(nodeConfig.latitude, 7) + ",";
  json += "\"lng\":" + String(nodeConfig.longitude, 7);
  json += "}";

  Serial.print("GUIAK_PONG|");
  Serial.println(json);
}

static void handleProvisionLine(String line) {
  line.trim();
  if (line.length() == 0) return;

  // Pausar peticiones HTTPS en segundo plano 12s mientras Web Serial está configurando la placa
  if (line.startsWith("GUIAK_")) {
    firebasePauseAutoLoop(12000);
  }

  if (line == "GUIAK_PING") {
    sendPongJson();
    return;
  }

  if (line.startsWith("GUIAK_SET_WIFI|")) {
    String parts[5];
    int n = splitPipe(line, parts, 5);
    if (n >= 4) {
      String ssid = parts[1];
      String pass = parts[2];
      bool sched = (parts[3] == "1" || parts[3] == "true");
      copyToBuf(nodeConfig.wifiSSID, sizeof(nodeConfig.wifiSSID), ssid);
      if (pass != "__KEEP__") {
        copyToBuf(nodeConfig.wifiPassword, sizeof(nodeConfig.wifiPassword), pass);
      }
      nodeConfig.wifiScheduleEnabled = sched;
      dbSaveConfig();
      addLog("SETUP", "Wi-Fi actualizado por USB: " + String(nodeConfig.wifiSSID));
      stopWifiService();
      startWifiService(true);
      Serial.println("GUIAK_OK|WIFI");
      sendPongJson();
    } else {
      Serial.println("GUIAK_ERR|WIFI_ARGS");
    }
    return;
  }

  if (line.startsWith("GUIAK_SET_FIREBASE|")) {
    String parts[5];
    int n = splitPipe(line, parts, 5);
    if (n >= 4) {
      String host = parts[1];
      String auth = parts[2];
      bool enabled = (parts[3] == "1" || parts[3] == "true");
      host.trim();
      while (host.endsWith("/")) host.remove(host.length() - 1);
      copyToBuf(nodeConfig.firebaseHost, sizeof(nodeConfig.firebaseHost), host);
      if (auth != "__KEEP__") {
        copyToBuf(nodeConfig.firebaseAuth, sizeof(nodeConfig.firebaseAuth), auth);
      }
      nodeConfig.firebaseEnabled = enabled;
      dbSaveConfig();
      bleRefreshInfoCharacteristic();
      firebaseInit();
      addLog("SETUP", "Firebase actualizado por USB: " + String(nodeConfig.firebaseHost));
      Serial.println("GUIAK_OK|FIREBASE");
    } else {
      Serial.println("GUIAK_ERR|FIREBASE_ARGS");
    }
    return;
  }

  if (line.startsWith("GUIAK_SET_ROOM|")) {
    String parts[7];
    int n = splitPipe(line, parts, 7);
    if (n >= 6) {
      String roomCode = parts[1];
      String roomName = parts[2];
      int floorVal    = parts[3].toInt();
      String building = parts[4];
      int roomType    = parts[5].toInt();

      roomCode.trim();
      if (roomCode.length() > 0) {
        copyToBuf(nodeConfig.roomCode, sizeof(nodeConfig.roomCode), roomCode);
        int numericRoom = roomCode.toInt();
        if (numericRoom > 0 && numericRoom <= 65535) {
          nodeConfig.minor = (uint16_t)numericRoom;
        }
      }
      if (roomName.length() > 0) {
        copyToBuf(nodeConfig.roomName, sizeof(nodeConfig.roomName), roomName);
      }
      if (floorVal >= 0 && floorVal <= 99) {
        nodeConfig.floor = (uint16_t)floorVal;
        nodeConfig.major = (uint16_t)floorVal;
      }
      if (building.length() > 0) {
        copyToBuf(nodeConfig.building, sizeof(nodeConfig.building), building);
      }
      if (roomType >= 0 && roomType <= ROOM_TYPE_EXIT) {
        nodeConfig.roomType = (uint8_t)roomType;
      }
      dbSaveConfig();
      bleRefreshInfoCharacteristic();
      firebaseInit();
      addLog("SETUP", "Aula actualizada por USB: " + String(nodeConfig.roomName) + " (" + String(nodeConfig.roomCode) + ")");
      Serial.println("GUIAK_OK|ROOM");
    } else {
      Serial.println("GUIAK_ERR|ROOM_ARGS");
    }
    return;
  }

  if (line.startsWith("GUIAK_SET_COORDS|")) {
    String parts[4];
    int n = splitPipe(line, parts, 4);
    if (n >= 3) {
      double lat = strtod(parts[1].c_str(), nullptr);
      double lng = strtod(parts[2].c_str(), nullptr);
      if (lat >= -90.0 && lat <= 90.0 && lng >= -180.0 && lng <= 180.0 &&
          (fabs(lat) > 0.0001 || fabs(lng) > 0.0001)) {
        nodeConfig.latitude = lat;
        nodeConfig.longitude = lng;
        nodeConfig.hasCoordinates = true;
        dbSaveConfig();
        bleRefreshInfoCharacteristic();
        addLog("SETUP", "Coordenadas GPS guardadas: " + String(lat, 6) + ", " + String(lng, 6));
        Serial.println("GUIAK_OK|COORDS");
      } else {
        nodeConfig.latitude = 0.0;
        nodeConfig.longitude = 0.0;
        nodeConfig.hasCoordinates = false;
        dbSaveConfig();
        Serial.println("GUIAK_OK|COORDS");
      }
    } else {
      Serial.println("GUIAK_ERR|COORDS_ARGS");
    }
    return;
  }

  if (line == "GUIAK_BOOTSTRAP") {
    firebasePauseAutoLoop(0);
    int code = firebaseBootstrapNode(true);
    Serial.print("GUIAK_BOOTSTRAP_RESULT|{\"httpCode\":");
    Serial.print(code);
    Serial.print(",\"nodeKey\":\"");
    Serial.print(firebaseGetEffectiveNodeKey());
    Serial.print("\",\"collisionFallback\":");
    Serial.print(firebaseHasCollisionFallback() ? "true" : "false");
    Serial.println("}");
    return;
  }

  if (line == "GUIAK_REBOOT") {
    Serial.println("GUIAK_OK|REBOOT");
    Serial.flush();
    delay(250);
#if defined(ESP32)
    ESP.restart();
#elif defined(ARDUINO_UNOR4_WIFI)
    NVIC_SystemReset();
#endif
    return;
  }
}

void serialProvisionLoop() {
  while (Serial.available() > 0) {
    char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      handleProvisionLine(serialCmdBuf);
      serialCmdBuf = "";
    } else if (serialCmdBuf.length() < 320) {
      serialCmdBuf += c;
    }
  }
}
