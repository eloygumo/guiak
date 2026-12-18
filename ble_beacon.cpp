#include "ble_beacon.h"
#include "config.h"
#include "audio_manager.h"
#include "firebase_client.h"
#include "component_detector.h"
#include "proximity_tracker.h"
#include "utils.h"
#include <ctype.h>

#define CHAR_TRIGGER_UUID        "0000FD01-0000-1000-8000-00805F9B34FB"
#define CHAR_INFO_UUID           "0000FD02-0000-1000-8000-00805F9B34FB"
#define CHAR_PRESENCE_UUID       "0000FD03-0000-1000-8000-00805F9B34FB"
#define CHAR_ACK_UUID            "0000FD04-0000-1000-8000-00805F9B34FB"
#define CHAR_CLOUD_UUID          "0000FD05-0000-1000-8000-00805F9B34FB"
#define BATTERY_SERVICE_UUID     "0000180F-0000-1000-8000-00805F9B34FB"
#define CHAR_BATTERY_LEVEL_UUID  "00002A19-0000-1000-8000-00805F9B34FB"

bool isBleAvailable = false;

static String buildRoomInfoPayload() {
  // Retrocompatible: los 3 primeros campos siguen siendo roomName|roomCode|floor
  // Campos extra para TalkBack/VoiceOver: |roomType|doorHint|accessNote|maxMeters
  String info = String(nodeConfig.roomName) + "|" +
                String(nodeConfig.roomCode) + "|" +
                String(nodeConfig.floor) + "|" +
                String(nodeConfig.roomType) + "|" +
                String(nodeConfig.doorHint) + "|" +
                String(nodeConfig.accessNote) + "|" +
                String(nodeConfig.presenceMaxMeters, 1);
  return info;
}

static String buildCloudBootstrapPayload() {
  // Permite que la app Android descubra automáticamente el Firebase del centro
  // y las coordenadas GPS de esta puerta sin que la persona ciega configure nada.
  // Formato: firebaseHost|lat|lng|roomCode|floor|roomName
  String host = nodeConfig.firebaseEnabled ? String(nodeConfig.firebaseHost) : "";
  host.trim();
  String latStr = nodeConfig.hasCoordinates ? String(nodeConfig.latitude, 6) : "";
  String lngStr = nodeConfig.hasCoordinates ? String(nodeConfig.longitude, 6) : "";
  String out = host + "|" + latStr + "|" + lngStr + "|" +
               String(nodeConfig.roomCode) + "|" +
               String(nodeConfig.floor) + "|" +
               String(nodeConfig.roomName);
  return out;
}

// Parsea "studentId", "studentId:-64" o "PING:studentId:-64"
static bool parsePresencePayload(const String& raw, int fallbackRssi, String& outStudentId, int& outRssi) {
  String s = raw;
  s.trim();
  if (s.length() == 0) return false;

  if (s.startsWith("PING:")) {
    s = s.substring(5);
    s.trim();
  }

  int colonIdx = s.lastIndexOf(':');
  if (colonIdx > 0 && colonIdx < (int)s.length() - 1) {
    String maybeRssi = s.substring(colonIdx + 1);
    maybeRssi.trim();
    if (maybeRssi.length() > 0 && (maybeRssi[0] == '-' || isdigit(maybeRssi[0]))) {
      outStudentId = s.substring(0, colonIdx);
      outStudentId.trim();
      outRssi = maybeRssi.toInt();
      return outStudentId.length() > 0;
    }
  }

  outStudentId = s;
  outRssi = (fallbackRssi < 0 && fallbackRssi > -115) ? fallbackRssi : -60;
  return outStudentId.length() > 0;
}

