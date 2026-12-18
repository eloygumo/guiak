#include "firebase_client.h"
#include "config.h"
#include "database.h"
#include "audio_manager.h"
#include "power_manager.h"
#include "component_detector.h"
#include "proximity_tracker.h"
#include "ble_beacon.h"
#include "utils.h"

#if defined(ESP32)
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#elif defined(ARDUINO_UNOR4_WIFI)
#include <WiFiS3.h>
#include <WiFiSSLClient.h>
#else
#include <WiFi.h>
#endif
#include <time.h>
#include <math.h>
#include <ctype.h>

static unsigned long lastSyncCheck = 0;
static unsigned long lastCommandCheck = 0;
static unsigned long lastBootstrapAttempt = 0;
static unsigned long firebasePauseUntilMs = 0;
static bool bootstrapCompleted = false;
static bool collisionFallbackActive = false;
static String effectiveNodeKey = "";

const unsigned long SYNC_INTERVAL_MS      = 30000; // Sincronizar config cada 30s
const unsigned long COMMAND_INTERVAL_MS   = 5000;  // Comprobar órdenes cada 5s
const unsigned long BOOTSTRAP_RETRY_MS    = 30000; // Reintentar auto-bootstrap cada 30s si falla

static String sanitizeFirebaseKey(const String& raw) {
  String out = raw;
  out.trim();
  out.replace(" ", "_");
  out.replace("/", "_");
  out.replace(".", "_");
  out.replace("#", "_");
  out.replace("$", "_");
  out.replace("[", "_");
  out.replace("]", "_");
  if (out.length() == 0) out = "node_" + getShortMacSuffix();
  return out;
}

static String jsonEscape(const String& s) {
  String out = s;
  out.replace("\\", "\\\\");
  out.replace("\"", "\\\"");
  return out;
}

String firebaseGetEffectiveNodeKey() {
  if (effectiveNodeKey.length() > 0) return effectiveNodeKey;
  return sanitizeFirebaseKey(String(nodeConfig.roomCode));
}

bool firebaseHasCollisionFallback() {
  return collisionFallbackActive;
}

// Filtro anti-spam de presencia por estudiante
static String lastPresenceStudent = "";
static unsigned long lastPresenceTime = 0;
const unsigned long PRESENCE_COOLDOWN_MS = 10000; // 10 segundos mínimo entre envíos del mismo alumno

// ── COLA CIRCULAR OFFLINE ──────────────────────
static QueuedEvent offlineQueue[OFFLINE_QUEUE_SIZE];
static int queueHead  = 0;
static int queueTail  = 0;
static int queueCount = 0;

static unsigned long getCurrentEpochSec() {
#if defined(ARDUINO_UNOR4_WIFI)
  unsigned long epoch = WiFi.getTime();
  if (epoch > 1000000UL) return epoch;
  return millis() / 1000UL;
#else
  time_t now = 0;
  time(&now);
  return (now > 1000000) ? (unsigned long)now : (millis() / 1000UL);
#endif
}

static void enqueueOfflineLog(const String& tag, const String& msg, uint8_t level) {
  if (queueCount >= OFFLINE_QUEUE_SIZE) {
    queueTail = (queueTail + 1) % OFFLINE_QUEUE_SIZE;
    queueCount--;
  }
  strncpy(offlineQueue[queueHead].tag, tag.c_str(), sizeof(offlineQueue[queueHead].tag) - 1);
  offlineQueue[queueHead].tag[sizeof(offlineQueue[queueHead].tag) - 1] = '\0';
  strncpy(offlineQueue[queueHead].msg, msg.c_str(), sizeof(offlineQueue[queueHead].msg) - 1);
  offlineQueue[queueHead].msg[sizeof(offlineQueue[queueHead].msg) - 1] = '\0';
  offlineQueue[queueHead].level = level;
  offlineQueue[queueHead].timestamp = millis() / 1000;

  queueHead = (queueHead + 1) % OFFLINE_QUEUE_SIZE;
  queueCount++;
}

#if defined(ESP32)
static String buildUrl(const String& path) {
  String host = String(nodeConfig.firebaseHost);
  host.trim();
  while (host.endsWith("/")) host.remove(host.length() - 1);
  if (!host.startsWith("http://") && !host.startsWith("https://")) {
    host = "https://" + host;
  }

  String url = host + path + ".json";
  if (strlen(nodeConfig.firebaseAuth) > 0) {
    url += "?auth=" + String(nodeConfig.firebaseAuth);
  }
  return url;
}
#endif

static String extractJsonStr(const String& src, const String& key) {
  int idx = src.indexOf("\"" + key + "\":");
  if (idx == -1) return "";
  int colon = src.indexOf(':', idx + key.length() + 1);
  if (colon == -1) return "";
  int start = colon + 1;
  while (start < (int)src.length() && src[start] == ' ') start++;
  if (start >= (int)src.length() || src[start] != '"') return "";
  start++;
  int end = src.indexOf('"', start);
  if (end == -1) return "";
  return src.substring(start, end);
}

