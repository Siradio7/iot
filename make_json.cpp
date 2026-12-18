#include "make_json.h"

#include "config.h"
#include "reporting.h"
#include "location.h"

#include <Arduino.h>
#include <WiFi.h>

JsonDocument makeJSON_fromstatus(SensorData data, EtatRegulation etat, int fanSpeed, bool fireDetected, bool hotspot, bool occupied) {
    JsonDocument doc;

    JsonObject status = doc["status"].to<JsonObject>();
    status["temperature"] = data.temperature;
    status["light"] = data.luminosite;
    status["regul"] = (etat == REPOS) ? "HALT" : "RUNNING";
    status["fire"] = fireDetected;
    status["heat"] = (etat == CHAUFFAGE) ? "ON" : "OFF";
    status["cold"] = (etat == CLIMATISATION) ? "ON" : "OFF";
    status["fanspeed"] = fanSpeed;

    JsonObject location = doc["location"].to<JsonObject>();
    location["room"] = LOCATION_ROOM;
    JsonObject gps = location["gps"].to<JsonObject>();
    double lat, lon;
    location_get(&lat, &lon);   // position courante : config.h ou PUT /gps
    gps["lat"] = lat;
    gps["lon"] = lon;
    location["address"] = LOCATION_ADDRESS;

    JsonObject regul = doc["regul"].to<JsonObject>();
    regul["lt"] = sensor_service_low_threshold();
    regul["ht"] = sensor_service_high_threshold();

    JsonObject info = doc["info"].to<JsonObject>();
    info["ident"] = INFO_IDENT;
    info["user"] = INFO_USER;
    info["loc"] = INFO_LOC;

    JsonObject net = doc["net"].to<JsonObject>();
    // Section net : valeurs reelles si le WiFi est connecte, "NOP" sinon
    bool wifiConnecte = (WiFi.status() == WL_CONNECTED);
    net["uptime"] = String(millis() / 1000);          // secondes depuis le demarrage
    net["ssid"] = wifiConnecte ? WiFi.SSID() : String(NET_NOP);
    net["mac"] = wifiConnecte ? WiFi.macAddress() : String(NET_NOP);
    net["ip"] = wifiConnecte ? WiFi.localIP().toString() : String(NET_NOP);

    // Section piscine (TP geolocalisation) : lue par la carte du prof ("json adapt")
    JsonObject piscine = doc["piscine"].to<JsonObject>();
    piscine["occupied"] = occupied;   // louee (serveur WaterBnB) OU presence (lumiere), calcule dans iot.ino
    piscine["hotspot"] = hotspot;   // calcule "at the edge" par le module hotspot

    JsonObject reporthost = doc["reporthost"].to<JsonObject>();
    reporthost["target_ip"] = reporting_ip();
    reporthost["target_port"] = reporting_port();
    reporthost["sp"] = reporting_period();

    return doc;
}
