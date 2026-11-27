#include "proximity_tracker.h"
#include "firebase_client.h"
#include "audio_manager.h"
#include "utils.h"
#include <math.h>
#include <string.h>

struct TrackedStudent {
  bool          active;
  char          studentId[28];
  char          method[14];
  float         smoothedRssi;
  float         estimatedMeters;
  int           lastRawRssi;
  uint8_t       hitsInRange;
  PresenceState state;
  bool          pendingEnterSync;
  bool          pendingHeartbeat;
  unsigned long firstInRangeMs;
  unsigned long outOfRangeSinceMs;
  unsigned long lastSeenMs;
  unsigned long lastFirebaseSyncMs;
};

static TrackedStudent students[MAX_TRACKED_STUDENTS];

const float         RSSI_EMA_ALPHA          = 0.35f; // Suavizado exponencial para filtrar rebotes en pasillo
const float         EXIT_HYSTERESIS_FACTOR  = 1.35f; // Margen de salida (+35%) para no parpadear en el borde
const float         IMMEDIATE_ARRIVAL_M     = 2.5f;  // < 2.5m confirma llegada al instante y silencia farol
const unsigned long HEARTBEAT_SYNC_MS       = 30000; // Actualización periódica en Firebase mientras está en clase
const unsigned long OUT_OF_RANGE_EXIT_MS    = 8000;  // 8s claramente fuera de rango para marcar salida

static void sanitizeId(const String& raw, char* outBuf, size_t outSize) {
  String s = raw;
  s.trim();
  s.replace(" ", "_");
  s.replace("/", "_");
  s.replace(".", "_");
  s.replace("|", "_");
  s.replace(":", "");
  if (s.length() >= outSize) {
    s = s.substring(0, outSize - 1);
  }
  s.toCharArray(outBuf, outSize);
}

static String normalizeMac(const String& mac) {
  String m = mac;
  m.trim();
  m.toUpperCase();
  m.replace("-", ":");
  return m;
}

static int findStudentSlot(const char* cleanId) {
  for (int i = 0; i < MAX_TRACKED_STUDENTS; i++) {
    if (students[i].active && strcmp(students[i].studentId, cleanId) == 0) {
      return i;
    }
  }
  return -1;
}

static int allocateStudentSlot(const char* cleanId) {
  int freeIdx = -1;
  int oldestIdx = 0;
  unsigned long oldestMs = 0xFFFFFFFFUL;

  for (int i = 0; i < MAX_TRACKED_STUDENTS; i++) {
    if (!students[i].active) {
      freeIdx = i;
      break;
    }
    if (students[i].lastSeenMs < oldestMs) {
      oldestMs = students[i].lastSeenMs;
      oldestIdx = i;
    }
  }

  int idx = (freeIdx >= 0) ? freeIdx : oldestIdx;
  memset(&students[idx], 0, sizeof(TrackedStudent));
  students[idx].active = true;
  strncpy(students[idx].studentId, cleanId, sizeof(students[idx].studentId) - 1);
  students[idx].state = PRESENCE_NONE;
  return idx;
}

void proximityInit() {
  memset(students, 0, sizeof(students));
}

float proximityEstimateMeters(int rssi) {
  if (rssi >= 0 || rssi < -115) {
    return 99.9f;
  }
  float txPower = (float)((nodeConfig.measuredPower < -30 && nodeConfig.measuredPower > -95)
                          ? nodeConfig.measuredPower
                          : BEACON_MEASURED_POWER);
  float n = (nodeConfig.pathLossExponent >= 1.5f && nodeConfig.pathLossExponent <= 4.5f)
            ? nodeConfig.pathLossExponent
            : DEFAULT_PATH_LOSS_EXPONENT;

  float exponent = (txPower - (float)rssi) / (10.0f * n);
  float meters = powf(10.0f, exponent);
  if (meters < 0.2f) meters = 0.2f;
  if (meters > 50.0f) meters = 50.0f;
  return meters;
}

