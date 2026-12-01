"""Serveur de surveillance des piscines : vérifie que personne ne triche sur le hotspot.

Abonné au topic des piscines (uca/iot/piscine), il recalcule le hotspot de chaque
piscine avec les règles de l'ESP et contrôle chaque statut JSON (schéma, identifiant
usurpé, température irréaliste). Les règles sont dans surveillance_core.py.

Lancement (depuis le dossier du projet) :
  mqtt_python/.venv/bin/python mqtt_python/surveillance.py --broker <adresse du broker>

Options utiles :
  --radius 10            rayon officiel du hotspot (km)
  --report 30            tableau récapitulatif toutes les 30 s (0 = jamais)
  --alert-topic T        publie aussi chaque alerte en JSON sur le topic T
  --log alertes.jsonl    garde une trace des alertes (une ligne JSON par alerte)
"""

import argparse
import json
import pathlib
import signal
import time
import uuid

import paho.mqtt.client as mqtt

from surveillance_core import INFO, Surveillance

SCHEMA_PATH = pathlib.Path(__file__).resolve().parent.parent / "validator" / "schema.json"


def stamp():
    return time.strftime("%H:%M:%S")


def print_report(surveillance, now):
    rows = surveillance.report(now)
    print(f"\n{stamp()}  {len(rows)} piscine(s) active(s), rayon {surveillance.radius_km:g} km")
    if not rows:
        return
    print(f"  {'ident':<22}{'temp':>8}  {'déclaré':<9}{'recalculé':<11}{'voisines':>8}  état")
    for p in rows:
        declared = {True: "oui", False: "non", None: "?"}[p.declared]
        computed = {True: "oui", False: "non", None: "-"}[p.computed]
        macs = f" ({len(p.macs)} MAC)" if len(p.macs) > 1 else ""
        print(f"  {p.ident:<22}{p.temperature:>7.2f}°  {declared:<9}{computed:<11}{p.neighbours:>8}  {p.status()}{macs}")
    print("  recalculé '-' : pas jugé (démarrage ou publication toute récente d'une voisine)\n")


def main():
    parser = argparse.ArgumentParser(description="Surveillance anti-triche des piscines (hotspot)")
    parser.add_argument("--broker", default="localhost")
    parser.add_argument("--port", type=int, default=1883)
    parser.add_argument("--topic", default="uca/iot/piscine")
    parser.add_argument("--radius", type=float, default=10.0, help="rayon officiel du hotspot en km")
    parser.add_argument("--confirm", type=int, default=3, help="messages contradictoires d'affilée avant de signaler une triche")
    parser.add_argument("--warmup", type=float, default=60.0, help="s sans jugement au démarrage (serveur ou ESP)")
    parser.add_argument("--report", type=float, default=30.0, help="s entre deux tableaux récapitulatifs (0 = jamais)")
    parser.add_argument("--alert-topic", help="topic où publier les alertes (aucune publication par défaut)")
    parser.add_argument("--log", help="fichier où ajouter les alertes (une ligne JSON par alerte)")
    parser.add_argument("--no-schema", action="store_true", help="ne pas vérifier le schéma JSON")
    args = parser.parse_args()

    schema = None if args.no_schema else json.loads(SCHEMA_PATH.read_text())
    surveillance = Surveillance(schema, radius_km=args.radius, confirm=args.confirm,
                                warmup=args.warmup, started=time.time())
    log = open(args.log, "a", encoding="utf-8") if args.log else None

    def on_connect(client, userdata, flags, reason_code, properties):
        print(f"{stamp()}  connecté à {args.broker}:{args.port} ({reason_code}), abonné à {args.topic}")
        client.subscribe(args.topic, qos=0)   # refait à chaque reconnexion

    def on_disconnect(client, userdata, flags, reason_code, properties):
        if reason_code.is_failure:   # coupure réseau, broker arrêté... (pas notre propre arrêt)
            print(f"{stamp()}  déconnecté du broker ({reason_code}), reconnexion automatique...")

    def on_message(client, userdata, message):
        for alert in surveillance.process(message.payload, time.time()):
            print(f"{stamp()}  {alert}")
            record = {"time": time.time(), "severity": alert.severity, "kind": alert.kind,
                      "ident": alert.ident, "message": alert.message}
            if log:
                log.write(json.dumps(record, ensure_ascii=False) + "\n")
                log.flush()
            if args.alert_topic and alert.severity != INFO:
                client.publish(args.alert_topic, json.dumps(record, ensure_ascii=False), qos=1)

    # clientId UNIQUE : sinon le broker déconnecte l'autre client qui a le même
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="surveillance-" + uuid.uuid4().hex[:8])
    client.on_connect = on_connect
    client.on_disconnect = on_disconnect
    client.on_message = on_message

    # Arrêt propre aussi sur SIGTERM (kill, Docker, systemd) et pas seulement sur Ctrl+C
    def stop(signum, frame):
        raise KeyboardInterrupt
    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)   # un processus lancé en arrière-plan ignore sinon Ctrl+C / kill -INT

    print(f"{stamp()}  surveillance de {args.topic} : pas de jugement du hotspot pendant {args.warmup:g} s "
          f"(le temps de connaître les piscines)")
    client.connect(args.broker, args.port)
    client.loop_start()
    try:
        last_report = time.time()
        while True:
            time.sleep(1)
            if args.report > 0 and time.time() - last_report >= args.report:
                print_report(surveillance, time.time())
                last_report = time.time()
    except KeyboardInterrupt:
        print_report(surveillance, time.time())
    finally:
        client.loop_stop()
        client.disconnect()
        if log:
            log.close()


if __name__ == "__main__":
    main()
