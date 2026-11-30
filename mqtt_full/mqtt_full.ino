/*********
  Exemple "mqtt_full" du TP MQTT (section 3.1), base sur le code de G. Menez
  (lui-meme base sur https://randomnerdtutorials.com/esp32-mqtt-publish-subscribe-arduino-ide/).

  L'ESP est un CLIENT MQTT :
    - il PUBLIE sa temperature sur TOPIC_TEMP toutes les PERIODE_PUBLICATION ms ;
    - il S'ABONNE a TOPIC_LED pour piloter sa LED (GPIO 2) ;
    - il S'ABONNE aussi a TOPIC_TEMP pour recevoir les temperatures des "autres" ESP.

  Differences avec le code fourni :
    - plus de delay() : loop() tourne en continu, donc mqttclient.loop() aussi
      (messages entrants traites tout de suite, keepalive envoye a temps) ;
    - reconnexion au broker non bloquante (nouvel essai toutes les 5 s) ;
    - get_Temperature() lit le vrai DS18B20 (GPIO 23).

  Tests depuis un terminal du Mac (CLI mosquitto, broker local) :
    mosquitto_sub -h localhost -t "uca/M1/iot/#" -v
    mosquitto_pub -h localhost -t "uca/M1/iot/led" -m "on"
    mosquitto_pub -h localhost -t "uca/M1/iot/led" -m "off"
*********/
#include <WiFi.h>
#include <PubSubClient.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include "wifi_utils.h"

/*============= GPIO ==============*/
const int ledPin = 2;                       // LED Pin
OneWire oneWire(23);                        // TEMP Pin
DallasTemperature tempSensor(&oneWire);     // via OneWire

/*===== MQTT broker/server ========*/
// Broker local (Mosquitto sur le Mac) : IP du Mac sur le reseau, jamais "localhost"
// (pour l'ESP, localhost serait l'ESP lui-meme). A mettre a jour si l'IP du Mac change :
//   ipconfig getifaddr en0
// Le reseau de l'ecole bloque le port 1883 vers Internet, d'ou le broker local.
const char* mqtt_server = "10.18.174.38";
// Broker public du TP (anonyme, partage avec toute la promo)
//const char* mqtt_server = "test.mosquitto.org";
const int mqtt_port = 1883;

/*===== MQTT TOPICS ===============*/
#define TOPIC_TEMP "uca/M1/iot/temp"
#define TOPIC_LED  "uca/M1/iot/led"

/*===== ESP is a MQTT Client =======*/
WiFiClient espClient;                       // lien TCP (WiFi) utilise par le client MQTT
PubSubClient mqttclient(espClient);         // client MQTT
String hostname = "ESP32-MQTT";             // sans espace

#define USE_SERIAL Serial

#define PERIODE_PUBLICATION 5000            // ms entre deux publications
#define PERIODE_RECONNEXION 5000            // ms entre deux essais de connexion au broker
unsigned long lastPublish = 0;
unsigned long lastReconnectTry = 0;

/*============= CAPTEURS / ACTIONNEURS ===================*/
void set_LED(int v) {
  digitalWrite(ledPin, v);
}

float get_Temperature() {
  // Bloquant le temps de la conversion (~750 ms en 12 bits)
  tempSensor.requestTemperaturesByIndex(0);
  return tempSensor.getTempCByIndex(0);     // -127 si le capteur est absent
}

/*============== CALLBACK ===================*/
// Appele par mqttclient.loop() quand le broker fait suivre une publication
// sur un des topics auxquels on est abonne.
void mqtt_pubcallback(char* topic, byte* payload, unsigned int length) {
  USE_SERIAL.print("Message arrived on topic : ");
  USE_SERIAL.println(topic);
  USE_SERIAL.print("=> ");

  // Le payload n'est PAS une chaine C terminee par '\0' : on la reconstruit
  String message;
  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }
  USE_SERIAL.println(message);

  // On peut etre abonne a plusieurs topics : on regarde lequel a publie
  if (String(topic) == TOPIC_LED) {
    message.trim();
    message.toLowerCase();
    USE_SERIAL.print("so ... changing output to ");
    if (message == "on") {
      USE_SERIAL.println("on");
      set_LED(HIGH);
    } else if (message == "off") {
      USE_SERIAL.println("off");
      set_LED(LOW);
    } else {
      USE_SERIAL.println("?? (attendu : on / off)");
    }
  }
  // TOPIC_TEMP : on recoit nos propres publications ET celles des autres ESP
  // (le champ "by" permet de savoir qui a publie)
}

