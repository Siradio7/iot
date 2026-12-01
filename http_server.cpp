#include "http_server.h"

#include "config.h"
#include "manual_control.h"
#include "reporting.h"
#include "mqtt_reporting.h"
#include "hotspot.h"
#include "location.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <LittleFS.h>

static AsyncWebServer server(HTTP_PORT);

// Derniere mesure : ecrite par loop(), lue par les handlers
static volatile bool measured = false;
static volatile float lastTemperature = 0;
static volatile int lastLight = 0;
static volatile EtatRegulation lastState = REPOS;
static volatile int lastFanSpeed = 0;
static volatile bool lastFire = false;

// Dernier calcul du hotspot : ecrit par loop(), lu par /value?hotspot
static volatile bool lastHotspot = false;
static volatile int lastNeighbours = 0;
static volatile float lastHottest = 0;
static volatile int lastKnown = 0;

void http_server_update_hotspot(bool hotspot, int voisines, float plusChaude, int connues) {
    lastHotspot = hotspot;
    lastNeighbours = voisines;
    lastHottest = plusChaude;
    lastKnown = connues;
}

void http_server_update(SensorData data, EtatRegulation etat, int fanSpeed, bool fireDetected) {
    lastTemperature = data.temperature;
    lastLight = data.luminosite;
    lastState = etat;
    lastFanSpeed = fanSpeed;
    lastFire = fireDetected;
    measured = true;
}

// Texte affiche pour une valeur pas encore mesuree
static String measuredText(const String& value) {
    return measured ? value : String("-");
}

// Remplace les placeholders %NOM% de data/index.html (pas de '%' litteral dans la page).
// Une valeur inconnue renvoie une chaine vide, comme le demande la bibliotheque.
static String processor(const String& var) {
    bool wifi = (WiFi.status() == WL_CONNECTED);

    if (var == "UPTIME") return String(millis() / 1000);
    if (var == "WHERE") return String(LOCATION_ROOM) + ", " + LOCATION_ADDRESS + " (" + INFO_LOC + ")";
    if (var == "IDENT") return String(INFO_IDENT) + " / " + INFO_USER;
    if (var == "HOSTNAME") return WIFI_HOSTNAME;
    if (var == "GPS") {
        double lat, lon;
        location_get(&lat, &lon);
        return String(lat, 6) + ", " + String(lon, 6);
    }

    if (var == "SSID") return wifi ? WiFi.SSID() : String(NET_NOP);
    if (var == "MAC") return wifi ? WiFi.macAddress() : String(NET_NOP);
    if (var == "IP") return wifi ? WiFi.localIP().toString() : String(NET_NOP);
    if (var == "RSSI") return wifi ? String(WiFi.RSSI()) : String(NET_NOP);

    if (var == "TEMPERATURE") return measuredText(String(lastTemperature, 2));
    if (var == "LIGHT") return measuredText(String(lastLight));
    if (var == "FIRE") return measuredText(lastFire ? "OUI" : "non");
    if (var == "COOLER") return measuredText(lastState == CLIMATISATION ? "ON" : "OFF");
    if (var == "HEATER") return measuredText(lastState == CHAUFFAGE ? "ON" : "OFF");
    if (var == "FAN") return measuredText(String(lastFanSpeed));
    if (var == "COOL_MODE") return manual_name(manual_cool());
    if (var == "HEAT_MODE") return manual_name(manual_heat());

    if (var == "RADIUS") return String(hotspot_radius(), 1);
    if (var == "LT") return String(sensor_service_low_threshold(), 1);
    if (var == "HT") return String(sensor_service_high_threshold(), 1);

    if (var == "PRT_IP") return reporting_ip();
    if (var == "PRT_PORT") return String(reporting_port());
    if (var == "PRT_T") return String(reporting_period());

    if (var == "MQTT_BROKER") return mqtt_reporting_broker();
    if (var == "MQTT_PORT") return String(mqtt_reporting_port());
    if (var == "MQTT_TOPIC") return mqtt_reporting_topic();
    if (var == "MQTT_T") return String(mqtt_reporting_period());
    if (var == "MQTT_STATE") return mqtt_reporting_connected() ? "connecté" : "non connecté";

    return String();
}

