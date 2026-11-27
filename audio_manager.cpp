#include "audio_manager.h"
#include "config.h"

static bool guidanceActive = false;
static unsigned long guidanceStartMs = 0;
static unsigned long guidanceDurationMs = 20000;
static unsigned long lastGuidancePulseMs = 0;
static unsigned long lastBeaconTriggerMs = 0;
static unsigned long lastEvacPulseMs = 0;

const unsigned long GUIDANCE_PULSE_INTERVAL_MS = 1200; // Pulso de localización cada 1.2 s
const unsigned long EVAC_PULSE_INTERVAL_MS     = 1400; // Pulso de salida de emergencia cada 1.4 s
const unsigned long DOUBLE_TRIGGER_BOOST_MS    = 5000; // Doble activación en <5s => Boost 100%

#if defined(ARDUINO_UNOR4_WIFI)
// ════════════════════════════════════════════════════════════════
//  AUDIO PARA ARDUINO UNO R4 WIFI (Buzzer piezoeléctrico / Altavoz)
// ════════════════════════════════════════════════════════════════
void audioInit() {
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);
}

void audioPowerDown() {
  noTone(BUZZER_PIN);
  digitalWrite(BUZZER_PIN, LOW);
  isSoundPlaying = false;
}

void playToneI2S(uint16_t freqHz, uint16_t durationMs, uint8_t volumePercent) {
  (void)volumePercent;
  if (!nodeConfig.hasBuzzer && !nodeConfig.hasSpeaker) {
#if defined(LED_STATUS_PIN) && (LED_STATUS_PIN >= 0)
    digitalWrite(LED_STATUS_PIN, HIGH);
    delay(durationMs > 60 ? 60 : durationMs);
    digitalWrite(LED_STATUS_PIN, LOW);
#endif
    return;
  }
  if (freqHz == 0 || durationMs == 0) return;

  isSoundPlaying = true;
  tone(BUZZER_PIN, freqHz, durationMs);
  delay(durationMs);
  audioPowerDown();
}

bool isAudioReady() {
  return (nodeConfig.hasBuzzer || nodeConfig.hasSpeaker);
}

#else
// ════════════════════════════════════════════════════════════════
//  AUDIO NATIVO ESP32-S3 (I2S Digital MAX98357A con corte a 0 uA)
// ════════════════════════════════════════════════════════════════
#include "driver/i2s.h"
#include <math.h>

#define I2S_PORT          I2S_NUM_0
#define I2S_SAMPLE_RATE   22050

static bool i2sInstalled = false;

void audioInit() {
  pinMode(I2S_SD_PIN, OUTPUT);
  digitalWrite(I2S_SD_PIN, LOW); // 0 uA en reposo

  if (!i2sInstalled) {
    i2s_config_t i2s_config = {
      .mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX),
      .sample_rate = I2S_SAMPLE_RATE,
      .bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT,
      .channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT,
      .communication_format = I2S_COMM_FORMAT_STAND_I2S,
      .intr_alloc_flags = ESP_INTR_FLAG_LEVEL1,
      .dma_buf_count = 4,
      .dma_buf_len = 256,
      .use_apll = false,
      .tx_desc_auto_clear = true,
      .fixed_mclk = 0
    };

    i2s_pin_config_t pin_config = {
      .bck_io_num = I2S_BCLK_PIN,
      .ws_io_num = I2S_LRC_PIN,
      .data_out_num = I2S_DIN_PIN,
      .data_in_num = I2S_PIN_NO_CHANGE
    };

    if (i2s_driver_install(I2S_PORT, &i2s_config, 0, NULL) == ESP_OK) {
      i2s_set_pin(I2S_PORT, &pin_config);
      i2sInstalled = true;
    }
  }

  audioPowerDown();
}

void audioPowerDown() {
  digitalWrite(I2S_SD_PIN, LOW);
  isSoundPlaying = false;
}

bool isAudioReady() {
  return i2sInstalled;
}