bool proximityMatchBleDevice(const String& macAddr,
                             const String& localName,
                             bool hasGuiakStudentSvc,
                             String& outStudentId) {
  String normMac = normalizeMac(macAddr);

  // 1. Comprobar lista explícita de pulseras/llaveros BLE (formato: "AA:BB:CC:DD:EE:FF=Lucia,11:22:33:44:55:66=Ana")
  if (strlen(nodeConfig.trackedTags) > 0 && normMac.length() > 0) {
    String tags = String(nodeConfig.trackedTags);
    int start = 0;
    while (start < (int)tags.length()) {
      int comma = tags.indexOf(',', start);
      String entry = (comma == -1) ? tags.substring(start) : tags.substring(start, comma);
      entry.trim();
      if (entry.length() > 0) {
        int eq = entry.indexOf('=');
        String entryMac = (eq == -1) ? entry : entry.substring(0, eq);
        String entryName = (eq == -1) ? "" : entry.substring(eq + 1);
        entryMac = normalizeMac(entryMac);
        entryName.trim();
        if (entryMac == normMac) {
          if (entryName.length() > 0) {
            outStudentId = entryName;
          } else {
            String compact = normMac;
            compact.replace(":", "");
            outStudentId = "Tag_" + compact;
          }
          return true;
        }
      }
      if (comma == -1) break;
      start = comma + 1;
    }
  }

  // 2. Comprobar prefijos reservados de dispositivos de alumnos Guiak (móvil en segundo plano o pulsera configurada)
  String trimmedName = localName;
  trimmedName.trim();

  if (trimmedName.length() > 0) {
    // Evitar confundir otros nodos de aula ("Guiak-104", "Guiak-Node-...")
    String prefix = String(nodeConfig.studentNamePrefix);
    prefix.trim();
    if (prefix.length() > 0 && trimmedName.startsWith(prefix)) {
      String idPart = trimmedName.substring(prefix.length());
      idPart.trim();
      outStudentId = (idPart.length() > 0) ? idPart : trimmedName;
      return true;
    }
    if (trimmedName.startsWith("Guiak-User-")) {
      String idPart = trimmedName.substring(11);
      idPart.trim();
      outStudentId = (idPart.length() > 0) ? idPart : trimmedName;
      return true;
    }
    if (trimmedName.startsWith("GUIAK-ALU-")) {
      String idPart = trimmedName.substring(10);
      idPart.trim();
      outStudentId = (idPart.length() > 0) ? idPart : trimmedName;
      return true;
    }
  }

  // 3. Comprobar anuncio explícito del servicio BLE de estudiante Guiak (UUID 0xFD10)
  if (hasGuiakStudentSvc) {
    if (trimmedName.length() > 0) {
      outStudentId = trimmedName;
    } else if (normMac.length() > 0) {
      String compact = normMac;
      compact.replace(":", "");
      outStudentId = "Stu_" + compact;
    } else {
      outStudentId = "Guiak_Student";
    }
    return true;
  }

  return false;
}

void proximityReportSighting(const String& studentId, const String& method, int rssi) {
  char cleanId[28];
  sanitizeId(studentId, cleanId, sizeof(cleanId));
  if (cleanId[0] == '\0') return;

  unsigned long now = millis();
  int idx = findStudentSlot(cleanId);
  bool isNew = false;
  if (idx < 0) {
    idx = allocateStudentSlot(cleanId);
    isNew = true;
  }

  TrackedStudent& st = students[idx];
  strncpy(st.method, method.c_str(), sizeof(st.method) - 1);
  st.method[sizeof(st.method) - 1] = '\0';
  st.lastSeenMs = now;

  // Si es RFID o no hay RSSI válido (ej. app antigua sin RSSI), asumir presencia directa a 0.5 m
  bool isRfid = (method == "RFID");
  bool hasValidRssi = (!isRfid && rssi < 0 && rssi > -115);

  if (isRfid) {
    st.smoothedRssi = (float)nodeConfig.measuredPower;
    st.lastRawRssi = nodeConfig.measuredPower;
    st.estimatedMeters = 0.5f;
  } else if (hasValidRssi) {
    st.lastRawRssi = rssi;
    if (isNew || st.smoothedRssi == 0.0f) {
      st.smoothedRssi = (float)rssi;
    } else {
      st.smoothedRssi = (RSSI_EMA_ALPHA * (float)rssi) + ((1.0f - RSSI_EMA_ALPHA) * st.smoothedRssi);
    }
    st.estimatedMeters = proximityEstimateMeters((int)roundf(st.smoothedRssi));
  } else {
    // Ping BLE antiguo sin RSSI incluido: asumir dentro del rango de la puerta
    st.lastRawRssi = -60;
    st.smoothedRssi = -60.0f;
    st.estimatedMeters = 1.5f;
  }

  float maxRange = (nodeConfig.presenceMaxMeters >= 2.0f && nodeConfig.presenceMaxMeters <= 30.0f)
                   ? nodeConfig.presenceMaxMeters
                   : DEFAULT_PRESENCE_MAX_METERS;
  float exitRange = maxRange * EXIT_HYSTERESIS_FACTOR;

  if (st.estimatedMeters <= maxRange) {
    st.outOfRangeSinceMs = 0;
    if (st.hitsInRange < 255) st.hitsInRange++;

    if (st.state == PRESENCE_NONE) {
      st.state = PRESENCE_NEAR;
      st.firstInRangeMs = now;
    }

    // Confirmación instantánea si está muy cerca (< 2.5 m) o pasa RFID
    unsigned long confirmMs = (unsigned long)nodeConfig.presenceConfirmSec * 1000UL;
    bool instantConfirm = (isRfid || st.estimatedMeters <= IMMEDIATE_ARRIVAL_M);
    bool timeConfirmed  = (st.hitsInRange >= 2 && (now - st.firstInRangeMs >= confirmMs));

    if (st.state == PRESENCE_NEAR && (instantConfirm || timeConfirmed)) {
      st.state = PRESENCE_IN_CLASS;
      st.pendingEnterSync = true;
    } else if (st.state == PRESENCE_IN_CLASS && (now - st.lastFirebaseSyncMs >= HEARTBEAT_SYNC_MS)) {
      st.pendingHeartbeat = true;
    }
  } else if (st.state == PRESENCE_IN_CLASS && st.estimatedMeters > exitRange) {
    if (st.outOfRangeSinceMs == 0) {
      st.outOfRangeSinceMs = now;
    }
  } else if (st.state == PRESENCE_NEAR && st.estimatedMeters > exitRange) {
    // Salió del pasillo antes de confirmar entrada en clase
    st.state = PRESENCE_NONE;
    st.hitsInRange = 0;
    st.firstInRangeMs = 0;
  }
}

