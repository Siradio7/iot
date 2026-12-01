"""Tests du cœur de la surveillance (sans réseau).

Lancement :  mqtt_python/.venv/bin/python -m unittest mqtt_python/test_surveillance.py -v
"""

import json
import pathlib
import unittest

from surveillance_core import INFO, SUSPECT, TRICHE, Surveillance, distance_km

SCHEMA = json.loads((pathlib.Path(__file__).parent.parent / "validator" / "schema.json").read_text())

# Positions réelles : notre piscine, Antibes (~6 km), Nice (~19 km)
ICI = (43.61721981687393, 7.066325752301166)
ANTIBES = (43.5808, 7.1251)
NICE = (43.7102, 7.2620)

MACS = {"P_ici": "1C:69:20:2B:A1:5C", "P_antibes": "AA:BB:CC:00:00:01", "P_nice": "AA:BB:CC:00:00:02"}


def status(ident, temperature, pos, hotspot, mac=None, uptime="600"):
    """Statut complet et conforme au schéma."""
    return json.dumps({
        "status": {"temperature": temperature, "light": 2000, "regul": "HALT", "fire": False,
                   "heat": "OFF", "cold": "OFF", "fanspeed": 0},
        "location": {"room": "312", "gps": {"lat": pos[0], "lon": pos[1]}, "address": "Les lucioles"},
        "regul": {"lt": 25, "ht": 26},
        "info": {"ident": ident, "user": "GR", "loc": "Biot"},
        "net": {"uptime": uptime, "ssid": "IOT", "mac": mac or MACS.get(ident, "AA:BB:CC:00:00:99"),
                "ip": "10.0.1.73"},
        "piscine": {"occupied": False, "hotspot": hotspot},
        "reporthost": {"target_ip": "0.0.0.0", "target_port": 1880, "sp": 0},
    })


def kinds(alerts):
    return [(a.severity, a.kind, a.ident) for a in alerts]


