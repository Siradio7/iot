// Point d'entree du firmware : initialisation des modules puis boucle de regulation.
// Chaque PERIODE_MESURE : lecture des capteurs, decision, commande des actionneurs
// et envoi d'une ligne JSON sur le port serie (lue par esp32-bridge puis Node-RED),
// en HTTP (reporting) et en MQTT (mqtt_reporting).

#include "config.h"
#include "sensor_data.h"
#include "sensor_service.h"
#include "led.h"
#include "fan.h"
#include "led_strip.h"
#include "make_json.h"
#include "command.h"
#include "littlefs_utils.h"
#include "wifi_utils.h"
#include "http_server.h"
#include "reporting.h"
#include "mqtt_reporting.h"
#include "hotspot.h"
#include "location.h"
#include "manual_control.h"

// Statut d'une autre piscine recu sur le topic MQTT : memorise pour le calcul du hotspot
static void on_piscine_message(const char* topic, const char* payload, unsigned int length) {
    hotspot_on_message(payload, length, millis());
}

EtatRegulation etatCourant = REPOS;  // conserve d'une mesure a l'autre pour l'hysteresis
unsigned long dernierePrise = 0;     // instant (ms) de la derniere mesure

void setup() {
    Serial.begin(SERIAL_BAUDRATE);

    // Fichiers en memoire flash (dossier data/ envoye avec "Upload LittleFS") :
    // la liste est affichee une seule fois, au demarrage
    if (littlefs_init()) {
        littlefs_list_dir("/", 1);
    }

    // WiFi : connexion au meilleur point d'acces connu (wificonnect_multi du cours).
    // Sans WiFi, la regulation fonctionne quand meme (voir WIFI_RESTART_IF_FAILED).
    wificonnect_multi(WIFI_HOSTNAME);
    if (WiFi.status() == WL_CONNECTED) {
        Serial.print("\nWiFi connected : yes ! \n");
    } else {
        Serial.print("\nWiFi connected : no ! \n");
    }

    sensor_service_init();
    led_init();
    fan_init();
    led_strip_init();
    reporting_init();
    mqtt_reporting_init();
    hotspot_init(INFO_IDENT);                       // nos propres publications seront ignorees
    mqtt_reporting_on_message(on_piscine_message);
    location_init();                                // position de la piscine (config.h, puis PUT /gps)

    // Serveur HTTP : page d'administration et API (necessite LittleFS et le WiFi)
    http_server_init();
}

void loop() {
    // Commandes du dashboard : lues a chaque tour, avant l'attente de la periode,
    // pour ne perdre aucun caractere recu
    command_process();

    // Client MQTT : nouvelle cible, (re)connexion, keepalive. A chaque tour,
    // pas seulement a chaque mesure, sinon le broker finit par nous deconnecter.
    mqtt_reporting_loop();

    // Cadence de mesure non bloquante (pas de delay)
    if (millis() - dernierePrise < PERIODE_MESURE) {
        return;
    }

    dernierePrise = millis();
    SensorData data = sensor_service_read();

    // Capteur absent ou debranche : on signale l'erreur sans piloter les actionneurs
    if (data.temperature == TEMPERATURE_ERROR) {
        Serial.println("{\"erreur\":\"capteur de temperature non detecte\"}");

        return;
    }

    // Decision de regulation (chauffage / repos / climatisation).
    // etatCourant garde la decision automatique pour l'hysteresis ; etat tient compte
    // d'un eventuel forcage demande par HTTP (/set?cool=on).
    etatCourant = sensor_service_decide(data.temperature, etatCourant);
    EtatRegulation etat = manual_apply(etatCourant);

    // Le ventilateur ne tourne qu'en climatisation, avec une vitesse progressive
    int vitesse = 0;

    if (etat == CLIMATISATION) {
        vitesse = sensor_service_fan_speed(data.temperature);
    }

    bool incendie = sensor_service_fire_detected(data);

    // Incendie : arret du ventilateur pour ne pas attiser le feu
    if (incendie) {
        vitesse = 0;
    }

    // Hotspot "at the edge" : plus chaude que toutes les autres piscines dans le rayon
    int voisines = 0;
    float plusChaude = 0;
    double lat, lon;
    location_get(&lat, &lon);                       // position courante (config.h ou PUT /gps)
    bool hotspot = hotspot_compute(data.temperature, lat, lon, millis(), &voisines, &plusChaude);
    bool occupee = sensor_service_occupied(data.luminosite);
    static bool hotspotPrecedent = false;
    static bool occupeePrecedente = false;

    http_server_update_hotspot(hotspot, voisines, plusChaude, hotspot_known(millis()));

    if (hotspot != hotspotPrecedent) {
        Serial.printf("Hotspot : %s (%d piscine(s) a moins de %.1f km)\n",
                      hotspot ? "OUI" : "non", voisines, hotspot_radius());
    }

    // Changement de hotspot ou d'occupation : publication sans attendre la periode,
    // pour que le marqueur de la carte change aussitot (et reste rouge tant que
    // la piscine est la plus chaude)
    if (hotspot != hotspotPrecedent || occupee != occupeePrecedente) {
        mqtt_reporting_send_soon();
        hotspotPrecedent = hotspot;
        occupeePrecedente = occupee;
    }

    // Actionneurs
    led_climatisation(etat == CLIMATISATION);
    led_radiateur(etat == CHAUFFAGE);
    // LED 2 : incendie OU hotspot (la LED interne est partagee, cf README)
    led_alerte_feu(incendie || hotspot);
    fan_set_speed(vitesse);

    // Bande LED : couleur selon la temperature, avec l'hysteresis de la regulation
    // (rouge > seuil haut, orange entre les seuils, vert < seuil bas)
    switch (etat) {
        case CLIMATISATION:
            led_strip_set_color(STRIP_RED);
            break;
        case CHAUFFAGE:
            led_strip_set_color(STRIP_GREEN);
            break;
        case REPOS:
        default:
            led_strip_set_color(STRIP_ORANGE);
            break;
    }

    // Derniere mesure pour les handlers HTTP (qui ne lisent jamais les capteurs)
    http_server_update(data, etat, vitesse, incendie);

    // Journalisation (une ligne JSON par mesure)
    JsonDocument status = makeJSON_fromstatus(data, etat, vitesse, incendie, hotspot);
    serializeJson(status, Serial);
    Serial.println();

    // Reporting periodique vers le serveur choisi dans la page d'administration
    if (reporting_due()) {
        String body;
        serializeJson(status, body);
        reporting_send(body);
    }

    // Meme statut, publie en MQTT sur le topic choisi dans la page d'administration
    if (mqtt_reporting_due()) {
        String body;
        serializeJson(status, body);
        mqtt_reporting_send(body);
    }
}