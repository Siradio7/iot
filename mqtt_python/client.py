# Client MQTT en Python (TP MQTT, section 3.2.3), d'apres le code de G. Menez.
# Adapte a paho-mqtt 2.x : le premier argument de mqtt.Client() est maintenant
# la version de l'API des callbacks (mqtt.Client("P1") ne marche plus).
#
# Lancement (depuis le dossier du projet) :
#   mqtt_python/.venv/bin/python mqtt_python/client.py
# Options utiles :
#   --broker test.mosquitto.org   --topic uca/M1/iot/temp   --count 0 (ecoute seule)

import argparse
import json
import time
import uuid

import paho.mqtt.client as mqtt


# ----------------------------------------------------------------------------
def on_connect(client, userdata, flags, reason_code, properties):
    """Appele quand le broker repond a la demande de connexion (CONNACK)."""
    print("Connected to broker : {}".format(reason_code))
    # S'abonner ICI : en cas de reconnexion automatique, l'abonnement est refait
    # (meme idee que mqtt_subscribe_mytopics() cote ESP)
    print("Subscribing to topic {}".format(userdata["topic"]))
    client.subscribe(userdata["topic"], qos=1)


def on_message(client, userdata, message):
    """Callback sur les messages arrivant sur un topic souscrit."""
    print("\nmessage received = {}".format(message.payload.decode("utf-8", errors="replace")))
    print("on topic = {}".format(message.topic))
    print("with qos = {}".format(message.qos))
    print("with retain flag = {}".format(message.retain))


# ----------------------------------------------------------------------------
if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Client MQTT du TP")
    parser.add_argument("--broker", default="localhost", help="adresse du broker")
    parser.add_argument("--port", type=int, default=1883)
    parser.add_argument("--topic", default="IoT/menez/sensors")
    parser.add_argument("--count", type=int, default=3, help="nombre de publications (0 = ecoute seule)")
    parser.add_argument("--listen", type=int, default=100, help="secondes d'ecoute apres les publications")
    args = parser.parse_args()

    # ----------- Instanciation du client MQTT -----------
    # clientId UNIQUE sur le broker : sinon le broker deconnecte l'autre client
    # qui a le meme id (piege classique avec un id fixe comme "P1")
    clientname = "P1-" + uuid.uuid4().hex[:8]
    print("Creating new Client : {}".format(clientname))
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id=clientname,
                         userdata={"topic": args.topic})
    client.on_connect = on_connect   # attache les callbacks
    client.on_message = on_message

    # ----------- Connexion au broker -----------
    print("Connecting to broker {}:{}".format(args.broker, args.port))
    client.connect(args.broker, args.port)

    # Boucle reseau dans un thread a part : sans elle, rien n'est recu
    # et les envois peuvent trainer (equivalent de mqttclient.loop() sur l'ESP)
    client.loop_start()

    # ----------- Payload JSON serialise -----------
    payload = {"Temperature": 10, "Humidity": 50}
    msg = json.dumps(payload)

    try:
        # Publie count fois, toutes les 5 s
        for i in range(args.count):
            print("\nPublishing message {} to topic {}".format(msg, args.topic))
            info = client.publish(args.topic, payload=msg, qos=2, retain=False)
            info.wait_for_publish()   # QoS 2 : attend la fin de l'echange avec le broker
            time.sleep(5)

        time.sleep(args.listen)        # continue d'ecouter
    except KeyboardInterrupt:
        pass
    finally:
        client.loop_stop()             # arrete la boucle et le script
        client.disconnect()
