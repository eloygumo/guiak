#include "database.h"
#include <string.h>

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#ifndef SECRET_CONFIG_REV
#define SECRET_CONFIG_REV 0
#endif
#ifndef SECRET_WIFI_SSID
#define SECRET_WIFI_SSID "Guiak-WiFi"
#endif
#ifndef SECRET_WIFI_PASSWORD
#define SECRET_WIFI_PASSWORD ""
#endif
#ifndef SECRET_WIFI_SCHEDULE_ENABLED
#define SECRET_WIFI_SCHEDULE_ENABLED true
#endif
#ifndef SECRET_FIREBASE_HOST
#define SECRET_FIREBASE_HOST "https://guiak-default-rtdb.firebaseio.com"
#endif
#ifndef SECRET_FIREBASE_AUTH
#define SECRET_FIREBASE_AUTH ""
#endif

#if defined(ESP32)
#include <Preferences.h>
static Preferences prefs;
#define NVS_NAMESPACE "guiak_node"
#elif defined(ARDUINO_UNOR4_WIFI)
#include <EEPROM.h>
#define USE_EEPROM_STORAGE 1
#elif __has_include(<EEPROM.h>)
#include <EEPROM.h>
#define USE_EEPROM_STORAGE 1
#endif

static uint32_t cachedAccessCount = 0;

static void setSafeStr(char* dst, size_t dstSize, const char* src) {
  if (!dst || dstSize == 0) return;
  strncpy(dst, src ? src : "", dstSize - 1);
  dst[dstSize - 1] = '\0';
}

static void populateDefaultConfig() {
  memset(&nodeConfig, 0, sizeof(NodeConfig));

  setSafeStr(nodeConfig.roomName, sizeof(nodeConfig.roomName), "Aula 104 - Informatica");
  setSafeStr(nodeConfig.roomCode, sizeof(nodeConfig.roomCode), "104");
  nodeConfig.floor = 1;
  setSafeStr(nodeConfig.building, sizeof(nodeConfig.building), "Edificio Principal");
  setSafeStr(nodeConfig.beaconUUID, sizeof(nodeConfig.beaconUUID), DEFAULT_BEACON_UUID);
  nodeConfig.major = 1;
  nodeConfig.minor = 104;
  nodeConfig.measuredPower = BEACON_MEASURED_POWER;
  nodeConfig.volume = 80;
  nodeConfig.advIntervalMs = DEFAULT_ADV_INTERVAL_MS;
  setSafeStr(nodeConfig.wifiSSID, sizeof(nodeConfig.wifiSSID), SECRET_WIFI_SSID);
  setSafeStr(nodeConfig.wifiPassword, sizeof(nodeConfig.wifiPassword), SECRET_WIFI_PASSWORD);
  nodeConfig.configTimeoutSec = 300;
  nodeConfig.wifiStartHour = 6;
  nodeConfig.wifiStartMin  = 30;
  nodeConfig.wifiEndHour   = 20;
  nodeConfig.wifiEndMin    = 30;
  nodeConfig.wifiScheduleEnabled = SECRET_WIFI_SCHEDULE_ENABLED;
  setSafeStr(nodeConfig.firebaseHost, sizeof(nodeConfig.firebaseHost), SECRET_FIREBASE_HOST);
  setSafeStr(nodeConfig.firebaseAuth, sizeof(nodeConfig.firebaseAuth), SECRET_FIREBASE_AUTH);
  nodeConfig.firebaseEnabled = true;
  nodeConfig.hasBuzzer = true;
  nodeConfig.hasSpeaker = true;

  // Accesibilidad y proximidad automática manos libres
  nodeConfig.roomType = ROOM_TYPE_CLASSROOM;
  setSafeStr(nodeConfig.doorHint, sizeof(nodeConfig.doorHint), "Puerta de acceso al aula");
  setSafeStr(nodeConfig.accessNote, sizeof(nodeConfig.accessNote), "Sin obstaculos");
  nodeConfig.hasBraille = false;
  nodeConfig.presenceMaxMeters = DEFAULT_PRESENCE_MAX_METERS;
  nodeConfig.presenceConfirmSec = DEFAULT_PRESENCE_CONFIRM_SEC;
  nodeConfig.presenceExitSec = DEFAULT_PRESENCE_EXIT_SEC;
  nodeConfig.pathLossExponent = DEFAULT_PATH_LOSS_EXPONENT;
  nodeConfig.autoProximityScan = true;
  nodeConfig.announceEntrySound = false; // Silencioso al entrar para no interrumpir clase
  setSafeStr(nodeConfig.studentNamePrefix, sizeof(nodeConfig.studentNamePrefix), DEFAULT_STUDENT_PREFIX);
  setSafeStr(nodeConfig.trackedTags, sizeof(nodeConfig.trackedTags), "");
  nodeConfig.latitude = 0.0;
  nodeConfig.longitude = 0.0;
  nodeConfig.hasCoordinates = false;
}