static void send_page(AsyncWebServerRequest* request) {
    request->send(LittleFS, "/index.html", String(), false, processor);
}

// Un parametre de /value est-il connu ? Remplit le JSON s'il l'est.
static bool add_value(JsonDocument& doc, const String& name) {
    if (name == "temperature") {
        doc[name] = lastTemperature;
    } else if (name == "light") {
        doc[name] = lastLight;
    } else if (name == "fire") {
        doc[name] = lastFire;
    } else if (name == "ht") {
        doc[name] = sensor_service_high_threshold();
    } else if (name == "lt") {
        doc[name] = sensor_service_low_threshold();
    } else if (name == "radius") {
        doc[name] = hotspot_radius();
    } else if (name == "hotspot") {
        // Pour comprendre la decision : combien de voisines, et la plus chaude d'entre elles
        doc["hotspot"] = lastHotspot;
        doc["voisines"] = lastNeighbours;

        if (lastNeighbours > 0) {
            doc["plus_chaude"] = lastHottest;
        } else {
            doc["plus_chaude"] = nullptr;   // aucune piscine dans le rayon
        }

        doc["connues"] = lastKnown;
        doc["radius"] = hotspot_radius();
    } else {
        return false;
    }

    return true;
}

// GET /value?temperature&light -> {"temperature":23.4,"light":843}
static void handle_value(AsyncWebServerRequest* request) {
    if (request->params() == 0) {
        request->send(400, "text/plain", "Parametres attendus : temperature, light, fire, ht, lt, radius, hotspot");
        return;
    }

    // Verifier tous les noms avant de repondre : un nom inconnu donne 404
    JsonDocument doc;

    for (size_t i = 0; i < request->params(); i++) {
        String name = request->getParam(i)->name();

        if (!add_value(doc, name)) {
            request->send(404, "text/plain", "Valeur inconnue : " + name);
            return;
        }
    }

    // Les mesures n'existent qu'apres la premiere periode de mesure
    if (!measured && (doc["temperature"].is<float>() || doc["light"].is<int>() || doc["fire"].is<bool>()
                      || doc["hotspot"].is<bool>())) {
        request->send(503, "text/plain", "Pas encore de mesure");
        return;
    }

    String body;
    serializeJson(doc, body);
    request->send(200, "application/json", body);
}

// GET /set?cool=on&heat=auto&lt=22&ht=25
static void handle_set(AsyncWebServerRequest* request) {
    if (request->params() == 0) {
        request->send(400, "text/plain", "Parametres attendus : cool, heat (on/off/auto), lt, ht, radius (km)");
        return;
    }

    // Tout verifier avant d'appliquer quoi que ce soit : une requete invalide ne change rien
    for (size_t i = 0; i < request->params(); i++) {
        String name = request->getParam(i)->name();

        if (name != "cool" && name != "heat" && name != "lt" && name != "ht" && name != "radius") {
            request->send(404, "text/plain", "Parametre inconnu : " + name);
            return;
        }
    }

    ManualMode cool = manual_cool();
    ManualMode heat = manual_heat();
    float low = sensor_service_low_threshold();
    float high = sensor_service_high_threshold();
    bool changeThresholds = false;
    float radius = hotspot_radius();

    for (size_t i = 0; i < request->params(); i++) {
        String name = request->getParam(i)->name();
        String value = request->getParam(i)->value();

        if (name == "cool" || name == "heat") {
            ManualMode mode;

            if (!manual_parse(value, &mode)) {
                request->send(400, "text/plain", name + " : on, off ou auto attendu");
                return;
            }

            if (name == "cool") {
                cool = mode;
            } else {
                heat = mode;
            }
        } else {
            char* end = nullptr;
            float number = strtof(value.c_str(), &end);

            if (value.length() == 0 || *end != '\0') {
                request->send(400, "text/plain", name + " : nombre attendu");
                return;
            }

            if (name == "radius") {
                radius = number;
            } else {
                if (name == "lt") {
                    low = number;
                } else {
                    high = number;
                }

                changeThresholds = true;
            }
        }
    }

    // Rayon verifie AVANT d'appliquer les seuils : une requete invalide ne change rien
    if (!(radius >= HOTSPOT_RAYON_MIN && radius <= HOTSPOT_RAYON_MAX)) {
        request->send(400, "text/plain", "radius : rayon en km entre " + String(HOTSPOT_RAYON_MIN, 1)
                                         + " et " + String(HOTSPOT_RAYON_MAX, 0));
        return;
    }

    if (changeThresholds && !sensor_service_set_thresholds(low, high)) {
        request->send(400, "text/plain", "Seuils hors limites ou lt >= ht");
        return;
    }

    hotspot_set_radius(radius);

    manual_set_cool(cool);
    manual_set_heat(heat);

    JsonDocument doc;
    doc["cool"] = manual_name(cool);
    doc["heat"] = manual_name(heat);
    doc["lt"] = sensor_service_low_threshold();
    doc["ht"] = sensor_service_high_threshold();
    doc["radius"] = hotspot_radius();

    String body;
    serializeJson(doc, body);
    request->send(200, "application/json", body);
}

