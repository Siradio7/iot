#include "mqtt_reporting.h"

#include "config.h"

#include <WiFi.h>
#include <PubSubClient.h>
#include <Preferences.h>

static WiFiClient espClient;              // lien TCP utilise par le client MQTT
static PubSubClient mqttclient(espClient);

// Cible demandee par le formulaire (ecrite par le handler HTTP, tache reseau)...
static portMUX_TYPE targetMux = portMUX_INITIALIZER_UNLOCKED;
static char pendingBroker[MQTT_BROKER_MAX] = MQTT_BROKER;
static int pendingPort = MQTT_PORT;
static char pendingTopic[MQTT_TOPIC_MAX] = MQTT_TOPIC;
static int pendingPeriod = MQTT_SP;
static bool targetChanged = true;         // applique la cible de depart au premier tour
static bool targetToSave = false;         // cible venue du formulaire : a garder en flash

// ...et cible utilisee par loop(). setServer() garde le POINTEUR vers le nom du
// broker sans copier la chaine : activeBroker doit donc rester valide (statique).
static char activeBroker[MQTT_BROKER_MAX] = "";
static int activePort = MQTT_PORT;
static char activeTopic[MQTT_TOPIC_MAX] = "";
static int activePeriod = 0;

static MqttMessageHandler messageHandler = nullptr;
static char extraTopic[MQTT_TOPIC_MAX] = "";   // topic de commande ("" = aucun)

static bool sendNow = false;              // premiere publication immediate apres un changement
static unsigned long lastSend = 0;
static unsigned long lastConnectTry = 0;
static bool connectTried = false;

// Texte imprimable sans espace : nom d'hote ou adresse IP
static bool valid_broker(const String& broker) {
    if (broker.length() == 0 || broker.length() >= MQTT_BROKER_MAX) {
        return false;
    }

    for (size_t i = 0; i < broker.length(); i++) {
        char c = broker[i];

        if (!(isAlphaNumeric(c) || c == '.' || c == '-' || c == '_')) {
            return false;
        }
    }

    return true;
}

// On publie sur un topic precis : les jokers + et # ne servent qu'a l'abonnement
static bool valid_topic(const String& topic) {
    if (topic.length() == 0 || topic.length() >= MQTT_TOPIC_MAX) {
        return false;
    }

    for (size_t i = 0; i < topic.length(); i++) {
        char c = topic[i];

        if (c == '+' || c == '#' || c < ' ') {
            return false;
        }
    }

    return true;
}

// Callback de PubSubClient : appele par mqttclient.loop(), donc dans loop()
static void on_mqtt_message(char* topic, byte* payload, unsigned int length) {
    if (messageHandler != nullptr) {
        messageHandler(topic, (const char*)payload, length);
    }
}

void mqtt_reporting_on_message(MqttMessageHandler handler) {
    messageHandler = handler;
}

bool mqtt_reporting_subscribe_extra(const char* topic) {
    if (topic == nullptr || topic[0] == '\0' || strlen(topic) >= sizeof(extraTopic)) {
        return false;
    }

    strlcpy(extraTopic, topic, sizeof(extraTopic));

    return true;
}

// Cible gardee en flash (NVS) : elle survit au redemarrage, au televersement du
// programme et a "Upload LittleFS". Ecrite uniquement depuis loop().
static void save_target(const char* broker, int port, const char* topic, int sp) {
    Preferences prefs;

    if (!prefs.begin(MQTT_NVS_NAMESPACE, false)) {
        Serial.println("Reporting MQTT : memoire NVS inaccessible, cible non enregistree");
        return;
    }

    bool ok = prefs.putString("broker", broker) > 0
              && prefs.putInt("port", port) > 0
              && prefs.putString("topic", topic) > 0
              && prefs.putInt("sp", sp) > 0;
    prefs.end();

    Serial.println(ok ? "Reporting MQTT : cible enregistree en flash"
                      : "Reporting MQTT : enregistrement en flash incomplet");
}

