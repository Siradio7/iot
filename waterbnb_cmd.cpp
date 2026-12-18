#include "waterbnb_cmd.h"

#include <ArduinoJson.h>
#include <stdio.h>
#include <string.h>

bool waterbnb_cmd_topic(char* buffer, size_t size, const char* ident) {
    int n = snprintf(buffer, size, "%s%s%s", WATERBNB_CMD_TOPIC_PREFIX, ident, WATERBNB_CMD_TOPIC_SUFFIX);

    if (n < 0 || (size_t)n >= size) {
        if (size > 0) {
            buffer[0] = '\0';
        }

        return false;
    }

    return true;
}

WaterbnbCmdResult waterbnb_cmd_parse(const char* payload, unsigned int length,
                                     const char* selfIdent, WaterbnbCmd* out) {
    if (payload == nullptr || length == 0) {
        return CMD_EMPTY;
    }

    // Seuls ident et occupied nous interessent ("color" est ignore : la couleur
    // de la bande se deduit de occupied). Le filtre evite d'allouer le reste.
    JsonDocument filter;
    filter["ident"] = true;
    filter["occupied"] = true;

    JsonDocument doc;

    // Version (pointeur, longueur) : le payload n'a pas de '\0' final
    if (deserializeJson(doc, payload, length, DeserializationOption::Filter(filter))) {
        return CMD_INVALID_JSON;
    }

    if (!doc.is<JsonObject>()) {
        return CMD_INVALID_JSON;   // ex. un nombre ou un tableau
    }

    const char* ident = doc["ident"];

    if (ident == nullptr || selfIdent == nullptr || strcmp(ident, selfIdent) != 0) {
        return CMD_OTHER_IDENT;
    }

    JsonVariant occupied = doc["occupied"];

    // is<bool>() est faux pour 1, "true", null... : seul un vrai booleen JSON est accepte
    if (!occupied.is<bool>()) {
        return CMD_BAD_FIELD;
    }

    if (out != nullptr) {
        out->occupied = occupied.as<bool>();
    }

    return CMD_OK;
}

const char* waterbnb_cmd_result_text(WaterbnbCmdResult result) {
    switch (result) {
        case CMD_OK:           return "ok";
        case CMD_EMPTY:        return "message vide";
        case CMD_INVALID_JSON: return "JSON invalide";
        case CMD_OTHER_IDENT:  return "autre ident";
        case CMD_BAD_FIELD:    return "occupied n'est pas un booleen";
    }

    return "inconnu";
}
