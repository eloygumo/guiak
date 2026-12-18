#ifndef FIREBASE_CLIENT_H
#define FIREBASE_CLIENT_H

#include <Arduino.h>

// Inicializa el cliente Firebase Realtime Database
void firebaseInit();

// Bucle principal: sincroniza config, revisa comandos remotos, vacía cola offline y actualiza estado
void firebaseLoop();

// Sincroniza la configuración remota (incluye parámetros de proximidad, accesibilidad y lista de tags)
void firebaseSyncConfig();

// Comprueba y ejecuta órdenes remotas del centro (sonar, farol guía, evacuación, lockdown, etc.)
void firebaseCheckCommands();

// Envía un evento a Firebase (si no hay Wi-Fi, lo encola en memoria offline)
void firebasePushLog(const String& tag, const String& message, uint8_t level = 1);

// Registra la presencia manos libres de un estudiante (app BLE, pulsera/tag BLE o RFID)
void firebaseRecordStudentPresence(const String& studentId,
                                   const String& method,
                                   int rssi = 0,
                                   float distanceMeters = 0.0f,
                                   bool inClass = true);

// Registra la salida automática del estudiante al alejarse o dejar de responder
void firebaseRecordStudentExit(const String& studentId, const String& method);

// Envía una alerta urgente de solicitud de asistencia (SOS) para conserjería/profesorado
void firebasePushAssistanceAlert(const String& source);

// Vacía los eventos pendientes acumulados durante caídas de Wi-Fi
void firebaseFlushOfflineQueue();

// Actualiza el estado en vivo (batería, RSSI, alumnos en clase, modo evacuación, uptime)
void firebaseUpdateStatus();

// Auto-inicializa la estructura de este nodo en Firebase sin sobrescribir otros Arduinos
int firebaseBootstrapNode(bool force = false);

// Pausa temporalmente el bucle automático de Firebase durante el aprovisionamiento USB
void firebasePauseAutoLoop(unsigned long durationMs);

// Devuelve la clave efectiva de este nodo en /nodes/{key} (con protección anti-colisión)
String firebaseGetEffectiveNodeKey();
bool firebaseHasCollisionFallback();

#endif // FIREBASE_CLIENT_H