#if defined(USE_EEPROM_STORAGE)
#define GUIAK_EEPROM_MAGIC   0x4755494BUL // "GUIK"
#define GUIAK_EEPROM_VERSION (38 + SECRET_CONFIG_REV)

struct EepromRecord {
  uint32_t   magic;
  uint16_t   version;
  uint16_t   reserved;
  uint32_t   accessCount;
  NodeConfig config;
  uint32_t   checksum;
};

static uint32_t computeChecksum(const NodeConfig& cfg, uint32_t accesses) {
  const uint8_t* data = reinterpret_cast<const uint8_t*>(&cfg);
  uint32_t hash = 2166136261UL;
  for (size_t i = 0; i < sizeof(NodeConfig); i++) {
    hash ^= data[i];
    hash *= 16777619UL;
  }
  hash ^= accesses;
  hash *= 16777619UL;
  return hash;
}
#endif

void dbInit() {
#if defined(ESP32)
  prefs.begin(NVS_NAMESPACE, false);
  if (!prefs.isKey("initialized")) {
    dbResetDefaults();
  } else {
    dbLoadConfig();
  }
#elif defined(USE_EEPROM_STORAGE)
  EepromRecord rec;
  EEPROM.get(0, rec);
  if (rec.magic == GUIAK_EEPROM_MAGIC &&
      rec.version == GUIAK_EEPROM_VERSION &&
      rec.checksum == computeChecksum(rec.config, rec.accessCount)) {
    nodeConfig = rec.config;
    cachedAccessCount = rec.accessCount;
  } else {
    dbResetDefaults();
  }
#else
  populateDefaultConfig();
#endif
}

void dbResetDefaults() {
  populateDefaultConfig();
  cachedAccessCount = 0;

#if defined(ESP32)
  prefs.clear();
  dbSaveConfig();
  prefs.putBool("initialized", true);
#elif defined(USE_EEPROM_STORAGE)
  dbSaveConfig();
#endif
}

void dbLoadConfig() {
#if defined(ESP32)
  populateDefaultConfig();
  prefs.getString("roomName", nodeConfig.roomName, sizeof(nodeConfig.roomName));
  prefs.getString("roomCode", nodeConfig.roomCode, sizeof(nodeConfig.roomCode));
  nodeConfig.floor = prefs.getUShort("floor", 1);
  prefs.getString("building", nodeConfig.building, sizeof(nodeConfig.building));
  prefs.getString("beaconUUID", nodeConfig.beaconUUID, sizeof(nodeConfig.beaconUUID));
  nodeConfig.major = prefs.getUShort("major", 1);
  nodeConfig.minor = prefs.getUShort("minor", 104);
  nodeConfig.measuredPower = (int8_t)prefs.getChar("measPower", BEACON_MEASURED_POWER);
  nodeConfig.volume = prefs.getUChar("volume", 80);
  nodeConfig.advIntervalMs = prefs.getUShort("advInt", DEFAULT_ADV_INTERVAL_MS);
  prefs.getString("wifiSSID", nodeConfig.wifiSSID, sizeof(nodeConfig.wifiSSID));
  prefs.getString("wifiPass", nodeConfig.wifiPassword, sizeof(nodeConfig.wifiPassword));
  nodeConfig.configTimeoutSec = prefs.getUShort("cfgTimeout", 300);
  nodeConfig.wifiStartHour = prefs.getUChar("wStartH", 6);
  nodeConfig.wifiStartMin  = prefs.getUChar("wStartM", 30);
  nodeConfig.wifiEndHour   = prefs.getUChar("wEndH", 20);
  nodeConfig.wifiEndMin    = prefs.getUChar("wEndM", 30);
  nodeConfig.wifiScheduleEnabled = prefs.getBool("wSchedEn", true);
  prefs.getString("fbHost", nodeConfig.firebaseHost, sizeof(nodeConfig.firebaseHost));
  prefs.getString("fbAuth", nodeConfig.firebaseAuth, sizeof(nodeConfig.firebaseAuth));
  nodeConfig.firebaseEnabled = prefs.getBool("fbEn", true);
  nodeConfig.hasBuzzer = prefs.getBool("hasBuzzer", true);
  nodeConfig.hasSpeaker = prefs.getBool("hasSpeaker", true);

  nodeConfig.roomType = prefs.getUChar("roomType", ROOM_TYPE_CLASSROOM);
  prefs.getString("doorHint", nodeConfig.doorHint, sizeof(nodeConfig.doorHint));
  prefs.getString("accessNote", nodeConfig.accessNote, sizeof(nodeConfig.accessNote));
  nodeConfig.hasBraille = prefs.getBool("hasBraille", false);
  nodeConfig.presenceMaxMeters = prefs.getFloat("presMaxM", DEFAULT_PRESENCE_MAX_METERS);
  nodeConfig.presenceConfirmSec = prefs.getUChar("presConfS", DEFAULT_PRESENCE_CONFIRM_SEC);
  nodeConfig.presenceExitSec = prefs.getUShort("presExitS", DEFAULT_PRESENCE_EXIT_SEC);
  nodeConfig.pathLossExponent = prefs.getFloat("pathLossN", DEFAULT_PATH_LOSS_EXPONENT);
  nodeConfig.autoProximityScan = prefs.getBool("autoScan", true);
  nodeConfig.announceEntrySound = prefs.getBool("annEntry", false);
  prefs.getString("stuPrefix", nodeConfig.studentNamePrefix, sizeof(nodeConfig.studentNamePrefix));
  prefs.getString("trackTags", nodeConfig.trackedTags, sizeof(nodeConfig.trackedTags));
  cachedAccessCount = prefs.getUInt("accessCount", 0);
#elif defined(USE_EEPROM_STORAGE)
  EepromRecord rec;
  EEPROM.get(0, rec);
  if (rec.magic == GUIAK_EEPROM_MAGIC &&
      rec.version == GUIAK_EEPROM_VERSION &&
      rec.checksum == computeChecksum(rec.config, rec.accessCount)) {
    nodeConfig = rec.config;
    cachedAccessCount = rec.accessCount;
  } else {
    populateDefaultConfig();
  }
#endif
}