static void executeTriggerCommand(uint8_t cmd, const String& extraStudentId) {
  if (extraStudentId.length() > 0) {
    proximityReportSighting(extraStudentId, "BLE_APP", -55);
  }

  if (cmd == 0 || cmd == '0') {
    stopGuidanceBeacon();
    firebasePushLog("AUDIO", "Farol acustico detenido por la app");
  } else if (cmd == 1 || cmd == '1') {
    playAcousticBeacon();
    firebasePushLog("AUDIO", "Baliza acustica activada por la app movil");
  } else if (cmd == 2 || cmd == '2') {
    stopGuidanceBeacon();
    playArrivalChime();
  } else if (cmd == 3 || cmd == '3') {
    playOminousAlarm(5000);
  } else if (cmd == 4 || cmd == '4') {
    startGuidanceBeacon(20);
    firebasePushLog("AUDIO", "Farol de guia continua (20s) activado por BLE");
  } else if (cmd == 5 || cmd == '5') {
    playSosConfirmChime();
    firebasePushAssistanceAlert("BLE_APP");
  } else if (cmd == 6 || cmd == '6') {
    evacuationMode = !evacuationMode;
    firebasePushLog("EVACUACION", evacuationMode ? "Evacuacion activada por BLE" : "Evacuacion detenida por BLE", LOG_WARN);
  }
}

#if defined(ESP32)
// ════════════════════════════════════════════════════════════════
//  IMPLEMENTACIÓN NATIVA BLE PARA ESP32 / ESP32-S3
//  (iBeacon + Servidor GATT Ping-Pong + Escáner Pasivo Simultáneo)
// ════════════════════════════════════════════════════════════════
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>
#include <BLEBeacon.h>
#include <BLEScan.h>
#include <BLEAdvertisedDevice.h>

static BLEServer* pServer = nullptr;
static BLECharacteristic* pTriggerChar = nullptr;
static BLECharacteristic* pInfoChar = nullptr;
static BLECharacteristic* pPresenceChar = nullptr;
static BLECharacteristic* pAckChar = nullptr;
static BLECharacteristic* pCloudChar = nullptr;
static BLECharacteristic* pBatteryChar = nullptr;
static BLEAdvertising* pAdvertising = nullptr;
static BLEScan* pBLEScan = nullptr;
static bool deviceConnected = false;

// Cola diferida para ejecutar audio/Firebase en el hilo principal de loop()
static volatile bool hasPendingCmd = false;
static volatile uint8_t pendingCmdByte = 0;
static char pendingCmdStudent[28] = {0};

static volatile bool hasPendingAck = false;
static char pendingAckStudent[28] = {0};

static volatile bool espScanRunning = false;
static unsigned long espLastScanMs = 0;
const unsigned long ESP_SCAN_INTERVAL_MS = 5000;

class GuiakServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* s) {
    (void)s;
    deviceConnected = true;
  }
  void onDisconnect(BLEServer* s) {
    (void)s;
    deviceConnected = false;
    if (pAdvertising) {
      pAdvertising->start();
    }
  }
};

class PresenceCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* pCharacteristic) {
    std::string val = pCharacteristic->getValue();
    if (val.length() > 0) {
      String raw = String(val.c_str());
      String stuId;
      int rssi = -60;
      if (parsePresencePayload(raw, -60, stuId, rssi)) {
        proximityReportSighting(stuId, "BLE_APP", rssi);
        stuId.toCharArray(pendingAckStudent, sizeof(pendingAckStudent));
        hasPendingAck = true;
      }
    }
  }
};

class TriggerCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* pCharacteristic) {
    std::string val = pCharacteristic->getValue();
    if (val.length() > 0) {
      pendingCmdByte = (uint8_t)val[0];
      pendingCmdStudent[0] = '\0';
      if (val.length() > 2 && val[1] == ':') {
        String stdId = String(val.substr(2).c_str());
        stdId.trim();
        stdId.toCharArray(pendingCmdStudent, sizeof(pendingCmdStudent));
      }
      hasPendingCmd = true;
    }
  }
};