/*============= CONNEXION + SOUSCRIPTIONS ===================*/
// Connexion et souscriptions vont ensemble : un client ne peut pas savoir
// si ses souscriptions ont survecu a une deconnexion, donc on se reabonne
// a CHAQUE connexion. Si on est connecte, on est forcement abonne.
void mqtt_subscribe_mytopics() {
  if (mqttclient.connected()) {
    return;
  }
  // Non bloquant : un essai toutes les PERIODE_RECONNEXION ms au plus
  if (lastReconnectTry != 0 && millis() - lastReconnectTry < PERIODE_RECONNEXION) {
    return;
  }
  lastReconnectTry = millis();

  USE_SERIAL.print("Attempting MQTT connection...");

  // clientId UNIQUE sur le broker (sinon le broker deconnecte l'autre client
  // qui a le meme id) : on le construit a partir de l'adresse MAC
  String mqttclientId = "ESP32-" + WiFi.macAddress();

  if (mqttclient.connect(mqttclientId.c_str(),  // clientId
                         NULL,                  // pas de user (broker anonyme)
                         NULL)) {               // pas de mot de passe
    USE_SERIAL.println("connected");

    // THEN Subscribe topics (QoS 1 en reception)
    mqttclient.subscribe(TOPIC_LED, 1);
    mqttclient.subscribe(TOPIC_TEMP, 1);        // temperatures des "autres"
  } else {
    // rc : -4 timeout, -2 connexion TCP impossible, 2 clientId refuse, 5 non autorise...
    USE_SERIAL.print("failed, rc=");
    USE_SERIAL.print(mqttclient.state());
    USE_SERIAL.println(" try again in 5 seconds");
  }
}

/*===== Arduino IDE paradigm : setup+loop =====*/
void setup() {
  Serial.begin(9600);
  while (!Serial);

  pinMode(ledPin, OUTPUT);
  set_LED(HIGH);

  tempSensor.begin();

  // WiFi
  wificonnect_multi(hostname);
  wifi_printstatus(0);

  // Associe le broker au client SANS se connecter (la connexion est dans loop)
  mqttclient.setServer(mqtt_server, mqtt_port);
  // Callback appele a la reception d'une publication sur un topic souscrit
  mqttclient.setCallback(mqtt_pubcallback);
}

void loop() {
  /*--- connexion + souscriptions si besoin */
  mqtt_subscribe_mytopics();

  /*--- traite les evenements MQTT (reception, keepalive) : a CHAQUE tour */
  mqttclient.loop();

  /*--- publication periodique, sans delay() */
  if (millis() - lastPublish < PERIODE_PUBLICATION) {
    return;
  }
  lastPublish = millis();

  if (!mqttclient.connected()) {
    return;
  }

  float temperature = get_Temperature();

  char payload[100];
  snprintf(payload, sizeof(payload),
           "{\"temperature\" : \"%.2f\", \"by\" : \"%s\" }",
           temperature, WiFi.macAddress().c_str());

  USE_SERIAL.print("Published payload : "); USE_SERIAL.print(payload);
  USE_SERIAL.print(" on topic : "); USE_SERIAL.println(TOPIC_TEMP);

  /*--- Publish payload on TOPIC_TEMP (QoS 0 : seul niveau possible avec PubSubClient) */
  if (!mqttclient.publish(TOPIC_TEMP, payload)) {
    USE_SERIAL.println("publish failed (payload trop gros ? cf setBufferSize)");
  }
}
