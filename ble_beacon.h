#ifndef BLE_BEACON_H
#define BLE_BEACON_H

#include <Arduino.h>

extern bool isBleAvailable;

// Inicializa el subsistema Bluetooth BLE (Baliza + Ping-Pong GATT + Escáner pasivo de proximidad)
void bleBeaconInit();

// Actualiza la característica CHAR_INFO_UUID cuando cambian los metadatos en Firebase
void bleRefreshInfoCharacteristic();

// Actualiza el nivel de batería en la característica BLE
void bleUpdateBatteryLevel(uint8_t percent);

// Detiene temporalmente la radio BLE
void bleStop();

// Reinicia la publicidad BLE
void bleStart();

// Procesa eventos BLE entrantes, respuestas ping-pong y ciclos de escaneo pasivo sin bloquear
void bleLoop();

#endif // BLE_BEACON_H