class GuiakScanCallbacks : public BLEAdvertisedDeviceCallbacks {
  void onResult(BLEAdvertisedDevice advertisedDevice) {
    String mac = String(advertisedDevice.getAddress().toString().c_str());
    String name = advertisedDevice.haveName() ? String(advertisedDevice.getName().c_str()) : "";
    bool hasStudentSvc = advertisedDevice.isAdvertisingService(BLEUUID(GUIAK_STUDENT_SERVICE_UUID));
    int rssi = advertisedDevice.getRSSI();

    String matchedId;
    if (proximityMatchBleDevice(mac, name, hasStudentSvc, matchedId)) {
      String method = hasStudentSvc ? "BLE_SCAN" : "BLE_TAG";
      proximityReportSighting(matchedId, method, rssi);
    }
  }
};

static void onEspScanComplete(BLEScanResults results) {
  (void)results;
  if (pBLEScan) {
    pBLEScan->clearResults();
  }
  espScanRunning = false;
}

void bleBeaconInit() {
  String advName = "Guiak-" + String(nodeConfig.roomCode);
  BLEDevice::init(advName.c_str());
  isBleAvailable = true;
  esp_ble_tx_power_set(ESP_BLE_PWR_TYPE_ADV, ESP_PWR_LVL_P6);

  pServer = BLEDevice::createServer();
  pServer->setCallbacks(new GuiakServerCallbacks());

  BLEService* pGuiakService = pServer->createService(GUIAK_SERVICE_UUID);
  pTriggerChar = pGuiakService->createCharacteristic(
    CHAR_TRIGGER_UUID,
    BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR
  );
  pTriggerChar->setCallbacks(new TriggerCallbacks());

  pPresenceChar = pGuiakService->createCharacteristic(
    CHAR_PRESENCE_UUID,
    BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_WRITE_NR
  );
  pPresenceChar->setCallbacks(new PresenceCallbacks());

  pInfoChar = pGuiakService->createCharacteristic(
    CHAR_INFO_UUID,
    BLECharacteristic::PROPERTY_READ
  );
  String infoPayload = buildRoomInfoPayload();
  pInfoChar->setValue(infoPayload.c_str());

  pAckChar = pGuiakService->createCharacteristic(
    CHAR_ACK_UUID,
    BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
  );
  pAckChar->addDescriptor(new BLE2902());
  pAckChar->setValue("READY");

  pCloudChar = pGuiakService->createCharacteristic(
    CHAR_CLOUD_UUID,
    BLECharacteristic::PROPERTY_READ
  );
  String cloudPayload = buildCloudBootstrapPayload();
  pCloudChar->setValue(cloudPayload.c_str());

  pGuiakService->start();

  BLEService* pBatteryService = pServer->createService(BATTERY_SERVICE_UUID);
  pBatteryChar = pBatteryService->createCharacteristic(
    CHAR_BATTERY_LEVEL_UUID,
    BLECharacteristic::PROPERTY_READ | BLECharacteristic::PROPERTY_NOTIFY
  );
  pBatteryChar->addDescriptor(new BLE2902());
  uint8_t bLevel = batteryPercent;
  pBatteryChar->setValue(&bLevel, 1);
  pBatteryService->start();

  BLEBeacon myBeacon;
  myBeacon.setManufacturerId(0x4C00);
  BLEUUID beaconUUID(nodeConfig.beaconUUID);
  myBeacon.setProximityUUID(beaconUUID);
  myBeacon.setMajor(nodeConfig.major);
  myBeacon.setMinor(nodeConfig.minor);
  myBeacon.setSignalPower(nodeConfig.measuredPower);

  BLEAdvertisementData oAdvertisementData;
  BLEAdvertisementData oScanResponseData;
  oAdvertisementData.setFlags(0x06);

  std::string beaconData = myBeacon.getData();
  std::string mfgData = "";
  mfgData += (char)0x02;
  mfgData += (char)0x15;
  mfgData += beaconData;
  oAdvertisementData.setManufacturerData(mfgData);

  oScanResponseData.setName(nodeConfig.roomName);
  oScanResponseData.setCompleteServices(BLEUUID(GUIAK_SERVICE_UUID));

  pAdvertising = pServer->getAdvertising();
  pAdvertising->setAdvertisementData(oAdvertisementData);
  pAdvertising->setScanResponseData(oScanResponseData);

  uint16_t advInterval = (nodeConfig.advIntervalMs > 0) ? nodeConfig.advIntervalMs : DEFAULT_ADV_INTERVAL_MS;
  uint16_t intervalUnits = (advInterval * 8) / 5;
  pAdvertising->setMinInterval(intervalUnits);
  pAdvertising->setMaxInterval(intervalUnits + 16);
  pAdvertising->start();

  // Configurar escáner BLE pasivo simultáneo (detecta pulseras/llaveros y móviles en segundo plano)
  pBLEScan = BLEDevice::getScan();
  pBLEScan->setAdvertisedDeviceCallbacks(new GuiakScanCallbacks(), true);
  pBLEScan->setActiveScan(true);
  pBLEScan->setInterval(160);
  pBLEScan->setWindow(80);
  espLastScanMs = millis();
}