// Síntesis psicoacústica: fundamental + armónicos suaves + ataque percusivo corto
// (mucho más fácil de localizar espacialmente en pasillos que una senoidal pura)
void playToneI2S(uint16_t freqHz, uint16_t durationMs, uint8_t volumePercent) {
  if (!i2sInstalled || freqHz == 0 || durationMs == 0) return;

  isSoundPlaying = true;
  digitalWrite(I2S_SD_PIN, HIGH);
  delay(8);

  volumePercent = constrain(volumePercent, 0, 100);
  int16_t maxAmplitude = (int16_t)((32767.0f * (volumePercent / 100.0f)) * 0.72f);

  size_t totalSamples = (I2S_SAMPLE_RATE * durationMs) / 1000;
  // Ataque rápido (~8 ms = 176 muestras) para mejorar la localización interaural (ITD)
  size_t attackSamples = (I2S_SAMPLE_RATE * 8) / 1000;
  if (attackSamples > totalSamples / 4) attackSamples = totalSamples / 4;
  if (attackSamples == 0) attackSamples = 1;
  size_t decaySamples = totalSamples / 3;
  if (decaySamples == 0) decaySamples = 1;

  const size_t CHUNK_SIZE = 128;
  int16_t buffer[CHUNK_SIZE * 2];

  float phase = 0.0f;
  float phaseStep = (2.0f * (float)M_PI * freqHz) / (float)I2S_SAMPLE_RATE;

  size_t samplesGenerated = 0;
  while (samplesGenerated < totalSamples) {
    size_t chunk = CHUNK_SIZE;
    if (samplesGenerated + chunk > totalSamples) {
      chunk = totalSamples - samplesGenerated;
    }

    for (size_t i = 0; i < chunk; i++) {
      size_t currentSample = samplesGenerated + i;
      float env = 1.0f;
      if (currentSample < attackSamples) {
        env = (float)currentSample / (float)attackSamples;
      } else if (currentSample > totalSamples - decaySamples) {
        env = (float)(totalSamples - currentSample) / (float)decaySamples;
      }

      // Mezcla armónica tipo campana/marimba (fundamental 72% + 2o armónico 20% + 3er armónico 8%)
      float wave = 0.72f * sinf(phase) +
                   0.20f * sinf(phase * 2.0f) +
                   0.08f * sinf(phase * 3.0f);

      int16_t sampleVal = (int16_t)(wave * maxAmplitude * env);
      phase += phaseStep;
      if (phase >= 2.0f * (float)M_PI) phase -= 2.0f * (float)M_PI;

      buffer[i * 2]     = sampleVal;
      buffer[i * 2 + 1] = sampleVal;
    }

    size_t bytesWritten = 0;
    i2s_write(I2S_PORT, buffer, chunk * 2 * sizeof(int16_t), &bytesWritten, portMAX_DELAY);
    samplesGenerated += chunk;
  }

  delay(20);
  audioPowerDown();
}
#endif

static uint8_t resolveBeaconVolume() {
  uint8_t baseVol = (nodeConfig.volume > 0) ? nodeConfig.volume : 80;
  unsigned long now = millis();
  // Si se solicita de nuevo en menos de 5 segundos (pasillo ruidoso), activar Boost al 100%
  if (lastBeaconTriggerMs > 0 && (now - lastBeaconTriggerMs) < DOUBLE_TRIGGER_BOOST_MS) {
    lastBeaconTriggerMs = now;
    return 100;
  }
  lastBeaconTriggerMs = now;
  return baseVol;
}

static void playRoomSignaturePulse(uint8_t vol) {
  switch (nodeConfig.roomType) {
    case ROOM_TYPE_RESTROOM:
      // Baño accesible: cadencia suave de 3 notas cortas
      playToneI2S(784,  85, vol); // G5
      delay(35);
      playToneI2S(988,  85, vol); // B5
      delay(35);
      playToneI2S(784, 130, vol); // G5
      break;

    case ROOM_TYPE_STAIRS:
      // Escaleras / Ascensor: par descendente de precaución clara
      playToneI2S(740, 110, vol); // F#5
      delay(45);
      playToneI2S(554, 170, vol); // C#5
      break;

    case ROOM_TYPE_OFFICE:
      // Secretaría / Conserjería: tríada cálida ascendente
      playToneI2S(523,  80, vol); // C5
      delay(30);
      playToneI2S(659,  80, vol); // E5
      delay(30);
      playToneI2S(784, 150, vol); // G5
      break;

    case ROOM_TYPE_EXIT:
      // Salida de emergencia: doble pulso brillante de alta claridad
      playToneI2S(1046, 100, 100); // C6
      delay(40);
      playToneI2S(1568, 180, 100); // G6
      break;

    case ROOM_TYPE_CLASSROOM:
    default:
      // Aula estándar: quinta armónica limpia fácil de triangular
      playToneI2S(880,  110, vol); // A5
      delay(45);
      playToneI2S(1320, 190, vol); // E6
      break;
  }
  audioPowerDown();
}

