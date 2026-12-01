#include "location.h"

#include "config.h"

#include <Arduino.h>

// Ecrites par le handler HTTP (tache reseau), lues par loop() et par les handlers.
// Un double fait 8 octets : sa copie n'est pas atomique, d'ou le verrou.
static portMUX_TYPE locationLock = portMUX_INITIALIZER_UNLOCKED;
static double latitude = LOCATION_LAT;
static double longitude = LOCATION_LON;

void location_init() {
    location_set(LOCATION_LAT, LOCATION_LON);
}

bool location_set(double lat, double lon) {
    // isfinite : refuse NaN et l'infini, que les comparaisons laisseraient passer
    if (!isfinite(lat) || !isfinite(lon) || lat < -90 || lat > 90 || lon < -180 || lon > 180) {
        return false;
    }

    portENTER_CRITICAL(&locationLock);
    latitude = lat;
    longitude = lon;
    portEXIT_CRITICAL(&locationLock);

    return true;
}

void location_get(double* lat, double* lon) {
    portENTER_CRITICAL(&locationLock);
    *lat = latitude;
    *lon = longitude;
    portEXIT_CRITICAL(&locationLock);
}
