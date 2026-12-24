// Parametres du projet : seuils, PWM, detection incendie, cadence et champs du JSON.

#ifndef CONFIG_H
#define CONFIG_H

// Liaison serie
#define SERIAL_BAUDRATE 9600         // bauds, doit correspondre a BAUD_RATE du bridge

// Regulation de temperature (en degres C)
// SEUIL_BAS et SEUIL_HAUT sont les seuils au demarrage : le dashboard peut les modifier ensuite
#define SEUIL_BAS       25.0         // en dessous : chauffage
#define SEUIL_HAUT      26.0         // au-dessus : climatisation
#define HYSTERESIS       0.3         // marge autour des seuils pour eviter les basculements repetes
#define TEMPERATURE_ERROR -127.0     // valeur renvoyee par DallasTemperature si le capteur est absent

// Bornes acceptees pour les seuils recus du dashboard (en degres C)
#define SEUIL_MIN       15.0
#define SEUIL_MAX       35.0

// Ventilateur (rapport cyclique PWM de 0 a 255)
#define VITESSE_MIN       80         // vitesse minimale pour que le ventilateur demarre
#define VITESSE_MAX       255        // pleine vitesse
#define ECART_VITESSE_MAX 5.0        // degres C au-dessus du seuil haut pour atteindre VITESSE_MAX

#define PWM_FREQUENCE  25000         // Hz, frequence standard des ventilateurs PWM
#define PWM_RESOLUTION 8             // bits, soit des valeurs de 0 a 255

// Detection incendie : lumiere forte ET chaleur, sur des moyennes glissantes
// (le capteur de lumiere est inverse : plus de lumiere = valeur ADC plus basse)
// La lumiere est comparee a une reference qui suit lentement la lumiere ambiante
// (jour/nuit) : seule une augmentation brusque (lampe, flamme) compte comme lumiere forte.
#define VARIATION_LUMIERE_FEU 0.3    // lumiere forte si la valeur est 30 % sous la reference
#define VITESSE_REFERENCE     0.02   // part de l'ecart rattrapee par la reference a chaque mesure
#define GEL_REFERENCE_MAX     120    // mesures (~2 min) pendant lesquelles la reference reste figee en lumiere forte
#define NB_ECHANTILLONS_LUMIERE 5    // taille de la moyenne glissante de luminosite
#define SEUIL_FEU_TEMPERATURE 28.0   // degres C : temperature moyenne au-dessus = chaleur (bas pour les tests)
#define NB_ECHANTILLONS_TEMPERATURE 5 // taille de la moyenne glissante de temperature

// Bande NeoPixel
#define LUMINOSITE_LEDS 50           // luminosite globale de la bande (0 a 255)

// Mesure
#define PERIODE_MESURE 1000          // ms entre deux mesures

// LittleFS : formater la partition seulement si elle ne peut pas etre montee
#define FORMAT_LITTLEFS_IF_FAILED true

// Commandes recues sur le port serie (une ligne JSON)
#define COMMAND_BUFFER_SIZE 64       // caracteres maximum par commande

// Modele JSON du cours : section info
#define INFO_IDENT "P_22410894"   // proprietaire de la piscine : "P_" + numero etudiant, comme le demande le sujet (nom du marqueur, unique sur la carte)
#define INFO_USER  "GR_F"
#define INFO_LOC   "A Biot"

// Piscine (TP geolocalisation) : presence detectee par la lumiere.
// Capteur inverse : occupied = true si la luminosite moyenne est SOUS ce seuil (plus de lumiere).
// Mesures : ~2200 en salle de TP, ~1300 dans une piece bien eclairee, 0 avec la lampe
// d'un telephone collee au capteur, 4095 capteur couvert. 500 : seule une lampe proche
// compte comme presence, pas l'eclairage de la piece.
#define SEUIL_OCCUPATION_LUMIERE 500