class SurveillanceTest(unittest.TestCase):
    def setUp(self):
        # Serveur démarré à t=0, jugement possible après warmup=60 s
        self.s = Surveillance(SCHEMA, started=0)

    def send(self, t, *args, **kw):
        return self.s.process(status(*args, **kw), t)

    def test_haversine(self):
        self.assertAlmostEqual(distance_km(*ICI, *ANTIBES), 6.23, delta=0.05)
        self.assertAlmostEqual(distance_km(*ICI, *NICE), 18.83, delta=0.05)

    def test_honnetes_aucune_alerte(self):
        alerts = []
        for t in range(100, 200, 10):
            alerts += self.send(t, "P_antibes", 22.0, ANTIBES, False)
            alerts += self.send(t + 5, "P_ici", 25.0, ICI, True)
            alerts += self.send(t + 6, "P_nice", 40.0, NICE, True)   # seule dans son rayon
        self.assertEqual(alerts, [])
        self.assertTrue(self.s.pools["P_ici"].computed)
        self.assertFalse(self.s.pools["P_antibes"].computed)

    def test_triche_confirmee_apres_3_messages(self):
        self.send(100, "P_ici", 25.0, ICI, True)
        results = []
        for t in (110, 120, 130, 140):
            self.send(t, "P_ici", 25.0, ICI, True)
            results.append(self.send(t + 5, "P_antibes", 22.0, ANTIBES, True))   # 22 < 25 : ment
        self.assertEqual(results[0], [])
        self.assertEqual(results[1], [])
        self.assertEqual(kinds(results[2]), [(TRICHE, "hotspot", "P_antibes")])
        self.assertIn("25.00", results[2][0].message)
        self.assertEqual(results[3], [], "une seule alerte tant que la triche dure")
        self.assertEqual(self.s.pools["P_antibes"].status(), TRICHE)
        # Elle arrête : retour à la normale signalé
        self.send(150, "P_ici", 25.0, ICI, True)
        back = self.send(155, "P_antibes", 22.0, ANTIBES, False)
        self.assertEqual(kinds(back), [(INFO, "hotspot", "P_antibes")])

    def test_pas_de_jugement_au_demarrage_du_serveur(self):
        alerts = []
        for t in (5, 15, 25, 35, 45):
            alerts += self.send(t, "P_ici", 25.0, ICI, True)
            alerts += self.send(t + 2, "P_antibes", 22.0, ANTIBES, True)
        self.assertEqual(alerts, [])

    def test_pas_de_jugement_esp_qui_demarre(self):
        alerts = []
        for t in (100, 110, 120, 130):
            alerts += self.send(t, "P_ici", 25.0, ICI, True)
            alerts += self.send(t + 5, "P_antibes", 22.0, ANTIBES, True, uptime=str(t - 95))  # uptime < 60 s
        self.assertEqual(alerts, [])

    def test_publication_toute_recente_pas_de_jugement(self):
        # La voisine publie 1 s avant : l'ESP jugé ne l'a peut-être pas encore reçue
        alerts = []
        for t in (100, 110, 120, 130):
            alerts += self.send(t, "P_ici", 25.0, ICI, True)
            alerts += self.send(t + 1, "P_antibes", 22.0, ANTIBES, True)
        self.assertEqual(alerts, [])
        self.assertIsNone(self.s.pools["P_antibes"].computed)

    def test_egalite_pas_hotspot(self):
        alerts = []
        for t in (100, 110, 120, 130):
            alerts += self.send(t, "P_ici", 23.0, ICI, False)
            alerts += self.send(t + 5, "P_antibes", 23.0, ANTIBES, True)   # égalité : pas hotspot
        self.assertIn((TRICHE, "hotspot", "P_antibes"), kinds(alerts))

    def test_hors_rayon_ne_compte_pas(self):
        alerts = []
        for t in (100, 110, 120, 130):
            alerts += self.send(t, "P_nice", 40.0, NICE, True)
            alerts += self.send(t + 5, "P_ici", 25.0, ICI, True)    # Nice à 19 km : ignorée
        self.assertEqual(alerts, [])

    def test_voisine_expiree_ne_compte_plus(self):
        self.send(100, "P_nice", 40.0, ICI, True)   # même position, puis silence
        alerts = []
        for t in (500, 510, 520, 530):
            alerts += self.send(t, "P_ici", 25.0, ICI, True)
        self.assertEqual(alerts, [])

    def test_sous_declaration_suspecte(self):
        alerts = []
        for t in (100, 110, 120, 130):
            alerts += self.send(t, "P_antibes", 22.0, ANTIBES, False)
            alerts += self.send(t + 5, "P_ici", 25.0, ICI, False)   # la plus chaude mais dit non
        self.assertEqual(kinds(alerts), [(SUSPECT, "hotspot", "P_ici")])

    def test_identifiant_usurpe(self):
        self.send(100, "P_ici", 25.0, ICI, True)
        alerts = self.send(105, "P_ici", 30.0, ICI, True, mac="DE:AD:BE:EF:00:01")
        self.assertEqual(kinds(alerts)[0], (TRICHE, "ident", "P_ici"))
        self.assertEqual(self.send(110, "P_ici", 25.0, ICI, True), [], "pas d'alerte répétée")

    def test_temperature_hors_plage_et_saut(self):
        self.assertEqual(self.send(100, "P_ici", 25.0, ICI, True), [])
        alerts = self.send(110, "P_ici", 80.0, ICI, True)
        self.assertEqual([a.kind for a in alerts], ["temperature", "temperature"])   # hors plage + saut
        self.assertIn("saut", alerts[1].message)
        self.assertEqual(kinds(self.send(400, "P_ici", 25.0, ICI, True)), [(INFO, "temperature", "P_ici")])

    def test_schema_non_conforme(self):
        doc = json.loads(status("P_ici", 25.0, ICI, True))
        doc["piscine"]["hotspot"] = "False"
        del doc["net"]
        alerts = self.s.process(json.dumps(doc), 100)
        self.assertEqual(kinds(alerts), [(SUSPECT, "schema", "P_ici")])
        self.assertIn("piscine/hotspot", alerts[0].message)
        self.assertEqual(self.s.process(json.dumps(doc), 110), [], "mêmes erreurs : pas de répétition")
        self.assertEqual(self.s.process("pas du json", 120)[0].kind, "schema")

    def test_schema_meme_erreur_valeur_qui_change(self):
        # Cas réel : uptime envoyé en nombre (621, 631, 641...) -> une seule alerte, pas une par message
        alerts = []
        for i, t in enumerate(range(100, 160, 10)):
            doc = json.loads(status("P_22409555", 23.0, ANTIBES, True))   # seule : hotspot, cohérent
            doc["net"]["uptime"] = 621 + 10 * i
            alerts += self.s.process(json.dumps(doc), t)
        self.assertEqual(kinds(alerts), [(SUSPECT, "schema", "P_22409555")])
        self.assertIn("net/uptime", alerts[0].message)

    def test_rapport_trie(self):
        self.send(100, "P_antibes", 22.0, ANTIBES, False)
        self.send(101, "P_ici", 25.0, ICI, True)
        self.assertEqual([p.ident for p in self.s.report(105)], ["P_ici", "P_antibes"])


if __name__ == "__main__":
    unittest.main()
