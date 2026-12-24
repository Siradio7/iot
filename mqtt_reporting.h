// Reporting periodique en MQTT : l'ESP publie son statut JSON (le meme que le
// reporting HTTP) sur un topic, via un broker. Broker, port, topic et periode
// sont choisis depuis la page d'administration (formulaire POST /targetmqtt).
//
// L'ESP s'abonne aussi a ce topic pour recevoir les statuts des autres objets,
// et a un topic supplementaire (commande du serveur WaterBnB, voir waterbnb_cmd.h).
//
// L'ESP est un CLIENT MQTT (bibliotheque PubSubClient, synchrone) : tout le
// travail reseau se fait dans loop(), jamais dans un handler HTTP.

#ifndef MQTT_REPORTING_H
#define MQTT_REPORTING_H

#include <Arduino.h>

// Fonction appelee pour chaque message recu sur le topic (y compris nos propres
// publications) : payload n'est PAS termine par '\0', utiliser length.
typedef void (*MqttMessageHandler)(const char* topic, const char* payload, unsigned int length);

// Reprend la cible gardee en flash (NVS) par le dernier formulaire accepte, sinon
// les valeurs de config.h (reporting inactif tant que sp vaut 0 ou qu'aucun broker n'est choisi)
void mqtt_reporting_init();

// L'ESP s'abonne au topic ou il publie (pour connaitre les autres piscines) :
// chaque message recu est passe a handler, depuis mqtt_reporting_loop().
void mqtt_reporting_on_message(MqttMessageHandler handler);

// Topic supplementaire auquel s'abonner (QoS 1), en plus du topic de publication :
// abonnement refait a chaque (re)connexion. A appeler dans setup(), avant le
// premier mqtt_reporting_loop(). Retourne false si le topic est vide ou trop long.
bool mqtt_reporting_subscribe_extra(const char* topic);

// Nouvelle cible. Retourne false sans rien changer si un champ est invalide
// (broker : nom ou IP sans espace ; port : 1 a 65535 ; topic : sans + ni # ;
// sp : secondes, 0 = arret). Peut etre appelee depuis un handler HTTP :
// la reconnexion au nouveau broker et l'enregistrement en flash sont faits plus
// tard par mqtt_reporting_loop().
bool mqtt_reporting_set_target(const String& broker, long port, const String& topic, long sp);

String mqtt_reporting_broker();
int mqtt_reporting_port();
String mqtt_reporting_topic();
int mqtt_reporting_period();   // secondes, 0 = reporting arrete
bool mqtt_reporting_connected();

// A appeler a CHAQUE tour de loop() : applique une nouvelle cible, (re)connecte
// au broker si besoin (un essai toutes les MQTT_RECONNECT_PERIOD ms) et fait
// tourner le client MQTT (keepalive, messages entrants).
void mqtt_reporting_loop();

// Vrai si le client est connecte, que sp > 0 et que la periode est ecoulee
bool mqtt_reporting_due();

// Publie body sur le topic choisi (QoS 0)
void mqtt_reporting_send(const String& body);

// Demande une publication anticipee, sans attendre la fin de la periode (hotspot ou
// occupation qui change : la carte change de couleur tout de suite).
// Au plus une toutes les MQTT_MIN_SEND_INTERVAL ms.
void mqtt_reporting_send_soon();

#endif