static int extractJsonInt(const String& src, const String& key, int fallback = -1) {
  int idx = src.indexOf("\"" + key + "\":");
  if (idx == -1) return fallback;
  int start = idx + key.length() + 3;
  while (start < (int)src.length() && (src[start] == ' ' || src[start] == ':')) start++;
  if (start >= (int)src.length()) return fallback;
  int end = start;
  if (src[end] == '-') end++;
  while (end < (int)src.length() && isdigit(src[end])) end++;
  if (end == start) return fallback;
  return src.substring(start, end).toInt();
}

static float extractJsonFloat(const String& src, const String& key, float fallback = -1.0f) {
  int idx = src.indexOf("\"" + key + "\":");
  if (idx == -1) return fallback;
  int start = idx + key.length() + 3;
  while (start < (int)src.length() && (src[start] == ' ' || src[start] == ':')) start++;
  if (start >= (int)src.length()) return fallback;
  int end = start;
  if (src[end] == '-') end++;
  while (end < (int)src.length() && (isdigit(src[end]) || src[end] == '.')) end++;
  if (end == start) return fallback;
  return src.substring(start, end).toFloat();
}

static bool extractJsonDouble(const String& src, const String& key, double& outVal) {
  int idx = src.indexOf("\"" + key + "\":");
  if (idx == -1) return false;
  int start = idx + key.length() + 3;
  while (start < (int)src.length() && (src[start] == ' ' || src[start] == ':')) start++;
  if (start >= (int)src.length()) return false;
  int end = start;
  if (src[end] == '-') end++;
  bool hasDigit = false;
  while (end < (int)src.length() && (isdigit(src[end]) || src[end] == '.')) {
    if (isdigit(src[end])) hasDigit = true;
    end++;
  }
  if (!hasDigit) return false;
  outVal = strtod(src.substring(start, end).c_str(), nullptr);
  return true;
}

static int extractJsonBool(const String& src, const String& key) {
  int idx = src.indexOf("\"" + key + "\":");
  if (idx == -1) return -1;
  int start = idx + key.length() + 3;
  while (start < (int)src.length() && (src[start] == ' ' || src[start] == ':')) start++;
  if (src.substring(start, start + 4) == "true") return 1;
  if (src.substring(start, start + 5) == "false") return 0;
  return -1;
}

// Envía peticiones HTTPS a Firebase REST API (Soporta ESP32 y Arduino UNO R4 WiFi)
static int sendFirebaseRequest(const String& method, const String& path, const String& payload = "", String* responseOut = nullptr) {
#if defined(ESP32)
  WiFiClientSecure client;
  client.setInsecure();
  HTTPClient https;
  String url = buildUrl(path);

  if (!https.begin(client, url)) return -1;
  https.addHeader("Content-Type", "application/json");

  int code = -1;
  if (method == "POST") {
    code = https.POST(payload);
  } else if (method == "PATCH") {
    code = https.PATCH(payload);
  } else if (method == "PUT") {
    code = https.PUT(payload);
  } else if (method == "GET") {
    code = https.GET();
  }

  if (responseOut && code > 0) {
    *responseOut = https.getString();
  }
  https.end();
  return code;

#elif defined(ARDUINO_UNOR4_WIFI)
  String host = String(nodeConfig.firebaseHost);
  host.trim();
  if (host.startsWith("https://")) host.remove(0, 8);
  else if (host.startsWith("http://")) host.remove(0, 7);
  int slashIdx = host.indexOf('/');
  if (slashIdx != -1) host = host.substring(0, slashIdx);

  String fullPath = path + ".json";
  if (strlen(nodeConfig.firebaseAuth) > 0) {
    fullPath += "?auth=" + String(nodeConfig.firebaseAuth);
  }

  WiFiSSLClient client;
  if (!client.connect(host.c_str(), 443)) {
    return -1;
  }

  client.print(method);
  client.print(" ");
  client.print(fullPath);
  client.println(" HTTP/1.1");
  client.print("Host: ");
  client.println(host);
  client.println("User-Agent: Guiak-Node/3.5");
  client.println("Connection: close");
  client.println("Content-Type: application/json");
  if (payload.length() > 0) {
    client.print("Content-Length: ");
    client.println(payload.length());
    client.println();
    client.print(payload);
  } else {
    client.println();
  }

  unsigned long start = millis();
  while (!client.available() && (millis() - start < 3000)) {
    if (!client.connected()) break;
    delay(10);
  }

  int statusCode = -1;
  String statusLine = client.readStringUntil('\n');
  if (statusLine.startsWith("HTTP/1.")) {
    int firstSpace = statusLine.indexOf(' ');
    if (firstSpace != -1) {
      statusCode = statusLine.substring(firstSpace + 1, firstSpace + 4).toInt();
    }
  }

  while (client.connected() || client.available()) {
    String line = client.readStringUntil('\n');
    if (line == "\r" || line.length() == 0) {
      break;
    }
  }

  if (responseOut) {
    *responseOut = "";
    unsigned long readStart = millis();
    while ((client.connected() || client.available()) && (millis() - readStart < 2000)) {
      while (client.available()) {
        *responseOut += (char)client.read();
      }
    }
  }

  client.stop();
  return statusCode;

#else
  (void)method; (void)path; (void)payload; (void)responseOut;
  return -1;
#endif
}

void firebasePauseAutoLoop(unsigned long durationMs) {
  firebasePauseUntilMs = millis() + durationMs;
}

