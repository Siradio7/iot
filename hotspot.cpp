#include "hotspot.h"

#include "config.h"

#include <ArduinoJson.h>
#include <math.h>
#include <string.h>

#define RAYON_TERRE_KM 6371.0
#define IDENT_MAX 32              // caracteres maximum d'un identifiant de piscine (avec le '\0')

// Derniere publication connue d'une autre piscine
struct Piscine {
    bool used;
    char ident[IDENT_MAX];
    float temperature;
    double lat;
    double lon;
    unsigned long seen;           // instant (ms) de la derniere publication recue
};

static Piscine piscines[HOTSPOT_MAX_PISCINES];
static char self[IDENT_MAX] = "";
static volatile float radiusKm = HOTSPOT_RAYON_KM;   // ecrit par un handler HTTP, lu par loop()

void hotspot_init(const char* selfIdent) {
    strncpy(self, selfIdent, sizeof(self) - 1);
    self[sizeof(self) - 1] = '\0';

    for (int i = 0; i < HOTSPOT_MAX_PISCINES; i++) {
        piscines[i].used = false;
    }
}

static bool expired(const Piscine& p, unsigned long now) {
    return now - p.seen > HOTSPOT_EXPIRATION;
}

static double deg2rad(double degrees) {
    return degrees * M_PI / 180.0;
}

double hotspot_distance_km(double lat1, double lon1, double lat2, double lon2) {
    double dLat = deg2rad(lat2 - lat1);
    double dLon = deg2rad(lon2 - lon1);
    double a = sin(dLat / 2) * sin(dLat / 2)
             + cos(deg2rad(lat1)) * cos(deg2rad(lat2)) * sin(dLon / 2) * sin(dLon / 2);

    return 2 * RAYON_TERRE_KM * atan2(sqrt(a), sqrt(1 - a));
}

// Case de la piscine ident : la sienne si elle est connue, sinon une case libre
// ou expiree, sinon la plus ancienne (la table est pleine)
static Piscine* slot_for(const char* ident, unsigned long now) {
    Piscine* freeSlot = nullptr;
    Piscine* oldest = &piscines[0];

    for (int i = 0; i < HOTSPOT_MAX_PISCINES; i++) {
        Piscine& p = piscines[i];

        if (p.used && strcmp(p.ident, ident) == 0) {
            return &p;
        }

        if (freeSlot == nullptr && (!p.used || expired(p, now))) {
            freeSlot = &p;
        }

        if (p.seen < oldest->seen) {
            oldest = &p;
        }
    }

    return freeSlot != nullptr ? freeSlot : oldest;
}

bool hotspot_on_message(const char* payload, unsigned int length, unsigned long now) {
    // Seuls ident, temperature et position nous interessent : le filtre evite
    // d'allouer le reste du JSON (les autres groupes peuvent envoyer plus de champs)
    JsonDocument filter;
    filter["info"]["ident"] = true;
    filter["status"]["temperature"] = true;
    filter["location"]["gps"]["lat"] = true;
    filter["location"]["gps"]["lon"] = true;

    JsonDocument doc;

    if (deserializeJson(doc, payload, length, DeserializationOption::Filter(filter))) {
        return false;   // pas du JSON
    }

    const char* ident = doc["info"]["ident"];
    JsonVariant temperature = doc["status"]["temperature"];
    JsonVariant lat = doc["location"]["gps"]["lat"];
    JsonVariant lon = doc["location"]["gps"]["lon"];

    // Champs manquants ou mal typés : message d'un objet qui ne suit pas le modele
    if (ident == nullptr || ident[0] == '\0' || !temperature.is<float>() || !lat.is<double>() || !lon.is<double>()) {
        return false;
    }

    // Nos propres publications reviennent aussi (on est abonne au topic ou l'on publie)
    if (strcmp(ident, self) == 0) {
        return false;
    }

    float t = temperature.as<float>();
    double la = lat.as<double>();
    double lo = lon.as<double>();

    // Capteur absent (-127) ou position impossible : valeur inutilisable
    if (t <= -55 || t >= 125 || la < -90 || la > 90 || lo < -180 || lo > 180) {
        return false;
    }

    Piscine* p = slot_for(ident, now);
    p->used = true;
    strncpy(p->ident, ident, IDENT_MAX - 1);
    p->ident[IDENT_MAX - 1] = '\0';
    p->temperature = t;
    p->lat = la;
    p->lon = lo;
    p->seen = now;

    return true;
}

bool hotspot_compute(float temperature, double lat, double lon, unsigned long now,
                     int* neighbours, float* hottest) {
    float radius = radiusKm;
    int count = 0;
    float max = -1000;
    bool hotspot = true;

    for (int i = 0; i < HOTSPOT_MAX_PISCINES; i++) {
        const Piscine& p = piscines[i];

        if (!p.used || expired(p, now)) {
            continue;
        }

        if (hotspot_distance_km(lat, lon, p.lat, p.lon) > radius) {
            continue;
        }

        count++;

        if (p.temperature > max) {
            max = p.temperature;
        }

        // Strictement superieure : a egalite, aucune des deux n'est le hotspot
        if (p.temperature >= temperature) {
            hotspot = false;
        }
    }

    if (neighbours != nullptr) *neighbours = count;
    if (hottest != nullptr) *hottest = max;

    return hotspot;
}

bool hotspot_set_radius(float km) {
    if (!(km >= HOTSPOT_RAYON_MIN && km <= HOTSPOT_RAYON_MAX)) {
        return false;
    }

    radiusKm = km;

    return true;
}

float hotspot_radius() {
    return radiusKm;
}

int hotspot_known(unsigned long now) {
    int count = 0;

    for (int i = 0; i < HOTSPOT_MAX_PISCINES; i++) {
        if (piscines[i].used && !expired(piscines[i], now)) {
            count++;
        }
    }

    return count;
}