void bleRefreshInfoCharacteristic() {
  if (pInfoChar) {
    String infoPayload = buildRoomInfoPayload();
    pInfoChar->setValue(infoPayload.c_str());
  }
  if (pCloudChar) {
    String cloudPayload = buildCloudBootstrapPayload();
    pCloudChar->setValue(cloudPayload.c_str());
  }
}

void bleUpdateBatteryLevel(uint8_t percent) {
  if (pBatteryChar) {
    pBatteryChar->setValue(&percent, 1);
    if (deviceConnected) {
      pBatteryChar->notify();
    }
  }
}

void bleStop() {
  if (pBLEScan && espScanRunning) {
    pBLEScan->stop();
    espScanRunning = false;
  }
  if (pAdvertising) {
    pAdvertising->stop();
  }
  BLEDevice::deinit(false);
}

void bleStart() {
  bleBeaconInit();
}

void bleLoop() {
  if (!isBleAvailable) return;

  // 1. Procesar comandos diferidos recibidos por GATT en el hilo principal
  if (hasPendingCmd) {
    hasPendingCmd = false;
    uint8_t cmd = pendingCmdByte;
    String stu = String(pendingCmdStudent);
    executeTriggerCommand(cmd, stu);
  }

  // 2. Responder ping-pong inmediato por notificación GATT (CHAR_ACK_UUID)
  if (hasPendingAck) {
    hasPendingAck = false;
    if (pAckChar) {
      String ack = proximityBuildAckPayload(String(pendingAckStudent));
      pAckChar->setValue(ack.c_str());
      if (deviceConnected) {
        pAckChar->notify();
      }
    }
  }

  // 3. Escaneo pasivo periódico no bloqueante (pulseras/tags BLE y móviles sin conectar)
  if (nodeConfig.autoProximityScan && pBLEScan && !espScanRunning) {
    if (millis() - espLastScanMs >= ESP_SCAN_INTERVAL_MS) {
      espLastScanMs = millis();
      espScanRunning = true;
      pBLEScan->start(1, onEspScanComplete, false);
    }
  }
}

#elif defined(ARDUINO_UNOR4_WIFI) || __has_include(<ArduinoBLE.h>)
// ════════════════════════════════════════════════════════════════
//  IMPLEMENTACIÓN BLE PARA ARDUINO UNO R4 WIFI (ArduinoBLE)
//  (Baliza + Ping-Pong Bidireccional + Escaneo Pasivo Time-Sliced)
// ════════════════════════════════════════════════════════════════
#include <ArduinoBLE.h>

