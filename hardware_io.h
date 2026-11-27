#ifndef HARDWARE_IO_H
#define HARDWARE_IO_H

#include <Arduino.h>

#if __has_include(<MFRC522.h>)
#include <MFRC522.h>
#define GUIAK_HAS_MFRC522_LIB 1
extern MFRC522 mfrc522;
#else
#define GUIAK_HAS_MFRC522_LIB 0
#endif

extern bool isRfidAvailable;

// Inicializa periféricos de entrada y salida (Botón accesible + RFID opcional)
void hardwareInit();

// Comprueba gestos del botón físico accesible (1 toque=baliza, 2=farol, 3=SOS, largo=Wi-Fi)
void checkConfigButton();

// Comprueba de forma no bloqueante si hay una tarjeta RFID presente (opcional)
void handleRFID();

// Comprueba si el lector RFID MFRC522 está conectado físicamente al bus SPI
bool checkRFIDConnected();

#endif // HARDWARE_IO_H