void firebaseInit() {
  effectiveNodeKey = sanitizeFirebaseKey(String(nodeConfig.roomCode));
  bootstrapCompleted = false;
  collisionFallbackActive = false;
  lastBootstrapAttempt = 0;
  uint32_t jitter = getDeviceJitterMs();
  lastSyncCheck = jitter;
  lastCommandCheck = jitter / 2;
  addLog("FIREBASE", "Cliente Firebase inicializado: " + String(nodeConfig.firebaseHost) +
                     " | Nodo: " + effectiveNodeKey + " (" + getUniqueDeviceId() + ")");
}

int firebaseBootstrapNode(bool force) {
  if (!nodeConfig.firebaseEnabled || WiFi.status() != WL_CONNECTED) return -1;
  if (bootstrapCompleted && !force) return 200;

  String baseKey = sanitizeFirebaseKey(String(nodeConfig.roomCode));
  String myDevId = getUniqueDeviceId();
  effectiveNodeKey = baseKey;
  collisionFallbackActive = false;

  // 1. Comprobar/crear cabecera compartida del centro (aditivo, nunca borra otros nodos)
  String schoolMode;
  int modeCode = sendFirebaseRequest("GET", "/school/mode", "", &schoolMode);
  if (modeCode != 200) {
    addLog("FIREBASE", "Auto-bootstrap fallido al consultar /school/mode (HTTP " + String(modeCode) + ")", LOG_WARN);
    return modeCode;
  }
  schoolMode.trim();
  if (schoolMode == "null" || schoolMode.length() < 4) {
    sendFirebaseRequest("PATCH", "/school/mode", "{\"lockdown\":false,\"evacuation\":false}");
    sendFirebaseRequest("PATCH", "/school/info",
                        "{\"ecosystem\":\"Guiak\",\"fwVersion\":\"" + String(FW_VERSION) + "\"}");
    addLog("FIREBASE", "Estructura global /school inicializada automáticamente");
  }

  // 2. Comprobar si /nodes/{roomCode}/config ya existe y a qué placa física pertenece
  String existingCfg;
  int cfgCode = sendFirebaseRequest("GET", "/nodes/" + baseKey + "/config", "", &existingCfg);
  if (cfgCode != 200) {
    return cfgCode;
  }
  existingCfg.trim();

  bool nodeExists = (existingCfg != "null" && existingCfg.length() > 4);
  if (nodeExists) {
    String ownerDevId = extractJsonStr(existingCfg, "deviceId");
    if (ownerDevId.length() > 0 && ownerDevId != myDevId) {
      // ¡OTRO ARDUINO YA USA ESTE roomCode! Aislamiento automático para no pelearse
      effectiveNodeKey = baseKey + "_" + getShortMacSuffix();
      collisionFallbackActive = true;
      addLog("FIREBASE",
             "COLISION EVITADA: /nodes/" + baseKey + " pertenece a " + ownerDevId +
             ". Esta placa (" + myDevId + ") usara /nodes/" + effectiveNodeKey,
             LOG_WARN);
      // Revisar si nuestro nodo aislado ya existe
      existingCfg = "";
      int fbCode = sendFirebaseRequest("GET", "/nodes/" + effectiveNodeKey + "/config", "", &existingCfg);
      existingCfg.trim();
      nodeExists = (fbCode == 200 && existingCfg != "null" && existingCfg.length() > 4);
    }
  }

  // 3. Crear/reclamar nodo de esta placa sin tocar jamás otros nodos
  String cfgPayload = "{";
  cfgPayload += "\"deviceId\":\"" + myDevId + "\",";
  cfgPayload += "\"roomCode\":\"" + jsonEscape(String(nodeConfig.roomCode)) + "\",";
  cfgPayload += "\"roomName\":\"" + jsonEscape(String(nodeConfig.roomName)) + "\",";
  cfgPayload += "\"floor\":" + String(nodeConfig.floor) + ",";
  cfgPayload += "\"building\":\"" + jsonEscape(String(nodeConfig.building)) + "\",";
  cfgPayload += "\"roomType\":" + String(nodeConfig.roomType) + ",";
  cfgPayload += "\"volume\":" + String(nodeConfig.volume) + ",";
  cfgPayload += "\"presenceMaxMeters\":" + String(nodeConfig.presenceMaxMeters, 1) + ",";
  cfgPayload += "\"presenceConfirmSec\":" + String(nodeConfig.presenceConfirmSec) + ",";
  cfgPayload += "\"presenceExitSec\":" + String(nodeConfig.presenceExitSec) + ",";
  cfgPayload += "\"pathLossN\":" + String(nodeConfig.pathLossExponent, 1) + ",";
  cfgPayload += "\"autoScan\":" + String(nodeConfig.autoProximityScan ? "true" : "false") + ",";
  cfgPayload += "\"hasBraille\":" + String(nodeConfig.hasBraille ? "true" : "false") + ",";
  cfgPayload += "\"hasCoords\":" + String(nodeConfig.hasCoordinates ? "true" : "false");
  if (nodeConfig.hasCoordinates) {
    cfgPayload += ",\"lat\":" + String(nodeConfig.latitude, 7);
    cfgPayload += ",\"lng\":" + String(nodeConfig.longitude, 7);
  }
  cfgPayload += "}";

  int writeCode = 200;
  if (!nodeExists) {
    writeCode = sendFirebaseRequest("PATCH", "/nodes/" + effectiveNodeKey + "/config", cfgPayload);
    sendFirebaseRequest("PUT", "/nodes/" + effectiveNodeKey + "/command", "\"idle\"");
    addLog("FIREBASE", "Nodo /nodes/" + effectiveNodeKey + " creado automáticamente (HTTP " + String(writeCode) + ")");
  } else {
    // Asegurar deviceId y coordenadas locales si se acaban de configurar por USB
    String claimPayload = "{\"deviceId\":\"" + myDevId + "\"";
    if (nodeConfig.hasCoordinates) {
      claimPayload += ",\"hasCoords\":true,\"lat\":" + String(nodeConfig.latitude, 7) +
                      ",\"lng\":" + String(nodeConfig.longitude, 7);
    }
    claimPayload += "}";
    writeCode = sendFirebaseRequest("PATCH", "/nodes/" + effectiveNodeKey + "/config", claimPayload);
  }

  if (writeCode == 200) {
    bootstrapCompleted = true;
    firebaseUpdateStatus();
  }
  return writeCode;
}

