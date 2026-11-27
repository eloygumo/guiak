#ifndef PROXIMITY_TRACKER_H
#define PROXIMITY_TRACKER_H

#include <Arduino.h>
#include "config.h"

enum PresenceState : uint8_t {
  PRESENCE_NONE     = 0,
  PRESENCE_NEAR     = 1, // En rango pero esperando confirmación (evita falsos positivos de pasillo)
  PRESENCE_IN_CLASS = 2  // Confirmado dentro del aula
};

// Inicializa la tabla de seguimiento manos libres
void proximityInit();

// Convierte un valor RSSI (dBm) en distancia aproximada en metros usando calibración del aula
float proximityEstimateMeters(int rssi);

// Comprueba si un dispositivo BLE escaneado pertenece a un alumno autorizado
// (por lista de pulseras/tags MAC, por UUID de servicio alumno 0xFD10 o por prefijo de nombre)
bool proximityMatchBleDevice(const String& macAddr,
                             const String& localName,
                             bool hasGuiakStudentSvc,
                             String& outStudentId);

// Registra una lectura de proximidad (seguro para llamar desde callbacks BLE o escaneo pasivo)
// method: "BLE_APP" (respuesta automática móvil), "BLE_TAG" (pulsera/llavero), "BLE_SCAN" o "RFID"
void proximityReportSighting(const String& studentId, const String& method, int rssi);

// Bucle principal no bloqueante: confirma entradas, envía latidos de presencia y detecta salidas
void proximityLoop();

// Construye la respuesta instantánea (ACK BLE) para devolver al móvil de la alumna
String proximityBuildAckPayload(const String& studentId);

// Devuelve cuántos alumnos están actualmente confirmados dentro del aula
uint8_t proximityGetInClassCount();

#endif // PROXIMITY_TRACKER_H
