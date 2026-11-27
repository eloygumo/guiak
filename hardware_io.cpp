#include "hardware_io.h"
#include "config.h"
#include "database.h"
#include "audio_manager.h"
#include "wifi_manager.h"
#include "firebase_client.h"
#include "proximity_tracker.h"
#include "utils.h"

#if GUIAK_HAS_MFRC522_LIB
#include <SPI.h>
MFRC522 mfrc522(RFID_SS_PIN, RFID_RST_PIN);
static String lastUID = "";
static unsigned long lastUIDTime = 0;
const unsigned long UID_DEBOUNCE_MS = 3000;
#endif

bool isRfidAvailable = false;

// Máquina de estados para botón accesible multi-toque (sin depender de LEDs)
static unsigned long btnPressStart = 0;
static bool btnWasPressed = false;
static bool longPressHandled = false;
static uint8_t shortClickCount = 0;
static unsigned long lastClickReleaseMs = 0;

const unsigned long BTN_DEBOUNCE_MS      = 45;
const unsigned long BTN_LONG_PRESS_MS    = 3000;
const unsigned long BTN_MULTI_CLICK_MS   = 550;

void hardwareInit() {
  pinMode(BTN_CONFIG_PIN, INPUT_PULLUP);

#if GUIAK_HAS_MFRC522_LIB
  #if defined(ARDUINO_UNOR4_WIFI)
  SPI.begin();
  #else
  SPI.begin(RFID_SCK_PIN, RFID_MISO_PIN, RFID_MOSI_PIN, RFID_SS_PIN);
  #endif

  mfrc522.PCD_Init();
  mfrc522.PCD_SetAntennaGain(mfrc522.RxGain_max);

  isRfidAvailable = checkRFIDConnected();
  if (isRfidAvailable) {
    addLog("HARDWARE", "Lector RFID MFRC522 opcional detectado y activo en bus SPI.");
  } else {
    addLog("HARDWARE", "Sin lector RFID conectado. Modo manos libres BLE activo (recomendado).");
  }
#else
  isRfidAvailable = false;
  addLog("HARDWARE", "Compilado sin libreria MFRC522. Modo manos libres BLE activo.");
#endif
}

void checkConfigButton() {
  unsigned long now = millis();
  bool btnState = (digitalRead(BTN_CONFIG_PIN) == LOW); // Activo a nivel bajo con PULLUP

  if (btnState && !btnWasPressed) {
    btnPressStart = now;
    btnWasPressed = true;
    longPressHandled = false;
  } else if (btnState && btnWasPressed) {
    // Pulsación larga (> 3 s): alternar Wi-Fi manual con confirmación sonora clara
    if (!longPressHandled && (now - btnPressStart >= BTN_LONG_PRESS_MS)) {
      longPressHandled = true;
      shortClickCount = 0;
      if (!isWifiActive) {
        startWifiService(true);
        playWifiToggleChime(true);
      } else {
        stopWifiService();
        playWifiToggleChime(false);
      }
    }
  } else if (!btnState && btnWasPressed) {
    unsigned long pressDuration = now - btnPressStart;
    btnWasPressed = false;
    if (!longPressHandled && pressDuration >= BTN_DEBOUNCE_MS && pressDuration < BTN_LONG_PRESS_MS) {
      shortClickCount++;
      lastClickReleaseMs = now;
    }
  }

  // Resolver secuencia de toques cortos cuando vence la ventana multi-click
  if (shortClickCount > 0 && !btnWasPressed && (now - lastClickReleaseMs >= BTN_MULTI_CLICK_MS)) {
    uint8_t clicks = shortClickCount;
    shortClickCount = 0;

    if (clicks == 1) {
      // 1 toque: si el farol estaba activo, silenciarlo; si no, emitir firma sonora del aula
      if (isGuidanceBeaconActive()) {
        stopGuidanceBeacon();
        playArrivalChime();
      } else {
        playAcousticBeacon();
      }
    } else if (clicks == 2) {
      // 2 toques: iniciar/detener Farol Acústico de guía continua (20 s)
      if (isGuidanceBeaconActive()) {
        stopGuidanceBeacon();
        playArrivalChime();
      } else {
        startGuidanceBeacon(20);
        firebasePushLog("AUDIO", "Farol de guia activado desde boton fisico");
      }
    } else {
      // 3 o más toques: SOS / Solicitud de asistencia inmediata
      playSosConfirmChime();
      firebasePushAssistanceAlert("DOOR_BUTTON");
    }
  }
}

void handleRFID() {
#if GUIAK_HAS_MFRC522_LIB
  if (!isRfidAvailable) return;

  if (!mfrc522.PICC_IsNewCardPresent() || !mfrc522.PICC_ReadCardSerial()) {
    return;
  }

  String uid = "";
  for (byte i = 0; i < mfrc522.uid.size; i++) {
    if (mfrc522.uid.uidByte[i] < 0x10) uid += "0";
    uid += String(mfrc522.uid.uidByte[i], HEX);
  }
  uid.toUpperCase();

  if (uid == lastUID && (millis() - lastUIDTime < UID_DEBOUNCE_MS)) {
    mfrc522.PICC_HaltA();
    return;
  }

  lastUID = uid;
  lastUIDTime = millis();

  if (lockdownMode) {
    playWarningChime();
    firebasePushLog("BLOQUEO", "Acceso DENEGADO por LOCKDOWN: Tarjeta " + uid, LOG_WARN);
    mfrc522.PICC_HaltA();
    return;
  }

  dbIncrementAccessCount();
  stopGuidanceBeacon();
  playSuccessChime();
  firebasePushLog("ACCESO", "Tarjeta UID: " + uid + " leida en aula " + String(nodeConfig.roomCode));

  // Unificar con el motor de proximidad manos libres
  proximityReportSighting(uid, "RFID", 0);

  mfrc522.PICC_HaltA();
  mfrc522.PCD_StopCrypto1();
#endif
}

bool checkRFIDConnected() {
#if GUIAK_HAS_MFRC522_LIB
  byte v = mfrc522.PCD_ReadRegister(MFRC522::PCD_Register::VersionReg);
  if (v == 0x00 || v == 0xFF) {
    return false;
  }
  return true;
#else
  return false;
#endif
}
