# Membres du groupe 6:

1. Olesea Popa
2. Mamadou Siradiou Diallo
3. Boulerbah Yasser

# IoT Project

Projet de régulation de température autour d'un ESP32, développé avec Arduino IDE (groupe GR_F).

L'ESP32 mesure la température et la luminosité, pilote un chauffage, une climatisation, un ventilateur, une bande de LEDs et une alerte incendie, et envoie son état au format JSON du cours. Un tableau de bord Node-RED affiche cet état et permet de modifier les seuils de régulation à distance.

**WaterBnB** (projet final) : un service de location de piscines connectées. Depuis la carte Node-RED, un client s'identifie et clique sur « Louer » ou « Partir » ; le serveur WaterBnB (dépôt d'Olesea, Flask + MongoDB Atlas) accepte ou refuse, puis publie l'état de la piscine sur MQTT ; la bande LED de l'ESP passe au **rouge** (occupée) ou au **vert** (libre). Voir [WaterBnB](#waterbnb-location-des-piscines).

```text
ESP32 ──USB série──▶ esp32-bridge (Mac) ──TCP 5001──▶ Node-RED (Docker) ──▶ tableau de bord
      ◀─────────────────────────────────────────────────── seuils (curseurs)

ESP32 ──WiFi, HTTP POST /esp (reporting)──────────────▶ Node-RED
ESP32 ──WiFi, MQTT uca/iot/piscine──▶ broker ──▶ Node-RED (carte des piscines), autres ESP (hotspot),
                                             └─▶ serveur anti-triche (mqtt_python/surveillance.py)
navigateur / curl ──HTTP──▶ ESP32 (page d'administration, API /value, /set, /gps)

WaterBnB : carte Node-RED ──lien « Louer » / « Partir » (GET /open, /close)──▶ serveur WaterBnB
           serveur WaterBnB ──MQTT uca/iot/piscine/<ident>/cmd (retained)──▶ broker ──▶ ESP32 (bande LED), Node-RED (liens)
```

Sommaire :

- [Démarrage rapide](#démarrage-rapide-macos)
- [Guide de test (critères d'évaluation)](#guide-de-test-critères-dévaluation)
- [Structure du projet](#structure-du-projet) et [rôle des fichiers](#rôle-des-fichiers)
- [Firmware Arduino](#firmware-arduino) : [régulation](#régulation), [détection d'incendie](#détection-dincendie), [serveur HTTP](#serveur-http-de-lesp-tp-http), [reporting MQTT](#reporting-mqtt-tp-mqtt), [JSON envoyé](#json-envoyé-par-lesp)
- Piscines (TP géolocalisation) : [carte](#carte-des-piscines-tp-géolocalisation), [position (API)](#position-de-la-piscine-api), [hotspot](#hotspot-edge-computing), [surveillance anti-triche](#surveillance-anti-triche-du-hotspot)
- [WaterBnB (location des piscines)](#waterbnb-location-des-piscines) : [côté ESP](#côté-esp--commande-du-serveur), [côté Node-RED](#côté-node-red--client-et-liens), [dashboard MongoDB Charts](#dashboard-mongodb-charts), [tests](#9-waterbnb--location-dune-piscine)
- [Validateur JSON](#validateur-json)
- [Bridge et Node-RED](#bridge-et-node-red) : [tableau de bord](#tableau-de-bord), [retour vers l'ESP](#retour-vers-lesp-seuils-depuis-le-dashboard)
- [Dépannage](#dépannage)

## Démarrage rapide (macOS)

Prérequis : Arduino IDE 2 avec le support ESP32 et les bibliothèques (voir [Prérequis firmware](#prérequis-firmware)), Docker Desktop démarré, Node.js 20 ou plus récent.

1. **WiFi** : copier `wifi_secrets.example.h` en `wifi_secrets.h` et y mettre le SSID et le mot de passe de son point d'accès (WiFi **2,4 GHz**, par exemple un partage de connexion). Sans ce fichier, l'ESP ne connaît que les points d'accès du cours (voir [Connexion WiFi](#connexion-wifi)).
2. **Envoyer la page d'administration** dans la mémoire flash de l'ESP : ⌘⇧P → **Upload LittleFS to Pico/ESP8266/ESP32** (voir [Fichiers en mémoire flash](#fichiers-en-mémoire-flash-littlefs)). Sans cette étape, pas de page, donc pas de formulaire de reporting HTTP ni MQTT. À refaire après chaque modification de `data/`.
3. **Téléverser le firmware** : ouvrir `iot.ino` dans Arduino IDE, choisir la carte et le port, cliquer sur **Téléverser**.
4. **Fermer le moniteur série** d'Arduino IDE : un seul programme peut utiliser le port USB à la fois.
5. **Lancer Node-RED**, depuis la racine du dépôt. Pour la carte des piscines et WaterBnB, créer d'abord `nodered/.env` avec l'adresse du broker MQTT (`MQTT_BROKER=test.mosquitto.org` avec Internet, en salle celle de l'enseignant) et celle du serveur WaterBnB (`WATERBNB_URL=...`, voir [WaterBnB](#côté-node-red--client-et-liens)) :

    ```bash
    cd nodered
    docker compose up -d --build
    ```

6. **Lancer le bridge**, dans un autre terminal, depuis la racine du dépôt :

    ```bash
    cd esp32-bridge
    npm ci        # une seule fois
    npm start
    ```

    Le port série par défaut est `/dev/cu.usbserial-0001`. S'il est différent (voir `ls /dev/cu.*`), le définir dans `esp32-bridge/.env` (voir [Lancer le bridge](#lancer-le-bridge-sérietcp)).

7. **Ouvrir le tableau de bord** : <http://localhost:1880/ui> (éditeur Node-RED : <http://localhost:1880>).

Le terminal du bridge doit afficher `ESP32 connecté`, puis `Node-RED connecté`, puis une ligne `ESP32 → {"status":...}` par seconde. Le tableau de bord se remplit en quelques secondes.

**Carte des piscines (MQTT)** : ouvrir la page de l'ESP (`http://<IP_ESP>/`, IP affichée au démarrage dans le moniteur série), saisir le broker dans le formulaire « Reporting MQTT » (aucun broker par défaut ; il est ensuite gardé en flash), puis ouvrir l'onglet « Tab of Swimming Pools » du tableau de bord (menu ☰). Le détail est dans le [guide de test, partie 8](#8-piscines--carte-position-hotspot-anti-triche-tp-géolocalisation).

**WaterBnB** : dans l'onglet des piscines, saisir son identifiant client dans le formulaire au-dessus de la carte, cliquer sur **SUBMIT**, puis sur le lien « Louer » du marqueur. Voir le [guide de test, partie 9](#9-waterbnb--location-dune-piscine).

## Guide de test (critères d'évaluation)

Ce guide reprend la grille d'évaluation, critère par critère. Il suppose que le [démarrage rapide](#démarrage-rapide-macos) est fait : firmware téléversé, Node-RED et bridge lancés, tableau de bord ouvert.

**Où observer :**

| Observation | Où |
| --- | --- |
| LEDs de la carte | LED rouge (GPIO 21, radiateur), LED verte (GPIO 19, clim), LED intégrée bleue (GPIO 2, incendie ou hotspot), bande de 5 LEDs (GPIO 13, occupation de la piscine WaterBnB), ventilateur (GPIO 27) |
| JSON brut envoyé chaque seconde | terminal du bridge : lignes `ESP32 → {...}` |
| Tableau de bord | <http://localhost:1880/ui> |

**Méthode : tester la régulation sans chauffer ni refroidir.** Les curseurs « Seuil haut » et « Seuil bas » du tableau de bord (carte Seuils) modifient les seuils de l'ESP en direct. Il suffit donc de placer les seuils au-dessus ou en dessous de la température actuelle de la pièce, notée **T** ci-dessous (jauge Température). Les textes « Seuil bas » / « Seuil haut » affichent les seuils **réellement appliqués** par l'ESP.

> Le seuil bas doit toujours rester **inférieur** au seuil haut, sinon l'ESP refuse la commande. Pour monter les deux seuils, déplacer d'abord le seuil haut ; pour les descendre, déplacer d'abord le seuil bas.
>
> Au redémarrage de l'ESP (relance du bridge, téléversement), les seuils reviennent à 25 °C / 26 °C.

### 1. Régulation (radiateur LED rouge, climatisation LED verte)

| Étape | Curseurs (dans l'ordre) | Attendu sur la carte | Attendu sur le tableau de bord / JSON |
| --- | --- | --- | --- |
| Chauffage | seuil haut = T + 3, puis seuil bas = T + 2 | **LED rouge** allumée, LED verte éteinte, ventilateur arrêté | bannière verte `CHAUFFAGE`, led Radiateur allumée ; `"heat":"ON"`, `"regul":"RUNNING"` |
| Repos | seuil bas = T − 1, puis seuil haut = T + 1 | LEDs rouge et verte éteintes, ventilateur arrêté | bannière orange `REPOS` ; `"heat":"OFF"`, `"cold":"OFF"`, `"regul":"HALT"` |
| Climatisation | seuil bas = T − 4, puis seuil haut = T − 2 | **LED verte** allumée, LED rouge éteinte, ventilateur en marche | bannière rouge `CLIMATISATION`, led Clim allumée ; `"cold":"ON"`, `"regul":"RUNNING"` |

Les basculements utilisent une hystérésis de 0,3 °C (voir [Régulation](#régulation)) : près d'un seuil, l'état précédent est conservé.

### 2. Ventilateur : régulation progressive

En climatisation, la vitesse augmente avec l'écart entre T et le seuil haut. Partir de l'étape Climatisation ci-dessus, **descendre d'abord le seuil bas** à T − 6, puis changer le seuil haut :

| Écart T − seuil haut | PWM (`fanspeed` du JSON) | Jauge Ventilateur |
| --- | --- | --- |
| 0 (ou clim maintenue par l'hystérésis) | 80 | 31 % |
| 1 °C | 115 | 45 % |
| 2 °C | 150 | 59 % |
| 3 °C | 185 | 73 % |
| 4 °C | 220 | 86 % |
| 5 °C ou plus | 255 | 100 % |

Le ventilateur est à 0 hors climatisation et en cas d'incendie.

### 3. Bande de LEDs : occupation de la piscine (WaterBnB)

Depuis le projet WaterBnB, la bande ne montre **plus la température** : elle montre si la piscine est disponible à la location, comme le demande le sujet (« verte : disponible, rouge : occupée »). La régulation, le ventilateur et les LEDs 1 et 2 ne changent pas.

| Situation | Couleur de la bande |
| --- | --- |
| Piscine libre (pas louée, pas de lampe sur le capteur) | **vert** |
| Piscine louée (dernière commande du serveur : `occupied` à `true`) | **rouge** |
| Lampe de téléphone collée au capteur de lumière (présence) | **rouge** |

Les tests détaillés sont dans la [partie 9](#9-waterbnb--location-dune-piscine).

### 4. Incendie : LED 2 et arrêt du ventilateur

La règle et ses choix sont détaillés dans [Détection d'incendie](#détection-dincendie). Il faut de la **lumière forte et de la chaleur en même temps**. Après le démarrage de l'ESP, attendre environ 30 s.

| Test | Attendu |
| --- | --- |
| Lampe (téléphone) collée au capteur de lumière, seule | pas d'incendie : `"fire":false` |
| Capteur de température chauffé seul (le tenir dans la main) au-delà de 28 °C | pas d'incendie |
| Lampe **et** capteur de température chauffé, au moins 5 s | **LED bleue (GPIO 2) allumée**, bannière `INCENDIE` qui clignote, led Feu allumée, `"fire":true` |
| Même test pendant la climatisation (étape 3 du test 1) | le **ventilateur s'arrête** (`"fanspeed":0`) alors que `"cold"` reste `"ON"` |
| Flash d'une seconde | pas d'incendie (moyennes glissantes) |
| Retirer lampe et chaleur | l'alerte s'éteint après quelques secondes |

La lampe doit éclairer plus fort que la lumière ambiante : en plein soleil, faire le test à l'ombre.

**Méthode (moyenne)** : la luminosité et la température sont chacune moyennées sur les 5 dernières mesures (`light_sensor.cpp`, `sensor_service.cpp`), et la lumière est comparée à une référence de lumière ambiante.

### 5. JSON : bibliothèque et validateur

| Test | Attendu |
| --- | --- |
| Lire une ligne `ESP32 → {...}` dans le terminal du bridge | une ligne JSON par seconde au format du cours (voir [JSON envoyé](#json-envoyé-par-lesp)), construite avec ArduinoJson dans `make_json.cpp` |
| `cd validator && npm ci && npm test` | `Tous les tests passent.` : 2 JSON valides acceptés, 12 JSON non conformes refusés avec la raison |
| Copier une ligne réelle (sans `ESP32 → `) dans un fichier, puis `node validate.js chemin/fichier.json` dans `validator/` | `✅ ... : VALIDE` |
| Valider n'importe quel autre fichier JSON | `✅ VALIDE` ou `❌ NON VALIDE` avec la liste des erreurs ; aucun plantage (fichier absent, vide, mal formé) |

### 6. Tableau de bord : informations et retour vers l'ESP

| Test | Attendu |
| --- | --- |
| Ouvrir <http://localhost:1880/ui> | les cartes décrites dans [Tableau de bord](#tableau-de-bord) se mettent à jour chaque seconde |
| Déplacer le curseur Seuil bas, puis Seuil haut (seuil bas < seuil haut) | le terminal du bridge affiche `Node-RED → {"lt":...}` / `{"ht":...}`, puis les textes Seuil bas / Seuil haut prennent les nouvelles valeurs (`regul.lt` / `regul.ht` du JSON) |
| Mettre le seuil bas au-dessus du seuil haut | commande refusée : les textes ne changent pas, Node-RED affiche un avertissement `commande refusee` |

Test du retour vers l'ESP sans Node-RED : bridge arrêté, moniteur série d'Arduino IDE à 9600 bauds avec la fin de ligne « New Line », envoyer `{"lt":22,"ht":24}` puis `{"ht":"abc"}` (refusée).

### 7. Code : structure et commentaires

- Un module par capteur ou actionneur (`*_sensor`, `led`, `fan`, `led_strip`), la logique dans `sensor_service`, le JSON dans `make_json`, les commandes reçues dans `command` ; `iot.ino` ne fait qu'orchestrer (voir [Rôle des fichiers](#rôle-des-fichiers)).
- Tous les GPIO sont dans `pins.h`, tous les réglages (avec leur unité) dans `config.h`.
- Chaque fichier commence par un commentaire de rôle ; les choix non évidents (hystérésis, vitesse du ventilateur, détection d'incendie, lecture des commandes) sont expliqués dans le code.

### 8. Piscines : carte, position, hotspot, anti-triche (TP géolocalisation)

Préparation :

- Mac et ESP sur un réseau d'où le broker est joignable (en salle, WiFi `IOT` et broker de l'enseignant ; avec Internet, `test.mosquitto.org`) ;
- page de l'ESP envoyée par **Upload LittleFS** puis firmware téléversé (voir [Démarrage rapide](#démarrage-rapide-macos)) ;
- `MQTT_BROKER` réglé dans `nodered/.env`, puis `docker compose up -d` dans `nodered/` (indispensable après chaque modification de `.env`) ;
- broker saisi dans le formulaire « Reporting MQTT » de la page de l'ESP (aucun broker par défaut ; ensuite gardé en flash, voir [Reporting MQTT](#reporting-mqtt-tp-mqtt)) ;
- pour le serveur anti-triche : environnement Python créé une fois (voir [Surveillance anti-triche](#surveillance-anti-triche-du-hotspot)).

| Test | Attendu |
| --- | --- |
| Moniteur série après la saisie du broker | `MQTT connecte a ...`, `MQTT abonne a uca/iot/piscine`, puis `Reporting MQTT : ... octets publies sur uca/iot/piscine` |
| <http://localhost:1880/ui>, onglet des piscines | notre marqueur `P_22410894` à la position de `config.h`, avec les piscines des autres groupes ; clic : propriétaire et température |
| `curl "http://<IP_ESP>/location/value?gps"` | `{"lat":...,"lon":...}` |
| `curl -X PUT http://<IP_ESP>/gps -H "Content-Type: application/json" -d '{"lat": 43.70, "lon": 7.25}'` | réponse `200` avec la nouvelle position ; le marqueur se déplace aussitôt sur la carte |
| Même commande avec `'{"lat": "abc"}'` | `400`, la position ne change pas |
| `curl "http://<IP_ESP>/value?hotspot"` | `hotspot`, `voisines` (piscines dans le rayon), `plus_chaude`, `connues` |
| Doigt sur le capteur de température jusqu'à dépasser `plus_chaude` | moniteur `Hotspot : OUI`, **LED 2 allumée**, marqueur **rouge** sans attendre la période ; il le reste tant que la piscine est la plus chaude, puis redevient bleu |
| Lampe de téléphone collée au capteur de lumière | `piscine.occupied` à `true` : pile **pleine** sur la carte, bande LED **rouge** |
| `curl "http://<IP_ESP>/set?radius=25"` puis `/value?hotspot` | `radius` 25, plus de `voisines` ; `/set?radius=0` est refusé (`400`) |
| `mqtt_python/.venv/bin/python mqtt_python/surveillance.py --broker <broker>` | tableau des piscines toutes les 30 s ; une piscine qui se déclare hotspot à tort est signalée `TRICHE` (voir [Surveillance anti-triche](#surveillance-anti-triche-du-hotspot)) |

### 9. WaterBnB : location d'une piscine

Préparation (en plus de la partie 8) :

- l'ESP et le Mac sur un réseau qui laisse passer le port 1883 vers Internet, par exemple **le partage de connexion d'un iPhone** (voir [Tester avec un partage de connexion](#tester-avec-un-partage-de-connexion-iphone)) ;
- broker `test.mosquitto.org`, port `1883`, topic `uca/iot/piscine`, période **10** (jamais `0` : l'ESP ne se connecterait pas et ne recevrait aucune commande) dans le formulaire « Reporting MQTT » de l'ESP ;
- `WATERBNB_URL` réglé dans `nodered/.env`, puis `docker compose up -d` dans `nodered/` ;
- un identifiant client **connu du serveur** (nom exact ou numéro étudiant).

**ESP seul** (sans le serveur, en simulant ses messages) :

| Test | Attendu |
| --- | --- |
| Moniteur série au démarrage | `Topic de commande WaterBnB : uca/iot/piscine/P_22410894/cmd`, `Piscine libre (...)`, bande **verte** |
| Après la saisie du broker | `MQTT abonne a uca/iot/piscine` puis `MQTT abonne a uca/iot/piscine/P_22410894/cmd` |
| `mosquitto_pub -h test.mosquitto.org -t uca/iot/piscine/P_22410894/cmd -r -q 1 -m '{"ident":"P_22410894","occupied":true,"color":"red"}'` | `Commande WaterBnB : louee`, `Piscine OCCUPEE (louee : oui, ...)`, bande **rouge** aussitôt ; `piscine.occupied` à `true` dans le statut publié environ 2 s après |
| Même commande avec `"occupied":false,"color":"green"` | `Commande WaterBnB : libre`, bande **verte** |
| Messages invalides, **sans `-r`** : `'{"ident":"P_22410894","occupied":"yes"}'`, `'pas du json'`, `'{"ident":"P_99999999","occupied":true}'`, `-n` (vide) | `Commande WaterBnB ignoree : ...` (raison), couleur inchangée, pas de redémarrage (`uptime` continue) |
| Commande « louée » avec `-r`, puis bouton **EN** | bande verte au démarrage, puis **rouge** toute seule : le broker renvoie le dernier message gardé |
| Capteur de température débranché, puis commandes louée / libre | `{"erreur":"capteur de temperature non detecte"}`, mais la bande suit quand même les commandes |
| Lampe collée au capteur de lumière, piscine libre | `Piscine OCCUPEE (louee : non, presence : oui)`, bande **rouge** ; lampe retirée : **verte** |
| Fin des tests : `mosquitto_pub -h test.mosquitto.org -t uca/iot/piscine/P_22410894/cmd -r -n` | le broker ne garde plus de commande (`mosquitto_sub ... -W 5` n'affiche rien) |

**Avec Node-RED et le serveur WaterBnB** (onglet « Tab of Swimming Pools » de <http://localhost:1880/ui>) :

| Test | Attendu |
| --- | --- |
| Clic sur le marqueur `P_22410894`, sans client | ligne `WaterBnB : identifiez-vous ...`, **pas de lien** |
| Identifiant saisi dans « Client ID », bouton **SUBMIT** (la touche Entrée n'envoie pas le formulaire), puis marqueur rouvert | `WaterBnB : client : <identifiant>` et lien **« Louer P_22410894 (client ...) »** vers `<WATERBNB_URL>/open?idu=...&idswp=P_22410894` |
| Clic sur « Louer » (piscine libre, ESP qui publie, pas de lampe) | nouvel onglet `{"granted":"YES",...}` ; bande **rouge** ; marqueur rouvert : lien **« Partir de P_22410894 »** vers `/close` |
| Clic sur « Partir » | `{"closed":"YES",...,"invoice":{...}}` (facture) ; bande **verte** ; le lien redevient « Louer » |

> Terminer toujours par « Partir » : sinon la piscine reste louée. Chaque essai est enregistré dans la base du serveur.

**Tests sur le Mac, sans ESP** :

```bash
# Lecture de la commande par l'ESP (module waterbnb_cmd, compilé pour le Mac)
c++ -std=c++17 -I. -I"$HOME/Documents/Arduino/libraries/ArduinoJson/src" \
    tests/test_waterbnb_cmd.cpp waterbnb_cmd.cpp -o /tmp/test_waterbnb_cmd && /tmp/test_waterbnb_cmd

# Fausses routes de Node-RED (aucune publication MQTT)
curl "http://localhost:1880/open?idu=test&idswp=P_22410894"    # {"granted":"YES",...}
curl "http://localhost:1880/close?idu=test&idswp=P_22410894"   # {"closed":"YES",...}
curl "http://localhost:1880/open?idswp=P_22410894"             # {"granted":"NO",...} : idu manquant
```

## Structure du projet

Les fichiers `.cpp` et `.h` du firmware sont à la racine du sketch, comme l'exige Arduino IDE. Les autres dossiers ne sont pas compilés par Arduino IDE.

```text
iot/
├── iot.ino                  point d'entrée du firmware
├── config.h                 réglages (seuils, PWM, incendie, JSON...)
├── pins.h                   brochage
├── temperature_sensor.h/.cpp
├── light_sensor.h/.cpp
├── led.h/.cpp
├── fan.h/.cpp
├── led_strip.h/.cpp
├── sensor_service.h/.cpp
├── sensor_data.h
├── make_json.h/.cpp
├── command.h/.cpp
├── littlefs_utils.h/.cpp    système de fichiers LittleFS
├── wifi_utils.h/.cpp        connexion WiFi (wificonnect_multi du cours)
├── http_server.h/.cpp       serveur HTTP asynchrone : page d'administration et API
├── reporting.h/.cpp         reporting périodique : POST /esp?mac=... vers Node-RED
├── mqtt_reporting.h/.cpp    reporting périodique en MQTT : publication du statut sur un topic
├── hotspot.h/.cpp           hotspot « at the edge » : piscines voisines (Haversine)
├── location.h/.cpp          position de la piscine : config.h au démarrage, puis PUT /gps
├── manual_control.h/.cpp    forçage manuel chauffage / climatisation (/set)
├── waterbnb_cmd.h/.cpp      WaterBnB : lecture du message de commande du serveur (topic .../cmd)
├── wifi_secrets.example.h   modèle du fichier local wifi_secrets.h (mot de passe WiFi, ignoré par Git)
├── data/                    fichiers envoyés dans la mémoire flash de l'ESP (LittleFS)
│   ├── index.html           page d'administration (placeholders %...%)
│   └── esp.css
├── tests/                   tests du firmware sur le Mac (non compilés par Arduino IDE)
│   └── test_waterbnb_cmd.cpp
├── mqtt_full/               exemple MQTT du TP (sketch autonome, compilé à part)
├── mqtt_python/             client MQTT et serveur de surveillance anti-triche (Python, paho-mqtt)
├── validator/               validateur JSON (Node.js, Ajv)
│   ├── schema.json
│   ├── validator.js
│   ├── validate.js
│   ├── test.js
│   └── examples/
├── esp32-bridge/            bridge série ⇄ TCP (Node.js)
│   └── bridge.js
├── nodered/                 Node-RED dans Docker
│   ├── .env                 local, ignoré par Git : MQTT_BROKER (broker du flow), WATERBNB_URL (serveur WaterBnB)
│   ├── docker-compose.yml
│   ├── Dockerfile
│   └── data/flows.json      flow et tableau de bord (seul fichier de data/ versionné)
└── README.md
```

## Brochage et matériel

Les GPIO sont définis dans `pins.h`. Adapter ces valeurs si le montage diffère :

| Fonction | GPIO | Remarque |
| --- | ---: | --- |
| Données du DS18B20 | 23 | Bus OneWire ; prévoir la résistance de rappel requise par le capteur, généralement 4,7 kΩ entre DATA et 3,3 V |
| Entrée analogique de luminosité | 33 | Signal analogique de 0 à 3,3 V, lu de 0 à 4095 |
| LED climatisation (verte) | 19 | Sortie logique, utiliser une résistance avec une LED |
| LED chauffage / radiateur (rouge) | 21 | Sortie logique, utiliser une résistance avec une LED |
| Commande PWM du ventilateur | 27 | GPIO de commande uniquement ; piloter le moteur avec un étage de puissance adapté |
| Bande NeoPixel (5 LED) | 13 | Alimentation adaptée à la bande et masse commune avec l'ESP32 |
| LED 2 (bleue intégrée) : alerte incendie **ou** hotspot | 2 | Allumée en cas d'incendie ou si la piscine est un hotspot ; le comportement au démarrage dépend de la carte |

Ne branchez pas directement un moteur, un radiateur ou un appareil secteur sur un GPIO. Utilisez des drivers et alimentations adaptés, reliez les masses lorsque le montage le requiert et vérifiez les tensions avant mise sous tension.

Le capteur de luminosité est **inversé** : plus de lumière donne une valeur ADC plus **basse**.

## Rôle des fichiers

| Fichier | Rôle |
| --- | --- |
| `iot.ino` | Point d'entrée : `setup()` initialise les modules ; `loop()` lit les commandes, puis toutes les `PERIODE_MESURE` ms mesure, décide, pilote les actionneurs et envoie le JSON. Trie aussi les messages MQTT reçus (commande WaterBnB ou statut d'une autre piscine) et tient l'état « louée » : la piscine est occupée si elle est louée **ou** si une présence est détectée, ce qui décide de la couleur de la bande. |
| `config.h` | Tous les réglages : seuils de température au démarrage et bornes, hystérésis, PWM, détection d'incendie, période de mesure, constantes du JSON, position de départ de la piscine, reporting HTTP et MQTT au démarrage (broker, topic, période), hotspot (rayon, expiration) et seuil de présence par la lumière (`SEUIL_OCCUPATION_LUMIERE`). |
| `pins.h` | Brochage ; les GPIO ne sont définis qu'ici. |
| `temperature_sensor` | Lecture du DS18B20. |
| `light_sensor` | Lecture de la photorésistance et moyenne glissante. |
| `led` | LEDs témoins climatisation, radiateur et alerte incendie. |
| `fan` | Ventilateur en PWM. |
| `led_strip` | Bande NeoPixel en vert (piscine libre) ou rouge (piscine occupée). |
| `sensor_service` | Logique : mesures, décision de régulation avec hystérésis, vitesse du ventilateur, seuils modifiables, détection d'incendie. États : `CHAUFFAGE`, `REPOS`, `CLIMATISATION`. |
| `sensor_data.h` | Structure `SensorData` (température, luminosité moyennée). |
| `make_json` | Construction du statut JSON du cours avec ArduinoJson ; `piscine.occupied` est calculé dans `iot.ino` (louée OU présence). |
| `command` | Lecture non bloquante des commandes JSON reçues sur le port série et application des seuils. |
| `littlefs_utils` | Montage de LittleFS et liste des fichiers présents (fonction `listDir` de l'exemple Espressif). |
| `http_server` | Serveur ESPAsyncWebServer : `GET /`, `POST /target`, `POST /targetmqtt`, `GET /value`, `GET /set`, `PUT /gps`, `GET /location/value`. Les handlers ne lisent jamais un capteur : ils renvoient la dernière mesure mémorisée par `loop()`. |
| `reporting` | Cible du reporting (ip, port, période) et envoi du `POST /esp?mac=...` depuis `loop()`. |
| `mqtt_reporting` | Client MQTT (PubSubClient) : cible du reporting (broker, port, topic, période), cible gardée en flash (NVS) et reprise au démarrage, connexion au broker et publication du statut depuis `loop()`. S'abonne, à chaque (re)connexion, au topic de publication et à un topic supplémentaire (la commande WaterBnB). |
| `location` | Latitude et longitude de la piscine : valeurs de `config.h` au démarrage, modifiables par `PUT /gps`, lues par le JSON, le hotspot et `GET /location/value?gps`. |
| `hotspot` | Mémorise la dernière température et la position des autres piscines reçues sur le topic MQTT et décide si la nôtre est un hotspot (distance de Haversine, rayon réglable). Indépendant d'Arduino : testable sur ordinateur. |
| `manual_control` | Forçage `on` / `off` / `auto` du chauffage et de la climatisation. |
| `waterbnb_cmd` | Seul endroit qui lit le message de commande du serveur WaterBnB (`ident`, `occupied`) et construit le topic `uca/iot/piscine/<INFO_IDENT>/cmd`. Indépendant d'Arduino : testé sur le Mac (`tests/`). |
| `wifi_utils` | Connexion WiFi au meilleur point d'accès connu (`wificonnect_multi` du cours) et affichage de son état. |

## Fonctionnement général

```text
                         iot.ino (loop)
                               │
        ┌──────────────────────┼─────────────────────────┐
        ▼                      ▼                         ▼
     command          sensor_service_read          make_json
 (seuils reçus)     temperature + light (moy.)   (ligne JSON → série)
        │                      │
        ▼                      ▼
  seuil bas / haut ──▶  décision de régulation ──▶ CHAUFFAGE / REPOS / CLIMATISATION
                               │                     │          │           │
                               │                LED rouge   (éteint)   LED verte + ventilateur
                               ▼
                     détection d'incendie ──▶ LED 2 + arrêt du ventilateur

   commande WaterBnB (MQTT .../cmd) ──▶ louée ─┐
   luminosité < SEUIL_OCCUPATION_LUMIERE ──────┴─ OU ──▶ occupée ──▶ bande rouge (sinon verte), piscine.occupied
```

## Firmware Arduino

### Prérequis firmware

- Arduino IDE 2.x et le paquet **esp32 by Espressif Systems**, version 3.x (le code utilise l'API PWM `ledcAttach` du core ESP32 3.x).
- Bibliothèques Arduino : `OneWire`, `DallasTemperature`, `Adafruit NeoPixel` et `ArduinoJson` version 7.
- MQTT : `PubSubClient` (Nick O'Leary), depuis le gestionnaire de bibliothèques.
- Serveur HTTP : `ESPAsyncWebServer` et `AsyncTCP` (organisation [ESP32Async](https://github.com/ESP32Async), à installer depuis les archives GitHub dans `~/Documents/Arduino/libraries`, puis rouvrir l'IDE). `HTTPClient` est fourni avec le paquet ESP32.
- Une carte ESP32 compatible avec les GPIO déclarés dans `pins.h`.

Installer le paquet ESP32 depuis **Outils → Type de carte → Gestionnaire de cartes**, puis les bibliothèques depuis **Croquis → Inclure une bibliothèque → Gérer les bibliothèques**. Sélectionner le bon modèle de carte et le bon port dans le menu **Outils**.

### Compiler et téléverser

Ouvrir `iot.ino` dans Arduino IDE. Cliquer sur **Vérifier**, puis **Téléverser**. Arrêter le bridge (`Ctrl+C`) avant de téléverser : le port USB doit être libre.

Le firmware ouvre le port série à **9600 bauds** et émet une ligne JSON par mesure, environ toutes les secondes. Pour la voir sans Node-RED, ouvrir le moniteur série à 9600 bauds (bridge arrêté).

Si le DS18B20 n'est pas détecté, le firmware écrit `{"erreur":"capteur de temperature non detecte"}` au lieu du statut et ne pilote pas les actionneurs (ni publication du statut). La bande LED suit quand même les commandes WaterBnB. Le tableau de bord ignore ces lignes.

### Régulation

Avec les seuils par défaut (25 °C et 26 °C, hystérésis 0,3 °C) :

```text
T < 24,7          → CHAUFFAGE      (LED rouge)
24,7 ≤ T ≤ 25,3   → état précédent conservé
25,3 < T < 25,7   → REPOS          (LEDs éteintes)
25,7 ≤ T ≤ 26,3   → état précédent conservé
T > 26,3          → CLIMATISATION  (LED verte, ventilateur)
```

- Conserver l'état précédent près des seuils évite que le chauffage ou la climatisation s'allument et s'éteignent à chaque petite variation de la mesure.
- **Ventilateur** (climatisation uniquement) : `PWM = VITESSE_MIN + (T − seuil haut) / ECART_VITESSE_MAX × (VITESSE_MAX − VITESSE_MIN)`, borné entre 80 et 255 ; il atteint 255 à 5 °C au-dessus du seuil haut. Tant que la climatisation est maintenue par l'hystérésis sous le seuil haut, il tourne à `VITESSE_MIN`. Il est arrêté en cas d'incendie.
- **Bande de LEDs** : elle ne dépend plus de la régulation ; elle montre l'occupation de la piscine (voir [WaterBnB](#côté-esp--commande-du-serveur)).
- `SEUIL_BAS` et `SEUIL_HAUT` (`config.h`) sont les seuils **au démarrage** : le tableau de bord peut les modifier ensuite (voir [Retour vers l'ESP](#retour-vers-lesp-seuils-depuis-le-dashboard)).
- La régulation utilise la température instantanée.

### Détection d'incendie

Un feu produit de la lumière **et** de la chaleur. L'incendie n'est déclaré que si les deux conditions sont vraies en même temps :

```text
incendie = lumière forte ET température moyenne > SEUIL_FEU_TEMPERATURE (28 °C)
```

| Condition | Calcul | Réglages (`config.h`) |
| --- | --- | --- |
| Chaleur | moyenne glissante des 5 dernières températures > 28 °C | `SEUIL_FEU_TEMPERATURE`, `NB_ECHANTILLONS_TEMPERATURE` |
| Lumière forte | moyenne glissante des 5 dernières luminosités au moins 30 % plus basse qu'une **référence** de lumière ambiante | `VARIATION_LUMIERE_FEU`, `NB_ECHANTILLONS_LUMIERE` |

Effets d'un incendie : la LED d'alerte (GPIO 2) s'allume, le ventilateur est arrêté pour ne pas attiser le feu, `status.fire` vaut `true` dans le JSON et la led Feu du tableau de bord s'allume.

**Pourquoi ces choix :**

- **Lumière ET chaleur** : une lampe seule ou une pièce chaude sans flamme ne déclenchent pas l'alerte.
- **Moyennes glissantes** : un pic isolé (flash, reflet, lecture parasite) ne suffit pas ; il faut que la situation dure quelques secondes.
- **Référence de lumière plutôt que seuil fixe** : la lumière ambiante varie énormément selon l'heure et le capteur (environ 100 en plein jour, 500 à 4000 à l'intérieur selon le montage). Le capteur étant inversé, « lumière forte » signifie une valeur nettement **plus basse** que la référence.

**La référence de lumière :**

- elle part de la première mesure, puis rattrape à chaque mesure 2 % de l'écart avec la lumière actuelle (`VITESSE_REFERENCE`) : le jour qui se lève ou la nuit qui tombe la déplacent sans alerte, alors qu'une lampe ou une flamme qui apparaît en quelques secondes crée un grand écart ;
- tant que la lumière est forte, elle reste figée : on peut éclairer le capteur puis le chauffer, le feu reste détecté. Ce gel est limité à `GEL_REFERENCE_MAX` (120 mesures, environ 2 min) pour qu'un changement durable de la lumière du jour finisse par être considéré comme normal.

Les tests sont décrits dans le [guide de test](#4-incendie--led-2-et-arrêt-du-ventilateur).

**Limites connues :**

- une lampe plus faible que la lumière du jour sur le capteur n'est pas détectée ;
- un changement brutal de la lumière du jour (nuage qui s'écarte) dans une pièce déjà au-dessus de 28 °C peut donner une fausse alerte ;
- 28 °C est volontairement bas pour pouvoir tester en chauffant le capteur à la main ; un détecteur réel utiliserait plutôt 45 à 50 °C, ou une hausse rapide de la température, et d'autres capteurs (fumée, flamme infrarouge).

### Fichiers en mémoire flash (LittleFS)

Le dossier `data/` (à côté de `iot.ino`) est copié dans la mémoire flash de l'ESP avec le plugin [arduino-littlefs-upload](https://github.com/earlephilhower/arduino-littlefs-upload/releases) (fichier `.vsix` dans `~/.arduinoIDE/plugins/`).

1. Une seule fenêtre Arduino IDE ouverte (`iot`), port sélectionné dans **Tools → Port**, moniteur série fermé et bridge arrêté.
2. **Tools → Partition Scheme** : *Default 4MB with spiffs* (la partition sert à LittleFS).
3. ⌘⇧P → **Upload LittleFS to Pico/ESP8266/ESP32**, puis **Téléverser** le programme (le programme n'efface pas les fichiers).

Au démarrage, l'ESP affiche la liste des fichiers (`Listing directory: /`, `FILE: index.html`). « Upload LittleFS » remplace toute la partition par le contenu de `data/`.

### Connexion WiFi

Au démarrage, `wificonnect_multi` (code du cours `tpwifi.pdf`) essaie les points d'accès connus et se connecte à celui qui a le meilleur signal. Il affiche `WiFi connected : yes !` puis l'adresse IP, l'adresse MAC, le SSID et la force du signal.

- Les points d'accès du cours (`GMAP`, `IOT`, `Bbox-…`) sont dans `wifi_utils.cpp` et ne doivent pas être supprimés (utilisés pour l'évaluation).
- Point d'accès personnel : copier `wifi_secrets.example.h` en `wifi_secrets.h` et y mettre son SSID et son mot de passe. Ce fichier est ignoré par Git.
- L'ESP32 ne voit que le WiFi **2,4 GHz** (partage de connexion iPhone : activer « Maximiser la compatibilité ») ; le WiFi de l'université n'est pas utilisable. Un SSID avec des espaces fonctionne (testé avec « iPhone de ... »).
- Sans point d'accès, la régulation fonctionne quand même (`WIFI_RESTART_IF_FAILED` à `false` dans `config.h` ; le code du cours redémarre l'ESP à la place). La connexion prend jusqu'à 10 s au démarrage.
- Corrections apportées au code du cours pour le paquet ESP32 3.x : `WiFi.SSID().c_str()` dans les `printf`, et un cas `default` dans `translateEncryptionType` (sinon erreur de compilation).

### Serveur HTTP de l'ESP (TP HTTP)

Quand le WiFi est connecté, l'ESP démarre un serveur HTTP sur le port 80 (son adresse IP est affichée au démarrage). Les fichiers `data/index.html` et `data/esp.css` doivent avoir été envoyés avec [Upload LittleFS](#fichiers-en-mémoire-flash-littlefs).

| Requête | Rôle |
| --- | --- |
| `GET /` | Page d'administration : identité, lieu, réseau, capteurs, actionneurs, seuils, formulaire de reporting. Les `%PLACEHOLDERS%` sont remplacés par `processor()` ; température, lumière et incendie sont ensuite rafraîchis toutes les 2 s par `fetch('/value?...')`. |
| `POST /target` | Paramètres `ip`, `port`, `sp` (période en secondes, `0` = arrêt). Réponse : la page mise à jour, ou `400` si une valeur est invalide. |
| `GET /value?temperature&light` | Valeurs demandées en JSON : `{"temperature":23.4,"light":843}`. Noms possibles : `temperature`, `light`, `fire`, `ht`, `lt`, `radius`, `hotspot` (voir [Hotspot](#hotspot-edge-computing)). Nom inconnu : `404`. `503` avant la première mesure. |
| `GET /set?cool=on` | Paramètres : `cool` et `heat` (`on`, `off`, `auto`), `lt` et `ht` (seuils, mêmes règles que le dashboard), `radius` (rayon du hotspot en km, 0,1 à 1000). Paramètre inconnu : `404` ; valeur invalide : `400`, sans rien modifier. |
| `POST /targetmqtt` | Formulaire « Reporting MQTT » : `broker`, `port`, `topic`, `sp` (voir [Reporting MQTT](#reporting-mqtt-tp-mqtt)). |
| `PUT /gps` | Nouvelle position de la piscine, corps JSON `{"lat":..,"lon":..}` (voir [Position de la piscine](#position-de-la-piscine-api)). |
| `GET /location/value?gps` | Position courante : `{"lat":..,"lon":..}`. |

Le forçage est repris par la régulation à chaque mesure : `cool=on` allume la climatisation (LED verte, ventilateur) quelle que soit la température, `cool=off` l'éteint même si elle devrait fonctionner, `auto` rend la main à la régulation. La climatisation l'emporte sur le chauffage s'ils sont forcés tous les deux. L'incendie arrête toujours le ventilateur.

**Reporting périodique.** Une fois la cible enregistrée avec une période `sp` > 0, `loop()` envoie le JSON du statut (même format que sur le port série) par `POST http://<ip>:<port>/esp?mac=<adresse MAC>` avec `Content-Type: application/json`, au rythme des mesures (précision d'une seconde). La requête bloque `loop()` au plus `REPORT_TIMEOUT` ms (1,5 s) si le serveur ne répond pas. Au démarrage, `sp` vaut 0 : aucun reporting. La section `reporthost` du JSON reflète la cible courante.

**Côté Node-RED** (groupe « Réception HTTP ») : `http in` (POST `/esp`) → `Extraction statut` (les mêmes widgets que via le bridge), un nœud debug (« JSON reçu en HTTP ») et `http response` (200). Dans le formulaire de l'ESP, mettre l'**adresse IP du Mac** (pas `localhost` : c'est l'ESP qui émet), port `1880`.

Tests avec cURL (remplacer `192.168.1.100` par l'IP de l'ESP) :

```bash
curl http://192.168.1.100/value?temperature\&light
curl -v "http://192.168.1.100/set?cool=on"
curl "http://192.168.1.100/set?cool=auto&lt=22&ht=25"
curl -i "http://192.168.1.100/value?inconnu"                               # 404
curl -d "ip=192.168.1.20&port=1880&sp=5" http://192.168.1.100/target       # active le reporting
curl -v -H "Content-type: application/json" -d @validator/examples/valid_esp.json \
     "http://localhost:1880/esp?mac=38:14:28:db:56:9d"                      # simule l'ESP côté Node-RED
```

Le reporting HTTP et le lien série (bridge) alimentent le même dashboard ; avec les deux actifs, les widgets reçoivent les deux flux.

### Reporting MQTT (TP MQTT)

Avec MQTT, l'ESP n'envoie plus son statut **à** un serveur : il le **publie** sur un *topic*, et le **broker** le fait suivre à tous les clients abonnés à ce topic (Node-RED, une console `mosquitto_sub`, d'autres ESP...). L'ESP, Node-RED et la console sont tous des **clients** ; seul le broker est serveur.

**Broker local.** Le réseau de l'école bloque le port 1883 vers Internet (`test.mosquitto.org` injoignable) : on utilise Mosquitto sur le Mac.

```bash
brew install mosquitto
brew services start mosquitto
```

Sur un Mac **Intel**, Homebrew ne fournit plus Mosquitto précompilé et sa compilation peut échouer : utiliser l'image Docker officielle, avec les mêmes commandes.

```bash
docker run --rm -it eclipse-mosquitto mosquitto_sub -h <broker> -t uca/iot/piscine -v
docker run --rm eclipse-mosquitto mosquitto_pub -h <broker> -t uca/iot/piscine -m '...'
docker run -d --name broker -p 1883:1883 eclipse-mosquitto mosquitto -c /mosquitto-no-auth.conf   # broker local
```

Configuration (équivalent macOS de `/etc/mosquitto/` du TP) : `/opt/homebrew/etc/mosquitto/mosquitto.conf` (persistance, logs, `include_dir`) et `/opt/homebrew/etc/mosquitto/conf.d/gm.conf` (`listener 1883` sur toutes les interfaces, `allow_anonymous true`). Après une modification : `brew services restart mosquitto`.

**Côté ESP.** Formulaire « Reporting MQTT » de la page d'administration (`POST /targetmqtt`) : `broker` (nom ou adresse IP ; pour un broker sur le Mac, **l'adresse IP du Mac**, jamais `localhost`), `port` (1883), `topic`, `sp` (période en secondes, `0` = arrêt). Valeurs au démarrage dans `config.h` : aucun broker (reporting MQTT inactif), 1883, `uca/iot/piscine`, 10 s ; la cible acceptée par le formulaire est **gardée en flash** (mémoire NVS de l'ESP32, bibliothèque `Preferences`, espace `mqtt`) et reprise au démarrage (`Reporting MQTT : cible lue en flash` dans le moniteur série) ; `config.h` ne sert que tant que le formulaire n'a jamais été envoyé. La NVS n'est effacée ni par **Téléverser** ni par « Upload LittleFS ». Pour couper le reporting durablement (par exemple sur un WiFi où le broker est injoignable), envoyer le formulaire avec `sp = 0` : c'est gardé aussi. Pour revenir aux valeurs de `config.h` : Tools → Erase All Flash Before Sketch Upload → Enabled, téléverser, puis remettre Disabled (cela efface aussi LittleFS : refaire « Upload LittleFS »). Le handler ne fait que mémoriser la cible ; `loop()` se (re)connecte au broker (un essai toutes les 5 s), fait tourner le client (`mqttclient.loop()` à chaque tour) et publie le statut JSON, le même que pour le reporting HTTP (le schéma du validateur interdit d'ajouter des champs). À chaque (re)connexion, l'ESP s'abonne aussi au topic de commande WaterBnB `uca/iot/piscine/P_22410894/cmd` (voir [WaterBnB](#côté-esp--commande-du-serveur)). L'ESP ne se connecte que si `sp` est supérieur à 0 : avec `sp = 0`, il ne reçoit donc pas non plus les commandes.

Points d'attention :

- **Taille du message** : le statut fait environ 450 octets, plus que les 256 octets par défaut de PubSubClient ; le tampon est porté à 1024 octets (`MQTT_BUFFER_SIZE`), sinon la publication échoue sans bruit.
- **clientId unique** (`ESP32-<adresse MAC>`) : deux clients avec le même identifiant se déconnectent mutuellement.
- **`setServer()` garde le pointeur** vers le nom du broker sans le copier : il est stocké dans un tableau statique.
- PubSubClient publie uniquement en QoS 0 ; l'abonnement au topic de commande est en QoS 1.

**Côté Node-RED** (groupe « Réception MQTT ») : `mqtt in` (topic `uca/iot/master/#`) → `json` → debug (« JSON reçu en MQTT ») et `Extraction statut`.

L'adresse du broker n'est pas écrite dans le flow : le nœud « Broker de la promo » (utilisé par les onglets ESP32 et Swimming Pools) contient `${MQTT_BROKER}`, une variable d'environnement. Sa valeur se règle dans `nodered/.env`, un fichier local ignoré par Git (sans ce fichier : `test.mosquitto.org`) :

```bash
# nodered/.env
MQTT_BROKER=<adresse>        # en salle : l'adresse du broker que donne l'enseignant
```

Après un changement : `docker compose up -d` dans le dossier `nodered`. Pour utiliser le Mosquitto du Mac, mettre `MQTT_BROKER=host.docker.internal` (c'est le Mac vu depuis le conteneur Docker). Avec `#`, les statuts de **tous** les groupes arrivent dans le flow (une flotte d'objets) ; pour n'afficher que notre ESP sur le dashboard, s'abonner à `uca/iot/master/gr_f`.

Tests depuis le Mac (remplacer `192.168.1.100` par l'IP de l'ESP et `10.18.174.38` par celle du Mac, `ipconfig getifaddr en0`) :

```bash
mosquitto_sub -h localhost -t "uca/#" -v                                     # écoute les publications
curl -d "broker=10.18.174.38&port=1883&topic=uca/iot/master&sp=10" http://192.168.1.100/targetmqtt
mosquitto_pub -h localhost -t uca/iot/master -f validator/examples/valid_esp.json   # simule l'ESP
mosquitto_sub -h localhost -v -t '$SYS/broker/clients/#'                    # clients connectés au broker
```

**Exemple du TP** (`mqtt_full/`, sketch autonome à ouvrir à part) : publie la température sur `uca/M1/iot/temp` et pilote la LED (GPIO 2) depuis `uca/M1/iot/led` (`mosquitto_pub -h localhost -t uca/M1/iot/led -m on`). Il a besoin de son propre `mqtt_full/wifi_secrets.h` (copie de celui du projet). Le broker y est écrit en dur (`mqtt_server`, en tête de `mqtt_full.ino`) : y mettre l'adresse IP du Mac pour un Mosquitto local (`ipconfig getifaddr en0`), ou `test.mosquitto.org` avec Internet, avant de téléverser.

**Client Python** (`mqtt_python/client.py`, paho-mqtt 2.x) :

```bash
python3 -m venv mqtt_python/.venv && mqtt_python/.venv/bin/pip install -r mqtt_python/requirements.txt
mqtt_python/.venv/bin/python mqtt_python/client.py --topic uca/iot/master --count 0
```

### JSON envoyé par l'ESP

Chaque mesure produit une ligne JSON au format imposé par le cours, construite avec **ArduinoJson** (`make_json.cpp`). Exemple, mis en forme pour la lecture (l'ESP l'envoie sur une seule ligne) :

```json
{
  "status": {"temperature": 25.5, "light": 520, "regul": "HALT", "fire": false,
             "heat": "OFF", "cold": "OFF", "fanspeed": 0},
  "location": {"room": "312", "gps": {"lat": 43.61721981687393, "lon": 7.066325752301166}, "address": "Les lucioles"},
  "regul": {"lt": 25, "ht": 26},
  "info": {"ident": "P_22410894", "user": "GR_F", "loc": "A Biot"},
  "net": {"uptime": "NOP", "ssid": "NOP", "mac": "NOP", "ip": "NOP"},
  "piscine": {"occupied": false, "hotspot": false},
  "reporthost": {"target_ip": "0.0.0.0", "target_port": 1880, "sp": 0}
}
```

| Champ | Contenu |
| --- | --- |
| `status.temperature` | température instantanée (°C) |
| `status.light` | luminosité moyennée (ADC 0 à 4095, capteur inversé) |
| `status.regul` | `RUNNING` si chauffage ou climatisation actif, `HALT` au repos |
| `status.fire` | incendie détecté |
| `status.heat` / `status.cold` | `ON` / `OFF` |
| `status.fanspeed` | PWM du ventilateur (0 à 255) |
| `regul.lt` / `regul.ht` | seuils bas / haut **actuellement appliqués** |
| `location`, `info` | valeurs de `config.h` ; `location.gps` modifiable par `PUT /gps` ; `info.ident` = `P_22410894` (`P_` + numéro étudiant, comme le demande le sujet), nom du marqueur de la piscine sur la carte |
| `piscine.occupied` | piscine **louée** (dernière commande du serveur WaterBnB) **ou présence** détectée : luminosité moyennée sous `SEUIL_OCCUPATION_LUMIERE` (500, capteur inversé : environ 1300 dans une pièce éclairée, 2200 en salle de TP, 0 avec une lampe collée au capteur) |
| `piscine.hotspot` | `true` si la piscine est plus chaude que toutes les autres dans le rayon (voir [Hotspot](#hotspot-edge-computing)) |
| `reporthost` | cible courante du reporting HTTP (`0.0.0.0`, port 1880, `sp` = 0 au démarrage) |
| `net` | si le WiFi est connecté : `ssid`, `ip`, `mac` réels ; sinon `NOP`. `uptime` : secondes depuis le démarrage |

Choix d'interprétation du modèle (à confirmer avec l'enseignant) : la signification de `status.regul`, `fanspeed` en PWM plutôt qu'en tours par minute, `net` à `NOP` sans WiFi, `reporthost` = cible du reporting HTTP.

### Carte des piscines (TP géolocalisation)

La carte du prof (flow `mapflow.json`, palette `node-red-contrib-web-worldmap`) écoute le topic **`uca/iot/piscine`** et transforme chaque statut en marqueur avec sa fonction `json adapt` :

- `info.ident` → nom du marqueur, **unique sur la carte** (`P_22410894` : `P_` + numéro étudiant, comme le demande le sujet) ; `info.user` (`GR_F`) s'affiche quand on clique sur le marqueur ;
- `location.gps.lat` / `lon` → position ;
- `piscine.hotspot` → marqueur rouge (`true`) ou bleu ; `piscine.occupied` → pile pleine ou vide.

Pour WaterBnB, notre `json adapt` ajoute au marqueur le lien « Louer » ou « Partir » (voir [côté Node-RED](#côté-node-red--client-et-liens)).

Sans la section `piscine`, `json adapt` s'arrête sur une erreur et **aucun marqueur n'apparaît**.

Au démarrage, `config.h` ne donne **aucun broker** (le topic `uca/iot/piscine` et la période de 10 s sont prêts) : l'ESP ne publie rien tant que le broker n'est pas saisi dans le formulaire « Reporting MQTT » de la page (en salle, l'adresse du broker de l'enseignant). Une fois saisi, il est gardé en flash et repris à chaque démarrage. Un broker injoignable, comme `test.mosquitto.org` sur le WiFi `IOT` sans Internet, ferait bloquer `loop()` plusieurs secondes à chaque essai de connexion (toutes les 5 s) et ralentirait la régulation. Quand le hotspot ou l'occupation change, ou après un `PUT /gps`, l'ESP publie aussitôt (au plus une publication anticipée toutes les 2 s) : le marqueur change de couleur ou de place sans attendre la période.

### Position de la piscine (API)

La position de départ est dans `config.h` (`LOCATION_LAT`, `LOCATION_LON`). Elle se change sans recompiler, comme le demande le sujet :

```bash
curl -X PUT http://<IP_ESP>/gps \
  -H "Content-Type: application/json" \
  -d '{"lat": 43.62453842, "lon": 7.050628185}'
curl "http://<IP_ESP>/location/value?gps"      # → {"lat":43.62453842,"lon":7.050628185}
```

| Requête | Rôle |
| --- | --- |
| `PUT /gps` | Corps JSON `{"lat": ..., "lon": ...}` avec `Content-Type: application/json` : exactement ces deux champs, des nombres, lat dans [-90, 90] et lon dans [-180, 180]. Réponse `200` avec la nouvelle position ; `400` si le corps est absent, invalide ou hors limites (rien n'est changé). |
| `GET /location/value?gps` | Position courante en JSON. Nom inconnu : `404`. |

La nouvelle position est utilisée tout de suite par le JSON (donc par la carte) et par le calcul du hotspot. Elle n'est pas sauvegardée : au redémarrage, l'ESP reprend celle de `config.h`.

### Hotspot (edge computing)

L'ESP décide **lui-même** s'il est un hotspot, sans serveur central : il s'abonne au topic où il publie (`uca/iot/piscine`), garde la dernière température et la position de chaque **autre** piscine (`info.ident` différent du nôtre), puis à chaque mesure :

```text
hotspot = ma température > celle de TOUTES les autres piscines à moins de rayon km
```

- Distance calculée avec la **formule de Haversine** (`hotspot_distance_km`).
- Rayon : 10 km au démarrage (`HOTSPOT_RAYON_KM`), modifiable par `GET /set?radius=5`, lu par `GET /value?radius`, affiché dans la page d'administration.
- Égalité de température : pas de hotspot. Sans aucune voisine dans le rayon : hotspot (aucune n'est plus chaude).
- Une piscine qui ne publie plus depuis 5 min est oubliée (`HOTSPOT_EXPIRATION`) ; messages invalides, sans position ou avec une température de -127 ignorés.
- Effets : `piscine.hotspot` dans le JSON (marqueur **rouge** sur la carte, bleu sinon), **LED 2 allumée**. La LED 2 est partagée avec l'alerte incendie : elle s'allume en cas d'incendie **ou** de hotspot.
- Le moniteur série affiche chaque changement : `Hotspot : OUI (2 piscine(s) a moins de 10.0 km)`.
- **Diagnostic** : `GET /value?hotspot` explique la décision (dernière mesure) :

  ```json
  {"hotspot":false,"voisines":7,"plus_chaude":26.5,"connues":9,"radius":10}
  ```

  `voisines` = piscines dans le rayon, `plus_chaude` = la plus haute de leurs températures (`null` s'il n'y en a aucune), `connues` = piscines reçues sur le topic, dans le rayon ou non. `connues` à 0 : l'ESP ne reçoit rien (reporting MQTT non configuré, mauvais broker ou mauvais topic). `plus_chaude` ≥ notre température : une voisine est au moins aussi chaude, pas de hotspot.

**Tester sans les autres groupes** (broker local du Mac, formulaire MQTT de l'ESP : broker = IP du Mac, topic `uca/iot/piscine`) : publier de fausses piscines à ~6 km (Antibes) et ~19 km (Nice) :

```bash
# voisine plus froide (15 °C) à 6 km : l'ESP devient hotspot
mosquitto_pub -h localhost -t uca/iot/piscine -m '{"status":{"temperature":15},"location":{"gps":{"lat":43.5808,"lon":7.1251}},"info":{"ident":"P_test_antibes"}}'
# voisine plus chaude (40 °C) à 6 km : l'ESP n'est plus hotspot
mosquitto_pub -h localhost -t uca/iot/piscine -m '{"status":{"temperature":40},"location":{"gps":{"lat":43.5808,"lon":7.1251}},"info":{"ident":"P_test_antibes"}}'
# piscine très chaude à 19 km : ignorée avec le rayon de 10 km, comptée après /set?radius=25
mosquitto_pub -h localhost -t uca/iot/piscine -m '{"status":{"temperature":50},"location":{"gps":{"lat":43.7102,"lon":7.2620}},"info":{"ident":"P_test_nice"}}'
```

Ne pas publier ces fausses piscines sur le broker de la promo : elles apparaîtraient sur la carte de tout le monde.

### Surveillance anti-triche du hotspot

`mqtt_python/surveillance.py` est un serveur Python abonné à `uca/iot/piscine` qui vérifie que personne ne triche :

| Contrôle | Alerte |
| --- | --- |
| **Hotspot** recalculé avec les règles de l'ESP (Haversine, rayon officiel 10 km, strictement plus chaud, seul = hotspot) | `TRICHE` si une piscine se déclare hotspot alors qu'une voisine est au moins aussi chaude ; `SUSPECT` si elle ne se déclare pas hotspot alors qu'elle l'est |
| **Schéma** JSON (`validator/schema.json`) | `SUSPECT`, une fois par nouvel ensemble d'erreurs |
| **Identifiant usurpé** : même `info.ident` publié par plusieurs adresses MAC | `TRICHE` |
| **Température irréaliste** : hors de [-10 ; 60] °C, ou saut d'au moins 5 °C en moins de 60 s pour un même ESP | `SUSPECT` |

Pour ne **jamais accuser à tort**, le hotspot n'est pas jugé pendant les 60 premières secondes du serveur, ni pour un ESP dont l'`uptime` est inférieur à 60 s (il ne connaît pas encore les autres), ni quand la réponse dépend d'une publication de moins de 3 s (pas encore reçue par l'ESP). Une triche n'est retenue qu'après **3 messages contradictoires d'affilée**. Un retour à la normale est signalé (`INFO`).

```bash
python3 -m venv mqtt_python/.venv                                           # une seule fois
mqtt_python/.venv/bin/pip install -r mqtt_python/requirements.txt           # paho-mqtt et jsonschema
mqtt_python/.venv/bin/python mqtt_python/surveillance.py --broker <broker>   # en salle : celui de l'enseignant
```

Il affiche chaque alerte au moment où elle survient, puis toutes les 30 s un tableau des piscines actives (température, hotspot déclaré / recalculé, voisines, état). Options : `--radius`, `--confirm`, `--warmup`, `--report`, `--log alertes.jsonl` (trace des alertes, une ligne JSON par alerte ; `alertes*.jsonl` est ignoré par Git), `--alert-topic T` (publie aussi les alertes en JSON sur le topic `T` ; rien n'est publié par défaut). Arrêt : `Ctrl+C`.

Les règles sont dans `surveillance_core.py`, sans réseau, testées par `test_surveillance.py` (triche confirmée, démarrage, publication récente, égalité, hors rayon, expiration, usurpation, sauts, schéma) :

```bash
cd mqtt_python && .venv/bin/python -m unittest test_surveillance -v
```

Limite : le rayon de 10 km est la règle officielle. Une piscine qui a changé son rayon par `/set?radius=` sera signalée si son hotspot diffère de celui calculé avec 10 km.

## WaterBnB (location des piscines)

Le sujet (`IoTapp.pdf`, partie 4) : un client choisit une piscine sur la carte Node-RED et demande à y entrer ; le service WaterBnB, dans le cloud, accepte ou refuse, et facture au départ. La bande LED de l'ESP montre l'état : **verte** = disponible, **rouge** = occupée.

Répartition : le serveur Flask, MongoDB Atlas et l'hébergement sont dans le dépôt d'Olesea (`WaterBnB_22410894`) ; l'ESP et Node-RED sont dans ce dépôt.

Vue d'ensemble :

```mermaid
flowchart TB
    NR["Node-RED<br/>carte, formulaire, liens"]
    SRV["Serveur Flask<br/>/open, /close"]
    MQ["Broker MQTT<br/>test.mosquitto.org"]
    ESP["ESP32 P_22410894<br/>bande LED rouge / vert"]
    DB["MongoDB Atlas<br/>demandes et factures"]
    CH["MongoDB Charts<br/>dashboard public"]

    NR -- "Louer / Partir" --> SRV
    SRV -- "cmd (retained)" --> MQ
    MQ -- "statuts" --> SRV
    MQ -- "cmd" --> ESP
    ESP -- "statut" --> MQ
    MQ -- "statuts + cmd" --> NR
    SRV -- "enregistre" --> DB
    DB --> CH

    classDef moi fill:#EEEDFE,stroke:#534AB7,color:#3C3489
    classDef olesea fill:#E1F5EE,stroke:#0F6E56,color:#085041
    classDef neutre fill:#EFEFEF,stroke:#5E5E5E,color:#444444
    class NR,ESP,CH moi
    class SRV,DB olesea
    class MQ neutre
```

Détail d'une location :

```text
client ──clic « Louer »──▶ GET <WATERBNB_URL>/open?idu=<client>&idswp=<piscine>
                               │  {"idu","idswp","granted":"YES"|"NO","reason"}
                               ▼
                  serveur WaterBnB ──publie (retained)──▶ uca/iot/piscine/<piscine>/cmd
                                                            │ {"ident":"P_22410894","occupied":true,"color":"red"}
                                          ┌─────────────────┴──────────────┐
                                          ▼                                ▼
                               ESP32 : bande rouge,                Node-RED : lien « Partir »
                               piscine.occupied = true             (GET <WATERBNB_URL>/close)
```

**Contrat avec le serveur** (à ne pas changer sans l'accord d'Olesea) :

| Élément | Valeur |
| --- | --- |
| Broker | le même pour l'ESP, Node-RED et le serveur : `test.mosquitto.org`, port 1883 (paramétrable) |
| Statut de l'ESP | `uca/iot/piscine`, sans champ en plus (`validator/schema.json`) |
| État d'une piscine (publié par le serveur, *retained*) | `uca/iot/piscine/<ident>/cmd` : `{"ident":"P_22410894","occupied":true,"color":"red"}` ou `occupied:false`, `"color":"green"` |
| Entrer | `GET <serveur>/open?idu=<client>&idswp=<piscine>` → `{"idu","idswp","granted":"YES"/"NO","reason"}` |
| Partir | `GET <serveur>/close?idu=<client>&idswp=<piscine>` → `{"idu","idswp","closed":"YES"/"NO","reason","invoice":{...}}` |

Conditions d'accès vérifiées par le serveur : client connu (nom exact ou numéro étudiant), ESP qui a publié depuis moins de 5 minutes, `piscine.occupied` à `false`.

### Côté ESP : commande du serveur

- **Abonnement** : `uca/iot/piscine/<INFO_IDENT>/cmd`, construit à partir de `INFO_IDENT` (`waterbnb_cmd_topic`), refait à chaque (re)connexion au broker (`mqtt_reporting_subscribe_extra`, QoS 1). Comme le message est *retained*, le broker le renvoie dès l'abonnement : après un redémarrage, l'ESP retrouve l'état sans attendre le serveur.
- **Tri des messages** (`on_mqtt_message` dans `iot.ino`) : un message du topic de commande va à la lecture de la commande ; tout autre message (statut d'une piscine) va au calcul du hotspot. Une commande n'est jamais prise pour un statut, et inversement.
- **Lecture** (`waterbnb_cmd.cpp`, le **seul** fichier à modifier si le prof impose un autre « standard » JSON) : ArduinoJson avec la longueur du payload (il n'est pas terminé par `'\0'`). Sont ignorés sans planter : message vide, JSON invalide ou qui n'est pas un objet, `ident` absent ou différent du nôtre, `occupied` absent ou qui n'est pas un booléen (`"true"`, `1`, `null`...). `color` n'est pas lu : la couleur se déduit de `occupied`.
- **État** : `louee` (dernière commande valide) et `presence` (lumière). `occupée = louée OU présence` est publié dans `piscine.occupied` et donne la couleur de la bande. À chaque changement, la bande change aussitôt (même depuis le callback MQTT, donc même sans capteur de température) et `mqtt_reporting_send_soon()` publie le statut sans attendre la période.
- Le broker reste vide par défaut dans `config.h` (voir [Carte des piscines](#carte-des-piscines-tp-géolocalisation)) : il se saisit une fois dans la page de l'ESP, puis il est gardé en flash (voir [Reporting MQTT](#reporting-mqtt-tp-mqtt)).

### Côté Node-RED : client et liens

Ajouts à l'onglet **Swimming Pools** :

| Nœud | Rôle |
| --- | --- |
| `WaterBnB Client Identification` (`ui_form`, topic `clientform`) | formulaire « Client ID » (obligatoire) au-dessus de la carte |
| `Callback du formulaire d'identification` | `flow.set("clientid", ...)` (espaces retirés, 64 caractères maximum), puis demande à `json adapt` de redessiner toutes les piscines |
| `uca/iot/piscine/+/cmd` (`mqtt in`, QoS 1) → `Lecture commande WaterBnB` | **seul** nœud qui lit le message de commande ; vérifie que l'ident du message est celui du topic et que `occupied` est un booléen ; un message vide (retained effacé) fait oublier la commande |
| `json adapt` | garde le dernier statut et la dernière commande de chaque piscine (contexte du flow) ; **occupée = statut de l'ESP OU dernière commande** ; construit le marqueur et son lien |
| `GET /open (test)`, `GET /close (test)` → `Fausses routes WaterBnB (JSON)` | fausses routes pour tester les liens sans Internet : même format JSON que le serveur, mais **aucune publication MQTT** (la piscine ne change pas d'état) |

Lien du marqueur (propriété `weblink` de `node-red-contrib-web-worldmap` 5.9.2, version fixée dans le `Dockerfile`) :

| Situation | Marqueur |
| --- | --- |
| Aucun client saisi | pas de lien ; ligne `WaterBnB : identifiez-vous ...` |
| Piscine libre | « Louer P_... (client ...) » → `<WATERBNB_URL>/open?idu=<client>&idswp=<piscine>` |
| Piscine occupée | « Partir de P_... (client ...) » → `<WATERBNB_URL>/close?idu=...&idswp=...` |

- Les liens changent dès que le client ou l'état change, sans attendre le prochain statut ; ils s'ouvrent dans un nouvel onglet. Pour voir le nouveau lien, fermer puis rouvrir la fenêtre du marqueur.
- Les paramètres sont encodés avec `encodeURIComponent` ; les textes affichés sont échappés (HTML).
- Le broker est public : les ident qui contiennent autre chose que des lettres, chiffres, `_` ou `-` sont ignorés, et au plus 200 piscines sont gardées en mémoire.
- La ligne `WaterBnB` est toujours envoyée : la carte garde les anciennes propriétés d'un marqueur mis à jour, une propriété absente ne serait pas effacée.
- Le client est **commun à tous les navigateurs** ouverts sur le tableau de bord (variable du flow, comme dans le sujet) : le dernier formulaire envoyé l'emporte. Il est oublié au redémarrage de Node-RED.

**Adresse du serveur** : variable d'environnement `WATERBNB_URL`, comme `MQTT_BROKER`. Valeur par défaut (`docker-compose.yml`) : `http://localhost:1880`, c'est-à-dire les fausses routes. Pour le vrai serveur :

```bash
# nodered/.env (local, ignoré par Git)
MQTT_BROKER=test.mosquitto.org
WATERBNB_URL=https://<adresse du serveur WaterBnB>
```

Puis `docker compose up -d` dans `nodered/`.

### Tester avec un partage de connexion iPhone

`test.mosquitto.org` n'est pas joignable depuis le WiFi de l'école (port 1883 bloqué). Avec le partage de connexion d'un iPhone, l'ESP, le Mac et le serveur atteignent tous le broker.

- iPhone : Réglages → Partage de connexion → **Maximiser la compatibilité** (2,4 GHz). Garder l'écran ouvert pendant les tests.
- ESP : le partage de connexion doit être dans `wifi_secrets.h` ; son IP est en `172.20.10.x` (`"ip"` dans le JSON).
- Mac : pour ouvrir la page de l'ESP, il faut que le Mac ait une adresse IPv4 sur ce réseau (`ipconfig getifaddr en0` ne doit pas être vide). Avec certains opérateurs, macOS n'utilise que l'IPv6 : Réglages Système → Wi-Fi → Détails… → TCP/IP → Configurer IPv4 **Manuellement** : adresse `172.20.10.13` (différente de celle de l'ESP), masque `255.255.255.240`, routeur `172.20.10.1`. Remettre « Via DHCP » après les tests.
- MQTT n'a pas besoin que l'ESP et le Mac soient sur le même réseau : chacun se connecte au broker. Seule la page de l'ESP demande le même réseau.

### Dashboard MongoDB Charts

Lien public (sans compte) : <https://charts.mongodb.com/charts-project-0-zydqzlj/public/dashboards/277e542c-14d5-4246-b4ee-c3326fb40fb8>

Les graphiques lisent la base `WaterBnB` remplie par le serveur d'Olesea :

| Graphique | Collection | Réglage |
|---|---|---|
| Piscines les plus demandées | `requests` | barres : `pool`, nombre de `_id` (tri décroissant) |
| Nombre total de demandes | `requests` | nombre de `_id` |
| Acceptées / refusées | `requests` | anneau : `granted` (`YES` / `NO`) |
| Dernières demandes | `requests` | tableau : `client`, `date`, `granted`, `pool`, `reason` |
| Températures | `temperatures` | courbe : moyenne de `temperature` par `date`, une série par `pool` |

Une demande est enregistrée à chaque clic sur « Louer », acceptée ou non. Les graphiques se mettent à jour avec le bouton d'actualisation du dashboard.

## Validateur JSON

Le dossier `validator/` vérifie qu'un fichier JSON respecte le modèle du cours, avec la bibliothèque [Ajv](https://ajv.js.org/) et le schéma `schema.json`.

```bash
cd validator
npm ci                                   # une seule fois
npm test                                 # tous les exemples de examples/
node validate.js examples/valid_esp.json # un ou plusieurs fichiers
```

- `npm test` vérifie que les fichiers `valid_*.json` sont acceptés et `invalid_*.json` refusés.
- Pour une mesure réelle : copier une ligne complète du terminal du bridge (sans le préfixe `ESP32 → `) ou du moniteur série dans un fichier, puis `node validate.js chemin/vers/fichier.json`.
- Le schéma exige toutes les sections et tous les champs, refuse les champs supplémentaires, les mauvais types, les valeurs non autorisées (`ON`/`OFF`, `RUNNING`/`HALT`), les valeurs hors limites et les formats MAC/IP invalides (`NOP` accepté).
- Le programme ne plante jamais : fichier absent, dossier, fichier vide ou syntaxe invalide donnent un message clair. Code de sortie : 0 si tout est valide, 1 sinon.
- `validator.js` ne fait aucune entrée/sortie et pourra être réutilisé par un serveur (TP5).

## Bridge et Node-RED

Node-RED tourne dans Docker ; sur macOS, un conteneur n'accède pas au port USB. Le bridge (`esp32-bridge/bridge.js`) tourne donc sur le Mac : il lit les lignes de l'ESP32, les envoie à Node-RED en TCP sur le port 5001, et renvoie à l'ESP32 ce que Node-RED lui envoie.

### Lancer Node-RED

Depuis la racine du dépôt :

```bash
cd nodered
docker compose up -d --build
```

L'image (`nodered/Dockerfile`) ajoute à Node-RED les palettes `node-red-dashboard`, `node-red-contrib-ui-led` et `node-red-contrib-web-worldmap` (carte des piscines, version fixée à 5.9.2 : celle dont la documentation `weblink` a été vérifiée). Le flow est lu depuis `nodered/data/flows.json` ; il a deux onglets : **ESP32** (statut de notre objet) et **Swimming Pools** (carte). Accès : <http://localhost:1880> (éditeur) et <http://localhost:1880/ui> (tableau de bord, menu ☰ pour passer d'un onglet à l'autre).

Le broker MQTT du flow se règle dans `nodered/.env` (`MQTT_BROKER=<adresse>`, voir [Reporting MQTT](#reporting-mqtt-tp-mqtt)) ; sans ce fichier, c'est `test.mosquitto.org`. L'adresse du serveur WaterBnB s'y règle aussi (`WATERBNB_URL`, voir [WaterBnB](#côté-node-red--client-et-liens)). Après une modification du `Dockerfile` (par exemple après un `git pull`), relancer avec `--build`.

> Node-RED ne lit `flows.json` qu'au démarrage. Après un `git pull` qui modifie le flow, lancer `docker compose restart` dans `nodered/` puis recharger l'éditeur **avant** de cliquer sur Déployer, sinon l'ancienne version écrase la nouvelle.

### Lancer le bridge série/TCP

Valeurs par défaut : port série `/dev/cu.usbserial-0001`, 9600 bauds, port TCP 5001. Pour les changer, créer `esp32-bridge/.env` (fichier local ignoré par Git) :

```dotenv
SERIAL_PORT=/dev/cu.usbserial-0001
BAUD_RATE=9600
TCP_PORT=5001
```

Le nom du port dépend de la carte et du câble : le vérifier avec `ls /dev/cu.*`. Puis :

```bash
cd esp32-bridge
npm ci
npm start
```

Le bridge affiche `ESP32 →` pour chaque ligne reçue de l'ESP32 et `Node-RED →` pour chaque commande envoyée vers l'ESP32. Il se reconnecte seul si l'ESP32 est débranché ou si le port est occupé.

> À l'ouverture du port série, l'ESP32 redémarre : ses seuils reviennent aux valeurs de `config.h` (25 °C / 26 °C).

### Tableau de bord

Le flow Node-RED : `tcp in` (connexion au bridge) → `json` (texte → objet) → fonction `Extraction statut` (une sortie par widget, ignore les lignes d'erreur) → widgets.

Les cartes forment une grille de 4 colonnes, sur 2 lignes de hauteur égale, dans un cadre :

| Ligne | Carte | Contenu |
| --- | --- | --- |
| 1 | État du système | bannière d'état, leds Feu, Clim, Radiateur |
| 1 | Température | jauge (°C) |
| 1 | Ventilateur | jauge en % (PWM × 100 / 255) |
| 1 | Luminosité | jauge (valeur moyennée, 0 à 4095) |
| 2 | Historique (2 colonnes) | courbe de la température |
| 2 | Seuils | seuil bas et seuil haut appliqués par l'ESP, chacun suivi de son curseur |
| 2 | Informations | pièce, adresse, identifiant de l'ESP et groupe, heure de la dernière mesure reçue |

Chaque widget a une taille fixe pour que les cartes d'une même ligne aient la même hauteur. La grille est prévue pour un écran d'au moins 1320 px de large.

L'interface est personnalisée avec deux nœuds `ui_template` :

- **Bannière d'état** : affiche le mode de régulation avec une couleur (rouge `CLIMATISATION`, orange `REPOS`, vert `CHAUFFAGE`) et une explication (la bande LED, elle, montre désormais l'occupation WaterBnB) ; en cas d'incendie, elle affiche `INCENDIE` en rouge foncé et clignote.
- **Style du tableau de bord** : feuille CSS ajoutée à la page (cadre autour de la grille, fond, barre de titre, cartes arrondies avec ombre, titres des cartes, couleurs de la bannière).

### Retour vers l'ESP (seuils depuis le dashboard)

```text
curseur → fonction Commande seuils → tcp out → bridge (TCP 5001) → port série → ESP32 (command.cpp)
```

Format d'une commande : une ligne JSON terminée par `\n`, avec les clés `lt` (seuil bas) et/ou `ht` (seuil haut) de la section `regul` du modèle du cours :

```json
{"ht":27}
{"lt":24}
{"lt":24,"ht":27}
```

Règles appliquées par `command.cpp` :

- les valeurs doivent être des nombres, compris entre `SEUIL_MIN` et `SEUIL_MAX` (15 et 35 °C) ;
- le seuil bas doit rester strictement inférieur au seuil haut ;
- toute autre clé, un JSON invalide ou une ligne de plus de `COMMAND_BUFFER_SIZE` caractères est refusé.

Une commande refusée ne modifie rien et l'ESP répond `{"erreur":"commande refusee : ..."}` (affiché comme avertissement dans Node-RED). Une commande acceptée apparaît dans `regul.lt` / `regul.ht` des lignes suivantes, donc dans les textes Seuil bas / Seuil haut du tableau de bord.

### Arrêter les services

Arrêter le bridge avec `Ctrl+C`, puis Node-RED :

```bash
cd nodered
docker compose down
```

Les changements de flow déployés depuis l'éditeur sont enregistrés dans `nodered/data/flows.json`.

## Dépannage

| Symptôme | Vérifications |
| --- | --- |
| Le bridge affiche `Resource busy` | Le moniteur série d'Arduino IDE (ou un téléversement) utilise le port : le fermer. |
| Le bridge ne trouve pas le port | Vérifier `ls /dev/cu.*` et corriger `SERIAL_PORT` dans `esp32-bridge/.env`. |
| Le téléversement échoue | Arrêter le bridge (`Ctrl+C`) avant de téléverser. |
| Tableau de bord vide, nœud `ESP32 (bridge)` « Déconnecté » | Le bridge n'est pas lancé, ou Docker Desktop est arrêté (`docker compose ps` dans `nodered/`). Node-RED se reconnecte seul toutes les 10 s. |
| Les curseurs n'ont aucun effet (pas de `Node-RED →` dans le bridge) | Le nœud `Vers ESP32` a perdu la connexion après une relance du bridge : cliquer sur Déployer (ou `docker compose restart`). |
| Une commande est refusée | Respecter seuil bas < seuil haut, entre 15 et 35 °C (voir le message `commande refusee` dans Node-RED). |
| Les seuils sont revenus à 25 / 26 | L'ESP a redémarré (relance du bridge, téléversement) : c'est normal. |
| L'éditeur Node-RED montre un ancien flow | Après un `git pull`, `docker compose restart` dans `nodered/` puis recharger la page. |
| La détection incendie ne se déclenche pas | Il faut une lumière forte **et** une température moyenne > 28 °C en même temps ; en plein soleil, tester à l'ombre. Ajuster `VARIATION_LUMIERE_FEU` et `SEUIL_FEU_TEMPERATURE` dans `config.h` si besoin. |
| Ma piscine n'apparaît pas sur la carte | L'ESP publie-t-il ? Moniteur série : `MQTT connecte a ...` puis `Reporting MQTT : ... octets publies`. Sinon, corriger broker / topic dans le formulaire « Reporting MQTT ». Node-RED est-il connecté au même broker (`MQTT_BROKER` dans `nodered/.env`, puis `docker compose up -d`) ? |
| `MQTT : connexion a ... impossible`, ou Node-RED `Connection failed to broker` | Le réseau de l'université bloque le port 1883 et le WiFi `IOT` n'a pas Internet : `test.mosquitto.org` n'est joignable que depuis un partage de connexion. En salle, utiliser le broker de l'enseignant. Le broker étant gardé en flash, l'ESP réessaie au démarrage : sur un réseau sans accès au broker, envoyer le formulaire avec `sp = 0` ou un autre broker. |
| `/value?hotspot` donne `"connues":0` | L'ESP ne reçoit aucune piscine : il n'est pas connecté au broker, ou pas sur le topic `uca/iot/piscine`. |
| Ma piscine est toujours rouge | Aucune autre piscine dans le rayon (`"voisines":0`) : elle est hotspot par définition. Agrandir le rayon avec `/set?radius=...`. |
| `PUT /gps` répond `400 Corps JSON attendu` | Ajouter `-H "Content-Type: application/json"` à la commande `curl`. |
| `{"erreur":"capteur de temperature non detecte"}` | Vérifier le câblage du DS18B20 et sa résistance de rappel. |
| La bande reste rouge alors que la piscine n'est pas louée | Présence détectée : `"light"` est sous `SEUIL_OCCUPATION_LUMIERE` (500) ; ou une commande « louée » est gardée par le broker (`mosquitto_sub -h test.mosquitto.org -t uca/iot/piscine/P_22410894/cmd -v -W 5`). |
| Aucune ligne `Commande WaterBnB` dans le moniteur | L'ESP n'est pas connecté au broker (page de l'ESP : « non connecté », broker vide après un redémarrage, ou `sp` à 0). Ressaisir le broker, attendre `MQTT abonne a .../cmd`. |
| `Commande WaterBnB ignoree : ...` | Le message ne respecte pas le contrat (voir la raison affichée) : c'est voulu, la couleur ne change pas. |
| Pas de lien sur le marqueur | Aucun client saisi : remplir « Client ID » puis cliquer sur **SUBMIT** (la touche Entrée ne suffit pas), puis rouvrir le marqueur. |
| « Louer » répond `"granted":"NO"` | Lire `reason` : client inconnu du serveur, ESP silencieux depuis plus de 5 minutes, ou piscine occupée (lampe sur le capteur, location en cours). |
| Le lien mène à `localhost:1880` | `WATERBNB_URL` n'est pas réglé dans `nodered/.env`, ou Node-RED n'a pas été relancé (`docker compose up -d`). Ce sont les fausses routes : elles répondent mais rien ne change. |
| La page de l'ESP ne s'ouvre pas sur un partage de connexion iPhone | Le Mac n'a pas d'adresse IPv4 (`ipconfig getifaddr en0` vide) : voir [Tester avec un partage de connexion](#tester-avec-un-partage-de-connexion-iphone). |
| La bande LED ou le ventilateur ne réagit pas | Vérifier GPIO, alimentation, masse commune et étage de commande ; un GPIO ne peut pas fournir le courant d'un moteur ou d'une bande. |

## Collaboration avec GitHub

Le dépôt GitHub contient la version commune du projet ; la branche principale est `master`.

```bash
git clone <URL_DU_REPOSITORY>
cd iot
git checkout -b feature/nom-de-la-fonctionnalite   # travailler sur une branche
git add <fichiers>
git commit -m "feat: description"
git push -u origin feature/nom-de-la-fonctionnalite
```

Avant de fusionner : vérifier que le projet compile avec Arduino IDE et lancer `npm test` dans `validator/`. Après un `git pull` qui modifie `nodered/data/flows.json`, redémarrer Node-RED (voir [Lancer Node-RED](#lancer-node-red)).

Conventions de commit : `feat` (fonctionnalité), `fix` (correction), `refactor` (structure), `docs` (documentation) et `chore` (maintenance).

## Ajouter un module

Pour un nouveau capteur ou actionneur, créer un fichier `.h` et `.cpp`, centraliser son GPIO dans `pins.h` et ses paramètres dans `config.h`, puis l'intégrer au service concerné. Garder `iot.ino` dédié à l'initialisation et à l'orchestration.
