import json
import os
import sqlite3
import ssl
from datetime import datetime, timezone
import paho.mqtt.client as mqtt

BROKER_HOST = os.getenv("MQTT_HOST", "127.0.0.1")
BROKER_PORT = int(os.getenv("MQTT_PORT", "8883"))
TOPIC = "campus/irrigation/node1/telemetry"
MQTT_USER = os.getenv("MQTT_USER", "pi_logger")
MQTT_PASS = os.getenv("MQTT_PASS", "CHANGE_ME")
CA_CERT = os.getenv("CA_CERT", "/etc/mosquitto/ca_certificates/ca.crt")
DB_PATH = os.getenv("DB_PATH", "/home/pi/irrigation_gw/irrigation_data.db")

os.makedirs(os.path.dirname(DB_PATH), exist_ok=True)
conn = sqlite3.connect(DB_PATH, check_same_thread=False)
cur = conn.cursor()
cur.execute("""
CREATE TABLE IF NOT EXISTS telemetry (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    timestamp_utc TEXT NOT NULL,
    node_id TEXT NOT NULL,
    soil_moisture_pct REAL NOT NULL,
    temperature_c REAL NOT NULL,
    humidity_pct REAL NOT NULL,
    valve_state INTEGER NOT NULL,
    seq INTEGER,
    pub_millis INTEGER
)
""")
conn.commit()


def on_connect(client, userdata, flags, reason_code, properties):
    print(f"[MQTT] Connected (rc={reason_code}), subscribing to {TOPIC}")
    client.subscribe(TOPIC, qos=1)


def on_message(client, userdata, msg):
    timestamp_utc = datetime.now(timezone.utc).isoformat()
    try:
        data = json.loads(msg.payload.decode("utf-8"))
        node_id = data.get("node_id", "arduino_node1")
        soil_pct = float(data["soil_pct"])
        temp_c = float(data["temp_c"])
        hum_pct = float(data["humidity_pct"])
        valve_state = int(data["valve_state"])
        seq = data.get("seq")
        pub_ms = data.get("pub_ms")

        cur.execute(
            """
            INSERT INTO telemetry
            (timestamp_utc, node_id, soil_moisture_pct, temperature_c, humidity_pct, valve_state, seq, pub_millis)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?)
            """,
            (timestamp_utc, node_id, soil_pct, temp_c, hum_pct, valve_state, seq, pub_ms),
        )
        conn.commit()
        print(
            f"[DB] {timestamp_utc} | seq={seq} | soil={soil_pct}% | "
            f"T={temp_c}C | H={hum_pct}% | valve={valve_state} | bytes={len(msg.payload)}"
        )
    except Exception as exc:
        print(f"[ERR] Bad payload: {exc} | raw={msg.payload}")


client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION2, client_id="pi_logger_gw")
client.username_pw_set(MQTT_USER, MQTT_PASS)
client.tls_set(ca_certs=CA_CERT, cert_reqs=ssl.CERT_REQUIRED, tls_version=ssl.PROTOCOL_TLSv1_2)
client.on_connect = on_connect
client.on_message = on_message

client.connect(BROKER_HOST, BROKER_PORT, keepalive=60)
client.loop_forever()
