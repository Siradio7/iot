// Tests du module waterbnb_cmd sur l'ordinateur (sans ESP).
//
// Compilation et execution depuis la racine du depot (ArduinoJson installe par
// le gestionnaire de bibliotheques d'Arduino IDE) :
//
//   c++ -std=c++17 -I. -I"$HOME/Documents/Arduino/libraries/ArduinoJson/src" \
//       tests/test_waterbnb_cmd.cpp waterbnb_cmd.cpp -o /tmp/test_waterbnb_cmd \
//       && /tmp/test_waterbnb_cmd
//
// Le dossier tests/ n'est pas compile par Arduino IDE (seuls la racine et src/ le sont).

#include "waterbnb_cmd.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;

#define SELF "P_22410894"

// Le payload MQTT n'a pas de '\0' final : on passe toujours la longueur explicitement
static void check(const char* name, const char* payload, unsigned int length,
                  WaterbnbCmdResult expected, bool expectedOccupied = false) {
    WaterbnbCmd cmd = {!expectedOccupied};   // valeur opposee : verifie que out est bien ecrit
    WaterbnbCmdResult result = waterbnb_cmd_parse(payload, length, SELF, &cmd);
    bool ok = (result == expected) && (result != CMD_OK || cmd.occupied == expectedOccupied);

    printf("%s %-45s -> %s\n", ok ? "OK  " : "FAIL", name, waterbnb_cmd_result_text(result));

    if (!ok) {
        failures++;
    }
}

static void check_str(const char* name, const char* payload, WaterbnbCmdResult expected,
                      bool expectedOccupied = false) {
    check(name, payload, (unsigned int)strlen(payload), expected, expectedOccupied);
}

int main() {
    check_str("location (rouge)", "{\"ident\":\"P_22410894\",\"occupied\":true,\"color\":\"red\"}", CMD_OK, true);
    check_str("depart (vert)", "{\"ident\":\"P_22410894\",\"occupied\":false,\"color\":\"green\"}", CMD_OK, false);
    check_str("sans color", "{\"ident\":\"P_22410894\",\"occupied\":true}", CMD_OK, true);

    check("message vide (effacement du retained)", "", 0, CMD_EMPTY);
    check("pointeur nul", nullptr, 0, CMD_EMPTY);
    check_str("JSON invalide", "{\"ident\":", CMD_INVALID_JSON);
    check_str("texte quelconque", "hello", CMD_INVALID_JSON);
    check_str("nombre seul", "42", CMD_INVALID_JSON);
    check_str("tableau", "[true]", CMD_INVALID_JSON);

    check_str("autre ident", "{\"ident\":\"P_12345678\",\"occupied\":true}", CMD_OTHER_IDENT);
    check_str("ident absent", "{\"occupied\":true}", CMD_OTHER_IDENT);
    check_str("ident pas une chaine", "{\"ident\":22410894,\"occupied\":true}", CMD_OTHER_IDENT);
    check_str("ident prefixe du notre", "{\"ident\":\"P_2241089\",\"occupied\":true}", CMD_OTHER_IDENT);

    check_str("occupied absent", "{\"ident\":\"P_22410894\"}", CMD_BAD_FIELD);
    check_str("occupied chaine \"true\"", "{\"ident\":\"P_22410894\",\"occupied\":\"true\"}", CMD_BAD_FIELD);
    check_str("occupied nombre 1", "{\"ident\":\"P_22410894\",\"occupied\":1}", CMD_BAD_FIELD);
    check_str("occupied null", "{\"ident\":\"P_22410894\",\"occupied\":null}", CMD_BAD_FIELD);

    // Longueur plus courte que le texte : seuls les premiers octets comptent
    // (comme un payload MQTT suivi d'autres octets en memoire)
    const char* withGarbage = "{\"ident\":\"P_22410894\",\"occupied\":true}GARBAGE";
    check("octets apres la longueur ignores", withGarbage, (unsigned int)strlen(withGarbage) - 7, CMD_OK, true);
    check("payload coupe par la longueur", withGarbage, 20, CMD_INVALID_JSON);

    // Topic de commande
    char topic[64];
    bool built = waterbnb_cmd_topic(topic, sizeof(topic), SELF);
    bool topicOk = built && strcmp(topic, "uca/iot/piscine/P_22410894/cmd") == 0;
    printf("%s %-45s -> %s\n", topicOk ? "OK  " : "FAIL", "topic de commande", topic);
    failures += topicOk ? 0 : 1;

    char small[10];
    bool tooSmall = !waterbnb_cmd_topic(small, sizeof(small), SELF) && small[0] == '\0';
    printf("%s %-45s\n", tooSmall ? "OK  " : "FAIL", "tampon trop petit refuse");
    failures += tooSmall ? 0 : 1;

    printf("\n%d echec(s)\n", failures);

    return failures == 0 ? 0 : 1;
}
