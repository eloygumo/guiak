#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>
#include "version.h"

// ════════════════════════════════════════════════════════════════
//  ABSTRACCIÓN DE HARDWARE (Arduino UNO R4 WiFi vs ESP32-S3)
// ════════════════════════════════════════════════════════════════
#if defined(ARDUINO_UNOR4_WIFI)
  // ── PINES ARDUINO UNO R4 WIFI ──────────────
  #define AUDIO_PIN          A0    // Pin DAC 12-bit / Salida analógica
  #define BUZZER_PIN         5     // Pin para buzzer piezoeléctrico / altavoz pasivo
  #define RFID_SS_PIN        10    // Slave Select (SDA) - Opcional
  #define RFID_RST_PIN       9     // Reset - Opcional
  #define RFID_SCK_PIN       13    // SPI Clock (D13)
  #define RFID_MISO_PIN      12    // SPI MISO (D12)
  #define RFID_MOSI_PIN      11    // SPI MOSI (D11)
  #define BTN_CONFIG_PIN     7     // Botón físico accesible en puerta (D7 con pull-up)
  #define BATTERY_ADC_PIN    A1    // Entrada analógica batería (opcional)
  #define LED_STATUS_PIN     13    // LED integrado
#else
  // ── PINES NATIVOS ESP32-S3 DEVKIT ──────────
  #define I2S_BCLK_PIN       15    // Bit Clock (BCLK)
  #define I2S_LRC_PIN        16    // Word Select (LRC)
  #define I2S_DIN_PIN        17    // Serial Data In (DIN)
  #define I2S_SD_PIN         18    // Shutdown amplificador (LOW = 0uA Sleep)
  #define BUZZER_PIN         47    // Pin alternativo para buzzer piezoeléctrico
  #define RFID_SS_PIN        10    // Slave Select (SDA) - Opcional
  #define RFID_RST_PIN       9     // Reset - Opcional
  #define RFID_SCK_PIN       12    // SPI Clock
  #define RFID_MISO_PIN      13    // SPI MISO
  #define RFID_MOSI_PIN      11    // SPI MOSI
  #define BTN_CONFIG_PIN     0     // Botón físico accesible (GPIO 0 / Boot)
  #define BATTERY_ADC_PIN    4     // Entrada analógica divisor resistivo (ADC1_CH3)
  #define LED_STATUS_PIN     48    // LED RGB integrado o externo
#endif

// ════════════════════════════════════════════════════════════════
//  PARÁMETROS DE ENERGÍA Y BATERÍA
// ════════════════════════════════════════════════════════════════
#define BATTERY_MIN_MV     3300  // 3.3V = 0% batería
#define BATTERY_MAX_MV     4200  // 4.2V = 100% batería
#define BATTERY_LOW_THRESH 20    // 20% umbral de aviso batería baja
#define ADC_DIVIDER_RATIO  2.0f  // Divisor resistivo 100k/100k

// ════════════════════════════════════════════════════════════════
//  PARÁMETROS DE BALIZA BLUETOOTH (iBeacon / Guiak)
// ════════════════════════════════════════════════════════════════
#define DEFAULT_BEACON_UUID        "FDA50693-A4E2-4FB1-AFCF-C6EB07647825"
#define GUIAK_SERVICE_UUID         "0000FD00-0000-1000-8000-00805F9B34FB"
#define GUIAK_STUDENT_SERVICE_UUID "0000FD10-0000-1000-8000-00805F9B34FB"
#define DEFAULT_ADV_INTERVAL_MS    100   // Anuncio a alta frecuencia (100 ms = 10 Hz)
#define BEACON_MEASURED_POWER      -59   // Calibración estándar RSSI a 1 metro

// ════════════════════════════════════════════════════════════════
//  PARÁMETROS DE PROXIMIDAD AUTOMÁTICA MANOS LIBRES
// ════════════════════════════════════════════════════════════════
#define DEFAULT_PRESENCE_MAX_METERS   10.0f // Rango por defecto para considerar "en clase" (configurable 2..25 m)
#define DEFAULT_PRESENCE_CONFIRM_SEC  4     // Segundos seguidos en rango para confirmar entrada (evita falsos positivos de pasillo)
#define DEFAULT_PRESENCE_EXIT_SEC     45    // Segundos sin señal para marcar salida automática del aula
#define DEFAULT_PATH_LOSS_EXPONENT    2.4f  // Exponente de atenuación interior (2.0 libre, 2.4-3.0 aula con paredes)
#define DEFAULT_STUDENT_PREFIX        "Guiak-S-"
#define MAX_TRACKED_STUDENTS          12    // Máximo de alumnos simultáneos rastreados en memoria

// ════════════════════════════════════════════════════════════════
//  TIPOS DE ESPACIO (FIRMAS SONORAS Y CONTEXTO ACCESIBLE)
// ════════════════════════════════════════════════════════════════
#define ROOM_TYPE_CLASSROOM  0   // Aula estándar
#define ROOM_TYPE_RESTROOM   1   // Baño accesible
#define ROOM_TYPE_STAIRS     2   // Escaleras / Ascensor (precaución)
#define ROOM_TYPE_OFFICE     3   // Secretaría / Conserjería / Dirección
#define ROOM_TYPE_EXIT       4   // Salida de emergencia / Evacuación