// ════════════════════════════════════════════════════════════════
//  PATRONES ACÚSTICOS DE ORIENTACIÓN Y CONFIRMACIÓN
// ════════════════════════════════════════════════════════════════
void playAcousticBeacon() {
  uint8_t vol = resolveBeaconVolume();
  playRoomSignaturePulse(vol);
}

void startGuidanceBeacon(uint16_t durationSec) {
  if (durationSec < 3) durationSec = 3;
  if (durationSec > 60) durationSec = 60;
  guidanceActive = true;
  guidanceStartMs = millis();
  guidanceDurationMs = (unsigned long)durationSec * 1000UL;
  lastGuidancePulseMs = 0; // Disparar el primer pulso de inmediato en audioLoop()
}

void stopGuidanceBeacon() {
  guidanceActive = false;
}

bool isGuidanceBeaconActive() {
  return guidanceActive;
}

void audioLoop() {
  unsigned long now = millis();

  // 1. Modo Evacuación: las salidas emiten faro continuo de alta visibilidad sonora
  if (evacuationMode) {
    if (now - lastEvacPulseMs >= EVAC_PULSE_INTERVAL_MS) {
      lastEvacPulseMs = now;
      if (nodeConfig.roomType == ROOM_TYPE_EXIT) {
        playToneI2S(1046, 110, 100);
        delay(45);
        playToneI2S(1568, 180, 100);
      } else {
        // En aulas normales, aviso breve de evacuación sin saturar el pasillo
        playToneI2S(988, 120, 95);
        delay(50);
        playToneI2S(784, 140, 95);
      }
      audioPowerDown();
    }
    return;
  }

  // 2. Modo Farol / Guía Continua (para triangular la puerta caminando)
  if (guidanceActive) {
    if (now - guidanceStartMs >= guidanceDurationMs) {
      guidanceActive = false;
      return;
    }
    if (lastGuidancePulseMs == 0 || (now - lastGuidancePulseMs >= GUIDANCE_PULSE_INTERVAL_MS)) {
      lastGuidancePulseMs = now;
      uint8_t vol = (nodeConfig.volume > 0) ? nodeConfig.volume : 80;
      playRoomSignaturePulse(vol);
    }
  }
}

void playArrivalChime() {
  uint8_t vol = (nodeConfig.volume > 0) ? nodeConfig.volume : 80;
  playToneI2S(523,  90, vol); // C5
  delay(25);
  playToneI2S(659,  90, vol); // E5
  delay(25);
  playToneI2S(784, 160, vol); // G5
  audioPowerDown();
}

void playSuccessChime() {
  uint8_t vol = (nodeConfig.volume > 0) ? nodeConfig.volume : 80;
  playToneI2S(1046,  75, vol); // C6
  delay(35);
  playToneI2S(1318, 130, vol); // E6
  audioPowerDown();
}

void playWarningChime() {
  uint8_t vol = (nodeConfig.volume > 0) ? nodeConfig.volume : 80;
  playToneI2S(440, 140, vol);
  delay(70);
  playToneI2S(349, 220, vol);
  audioPowerDown();
}

void playWifiToggleChime(bool enabled) {
  uint8_t vol = (nodeConfig.volume > 0) ? nodeConfig.volume : 80;
  if (enabled) {
    playToneI2S(659, 80, vol);
    delay(30);
    playToneI2S(988, 120, vol);
  } else {
    playToneI2S(988, 80, vol);
    delay(30);
    playToneI2S(494, 130, vol);
  }
  audioPowerDown();
}

void playSosConfirmChime() {
  uint8_t vol = 100;
  for (int i = 0; i < 3; i++) {
    playToneI2S(1175, 90, vol); // D6 triple pulso inequívoco
    delay(55);
  }
  audioPowerDown();
}