void firebasePushLog(const String& tag, const String& message, uint8_t level) {
  if (!nodeConfig.firebaseEnabled) return;

  if (WiFi.status() != WL_CONNECTED) {
    enqueueOfflineLog(tag, message, level);
    return;
  }

  const char* lvlStr = "INFO";
  if (level == LOG_DEBUG) lvlStr = "DEBUG";
  else if (level == LOG_WARN)  lvlStr = "WARN";
  else if (level == LOG_ERROR) lvlStr = "ERROR";

  String nodeKey = firebaseGetEffectiveNodeKey();
  String payload = "{";
  payload += "\"node\":\"" + nodeKey + "\",";
  payload += "\"deviceId\":\"" + getUniqueDeviceId() + "\",";
  payload += "\"tag\":\"" + jsonEscape(tag) + "\",";
  payload += "\"msg\":\"" + jsonEscape(message) + "\",";
  payload += "\"lvl\":\"" + String(lvlStr) + "\",";
  payload += "\"bat\":" + String(batteryPercent) + ",";
  payload += "\"uptime\":" + String(millis() / 1000);
  payload += "}";

  sendFirebaseRequest("POST", "/nodes/" + nodeKey + "/logs", payload);
}

void firebaseRecordStudentPresence(const String& studentId,
                                   const String& method,
                                   int rssi,
                                   float distanceMeters,
                                   bool inClass) {
  if (!nodeConfig.firebaseEnabled) return;

  String cleanId = studentId;
  cleanId.trim();
  cleanId.replace(" ", "_");
  cleanId.replace("/", "_");
  cleanId.replace(".", "_");
  if (cleanId.length() == 0) return;

  if (cleanId == lastPresenceStudent && (millis() - lastPresenceTime < PRESENCE_COOLDOWN_MS)) {
    return;
  }
  lastPresenceStudent = cleanId;
  lastPresenceTime = millis();

  unsigned long timestamp = getCurrentEpochSec();

  addLog("PRESENCIA",
         "Alumna detectada [" + method + "]: " + cleanId +
         " en " + String(nodeConfig.roomCode) +
         " (~" + String(distanceMeters, 1) + " m, RSSI " + String(rssi) + ")",
         LOG_INFO);

  if (WiFi.status() != WL_CONNECTED) {
    enqueueOfflineLog("PRESENCE",
                      cleanId + "|" + method + "|" + String(nodeConfig.roomCode) + "|" + String(distanceMeters, 1) + "m",
                      LOG_INFO);
    return;
  }

  String nodeKey = firebaseGetEffectiveNodeKey();
  String myDevId = getUniqueDeviceId();

  // 1. Registro por aula sin colisiones: /students/{cleanId}/sightings/{nodeKey}.json
  //    Si 2 Arduinos ven al mismo alumno a la vez, cada uno escribe en su propia clave.
  String sightingPayload = "{";
  sightingPayload += "\"deviceId\":\"" + myDevId + "\",";
  sightingPayload += "\"nodeKey\":\"" + nodeKey + "\",";
  sightingPayload += "\"roomCode\":\"" + jsonEscape(String(nodeConfig.roomCode)) + "\",";
  sightingPayload += "\"roomName\":\"" + jsonEscape(String(nodeConfig.roomName)) + "\",";
  sightingPayload += "\"floor\":" + String(nodeConfig.floor) + ",";
  sightingPayload += "\"building\":\"" + jsonEscape(String(nodeConfig.building)) + "\",";
  sightingPayload += "\"inClass\":" + String(inClass ? "true" : "false") + ",";
  sightingPayload += "\"distanceMeters\":" + String(distanceMeters, 1) + ",";
  sightingPayload += "\"timestamp\":" + String(timestamp) + ",";
  sightingPayload += "\"method\":\"" + method + "\",";
  sightingPayload += "\"rssi\":" + String(rssi);
  sightingPayload += "}";
  sendFirebaseRequest("PATCH", "/students/" + cleanId + "/sightings/" + nodeKey, sightingPayload);

  // 2. Actualizar ficha global de última detección: /students/{cleanId}/lastSeen.json
  String studentPath = "/students/" + cleanId + "/lastSeen";
  String studentPayload = "{";
  studentPayload += "\"studentId\":\"" + cleanId + "\",";
  studentPayload += "\"deviceId\":\"" + myDevId + "\",";
  studentPayload += "\"nodeKey\":\"" + nodeKey + "\",";
  studentPayload += "\"roomCode\":\"" + jsonEscape(String(nodeConfig.roomCode)) + "\",";
  studentPayload += "\"roomName\":\"" + jsonEscape(String(nodeConfig.roomName)) + "\",";
  studentPayload += "\"floor\":" + String(nodeConfig.floor) + ",";
  studentPayload += "\"building\":\"" + jsonEscape(String(nodeConfig.building)) + "\",";
  studentPayload += "\"inClass\":" + String(inClass ? "true" : "false") + ",";
  studentPayload += "\"distanceMeters\":" + String(distanceMeters, 1) + ",";
  studentPayload += "\"timestamp\":" + String(timestamp) + ",";
  studentPayload += "\"method\":\"" + method + "\",";
  studentPayload += "\"rssi\":" + String(rssi);
  studentPayload += "}";
  sendFirebaseRequest("PATCH", studentPath, studentPayload);

  // 3. Actualizar registro local del aula: /nodes/{nodeKey}/presence/{cleanId}.json
  String roomPath = "/nodes/" + nodeKey + "/presence/" + cleanId;
  String roomPayload = "{";
  roomPayload += "\"studentId\":\"" + cleanId + "\",";
  roomPayload += "\"inClass\":" + String(inClass ? "true" : "false") + ",";
  roomPayload += "\"distanceMeters\":" + String(distanceMeters, 1) + ",";
  roomPayload += "\"timestamp\":" + String(timestamp) + ",";
  roomPayload += "\"method\":\"" + method + "\",";
  roomPayload += "\"rssi\":" + String(rssi);
  roomPayload += "}";
  sendFirebaseRequest("PATCH", roomPath, roomPayload);

  // 3. Registrar el evento en el histórico del aula
  firebasePushLog("PRESENCIA",
                  cleanId + " en clase (" + method + ", ~" + String(distanceMeters, 1) + " m)",
                  LOG_INFO);
}

