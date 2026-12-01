// Geolocalisation de la piscine (TP geolocalisation).
// Position de depart dans config.h (LOCATION_LAT, LOCATION_LON), modifiable ensuite
// par l'API HTTP (PUT /gps), relue par le JSON de statut, le calcul du hotspot
// et GET /location/value?gps.

#ifndef LOCATION_H
#define LOCATION_H

// Valeurs de config.h
void location_init();

// Nouvelle position. Retourne false sans rien changer si lat n'est pas dans
// [-90, 90] ou lon dans [-180, 180]. Peut etre appelee depuis un handler HTTP.
bool location_set(double lat, double lon);

// Lecture coherente des deux valeurs (jamais une latitude neuve avec une longitude ancienne)
void location_get(double* lat, double* lon);

#endif
