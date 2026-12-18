// Commande du serveur WaterBnB (location de la piscine).
//
// Le serveur publie l'etat de chaque piscine sur uca/iot/piscine/<ident>/cmd,
// en message "retained" (le broker le renvoie a chaque nouvel abonnement) :
//
//   {"ident":"P_22410894","occupied":true,"color":"red"}     piscine louee
//   {"ident":"P_22410894","occupied":false,"color":"green"}  piscine libre
//
// TOUTE la lecture de ce message est dans waterbnb_cmd.cpp : si le prof impose
// un autre format ("standard" JSON), c'est le seul fichier a modifier.
//
// Ce module ne depend pas d'Arduino : il est teste sur un ordinateur
// (tests/test_waterbnb_cmd.cpp).

#ifndef WATERBNB_CMD_H
#define WATERBNB_CMD_H

#include <stddef.h>

// Prefixe et suffixe du topic de commande : <prefixe><ident><suffixe>
#define WATERBNB_CMD_TOPIC_PREFIX "uca/iot/piscine/"
#define WATERBNB_CMD_TOPIC_SUFFIX "/cmd"

// Resultat de la lecture d'un message de commande
enum WaterbnbCmdResult {
    CMD_OK,             // commande valide pour notre piscine
    CMD_EMPTY,          // message vide (ex. effacement du message "retained")
    CMD_INVALID_JSON,   // pas du JSON, ou pas un objet JSON
    CMD_OTHER_IDENT,    // ident absent ou different du notre
    CMD_BAD_FIELD       // "occupied" absent ou qui n'est pas un booleen
};

// Contenu utile d'une commande
struct WaterbnbCmd {
    bool occupied;      // true : piscine louee
};

// Construit le topic de commande de la piscine ident dans buffer.
// Retourne false si buffer est trop petit (buffer contient alors "").
bool waterbnb_cmd_topic(char* buffer, size_t size, const char* ident);

// Lit un message de commande. payload n'est PAS termine par '\0' : seule
// length compte. out n'est rempli que si le resultat est CMD_OK.
WaterbnbCmdResult waterbnb_cmd_parse(const char* payload, unsigned int length,
                                     const char* selfIdent, WaterbnbCmd* out);

// Texte court pour le moniteur serie
const char* waterbnb_cmd_result_text(WaterbnbCmdResult result);

#endif
