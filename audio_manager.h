#ifndef AUDIO_MANAGER_H
#define AUDIO_MANAGER_H

#include <Arduino.h>

// Inicializa el subsistema de audio (I2S MAX98357A en ESP32-S3 o Buzzer/DAC en UNO R4)
void audioInit();

// Bucle no bloqueante: gestiona el farol acústico continuo y el modo evacuación
void audioLoop();

// Reproduce la baliza acústica adaptada al tipo de espacio (con boost automático si se repite rápido)
void playAcousticBeacon();

// Inicia/detiene el modo "Farol Acústico" (pulsos rítmicos de localización no bloqueantes)
void startGuidanceBeacon(uint16_t durationSec = 20);
void stopGuidanceBeacon();
bool isGuidanceBeaconActive();

// Reproduce un acorde de confirmación de llegada
void playArrivalChime();

// Reproduce un tono de confirmación de acceso / acción exitosa
void playSuccessChime();

// Reproduce un tono de aviso / error / lockdown
void playWarningChime();

// Confirmación sonora diferenciada para encendido/apagado de Wi-Fi (sin depender de LEDs)
void playWifiToggleChime(bool enabled);

// Confirmación sonora de llamada de asistencia (SOS) enviada
void playSosConfirmChime();

// Genera y reproduce un tono optimizado para localización espacial (armónicos + ataque percusivo)
void playToneI2S(uint16_t freqHz, uint16_t durationMs, uint8_t volumePercent = 80);

// Apaga manualmente el amplificador a 0 uA
void audioPowerDown();

// Comprueba si el subsistema de audio está inicializado y listo
bool isAudioReady();

#endif // AUDIO_MANAGER_H