// POST /target (formulaire de la page) : ip, port, sp
static void handle_target(AsyncWebServerRequest* request) {
    if (!(request->hasArg("ip") && request->hasArg("port") && request->hasArg("sp"))) {
        request->send(400, "text/plain", "Parametres attendus : ip, port, sp");
        return;
    }

    String ip = request->arg("ip");
    String port = request->arg("port");
    String sp = request->arg("sp");

    ip.trim();
    port.trim();
    sp.trim();

    // atol renvoie 0 pour un texte non numerique : on verifie les chiffres nous-memes
    bool numeric = port.length() > 0 && sp.length() > 0;

    for (size_t i = 0; i < port.length(); i++) numeric = numeric && isDigit(port[i]);
    for (size_t i = 0; i < sp.length(); i++) numeric = numeric && isDigit(sp[i]);

    if (!numeric || !reporting_set_target(ip, port.toInt(), sp.toInt())) {
        request->send(400, "text/plain", "ip (IPv4), port (1 a 65535) et sp (secondes, 0 = arret) invalides");
        return;
    }

    Serial.printf("Reporting : %s:%d toutes les %d s\n", reporting_ip(), reporting_port(), reporting_period());
    send_page(request);
}

// Texte non vide fait uniquement de chiffres (atol renverrait 0 pour un texte non numerique)
static bool all_digits(const String& text) {
    if (text.length() == 0) {
        return false;
    }

    for (size_t i = 0; i < text.length(); i++) {
        if (!isDigit(text[i])) {
            return false;
        }
    }

    return true;
}

// POST /targetmqtt (formulaire de la page) : broker, port, topic, sp.
// Le handler ne fait que memoriser la cible : la (re)connexion au broker et les
// publications sont faites par loop() (PubSubClient est synchrone et bloquant).
static void handle_targetmqtt(AsyncWebServerRequest* request) {
    if (!(request->hasArg("broker") && request->hasArg("port") && request->hasArg("topic") && request->hasArg("sp"))) {
        request->send(400, "text/plain", "Parametres attendus : broker, port, topic, sp");
        return;
    }

    String broker = request->arg("broker");
    String port = request->arg("port");
    String topic = request->arg("topic");
    String sp = request->arg("sp");

    broker.trim();
    port.trim();
    topic.trim();
    sp.trim();

    if (!all_digits(port) || !all_digits(sp)
        || !mqtt_reporting_set_target(broker, port.toInt(), topic, sp.toInt())) {
        request->send(400, "text/plain",
                      "broker (nom ou IP), port (1 a 65535), topic (sans + ni #) et sp (secondes, 0 = arret) invalides");
        return;
    }

    send_page(request);
}

// Position courante en JSON : {"lat":43.62453842,"lon":7.050628185}
static String gps_json() {
    double lat, lon;
    location_get(&lat, &lon);

    JsonDocument doc;
    doc["lat"] = lat;
    doc["lon"] = lon;

    String body;
    serializeJson(doc, body);
    return body;
}