// Reprend la cible gardee en flash, si elle existe et reste valide. Sinon, on
// garde les valeurs de config.h (MQTT_BROKER vide : pas de reporting).
static void load_target() {
    Preferences prefs;

    // Lecture seule : echoue (sans danger) si le formulaire n'a jamais ete envoye
    if (!prefs.begin(MQTT_NVS_NAMESPACE, true)) {
        Serial.println("Reporting MQTT : aucune cible en flash, valeurs de config.h");
        return;
    }

    String broker = prefs.getString("broker", "");
    long port = prefs.getInt("port", -1);
    String topic = prefs.getString("topic", "");
    long sp = prefs.getInt("sp", -1);
    prefs.end();

    if (!valid_broker(broker) || !valid_topic(topic) || port < 1 || port > 65535 || sp < 0) {
        Serial.println("Reporting MQTT : cible en flash invalide, valeurs de config.h");
        return;
    }

    portENTER_CRITICAL(&targetMux);
    strlcpy(pendingBroker, broker.c_str(), sizeof(pendingBroker));
    pendingPort = (int)port;
    strlcpy(pendingTopic, topic.c_str(), sizeof(pendingTopic));
    pendingPeriod = (int)sp;
    targetChanged = true;
    portEXIT_CRITICAL(&targetMux);

    Serial.printf("Reporting MQTT : cible lue en flash (%s:%ld, sp %ld s)\n", broker.c_str(), port, sp);
}

void mqtt_reporting_init() {
    // Le statut JSON fait ~450 octets : bien plus que les 256 octets par defaut
    // de PubSubClient (en-tete et topic compris). Sans ceci, publish() echoue.
    mqttclient.setBufferSize(MQTT_BUFFER_SIZE);   // vaut aussi pour les messages recus
    mqttclient.setCallback(on_mqtt_message);
    lastSend = millis();
    load_target();
}

bool mqtt_reporting_set_target(const String& broker, long port, const String& topic, long sp) {
    if (!valid_broker(broker) || !valid_topic(topic) || port < 1 || port > 65535 || sp < 0) {
        return false;
    }

    // Copie atomique vis-a-vis de loop() (qui tourne sur un autre coeur)
    portENTER_CRITICAL(&targetMux);
    strlcpy(pendingBroker, broker.c_str(), sizeof(pendingBroker));
    pendingPort = (int)port;
    strlcpy(pendingTopic, topic.c_str(), sizeof(pendingTopic));
    pendingPeriod = (int)sp;
    targetChanged = true;
    targetToSave = true;
    portEXIT_CRITICAL(&targetMux);

    return true;
}

String mqtt_reporting_broker() {
    portENTER_CRITICAL(&targetMux);
    String broker(pendingBroker);
    portEXIT_CRITICAL(&targetMux);

    return broker;
}

int mqtt_reporting_port() {
    return pendingPort;
}

String mqtt_reporting_topic() {
    portENTER_CRITICAL(&targetMux);
    String topic(pendingTopic);
    portEXIT_CRITICAL(&targetMux);

    return topic;
}

int mqtt_reporting_period() {
    return pendingPeriod;
}

bool mqtt_reporting_connected() {
    return mqttclient.connected();
}

// Nouvelle cible demandee : on quitte l'ancien broker et on reprend la connexion de zero
static void apply_new_target() {
    portENTER_CRITICAL(&targetMux);
    bool changed = targetChanged;
    bool save = targetToSave;

    if (changed) {
        strlcpy(activeBroker, pendingBroker, sizeof(activeBroker));
        activePort = pendingPort;
        strlcpy(activeTopic, pendingTopic, sizeof(activeTopic));
        activePeriod = pendingPeriod;
        targetChanged = false;
        targetToSave = false;
    }
    portEXIT_CRITICAL(&targetMux);

    if (!changed) {
        return;
    }

    // Ecriture en flash hors section critique (elle prend quelques millisecondes)
    if (save) {
        save_target(activeBroker, activePort, activeTopic, activePeriod);
    }

    if (mqttclient.connected()) {
        mqttclient.disconnect();
    }

    mqttclient.setServer(activeBroker, activePort);   // associe le broker SANS se connecter
    connectTried = false;                              // essai de connexion immediat
    sendNow = (activePeriod > 0);

    if (activePeriod > 0 && activeBroker[0] != '\0') {
        Serial.printf("Reporting MQTT : %s:%d topic %s toutes les %d s\n",
                      activeBroker, activePort, activeTopic, activePeriod);
    } else {
        Serial.println("Reporting MQTT : arrete");
    }
}

