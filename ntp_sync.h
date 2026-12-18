#ifndef NTP_SYNC_H
#define NTP_SYNC_H

#include <Arduino.h>

// Sincroniza la hora del nodo mediante SNTP/WiFiS3 (GMT+1 España)
bool ntpSync(int gmtOffsetSec = 3600, int daylightOffsetSec = 0);

#endif // NTP_SYNC_H