void proximityLoop() {
  unsigned long now = millis();
  unsigned long exitTimeoutMs = (unsigned long)(nodeConfig.presenceExitSec >= 10
                                                ? nodeConfig.presenceExitSec
                                                : DEFAULT_PRESENCE_EXIT_SEC) * 1000UL;
  unsigned long confirmMs = (unsigned long)nodeConfig.presenceConfirmSec * 1000UL;
  float maxRange = (nodeConfig.presenceMaxMeters >= 2.0f && nodeConfig.presenceMaxMeters <= 30.0f)
                   ? nodeConfig.presenceMaxMeters
                   : DEFAULT_PRESENCE_MAX_METERS;

  for (int i = 0; i < MAX_TRACKED_STUDENTS; i++) {
    TrackedStudent& st = students[i];
    if (!st.active) continue;

    // 1. Confirmación por tiempo si sigue detectado recientemente dentro del rango
    if (st.state == PRESENCE_NEAR &&
        st.estimatedMeters <= maxRange &&
        (now - st.lastSeenMs) < 12000 &&
        (now - st.firstInRangeMs) >= confirmMs) {
      st.state = PRESENCE_IN_CLASS;
      st.pendingEnterSync = true;
    }

    // 2. Sincronización de ENTRADA confirmada en clase
    if (st.pendingEnterSync) {
      st.pendingEnterSync = false;
      st.lastFirebaseSyncMs = now;

      addLog("PROXIMIDAD",
             "EN CLASE (automatico): " + String(st.studentId) +
             " [" + String(st.method) + "] ~" + String(st.estimatedMeters, 1) +
             " m (RSSI " + String((int)roundf(st.smoothedRssi)) + " dBm)",
             LOG_INFO);

      // Si el farol acústico estaba sonando para guiarla, apagarlo al llegar a la puerta
      if (isGuidanceBeaconActive() && st.estimatedMeters <= IMMEDIATE_ARRIVAL_M) {
        stopGuidanceBeacon();
        playArrivalChime();
      } else if (nodeConfig.announceEntrySound) {
        playArrivalChime();
      }

      firebaseRecordStudentPresence(String(st.studentId),
                                    String(st.method),
                                    (int)roundf(st.smoothedRssi),
                                    st.estimatedMeters,
                                    true);
    }

    // 3. Latido periódico en clase (para actualizar distancia y desempate entre aulas)
    if (st.pendingHeartbeat && st.state == PRESENCE_IN_CLASS) {
      st.pendingHeartbeat = false;
      st.lastFirebaseSyncMs = now;
      firebaseRecordStudentPresence(String(st.studentId),
                                    String(st.method),
                                    (int)roundf(st.smoothedRssi),
                                    st.estimatedMeters,
                                    true);
    }

    // 4. Detección automática de SALIDA del aula (por timeout o alejamiento sostenido)
    bool timedOut = (now - st.lastSeenMs >= exitTimeoutMs);
    bool walkedAway = (st.state == PRESENCE_IN_CLASS &&
                       st.outOfRangeSinceMs > 0 &&
                       (now - st.outOfRangeSinceMs >= OUT_OF_RANGE_EXIT_MS));

    if (timedOut || walkedAway) {
      if (st.state == PRESENCE_IN_CLASS) {
        addLog("PROXIMIDAD",
               "SALIDA automatica del aula: " + String(st.studentId) +
               (walkedAway ? " (fuera de rango)" : " (sin senal)"),
               LOG_INFO);
        firebaseRecordStudentExit(String(st.studentId), String(st.method));
      }
      st.active = false;
      st.state = PRESENCE_NONE;
    }
  }
}

String proximityBuildAckPayload(const String& studentId) {
  char cleanId[28];
  sanitizeId(studentId, cleanId, sizeof(cleanId));
  int idx = findStudentSlot(cleanId);

  String status = "NEAR";
  float dist = 0.0f;
  if (idx >= 0) {
    dist = students[idx].estimatedMeters;
    if (students[idx].state == PRESENCE_IN_CLASS) {
      status = "IN_CLASS";
    }
  }

  // Formato compacto: ESTADO|codigoAula|metros|pistaPuerta
  String ack = status + "|" + String(nodeConfig.roomCode) + "|" + String(dist, 1) + "|" + String(nodeConfig.doorHint);
  return ack;
}

uint8_t proximityGetInClassCount() {
  uint8_t count = 0;
  for (int i = 0; i < MAX_TRACKED_STUDENTS; i++) {
    if (students[i].active && students[i].state == PRESENCE_IN_CLASS) {
      count++;
    }
  }
  return count;
}
