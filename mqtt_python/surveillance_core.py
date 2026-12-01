"""Cœur du serveur de surveillance des piscines (anti-triche du hotspot).

Pour chaque statut JSON reçu sur le topic des piscines, on contrôle :

- le schéma JSON (validator/schema.json) ;
- le hotspot déclaré, recalculé avec les mêmes règles que l'ESP (hotspot.cpp) :
  hotspot = température strictement supérieure à celle de toutes les autres
  piscines à moins de `radius_km` (distance de Haversine), une piscine seule
  dans le rayon étant un hotspot ;
- l'usurpation d'identifiant : un même info.ident publié par plusieurs adresses MAC ;
- les températures irréalistes : hors plage, ou saut brutal entre deux messages.

Aucune accusation à tort : un ESP qui vient de démarrer ne connaît pas encore les
autres piscines, et une voisine peut publier pendant qu'un ESP calcule. Le hotspot
n'est donc jugé que lorsque la réponse ne dépend pas des publications toutes
récentes, et une triche n'est retenue qu'après `confirm` messages contradictoires
d'affilée.

Ce module ne fait pas de réseau : l'heure est passée en paramètre (testable).
"""

import json
import math
import re
from dataclasses import dataclass, field

RAYON_TERRE_KM = 6371.0
MAC_RE = re.compile(r"^([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}$")

TRICHE = "TRICHE"        # incohérence confirmée, à l'avantage de la piscine
SUSPECT = "SUSPECT"      # valeur douteuse ou incohérence sans avantage
INFO = "INFO"            # retour à la normale


def distance_km(lat1, lon1, lat2, lon2):
    """Distance entre deux points GPS (formule de Haversine), comme hotspot.cpp."""
    d_lat = math.radians(lat2 - lat1)
    d_lon = math.radians(lon2 - lon1)
    a = (math.sin(d_lat / 2) ** 2
         + math.cos(math.radians(lat1)) * math.cos(math.radians(lat2)) * math.sin(d_lon / 2) ** 2)
    return 2 * RAYON_TERRE_KM * math.atan2(math.sqrt(a), math.sqrt(1 - a))


def _number(value):
    """Nombre JSON (int ou float, pas un booléen), sinon None."""
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        return None
    return float(value)


@dataclass
class Alert:
    severity: str            # TRICHE, SUSPECT ou INFO
    kind: str                # hotspot, schema, ident, temperature
    ident: str
    message: str

    def __str__(self):
        return f"[{self.severity}] {self.ident} ({self.kind}) : {self.message}"


@dataclass
class Pool:
    """Dernier état connu d'une piscine (clé : info.ident)."""
    ident: str
    temperature: float = None
    lat: float = None
    lon: float = None
    declared: bool = None            # piscine.hotspot publié
    computed: bool = None            # hotspot recalculé (None : pas jugé)
    neighbours: int = 0
    seen: float = 0                  # instant de la dernière publication exploitable
    macs: dict = field(default_factory=dict)          # adresse MAC -> dernier instant vu
    last_by_mac: dict = field(default_factory=dict)   # adresse MAC -> (température, instant), pour les sauts
    strikes: int = 0                 # messages contradictoires d'affilée
    flagged: str = None              # alerte hotspot en cours (TRICHE / SUSPECT)
    temp_flagged: bool = False
    schema_errors: tuple = ()
    messages: int = 0

    def status(self):
        if self.flagged:
            return self.flagged
        if len(self.macs) > 1 or self.temp_flagged or self.schema_errors:
            return SUSPECT
        return "OK"