// Hotspot (TP geolocalisation, TODO 2) : la piscine est un hotspot si sa temperature
// est strictement superieure a celle de toutes les autres piscines dans le rayon.
// Le rayon est modifiable par l'API (GET /set?radius=10), en km.
#define HOTSPOT_RAYON_KM     10.0
#define HOTSPOT_RAYON_MIN     0.1
#define HOTSPOT_RAYON_MAX  1000.0
#define HOTSPOT_MAX_PISCINES   32      // piscines memorisees au maximum
#define HOTSPOT_EXPIRATION 300000UL    // ms : piscine oubliee si elle ne publie plus depuis 5 min

// Modele JSON du cours : section location
#define LOCATION_ROOM    "312"
#define LOCATION_ADDRESS "Les lucioles"
// Position de depart de la piscine, modifiable ensuite par l'API : PUT /gps {"lat":..,"lon":..}
#define LOCATION_LAT     43.65762185501901
#define LOCATION_LON     7.1525479077658884

// Modele JSON du cours : section net ("NOP" si le WiFi n'est pas connecte)
#define NET_NOP "NOP"

// WiFi (points d'acces dans wifi_utils.cpp et wifi_secrets.h)
#define WIFI_HOSTNAME "ESP32-GRF"        // nom de l'ESP sur le reseau (sans espace)
#define WIFI_RESTART_IF_FAILED false     // true : redemarrer si aucun point d'acces (comme le cours)

// Serveur HTTP de l'ESP (page d'administration et API)
#define HTTP_PORT 80

// Reporting periodique (POST /esp?mac=... vers le serveur de donnees) :
// valeurs au demarrage, modifiables depuis la page d'administration (POST /target).
// sp = periode en secondes, 0 = pas de reporting. 0.0.0.0 = aucun serveur choisi.
#define REPORT_TARGET_IP   "0.0.0.0"
#define REPORT_TARGET_PORT 1880
#define REPORT_SP          0
#define REPORT_TIMEOUT     1500         // ms : delai maximum d'une requete POST (loop bloquee pendant ce temps)

// Reporting periodique en MQTT (publication du meme statut JSON sur un topic) :
// valeurs au demarrage, modifiables depuis la page d'administration (POST /targetmqtt).
// sp = periode en secondes, 0 = pas de reporting. "" = aucun broker choisi.
// Par defaut : AUCUN broker. Un broker injoignable (test.mosquitto.org sur le WiFi IOT
// sans Internet) ferait bloquer loop() plusieurs secondes a chaque essai de connexion
// (DNS + TCP, toutes les MQTT_RECONNECT_PERIOD ms) et ralentirait la regulation.
// Saisir le broker dans le formulaire « Reporting MQTT » : topic et periode sont deja prets.
// La cible acceptee par le formulaire est gardee en flash (NVS) et reprise au demarrage :
// ces valeurs ne servent donc que tant que le formulaire n'a jamais ete envoye.
// Pour couper le reporting (ex. WiFi de l'ecole sans acces au port 1883) : sp = 0
// dans le formulaire, c'est garde aussi.
#define MQTT_BROKER           ""
#define MQTT_PORT             1883
#define MQTT_TOPIC            "uca/iot/piscine"
#define MQTT_SP               10
#define MQTT_BROKER_MAX       64        // caracteres maximum du nom du broker (avec le '\0')
#define MQTT_TOPIC_MAX        128       // caracteres maximum du topic (avec le '\0')
#define MQTT_BUFFER_SIZE      1024      // octets : message MQTT complet (en-tete + topic + JSON ~450 o)
#define MQTT_RECONNECT_PERIOD 5000      // ms entre deux essais de connexion au broker
#define MQTT_MIN_SEND_INTERVAL 2000     // ms minimum entre deux publications anticipees (hotspot ou occupation qui change)
#define MQTT_NVS_NAMESPACE    "mqtt"    // espace de la memoire NVS ou la cible MQTT est gardee (15 caracteres max)

#endif