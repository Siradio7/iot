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
#include "waterbnb_cmd.h"

#include <string.h>

// --- Occupation de la piscine (WaterBnB) ---
// Occupee = louee (derniere commande du serveur) OU presence detectee par la lumiere.
// C'est la valeur publiee dans piscine.occupied et la couleur de la bande LED.
static char cmdTopic[MQTT_TOPIC_MAX] = "";   // uca/iot/piscine/<INFO_IDENT>/cmd
static bool louee = false;                   // pas de location connue au demarrage
static bool presence = false;                // derniere detection par la lumiere
static bool occupeeAffichee = false;         // etat montre par la bande et deja publie

static bool piscine_occupee() {
    return louee || presence;
}

// Bande LED : rouge si occupee, verte si libre. Appelee a chaque changement de louee
// ou de presence, y compris depuis le callback MQTT : la couleur change des la
// reception de la commande, meme si le capteur de temperature est absent.
static void appliquer_occupation(bool force) {
    bool occupee = piscine_occupee();

    if (!force && occupee == occupeeAffichee) {
        return;
    }

    occupeeAffichee = occupee;
    led_strip_set_color(occupee ? STRIP_RED : STRIP_GREEN);
    Serial.printf("Piscine %s (louee : %s, presence : %s)\n",
                  occupee ? "OCCUPEE" : "libre", louee ? "oui" : "non", presence ? "oui" : "non");

    // Publication anticipee : la carte et le serveur voient le changement tout de suite
    mqtt_reporting_send_soon();
}

// Commande du serveur WaterBnB (topic cmd) : un message refuse ne change rien
static void on_commande(const char* payload, unsigned int length) {
    WaterbnbCmd cmd;
    WaterbnbCmdResult result = waterbnb_cmd_parse(payload, length, INFO_IDENT, &cmd);

    if (result != CMD_OK) {
        Serial.printf("Commande WaterBnB ignoree : %s\n", waterbnb_cmd_result_text(result));
        return;
    }

    Serial.printf("Commande WaterBnB : %s\n", cmd.occupied ? "louee" : "libre");
    louee = cmd.occupied;
    appliquer_occupation(false);
}

// Tri des messages MQTT selon leur topic : une commande ne va jamais au calcul du
// hotspot, et un statut (topic uca/iot/piscine) n'est jamais lu comme une commande
static void on_mqtt_message(const char* topic, const char* payload, unsigned int length) {
    if (cmdTopic[0] != '\0' && strcmp(topic, cmdTopic) == 0) {
        on_commande(payload, length);
        return;
    }

    // Statut d'une autre piscine : memorise pour le calcul du hotspot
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
    mqtt_reporting_on_message(on_mqtt_message);

    // Commande du serveur WaterBnB : topic construit a partir de INFO_IDENT
    if (waterbnb_cmd_topic(cmdTopic, sizeof(cmdTopic), INFO_IDENT)
        && mqtt_reporting_subscribe_extra(cmdTopic)) {
        Serial.printf("Topic de commande WaterBnB : %s\n", cmdTopic);
    } else {
        Serial.println("Topic de commande WaterBnB trop long : commandes desactivees");
        cmdTopic[0] = '\0';
    }

    appliquer_occupation(true);                     // bande verte : piscine libre au demarrage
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

    // Presence par la lumiere : AVANT le test du capteur de temperature, pour que la
    // bande reste juste meme sans ce capteur
    presence = sensor_service_occupied(data.luminosite);
    appliquer_occupation(false);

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
    static bool hotspotPrecedent = false;

    http_server_update_hotspot(hotspot, voisines, plusChaude, hotspot_known(millis()));

    if (hotspot != hotspotPrecedent) {
        Serial.printf("Hotspot : %s (%d piscine(s) a moins de %.1f km)\n",
                      hotspot ? "OUI" : "non", voisines, hotspot_radius());
    }

    // Changement de hotspot : publication sans attendre la periode, pour que le
    // marqueur de la carte change aussitot (et reste rouge tant que la piscine est
    // la plus chaude). Un changement d'occupation est publie par appliquer_occupation().
    if (hotspot != hotspotPrecedent) {
        mqtt_reporting_send_soon();
        hotspotPrecedent = hotspot;
    }

    // Actionneurs
    led_climatisation(etat == CLIMATISATION);
    led_radiateur(etat == CHAUFFAGE);
    // LED 2 : incendie OU hotspot (la LED interne est partagee, cf README)
    led_alerte_feu(incendie || hotspot);
    fan_set_speed(vitesse);
    // Bande LED : elle montre l'occupation (appliquer_occupation), plus la temperature

    // Derniere mesure pour les handlers HTTP (qui ne lisent jamais les capteurs)
    http_server_update(data, etat, vitesse, incendie);

    // Journalisation (une ligne JSON par mesure)
    JsonDocument status = makeJSON_fromstatus(data, etat, vitesse, incendie, hotspot, piscine_occupee());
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