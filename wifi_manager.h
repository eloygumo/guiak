#ifndef WIFI_MANAGER_H
#define WIFI_MANAGER_H

#include <Arduino.h>

// Inicializa el servicio de Wi-Fi respetando el horario escolar (06:30 a 20:30)
void wifiServiceInit();

// Gestiona reconexión, sincronización NTP y ciclo de encendido/apagado programado
void handleWifiService();

// Enciende la radio Wi-Fi en modo estación (STA) para sincronizar con Firebase
void startWifiService(bool isManual = false);

// Apaga la radio Wi-Fi para ahorro de energía fuera de horario
void stopWifiService();

// Comprueba si la hora actual está dentro del intervalo escolar programado
bool isWithinWifiSchedule();

#endif // WIFI_MANAGER_H