static BLEService r4GuiakService("FD00");
static BLECharacteristic r4TriggerChar(CHAR_TRIGGER_UUID, BLEWrite | BLEWriteWithoutResponse, 40);
static BLECharacteristic r4InfoChar(CHAR_INFO_UUID, BLERead, 180);
static BLECharacteristic r4PresenceChar(CHAR_PRESENCE_UUID, BLEWrite | BLEWriteWithoutResponse, 48);
static BLECharacteristic r4AckChar(CHAR_ACK_UUID, BLERead | BLENotify, 96);
static BLECharacteristic r4CloudChar(CHAR_CLOUD_UUID, BLERead, 180);
static BLEService r4BatteryService(BATTERY_SERVICE_UUID);
static BLEUnsignedCharCharacteristic r4BatteryChar(CHAR_BATTERY_LEVEL_UUID, BLERead | BLENotify);

// Multiplexación de tiempo (Time-Slicing) para alternar Baliza <-> Escaneo pasivo en UNO R4 WiFi
static bool r4IsScanning = false;
static unsigned long r4ScanStartMs = 0;
static unsigned long r4LastScanEndMs = 0;
const unsigned long R4_SCAN_INTERVAL_MS = 5000; // Escanear cada 5 segundos
const unsigned long R4_SCAN_WINDOW_MS   = 1200; // Ventana corta de escucha (1.2 s)

static bool peripheralHasStudentService(BLEDevice& peripheral) {
  int count = peripheral.advertisedServiceUuidCount();
  for (int i = 0; i < count; i++) {
    String u = peripheral.advertisedServiceUuid(i);
    u.toUpperCase();
    if (u == "FD10" || u == "0000FD10-0000-1000-8000-00805F9B34FB") {
      return true;
    }
  }
  return false;
}

void bleBeaconInit() {
  if (!BLE.begin()) {
    isBleAvailable = false;
    addLog("BLE", "Aviso: Hardware BLE no pudo iniciar. Modo adaptado: sin Bluetooth.", LOG_WARN);
    return;
  }
  isBleAvailable = true;

  String advName = "Guiak-" + String(nodeConfig.roomCode);
  BLE.setDeviceName(advName.c_str());
  BLE.setLocalName(advName.c_str());
  BLE.setAdvertisedService(r4GuiakService);

  r4GuiakService.addCharacteristic(r4TriggerChar);
  r4GuiakService.addCharacteristic(r4InfoChar);
  r4GuiakService.addCharacteristic(r4PresenceChar);
  r4GuiakService.addCharacteristic(r4AckChar);
  r4GuiakService.addCharacteristic(r4CloudChar);
  BLE.addService(r4GuiakService);

  r4BatteryService.addCharacteristic(r4BatteryChar);
  BLE.addService(r4BatteryService);

  r4BatteryChar.writeValue(batteryPercent);

  String infoPayload = buildRoomInfoPayload();
  if (infoPayload.length() > 179) infoPayload = infoPayload.substring(0, 179);
  r4InfoChar.writeValue(infoPayload.c_str());
  r4AckChar.writeValue("READY");

  String cloudPayload = buildCloudBootstrapPayload();
  if (cloudPayload.length() > 179) cloudPayload = cloudPayload.substring(0, 179);
  r4CloudChar.writeValue(cloudPayload.c_str());

  // Intervalo de anuncio rápido (100 ms = 160 * 0.625 ms) para detección inmediata
  BLE.setAdvertisingInterval(160);
  BLE.advertise();

  r4IsScanning = false;
  r4LastScanEndMs = millis();

  addLog("BLE", "Baliza + Ping-Pong + Escaneo pasivo activos en UNO R4 como: " + advName);
}

void bleRefreshInfoCharacteristic() {
  if (!isBleAvailable) return;
  String infoPayload = buildRoomInfoPayload();
  if (infoPayload.length() > 179) infoPayload = infoPayload.substring(0, 179);
  r4InfoChar.writeValue(infoPayload.c_str());

  String cloudPayload = buildCloudBootstrapPayload();
  if (cloudPayload.length() > 179) cloudPayload = cloudPayload.substring(0, 179);
  r4CloudChar.writeValue(cloudPayload.c_str());
}