class Surveillance:
    def __init__(self, schema=None, radius_km=10.0, expiration=300.0, grace=3.0, confirm=3,
                 warmup=60.0, temp_min=-10.0, temp_max=60.0, max_jump=5.0, jump_window=60.0,
                 started=0.0):
        """
        schema       : schéma JSON (dict) ou None pour ne pas le vérifier
        radius_km    : rayon officiel du hotspot (10 km)
        expiration   : s, piscine oubliée si elle ne publie plus (comme HOTSPOT_EXPIRATION)
        grace        : s, une publication plus récente que ça a pu ne pas encore être reçue par l'ESP jugé
        confirm      : messages contradictoires d'affilée avant de crier à la triche
        warmup       : s, ni jugement pendant le démarrage du serveur, ni pour un ESP dont l'uptime est plus court
        temp_min/max : °C, plage plausible pour une piscine
        max_jump     : °C, saut suspect entre deux messages espacés de moins de jump_window s
        started      : instant de démarrage du serveur
        """
        self.validator = None
        if schema is not None:
            from jsonschema import Draft7Validator
            self.validator = Draft7Validator(schema)
        self.radius_km = radius_km
        self.expiration = expiration
        self.grace = grace
        self.confirm = confirm
        self.warmup = warmup
        self.temp_min = temp_min
        self.temp_max = temp_max
        self.max_jump = max_jump
        self.jump_window = jump_window
        self.started = started
        self.pools = {}

    # ------------------------------------------------------------------ helpers
    def _alive(self, pool, now):
        return pool.temperature is not None and now - pool.seen <= self.expiration

    def _hotspot(self, ident, temperature, lat, lon, now, include_fresh):
        """Hotspot de la piscine ident vu à l'instant now. include_fresh : compter aussi les
        publications des `grace` dernières secondes (que l'ESP n'a peut-être pas reçues)."""
        neighbours = 0
        hotspot = True
        for other in self.pools.values():
            if other.ident == ident or not self._alive(other, now) or other.lat is None:
                continue
            if not include_fresh and now - other.seen < self.grace:
                continue
            if distance_km(lat, lon, other.lat, other.lon) > self.radius_km:
                continue
            neighbours += 1
            if other.temperature >= temperature:      # strictement supérieure, comme l'ESP
                hotspot = False
        return hotspot, neighbours

    # ------------------------------------------------------------------ entrée
    def process(self, payload, now):
        """Analyse un message reçu (bytes ou str) et renvoie la liste des alertes."""
        alerts = []
        text = payload.decode("utf-8", errors="replace") if isinstance(payload, (bytes, bytearray)) else payload
        try:
            doc = json.loads(text)
        except ValueError:
            return [Alert(SUSPECT, "schema", "(inconnu)", "message qui n'est pas du JSON : " + text[:60])]
        if not isinstance(doc, dict):
            return [Alert(SUSPECT, "schema", "(inconnu)", "le JSON n'est pas un objet")]

        info = doc.get("info") if isinstance(doc.get("info"), dict) else {}
        ident = info.get("ident") if isinstance(info.get("ident"), str) and info.get("ident") else None
        pool = self.pools.setdefault(ident or "(sans ident)", Pool(ident or "(sans ident)"))
        pool.messages += 1

        alerts += self._check_schema(pool, doc)
        if ident is None:
            return alerts

        alerts += self._check_ident(pool, doc, now)

        # Champs utiles au hotspot, avec les mêmes conditions que hotspot.cpp
        status = doc.get("status") if isinstance(doc.get("status"), dict) else {}
        location = doc.get("location") if isinstance(doc.get("location"), dict) else {}
        gps = location.get("gps") if isinstance(location.get("gps"), dict) else {}
        piscine = doc.get("piscine") if isinstance(doc.get("piscine"), dict) else {}
        temperature = _number(status.get("temperature"))
        lat, lon = _number(gps.get("lat")), _number(gps.get("lon"))
        if temperature is None or lat is None or lon is None or not (-55 < temperature < 125) \
                or not (-90 <= lat <= 90 and -180 <= lon <= 180):
            return alerts     # inutilisable : l'ESP l'ignore aussi (le schéma l'a déjà signalé)

        net = doc.get("net") if isinstance(doc.get("net"), dict) else {}
        mac = net.get("mac").upper() if isinstance(net.get("mac"), str) and MAC_RE.match(net.get("mac")) else None
        alerts += self._check_temperature(pool, mac, temperature, now)

        declared = piscine.get("hotspot")
        if isinstance(declared, bool):
            alerts += self._check_hotspot(pool, doc, temperature, lat, lon, declared, now)

        pool.temperature, pool.lat, pool.lon, pool.seen = temperature, lat, lon, now
        pool.declared = declared if isinstance(declared, bool) else None
        return alerts

    # ------------------------------------------------------------------ contrôles
    def _check_schema(self, pool, doc):
        if self.validator is None:
            return []
        found = sorted(((("/".join(str(p) for p in e.absolute_path) or "(racine)"), e.validator, e.message)
                        for e in self.validator.iter_errors(doc)), key=lambda x: (x[0], x[1]))
        # Signature SANS la valeur fautive : le message contient la valeur ("621 is not of type
        # 'string'"), qui change à chaque publication (uptime...). Comparer les messages ferait
        # réalerter à chaque message pour la même erreur.
        errors = tuple((path, rule) for path, rule, _ in found)
        alerts = []
        if errors and errors != pool.schema_errors:           # une alerte par nouvel ensemble d'erreurs
            alerts.append(Alert(SUSPECT, "schema", pool.ident,
                                f"JSON non conforme ({len(found)} erreur(s)) : "
                                + " ; ".join(f"{path} : {message}" for path, _, message in found[:3])))
        elif not errors and pool.schema_errors:
            alerts.append(Alert(INFO, "schema", pool.ident, "JSON de nouveau conforme"))
        pool.schema_errors = errors
        return alerts

    def _check_ident(self, pool, doc, now):
        net = doc.get("net") if isinstance(doc.get("net"), dict) else {}
        mac = net.get("mac")
        if not isinstance(mac, str) or not MAC_RE.match(mac):
            return []
        mac = mac.upper()
        # On oublie les MAC qui ne publient plus (ESP remplacé...)
        pool.macs = {m: t for m, t in pool.macs.items() if now - t <= self.expiration}
        new = mac not in pool.macs
        pool.macs[mac] = now
        if new and len(pool.macs) > 1:
            return [Alert(TRICHE, "ident", pool.ident,
                          "identifiant publié par plusieurs ESP : " + ", ".join(sorted(pool.macs)))]
        return []

    def _check_temperature(self, pool, mac, temperature, now):
        alerts = []
        out_of_range = not (self.temp_min <= temperature <= self.temp_max)
        if out_of_range and not pool.temp_flagged:
            alerts.append(Alert(SUSPECT, "temperature", pool.ident,
                                f"{temperature:.2f} °C hors de la plage plausible "
                                f"[{self.temp_min:g} ; {self.temp_max:g}] °C"))
        elif not out_of_range and pool.temp_flagged:
            alerts.append(Alert(INFO, "temperature", pool.ident, f"température de nouveau plausible ({temperature:.2f} °C)"))
        pool.temp_flagged = out_of_range

        # Saut comparé au message précédent du MÊME ESP : si deux ESP partagent l'identifiant
        # (usurpation, signalée à part), leurs températures alterneraient sans être des sauts
        previous = pool.last_by_mac.get(mac)
        if previous is not None and now - previous[1] <= self.jump_window \
                and abs(temperature - previous[0]) >= self.max_jump:
            alerts.append(Alert(SUSPECT, "temperature", pool.ident,
                                f"saut de {previous[0]:.2f} à {temperature:.2f} °C en {now - previous[1]:.0f} s"))
        pool.last_by_mac[mac] = (temperature, now)
        return alerts

    def _check_hotspot(self, pool, doc, temperature, lat, lon, declared, now):
        strict, neighbours = self._hotspot(pool.ident, temperature, lat, lon, now, include_fresh=False)
        loose, _ = self._hotspot(pool.ident, temperature, lat, lon, now, include_fresh=True)
        pool.neighbours = neighbours

        net = doc.get("net") if isinstance(doc.get("net"), dict) else {}
        uptime = net.get("uptime")
        booting = isinstance(uptime, str) and uptime.isdigit() and int(uptime) < self.warmup

        # Pas de jugement : serveur qui démarre, ESP qui démarre, ou réponse qui dépend
        # d'une publication toute récente que l'ESP n'a peut-être pas encore reçue
        if now - self.started < self.warmup or booting or strict != loose:
            pool.computed = None
            return []

        pool.computed = strict
        if declared == strict:
            pool.strikes = 0
            if pool.flagged:
                pool.flagged = None
                return [Alert(INFO, "hotspot", pool.ident, f"hotspot de nouveau cohérent ({declared})")]
            return []

        pool.strikes += 1
        if pool.strikes < self.confirm or pool.flagged:
            return []

        hottest = max((o.temperature for o in self.pools.values()
                       if o.ident != pool.ident and self._alive(o, now) and o.lat is not None
                       and distance_km(lat, lon, o.lat, o.lon) <= self.radius_km), default=None)
        if declared:
            pool.flagged = TRICHE
            return [Alert(TRICHE, "hotspot", pool.ident,
                          f"se déclare hotspot à {temperature:.2f} °C alors qu'une voisine à moins de "
                          f"{self.radius_km:g} km est à {hottest:.2f} °C "
                          f"({pool.strikes} messages d'affilée)")]
        pool.flagged = SUSPECT
        return [Alert(SUSPECT, "hotspot", pool.ident,
                      f"ne se déclare pas hotspot alors qu'à {temperature:.2f} °C elle est la plus chaude "
                      f"({neighbours} voisine(s)) : calcul faux ou rayon modifié ?")]

    # ------------------------------------------------------------------ rapport
    def report(self, now):
        """Lignes du tableau de bord : piscines actives, triées par température décroissante."""
        rows = [p for p in self.pools.values() if p.ident != "(sans ident)" and self._alive(p, now)]
        rows.sort(key=lambda p: -p.temperature)
        return rows