// GET /location/value?gps -> {"lat":...,"lon":...}
static void handle_location_value(AsyncWebServerRequest* request) {
    if (request->params() == 0) {
        request->send(400, "text/plain", "Parametre attendu : gps");
        return;
    }

    // Meme regle que /value : un nom inconnu donne 404
    for (size_t i = 0; i < request->params(); i++) {
        String name = request->getParam(i)->name();

        if (name != "gps") {
            request->send(404, "text/plain", "Valeur inconnue : " + name);
            return;
        }
    }

    request->send(200, "application/json", gps_json());
}

#define GPS_BODY_MAX 256   // octets : un corps {"lat":...,"lon":...} est bien plus court

// Corps de PUT /gps : il peut arriver en plusieurs morceaux, on le recopie dans
// _tempObject (libere par la bibliotheque a la fin de la requete)
static void gps_body(AsyncWebServerRequest* request, uint8_t* data, size_t len, size_t index, size_t total) {
    if (total == 0 || total > GPS_BODY_MAX) {
        return;   // refuse dans handle_put_gps
    }

    if (index == 0) {
        request->_tempObject = malloc(total + 1);
    }

    char* buffer = (char*)request->_tempObject;

    if (buffer == nullptr || index + len > total) {
        return;
    }

    memcpy(buffer + index, data, len);

    if (index + len == total) {
        buffer[total] = '\0';
    }
}

// PUT /gps, corps JSON {"lat": 43.62453842, "lon": 7.050628185}
// (Content-Type: application/json). Reponse : la nouvelle position.
static void handle_put_gps(AsyncWebServerRequest* request) {
    if (request->contentLength() > GPS_BODY_MAX) {
        request->send(413, "text/plain", "Corps trop long");
        return;
    }

    // Sans "Content-Type: application/json", la bibliotheque lit le corps comme
    // un formulaire et gps_body n'est jamais appele
    const char* body = (const char*)request->_tempObject;

    if (body == nullptr) {
        request->send(400, "text/plain", "Corps JSON attendu (Content-Type: application/json) : {\"lat\": ..., \"lon\": ...}");
        return;
    }

    JsonDocument doc;

    if (deserializeJson(doc, body) != DeserializationError::Ok || !doc.is<JsonObject>()) {
        request->send(400, "text/plain", "JSON invalide");
        return;
    }

    JsonObject object = doc.as<JsonObject>();

    // Exactement deux champs, lat et lon, et des nombres (pas de texte "43.6")
    if (object.size() != 2 || !object["lat"].is<double>() || !object["lon"].is<double>()) {
        request->send(400, "text/plain", "Champs attendus : lat et lon (nombres)");
        return;
    }

    if (!location_set(object["lat"].as<double>(), object["lon"].as<double>())) {
        request->send(400, "text/plain", "lat (-90 a 90) ou lon (-180 a 180) hors limites");
        return;
    }

    // Publication MQTT anticipee : le marqueur se deplace sur la carte sans attendre la periode
    mqtt_reporting_send_soon();

    Serial.printf("Nouvelle position : %s\n", gps_json().c_str());
    request->send(200, "application/json", gps_json());
}

void http_server_init() {
    if (WiFi.status() != WL_CONNECTED) {
        Serial.println("Serveur HTTP non demarre : pas de WiFi");
        return;
    }

    server.on("/", HTTP_GET, [](AsyncWebServerRequest* request) {
        send_page(request);
    });

    server.on("/esp.css", HTTP_GET, [](AsyncWebServerRequest* request) {
        request->send(LittleFS, "/esp.css", "text/css");
    });

    server.on("/value", HTTP_GET, handle_value);
    server.on("/set", HTTP_GET, handle_set);
    server.on("/target", HTTP_POST, handle_target);
    server.on("/targetmqtt", HTTP_POST, handle_targetmqtt);
    server.on("/location/value", HTTP_GET, handle_location_value);
    server.on("/gps", HTTP_PUT, handle_put_gps, nullptr, gps_body);

    // Toute autre route : 404
    server.onNotFound([](AsyncWebServerRequest* request) {
        request->send(404, "text/plain", "Not found");
    });

    server.begin();
    Serial.printf("Serveur HTTP : http://%s/\n", WiFi.localIP().toString().c_str());
}