void bleUpdateBatteryLevel(uint8_t percent) {
  if (!isBleAvailable) return;
  r4BatteryChar.writeValue(percent);
}

void bleStop() {
  if (!isBleAvailable) return;
  if (r4IsScanning) {
    BLE.stopScan();
    r4IsScanning = false;
  }
  BLE.stopAdvertise();
  BLE.end();
}

void bleStart() {
  bleBeaconInit();
}

void bleLoop() {
  if (!isBleAvailable) return;

  BLE.poll();

  unsigned long now = millis();

  // Atender conexiones entrantes del móvil (comandos de guía y presencia)
  static bool wasConnected = false;
  static unsigned long connectedSinceMs = 0;
  static unsigned long lastAdvKeepaliveMs = 0;

  BLEDevice central = BLE.central();
  if (central && central.connected()) {
    if (!wasConnected) {
      wasConnected = true;
      connectedSinceMs = now;
    }

    if (r4TriggerChar.written()) {
      connectedSinceMs = now;
      int len = r4TriggerChar.valueLength();
      const uint8_t* val = r4TriggerChar.value();
      if (len > 0) {
        String stdId = "";
        if (len > 2 && val[1] == ':') {
          for (int i = 2; i < len; i++) stdId += (char)val[i];
          stdId.trim();
        }
        executeTriggerCommand(val[0], stdId);
      }
    }

    if (r4PresenceChar.written()) {
      connectedSinceMs = now;
      int len = r4PresenceChar.valueLength();
      const uint8_t* val = r4PresenceChar.value();
      if (len > 0) {
        String raw = "";
        for (int i = 0; i < len; i++) raw += (char)val[i];

        int fallbackRssi = central.rssi();
        String stuId;
        int rssi = -60;
        if (parsePresencePayload(raw, fallbackRssi, stuId, rssi)) {
          proximityReportSighting(stuId, "BLE_APP", rssi);
          // Respuesta bidireccional inmediata al móvil de la alumna
          String ack = proximityBuildAckPayload(stuId);
          if (ack.length() > 95) ack = ack.substring(0, 95);
          r4AckChar.writeValue(ack.c_str());
        }
      }
    }

    // Protección anti-bloqueo: ningún móvil puede retener GATT más de 6s sin escribir
    if (now - connectedSinceMs >= 6000) {
      addLog("BLE", "Timeout cliente GATT (6s) -> desconectando para reanudar baliza", LOG_WARN);
      central.disconnect();
      wasConnected = false;
      BLE.advertise();
      lastAdvKeepaliveMs = now;
    }
    return;
  } else if (wasConnected) {
    wasConnected = false;
    // Reanudar anuncios inmediatamente al desconectarse el móvil
    BLE.advertise();
    lastAdvKeepaliveMs = now;
    addLog("BLE", "Cliente desconectado -> baliza reanudada");
  }

  // En UNO R4 WiFi (ESP32-S3 por puente AT-HCI), alternar BLE.stopAdvertise() + BLE.scan()
  // bloquea los anuncios mientras WiFiS3 está activo. Mantenemos emisión continua 10 Hz
  // para que el móvil reciba RSSI en tiempo real sin cortes.
  if (now - lastAdvKeepaliveMs >= 10000) {
    lastAdvKeepaliveMs = now;
    BLE.advertise();
  }
}

#else
// Fallback para placas sin BLE
void bleBeaconInit() { isBleAvailable = false; }
void bleRefreshInfoCharacteristic() {}
void bleUpdateBatteryLevel(uint8_t percent) { (void)percent; }
void bleStop() {}
void bleStart() {}
void bleLoop() {}
#endif