void firebaseRecordStudentExit(const String& studentId, const String& method) {
  if (!nodeConfig.firebaseEnabled) return;

  String cleanId = studentId;
  cleanId.trim();
  cleanId.replace(" ", "_");
  cleanId.replace("/", "_");
  cleanId.replace(".", "_");
  if (cleanId.length() == 0) return;

  unsigned long timestamp = getCurrentEpochSec();

  if (WiFi.status() != WL_CONNECTED) {
    enqueueOfflineLog("EXIT", cleanId + "|" + method + "|" + String(nodeConfig.roomCode), LOG_INFO);
    return;
  }

  String nodeKey = firebaseGetEffectiveNodeKey();
  String roomPath = "/nodes/" + nodeKey + "/presence/" + cleanId;
  String roomPayload = "{";
  roomPayload += "\"inClass\":false,";
  roomPayload += "\"leftAt\":" + String(timestamp);
  roomPayload += "}";
  sendFirebaseRequest("PATCH", roomPath, roomPayload);
  sendFirebaseRequest("PATCH", "/students/" + cleanId + "/sightings/" + nodeKey, roomPayload);

  firebasePushLog("SALIDA", cleanId + " salio del aula " + nodeKey, LOG_INFO);
}

void firebasePushAssistanceAlert(const String& source) {
  if (!nodeConfig.firebaseEnabled) return;

  unsigned long timestamp = getCurrentEpochSec();
  addLog("SOS", "SOLICITUD DE ASISTENCIA en " + String(nodeConfig.roomName) + " (" + source + ")", LOG_WARN);

  if (WiFi.status() != WL_CONNECTED) {
    enqueueOfflineLog("SOS", "Asistencia solicitada via " + source, LOG_WARN);
    return;
  }

  String nodeKey = firebaseGetEffectiveNodeKey();
  String alertPath = "/alerts/" + nodeKey;
  String payload = "{";
  payload += "\"active\":true,";
  payload += "\"deviceId\":\"" + getUniqueDeviceId() + "\",";
  payload += "\"nodeKey\":\"" + nodeKey + "\",";
  payload += "\"roomCode\":\"" + jsonEscape(String(nodeConfig.roomCode)) + "\",";
  payload += "\"roomName\":\"" + jsonEscape(String(nodeConfig.roomName)) + "\",";
  payload += "\"floor\":" + String(nodeConfig.floor) + ",";
  payload += "\"source\":\"" + jsonEscape(source) + "\",";
  payload += "\"timestamp\":" + String(timestamp);
  payload += "}";

  sendFirebaseRequest("PATCH", alertPath, payload);
  firebasePushLog("SOS", "Asistencia solicitada (" + source + ")", LOG_WARN);
}

