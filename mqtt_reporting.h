// Reporting periodique en MQTT : l'ESP publie son statut JSON (le meme que le
// reporting HTTP) sur un topic, via un broker. Broker, port, topic et periode
// sont choisis depuis la page d'administration (formulaire POST /targetmqtt).
//
// L'ESP est un CLIENT MQTT (bibliotheque PubSubClient, synchrone) : tout le
// travail reseau se fait dans loop(), jamais dans un handler HTTP.

#ifndef MQTT_REPORTING_H
#define MQTT_REPORTING_H

#include <Arduino.h>

// Valeurs de config.h (reporting inactif tant que sp vaut 0 ou qu'aucun broker n'est choisi)
void mqtt_reporting_init();

// Nouvelle cible. Retourne false sans rien changer si un champ est invalide
// (broker : nom ou IP sans espace ; port : 1 a 65535 ; topic : sans + ni # ;
// sp : secondes, 0 = arret). Peut etre appelee depuis un handler HTTP :
// la reconnexion au nouveau broker est faite plus tard par mqtt_reporting_loop().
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

#endif