void dbSaveConfig() {
#if defined(ESP32)
  prefs.putString("roomName", nodeConfig.roomName);
  prefs.putString("roomCode", nodeConfig.roomCode);
  prefs.putUShort("floor", nodeConfig.floor);
  prefs.putString("building", nodeConfig.building);
  prefs.putString("beaconUUID", nodeConfig.beaconUUID);
  prefs.putUShort("major", nodeConfig.major);
  prefs.putUShort("minor", nodeConfig.minor);
  prefs.putChar("measPower", (int8_t)nodeConfig.measuredPower);
  prefs.putUChar("volume", nodeConfig.volume);
  prefs.putUShort("advInt", nodeConfig.advIntervalMs);
  prefs.putString("wifiSSID", nodeConfig.wifiSSID);
  prefs.putString("wifiPass", nodeConfig.wifiPassword);
  prefs.putUShort("cfgTimeout", nodeConfig.configTimeoutSec);
  prefs.putUChar("wStartH", nodeConfig.wifiStartHour);
  prefs.putUChar("wStartM", nodeConfig.wifiStartMin);
  prefs.putUChar("wEndH", nodeConfig.wifiEndHour);
  prefs.putUChar("wEndM", nodeConfig.wifiEndMin);
  prefs.putBool("wSchedEn", nodeConfig.wifiScheduleEnabled);
  prefs.putString("fbHost", nodeConfig.firebaseHost);
  prefs.putString("fbAuth", nodeConfig.firebaseAuth);
  prefs.putBool("fbEn", nodeConfig.firebaseEnabled);
  prefs.putBool("hasBuzzer", nodeConfig.hasBuzzer);
  prefs.putBool("hasSpeaker", nodeConfig.hasSpeaker);

  prefs.putUChar("roomType", nodeConfig.roomType);
  prefs.putString("doorHint", nodeConfig.doorHint);
  prefs.putString("accessNote", nodeConfig.accessNote);
  prefs.putBool("hasBraille", nodeConfig.hasBraille);
  prefs.putFloat("presMaxM", nodeConfig.presenceMaxMeters);
  prefs.putUChar("presConfS", nodeConfig.presenceConfirmSec);
  prefs.putUShort("presExitS", nodeConfig.presenceExitSec);
  prefs.putFloat("pathLossN", nodeConfig.pathLossExponent);
  prefs.putBool("autoScan", nodeConfig.autoProximityScan);
  prefs.putBool("annEntry", nodeConfig.announceEntrySound);
  prefs.putString("stuPrefix", nodeConfig.studentNamePrefix);
  prefs.putString("trackTags", nodeConfig.trackedTags);
#elif defined(USE_EEPROM_STORAGE)
  EepromRecord rec;
  rec.magic = GUIAK_EEPROM_MAGIC;
  rec.version = GUIAK_EEPROM_VERSION;
  rec.reserved = 0;
  rec.accessCount = cachedAccessCount;
  rec.config = nodeConfig;
  rec.checksum = computeChecksum(rec.config, rec.accessCount);
  EEPROM.put(0, rec);
#endif
}

void dbIncrementAccessCount() {
  cachedAccessCount++;
#if defined(ESP32)
  prefs.putUInt("accessCount", cachedAccessCount);
#elif defined(USE_EEPROM_STORAGE)
  dbSaveConfig();
#endif
}

uint32_t dbGetAccessCount() {
#if defined(ESP32)
  cachedAccessCount = prefs.getUInt("accessCount", cachedAccessCount);
#endif
  return cachedAccessCount;
}

bool dbIsCardAuthorized(const String& uid) {
#if defined(ESP32)
  String key = "card_" + uid;
  return prefs.isKey(key.c_str());
#else
  (void)uid;
  return true;
#endif
}

void dbAuthorizeCard(const String& uid, const String& ownerName) {
#if defined(ESP32)
  String key = "card_" + uid;
  prefs.putString(key.c_str(), ownerName.c_str());
#else
  (void)uid;
  (void)ownerName;
#endif
}