// ════════════════════════════════════════════════════════════════
//  COLA DE EVENTOS OFFLINE (RESILIENCIA SIN CONEXIÓN)
// ════════════════════════════════════════════════════════════════
#define OFFLINE_QUEUE_SIZE 25

struct QueuedEvent {
  char     tag[16];
  char     msg[64];
  uint8_t  level;
  uint32_t timestamp;
};

// ════════════════════════════════════════════════════════════════
//  ESTRUCTURA DE CONFIGURACIÓN DEL NODO
// ════════════════════════════════════════════════════════════════
struct NodeConfig {
  char     roomName[48];        // Ej: "Aula 104 - Informatica"
  char     roomCode[12];        // Ej: "104"
  uint16_t floor;               // Planta (ej: 1)
  char     building[32];        // Ej: "Edificio Principal"
  char     beaconUUID[37];      // UUID de la baliza iBeacon
  uint16_t major;               // Major iBeacon (Planta)
  uint16_t minor;               // Minor iBeacon (Número de Aula)
  int8_t   measuredPower;       // Potencia de referencia a 1m (-59 dBm)
  uint8_t  volume;              // Nivel de volumen (0 a 100%)
  uint16_t advIntervalMs;       // Intervalo de publicidad BLE en ms (ej: 100)
  char     wifiSSID[32];        // SSID Wi-Fi del centro
  char     wifiPassword[64];    // Contraseña Wi-Fi
  uint16_t configTimeoutSec;    // Timeout de Wi-Fi manual fuera de horario (ej: 300 s)

  // ── PROGRAMACIÓN HORARIA DE WI-FI ──────────
  uint8_t  wifiStartHour;       // Hora de encendido matutino (ej: 6 = 06:30)
  uint8_t  wifiStartMin;        // Minuto de encendido (ej: 30)
  uint8_t  wifiEndHour;         // Hora de apagado vespertino (ej: 20 = 20:30)
  uint8_t  wifiEndMin;          // Minuto de apagado (ej: 30)
  bool     wifiScheduleEnabled; // True = respetar horario escolar

  // ── INTEGRACIÓN FIREBASE ───────────────────
  char     firebaseHost[96];    // URL de Firebase Realtime Database
  char     firebaseAuth[64];    // Auth token / secreto
  bool     firebaseEnabled;     // True = sincronizar con Firebase

  // ── ACTUADORES Y HARDWARE DISPONIBLE ───────
  bool     hasBuzzer;           // True = zumbador/buzzer piezoeléctrico disponible
  bool     hasSpeaker;          // True = altavoz (I2S MAX98357A / DAC) disponible

  // ── ACCESIBILIDAD Y DETECCIÓN MANOS LIBRES ─
  uint8_t  roomType;            // ROOM_TYPE_* (aula, baño, escaleras, secretaría, salida)
  char     doorHint[48];        // Ej: "Puerta a la derecha, abre hacia fuera"
  char     accessNote[48];      // Ej: "Sin escalones, suelo liso"
  bool     hasBraille;          // True = placa Braille disponible junto a la puerta
  float    presenceMaxMeters;   // Distancia máxima para considerar "en clase" (ej: 10.0 m)
  uint8_t  presenceConfirmSec;  // Segundos en rango para confirmar presencia (ej: 4 s)
  uint16_t presenceExitSec;     // Segundos sin señal para marcar salida (ej: 45 s)
  float    pathLossExponent;    // Exponente RSSI->metros en interiores (ej: 2.4)
  bool     autoProximityScan;   // True = escanear pasivamente pulseras/tags y móviles BLE
  bool     announceEntrySound;  // False = entrada silenciosa en clase (máxima comodidad)
  char     studentNamePrefix[16]; // Prefijo BLE de dispositivos de alumnos (ej: "Guiak-S-")
  char     trackedTags[160];    // Lista "MAC=Nombre,MAC2=Nombre2" para pulseras/llaveros BLE

  // ── COORDENADAS GPS PARA NAVEGACIÓN HÍBRIDA (GPS -> BLE) ─
  double   latitude;            // Latitud WGS84 de la puerta/edificio
  double   longitude;           // Longitud WGS84 de la puerta/edificio
  bool     hasCoordinates;      // True si hay coordenadas GPS válidas configuradas
};

// ════════════════════════════════════════════════════════════════
//  PARÁMETROS DEL SISTEMA DE DETECCIÓN Y DIAGNÓSTICO
// ════════════════════════════════════════════════════════════════
#define COMPONENT_CHECK_INTERVAL_MS  20000 // Comprobación en bucle cada 20 segundos
#define COMPONENT_ALARM_DURATION_MS  5000  // Alarma de 5 segundos si falta algún componente crítico

// ════════════════════════════════════════════════════════════════
//  ESTADO Y VARIABLES GLOBALES
// ════════════════════════════════════════════════════════════════
extern NodeConfig nodeConfig;
extern bool isWifiActive;                 // True si la radio Wi-Fi está encendida
extern bool isManualWifiOverride;         // True si se forzó encendido manual fuera de horario
extern unsigned long manualOverrideStart; // Marca de tiempo de encendido manual
extern uint8_t batteryPercent;            // 0 - 100%
extern uint16_t batteryMillivolts;        // Ej: 3850 mV
extern bool isSoundPlaying;               // True mientras el amplificador/buzzer suena
extern bool lockdownMode;                 // True si el centro ordenó bloqueo de emergencia remoto
extern bool evacuationMode;               // True si hay evacuación activa (faro en salidas)

#endif // CONFIG_H