void firebaseFlushOfflineQueue() {
  if (queueCount == 0 || WiFi.status() != WL_CONNECTED) return;

  addLog("FIREBASE", "Volcando " + String(queueCount) + " eventos acumulados offline...", LOG_INFO);

  while (queueCount > 0) {
    QueuedEvent ev = offlineQueue[queueTail];
    queueTail = (queueTail + 1) % OFFLINE_QUEUE_SIZE;
    queueCount--;

    firebasePushLog(String(ev.tag) + "_OFFLINE", String(ev.msg), ev.level);
    delay(50);
  }
}

void firebaseUpdateStatus() {
  if (!nodeConfig.firebaseEnabled || WiFi.status() != WL_CONNECTED) return;

  ComponentReport rep = getLastComponentReport();

  String nodeKey = firebaseGetEffectiveNodeKey();
  String payload = "{";
  payload += "\"online\":true,";
  payload += "\"deviceId\":\"" + getUniqueDeviceId() + "\",";
  payload += "\"nodeKey\":\"" + nodeKey + "\",";
  payload += "\"collisionFallback\":" + String(collisionFallbackActive ? "true" : "false") + ",";
  payload += "\"fwVersion\":\"" + String(FW_VERSION) + "\",";
  payload += "\"roomCode\":\"" + jsonEscape(String(nodeConfig.roomCode)) + "\",";
  payload += "\"roomName\":\"" + jsonEscape(String(nodeConfig.roomName)) + "\",";
  payload += "\"roomType\":" + String(nodeConfig.roomType) + ",";
  payload += "\"floor\":" + String(nodeConfig.floor) + ",";
  payload += "\"battery\":" + String(batteryPercent) + ",";
  payload += "\"mv\":" + String(batteryMillivolts) + ",";
  payload += "\"rssi\":" + String(WiFi.RSSI()) + ",";
  payload += "\"studentsInClass\":" + String(proximityGetInClassCount()) + ",";
  payload += "\"presenceMaxMeters\":" + String(nodeConfig.presenceMaxMeters, 1) + ",";
  payload += "\"autoScan\":" + String(nodeConfig.autoProximityScan ? "true" : "false") + ",";
  payload += "\"guidanceActive\":" + String(isGuidanceBeaconActive() ? "true" : "false") + ",";
  payload += "\"lockdown\":" + String(lockdownMode ? "true" : "false") + ",";
  payload += "\"evacuation\":" + String(evacuationMode ? "true" : "false") + ",";
  payload += "\"componentsOk\":" + String(rep.allCriticalOk ? "true" : "false") + ",";
  payload += "\"rfidOk\":" + String(rep.rfidOk ? "true" : "false") + ",";
  payload += "\"hasCoords\":" + String(nodeConfig.hasCoordinates ? "true" : "false") + ",";
  if (nodeConfig.hasCoordinates) {
    payload += "\"lat\":" + String(nodeConfig.latitude, 7) + ",";
    payload += "\"lng\":" + String(nodeConfig.longitude, 7) + ",";
  }
  payload += "\"uptime\":" + String(millis() / 1000);
  payload += "}";

  int code = sendFirebaseRequest("PATCH", "/nodes/" + nodeKey + "/status", payload);
  addLog("FIREBASE", "Heartbeat /nodes/" + nodeKey + " HTTP " + String(code), code == 200 ? LOG_INFO : LOG_WARN);
}

