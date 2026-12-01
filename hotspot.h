// Service "hotspot" calcule "at the edge" (TP geolocalisation, TODO 2).
//
// L'ESP est abonne au topic des piscines (uca/iot/piscine) : il garde la derniere
// temperature et la position de chaque AUTRE piscine, puis decide lui-meme s'il est
// un hotspot, sans serveur central :
//
//   hotspot = ma temperature est strictement superieure a celle de toutes les
//             autres piscines situees a moins de rayon km (distance de Haversine).
//
// Sans aucune voisine dans le rayon, la piscine est un hotspot (aucune n'est plus chaude).
// Une piscine qui ne publie plus depuis HOTSPOT_EXPIRATION ms est oubliee.
//
// Ce module ne depend pas d'Arduino (l'heure est passee en parametre) : il peut etre
// teste sur un ordinateur.

#ifndef HOTSPOT_H
#define HOTSPOT_H

// Identifiant de notre piscine (info.ident) : nos propres messages sont ignores
void hotspot_init(const char* selfIdent);

// Message recu sur le topic des piscines (statut JSON d'un ESP).
// Retourne true s'il a ete retenu (autre piscine, champs utiles presents et valides).
bool hotspot_on_message(const char* payload, unsigned int length, unsigned long now);

// Decision pour notre piscine. neighbours (optionnel) recoit le nombre de piscines
// dans le rayon, hottest (optionnel) la temperature la plus haute parmi elles.
bool hotspot_compute(float temperature, double lat, double lon, unsigned long now,
                     int* neighbours, float* hottest);

// Rayon de voisinage en km. hotspot_set_radius retourne false si hors limites
// (HOTSPOT_RAYON_MIN a HOTSPOT_RAYON_MAX). Peut etre appele depuis un handler HTTP.
bool hotspot_set_radius(float km);
float hotspot_radius();

// Nombre de piscines connues (non expirees)
int hotspot_known(unsigned long now);

// Distance en km entre deux points GPS (formule de Haversine)
double hotspot_distance_km(double lat1, double lon1, double lat2, double lon2);

#endif