// Connexion au broker, non bloquante entre deux essais. connect() lui-meme peut
// bloquer quelques secondes si le broker ne repond pas (resolution DNS, TCP).
static void connect_if_needed() {
    if (mqttclient.connected() || activePeriod <= 0 || activeBroker[0] == '\0') {
        return;
    }

    if (connectTried && millis() - lastConnectTry < MQTT_RECONNECT_PERIOD) {
        return;
    }

    connectTried = true;
    lastConnectTry = millis();

    // clientId UNIQUE sur le broker : sinon le broker deconnecte l'autre client
    // qui utilise le meme identifiant
    String clientId = "ESP32-" + WiFi.macAddress();

    // Pas de user / mot de passe : broker anonyme (allow_anonymous true)
    if (mqttclient.connect(clientId.c_str())) {
        Serial.printf("MQTT connecte a %s:%d (clientId %s)\n", activeBroker, activePort, clientId.c_str());
        // Abonnement au topic ou l'on publie (statuts des autres piscines, pour le hotspot).
        // Fait ICI pour etre refait a chaque reconnexion. QoS 0 : on garde la derniere valeur.
        if (mqttclient.subscribe(activeTopic, 0)) {
            Serial.printf("MQTT abonne a %s\n", activeTopic);
        } else {
            Serial.printf("MQTT : abonnement a %s impossible\n", activeTopic);
        }

        // Commande du serveur WaterBnB : QoS 1 pour ne pas la perdre. Le broker
        // renvoie aussitot le dernier message "retained" : apres un redemarrage,
        // l'ESP retrouve donc l'etat de location sans attendre le serveur.
        if (extraTopic[0] != '\0') {
            if (mqttclient.subscribe(extraTopic, 1)) {
                Serial.printf("MQTT abonne a %s\n", extraTopic);
            } else {
                Serial.printf("MQTT : abonnement a %s impossible\n", extraTopic);
            }
        }
    } else {
        // -4 timeout, -2 connexion TCP impossible, 2 clientId refuse, 5 non autorise
        Serial.printf("MQTT : connexion a %s:%d impossible (rc=%d), nouvel essai dans %d s\n",
                      activeBroker, activePort, mqttclient.state(), MQTT_RECONNECT_PERIOD / 1000);
    }
}

void mqtt_reporting_loop() {
    apply_new_target();

    if (WiFi.status() != WL_CONNECTED) {
        return;
    }

    connect_if_needed();

    // Traite les evenements MQTT (keepalive, messages entrants) : a chaque tour
    mqttclient.loop();
}

bool mqtt_reporting_due() {
    if (activePeriod <= 0 || !mqttclient.connected()) {
        return false;
    }

    unsigned long elapsed = millis() - lastSend;

    return (sendNow && elapsed >= MQTT_MIN_SEND_INTERVAL) || elapsed >= (unsigned long)activePeriod * 1000UL;
}

void mqtt_reporting_send_soon() {
    sendNow = true;
}

void mqtt_reporting_send(const String& body) {
    sendNow = false;
    lastSend = millis();

    if (mqttclient.publish(activeTopic, body.c_str())) {
        Serial.printf("Reporting MQTT : %u octets publies sur %s\n", body.length(), activeTopic);
    } else {
        Serial.printf("Reporting MQTT : publication de %u octets sur %s impossible (tampon %d octets)\n",
                      body.length(), activeTopic, MQTT_BUFFER_SIZE);
    }
}