void firebaseSyncConfig() {
  if (!nodeConfig.firebaseEnabled || WiFi.status() != WL_CONNECTED) return;

  bool changed = false;
  bool infoChanged = false;

  String nodeKey = firebaseGetEffectiveNodeKey();
  String json;
  int code = sendFirebaseRequest("GET", "/nodes/" + nodeKey + "/config", "", &json);
  if (code == 200 && json.length() > 5 && json != "null") {
    String newName   = extractJsonStr(json, "roomName");
    String newBld    = extractJsonStr(json, "building");
    String newHint   = extractJsonStr(json, "doorHint");
    String newNote   = extractJsonStr(json, "accessNote");
    String newPrefix = extractJsonStr(json, "studentPrefix");
    String newTags   = extractJsonStr(json, "trackedTags");

    int newFloor    = extractJsonInt(json, "floor", -1);
    int newVol      = extractJsonInt(json, "volume", -1);
    int newRoomType = extractJsonInt(json, "roomType", -1);
    int newConfSec  = extractJsonInt(json, "presenceConfirmSec", -1);
    int newExitSec  = extractJsonInt(json, "presenceExitSec", -1);

    float newMaxM   = extractJsonFloat(json, "presenceMaxMeters", -1.0f);
    float newPathN  = extractJsonFloat(json, "pathLossN", -1.0f);

    int bBraille    = extractJsonBool(json, "hasBraille");
    int bAutoScan   = extractJsonBool(json, "autoScan");
    int bAnnEntry   = extractJsonBool(json, "announceEntry");

    if (newName.length() > 0 && String(nodeConfig.roomName) != newName) {
      newName.toCharArray(nodeConfig.roomName, sizeof(nodeConfig.roomName));
      changed = true; infoChanged = true;
    }
    if (newBld.length() > 0 && String(nodeConfig.building) != newBld) {
      newBld.toCharArray(nodeConfig.building, sizeof(nodeConfig.building));
      changed = true;
    }
    if (newHint.length() > 0 && String(nodeConfig.doorHint) != newHint) {
      newHint.toCharArray(nodeConfig.doorHint, sizeof(nodeConfig.doorHint));
      changed = true; infoChanged = true;
    }
    if (newNote.length() > 0 && String(nodeConfig.accessNote) != newNote) {
      newNote.toCharArray(nodeConfig.accessNote, sizeof(nodeConfig.accessNote));
      changed = true; infoChanged = true;
    }
    if (newPrefix.length() > 0 && String(nodeConfig.studentNamePrefix) != newPrefix) {
      newPrefix.toCharArray(nodeConfig.studentNamePrefix, sizeof(nodeConfig.studentNamePrefix));
      changed = true;
    }
    if (newTags.length() > 0 && String(nodeConfig.trackedTags) != newTags) {
      newTags.toCharArray(nodeConfig.trackedTags, sizeof(nodeConfig.trackedTags));
      changed = true;
    }
    if (newFloor >= 0 && nodeConfig.floor != (uint16_t)newFloor) {
      nodeConfig.floor = (uint16_t)newFloor;
      changed = true; infoChanged = true;
    }
    if (newVol >= 0 && newVol <= 100 && nodeConfig.volume != (uint8_t)newVol) {
      nodeConfig.volume = (uint8_t)newVol;
      changed = true;
    }
    if (newRoomType >= 0 && newRoomType <= ROOM_TYPE_EXIT && nodeConfig.roomType != (uint8_t)newRoomType) {
      nodeConfig.roomType = (uint8_t)newRoomType;
      changed = true; infoChanged = true;
    }
    if (newConfSec >= 0 && newConfSec <= 30 && nodeConfig.presenceConfirmSec != (uint8_t)newConfSec) {
      nodeConfig.presenceConfirmSec = (uint8_t)newConfSec;
      changed = true;
    }
    if (newExitSec >= 10 && newExitSec <= 600 && nodeConfig.presenceExitSec != (uint16_t)newExitSec) {
      nodeConfig.presenceExitSec = (uint16_t)newExitSec;
      changed = true;
    }
    if (newMaxM >= 2.0f && newMaxM <= 30.0f && fabsf(nodeConfig.presenceMaxMeters - newMaxM) > 0.05f) {
      nodeConfig.presenceMaxMeters = newMaxM;
      changed = true; infoChanged = true;
    }
    if (newPathN >= 1.5f && newPathN <= 4.5f && fabsf(nodeConfig.pathLossExponent - newPathN) > 0.05f) {
      nodeConfig.pathLossExponent = newPathN;
      changed = true;
    }
    if (bBraille != -1 && nodeConfig.hasBraille != (bBraille == 1)) {
      nodeConfig.hasBraille = (bBraille == 1);
      changed = true;
    }
    if (bAutoScan != -1 && nodeConfig.autoProximityScan != (bAutoScan == 1)) {
      nodeConfig.autoProximityScan = (bAutoScan == 1);
      changed = true;
    }
    if (bAnnEntry != -1 && nodeConfig.announceEntrySound != (bAnnEntry == 1)) {
      nodeConfig.announceEntrySound = (bAnnEntry == 1);
      changed = true;
    }

    double remoteLat = 0.0, remoteLng = 0.0;
    if (extractJsonDouble(json, "lat", remoteLat) && extractJsonDouble(json, "lng", remoteLng)) {
      if (remoteLat >= -90.0 && remoteLat <= 90.0 && remoteLng >= -180.0 && remoteLng <= 180.0 &&
          (fabs(remoteLat) > 0.0001 || fabs(remoteLng) > 0.0001)) {
        if (!nodeConfig.hasCoordinates ||
            fabs(nodeConfig.latitude - remoteLat) > 0.000001 ||
            fabs(nodeConfig.longitude - remoteLng) > 0.000001) {
          nodeConfig.latitude = remoteLat;
          nodeConfig.longitude = remoteLng;
          nodeConfig.hasCoordinates = true;
          changed = true;
          infoChanged = true;
        }
      }
    }
  }

  // Sincronización opcional de lista global de pulseras/llaveros BLE del centro: /config/trackedTags
  String globalTags;
  int globalCode = sendFirebaseRequest("GET", "/config/trackedTags", "", &globalTags);
  if (globalCode == 200) {
    globalTags.trim();
    globalTags.replace("\"", "");
    if (globalTags.length() > 3 && globalTags != "null" && String(nodeConfig.trackedTags) != globalTags) {
      globalTags.toCharArray(nodeConfig.trackedTags, sizeof(nodeConfig.trackedTags));
      changed = true;
    }
  }

  if (changed) {
    dbSaveConfig();
    if (infoChanged) {
      bleRefreshInfoCharacteristic();
    }
    addLog("FIREBASE", "Configuracion remota de accesibilidad/proximidad aplicada", LOG_INFO);
    firebasePushLog("CONFIG", "Nodo adaptado a nueva configuracion remota");
  }
}

