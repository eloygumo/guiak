/*
 * ════════════════════════════════════════════════════════════════
 *  Guiak System v3.5 (guiak.com) — Nodo de Navegación Asistida Manos Libres
 *  Plataformas: Arduino UNO R4 WiFi y ESP32-S3 (Compatibilidad Dual Nativa)
 * ════════════════════════════════════════════════════════════════
 *  - Detección automática manos libres (sin escanear ni sacar el móvil):
 *      1) Ping-Pong BLE bidireccional (baliza aula <-> respuesta móvil)
 *      2) Escaneo pasivo BLE de pulseras/llaveros y dispositivos de alumnos
 *  - Estimación de distancia (RSSI suavizado + histéresis + entrada/salida)
 *  - Audio psicoacústico con firmas por tipo de espacio y Farol de Guía Continuo
 *  - Botón físico accesible (baliza, farol, SOS asistencia y Wi-Fi con sonido)
 *  - Sincronización en tiempo real con Firebase (sin servidor web local)
 *  - Almacenamiento persistente nativo (EEPROM en UNO R4 / NVS Preferences en ESP32)
 *  - Lector RFID opcional (respaldo si está conectado, nunca obligatorio)
 * ════════════════════════════════════════════════════════════════
 */

#include "config.h"
#include "version.h"
#include "utils.h"
#include "database.h"
#include "power_manager.h"
#include "audio_manager.h"
#include "ble_beacon.h"
#include "proximity_tracker.h"
#include "hardware_io.h"
#include "wifi_manager.h"
#include "firebase_client.h"
#include "component_detector.h"
#include "serial_provision.h"

#if defined(ARDUINO_UNOR4_WIFI)
#include <ArduinoBLE.h>
#include <WiFiS3.h>
#endif

static unsigned long lastBatteryCheck = 0;
const unsigned long BATTERY_CHECK_INTERVAL = 30000; // Cada 30 segundos

void setup() {
  Serial.begin(115200);
  delay(300);

#if defined(ARDUINO_UNOR4_WIFI)
  addLog("SISTEMA", "Iniciando Guiak Node v" + String(FW_VERSION) + " en Arduino UNO R4 WiFi...");
#elif defined(ESP32)
  addLog("SISTEMA", "Iniciando Guiak Node v" + String(FW_VERSION) + " en ESP32-S3...");
#else
  addLog("SISTEMA", "Iniciando Guiak Node v" + String(FW_VERSION) + "...");
#endif

  // 1. Inicializar almacenamiento persistente (EEPROM en UNO R4 / NVS en ESP32)
  dbInit();
  addLog("SISTEMA", "Aula: " + String(nodeConfig.roomName) + " (Codigo: " + String(nodeConfig.roomCode) + ")");
  addLog("PROXIMIDAD", "Rango automatico en clase: <= " + String(nodeConfig.presenceMaxMeters, 1) +
                       " m (confirmacion " + String(nodeConfig.presenceConfirmSec) +
                       " s, salida " + String(nodeConfig.presenceExitSec) + " s)");

  char schedBuf[32];
  snprintf(schedBuf, sizeof(schedBuf), "%02d:%02d a %02d:%02d",
           nodeConfig.wifiStartHour, nodeConfig.wifiStartMin,
           nodeConfig.wifiEndHour, nodeConfig.wifiEndMin);
  addLog("SISTEMA", "Horario Wi-Fi configurado: " + String(schedBuf));

  // 2. Inicializar sistema de energía y lectura de batería
  powerInit();
  addLog("ENERGIA", "Bateria inicial: " + String(batteryPercent) + "% (" + String(batteryMillivolts) + " mV)");

  // 3. Inicializar subsistema de audio (I2S en ESP32-S3 / Buzzer en UNO R4)
  audioInit();

  // 4. Inicializar motor de proximidad manos libres
  proximityInit();

  // 5. Inicializar periféricos físicos (Botón accesible + RFID opcional)
  hardwareInit();

  // 6. Arrancar baliza BLE + servidor ping-pong + escáner pasivo de proximidad
  bleBeaconInit();
  addLog("BLE", "Baliza + Escaneo pasivo listos (Intervalo: " + String(nodeConfig.advIntervalMs) + " ms)");

  // 7. Autodiagnóstico y detección de componentes hardware (POST)
  componentDetectorInit();
  ComponentReport compReport = runComponentSelfTest();
  if (!compReport.allCriticalOk) {
    triggerComponentFailureAlarm(compReport);
    adaptSystemToAvailableHardware(compReport);
  } else {
    playArrivalChime();
  }

  // 8. Arrancar servicio Wi-Fi STA según horario escolar (o forzado con botón en arranque)
  if (digitalRead(BTN_CONFIG_PIN) == LOW) {
    addLog("SISTEMA", "Boton presionado al arrancar -> Forzando Wi-Fi manual...");
    startWifiService(true);
    playWifiToggleChime(true);
  } else {
    wifiServiceInit();
  }

  firebaseInit();

  addLog("SISTEMA", "Nodo Guiak iniciado con exito (" +
                    String(isAdaptiveModeActive ? "Modo Adaptado Resiliente" : "Modo Completo Manos Libres") +
                    "). RAM libre: " + String(getFreeHeapBytes() / 1024) + " KB");
}

void loop() {
  // -1. Comandos de aprovisionamiento USB (Web Serial Configurator)
  serialProvisionLoop();

  // 0. Procesar eventos BLE (Ping-Pong móvil + escaneo pasivo de pulseras/tags)
  bleLoop();

  // 1. Motor de proximidad manos libres (confirma entradas en clase y salidas automáticas)
  proximityLoop();

  // 2. Audio no bloqueante (Farol acústico continuo y modo evacuación)
  audioLoop();

  // 3. Gestos del botón físico accesible (baliza, farol, SOS, Wi-Fi)
  checkConfigButton();

  // 4. Gestionar conexión Wi-Fi STA, NTP y horario escolar
  handleWifiService();

  // 5. Sincronización en tiempo real con Firebase
  firebaseLoop();

  // 6. Escuchar tarjetas RFID solo si hay lector conectado (opcional)
  handleRFID();

  // 7. Monitorización periódica del nivel de batería
  if (millis() - lastBatteryCheck > BATTERY_CHECK_INTERVAL) {
    lastBatteryCheck = millis();
    updateBatteryStatus();
    bleUpdateBatteryLevel(batteryPercent);

    if (isBatteryLow()) {
      addLog("BATERIA", "AVISO: Bateria baja (" + String(batteryPercent) + "%)", LOG_WARN);
      firebasePushLog("BATERIA", "AVISO: Bateria baja (" + String(batteryPercent) + "%)", LOG_WARN);
    }
  }

  // 8. Supervisión continua de salud de hardware
  checkComponentHealthLoop();

  // 9. Ceder ciclo de CPU sin retardos perceptibles
  delay(1);
}