void firebaseCheckCommands() {
  if (!nodeConfig.firebaseEnabled || WiFi.status() != WL_CONNECTED) return;

  // 1. Modo global del centro (solo lectura: todos los Arduinos lo leen sin pisarse)
  String modeJson;
  int modeCode = sendFirebaseRequest("GET", "/school/mode", "", &modeJson);
  if (modeCode == 200 && modeJson.length() > 4 && modeJson != "null") {
    int gLock = extractJsonBool(modeJson, "lockdown");
    int gEvac = extractJsonBool(modeJson, "evacuation");
    if (gLock != -1 && lockdownMode != (gLock == 1)) {
      lockdownMode = (gLock == 1);
      addLog("SEGURIDAD", lockdownMode ? "Lockdown global ACTIVADO" : "Lockdown global DESACTIVADO", LOG_WARN);
      if (lockdownMode) playWarningChime(); else playSuccessChime();
    }
    if (gEvac != -1 && evacuationMode != (gEvac == 1)) {
      evacuationMode = (gEvac == 1);
      addLog("EVACUACION", evacuationMode ? "Evacuación global ACTIVADA" : "Evacuación global DESACTIVADA", LOG_WARN);
      if (!evacuationMode) playSuccessChime();
    }
  }

  // 2. Comandos exclusivos de esta puerta (/nodes/{nodeKey}/command)
  String nodeKey = firebaseGetEffectiveNodeKey();
  String cmd;
  int code = sendFirebaseRequest("GET", "/nodes/" + nodeKey + "/command", "", &cmd);
  if (code == 200) {
    cmd.trim();
    cmd.replace("\"", "");

    if (cmd.length() > 0 && cmd != "null" && cmd != "idle") {
      addLog("COMANDO", "Orden remota recibida: " + cmd, LOG_WARN);

      if (cmd == "trigger_sound" || cmd == "sound") {
        playAcousticBeacon();
        firebasePushLog("COMANDO", "Baliza acustica ejecutada por orden remota");
      } else if (cmd == "guide_start") {
        startGuidanceBeacon(20);
        firebasePushLog("COMANDO", "Farol acustico de guia continua iniciado (20s)");
      } else if (cmd == "guide_stop") {
        stopGuidanceBeacon();
        firebasePushLog("COMANDO", "Farol acustico detenido");
      } else if (cmd == "evac_on") {
        evacuationMode = true;
        firebasePushLog("EVACUACION", "Modo evacuacion accesible ACTIVADO", LOG_WARN);
      } else if (cmd == "evac_off") {
        evacuationMode = false;
        playSuccessChime();
        firebasePushLog("EVACUACION", "Modo evacuacion DESACTIVADO", LOG_INFO);
      } else if (cmd == "lockdown_on") {
        lockdownMode = true;
        playWarningChime();
        firebasePushLog("SEGURIDAD", "Bloqueo de emergencia (Lockdown) ACTIVADO", LOG_WARN);
      } else if (cmd == "lockdown_off") {
        lockdownMode = false;
        playSuccessChime();
        firebasePushLog("SEGURIDAD", "Bloqueo de emergencia DESACTIVADO", LOG_INFO);
      } else if (cmd == "test_alarm" || cmd == "test_component_alarm") {
        firebasePushLog("TEST", "Disparando prueba remota de alarma de componentes (5s)");
        playOminousAlarm(5000);
      } else if (cmd == "selftest") {
        ComponentReport rep = runComponentSelfTest();
        firebasePushLog("TEST", "Self-test manual: " + String(rep.allCriticalOk ? "OK" : rep.missingSummary));
        if (!rep.allCriticalOk) {
          triggerComponentFailureAlarm(rep);
        }
      } else if (cmd == "reboot") {
        firebasePushLog("SISTEMA", "Reinicio remoto solicitado");
        delay(500);
#if defined(ESP32)
        ESP.restart();
#elif defined(ARDUINO_UNOR4_WIFI)
        NVIC_SystemReset();
#endif
      }

      sendFirebaseRequest("PUT", "/nodes/" + nodeKey + "/command", "\"idle\"");
    }
  }
}

void firebaseLoop() {
  if (!isWifiActive || WiFi.status() != WL_CONNECTED || !nodeConfig.firebaseEnabled) {
    return;
  }

  // No bloquear el puerto serie USB mientras el configurador Web Serial envía varios comandos seguidos
  if (firebasePauseUntilMs != 0 && (long)(firebasePauseUntilMs - millis()) > 0) {
    return;
  }

  // 0. Auto-bootstrap inicial (crea este nodo y /school si faltan, sin pisar otros Arduinos)
  if (!bootstrapCompleted) {
    if (lastBootstrapAttempt == 0 || millis() - lastBootstrapAttempt > BOOTSTRAP_RETRY_MS) {
      lastBootstrapAttempt = millis();
      firebaseBootstrapNode(false);
    }
    return;
  }

  // 1. Volcar eventos pendientes offline
  if (queueCount > 0) {
    firebaseFlushOfflineQueue();
  }

  // 2. Comprobar órdenes remotas cada 5s
  if (millis() - lastCommandCheck > COMMAND_INTERVAL_MS) {
    lastCommandCheck = millis();
    firebaseCheckCommands();
  }

  // 3. Comprobar actualización de configuración y estado cada 30s
  if (millis() - lastSyncCheck > SYNC_INTERVAL_MS) {
    lastSyncCheck = millis();
    firebaseSyncConfig();
    firebaseUpdateStatus();
  }
}
