# NET3054 — Smart Irrigation for a Campus Garden (Group 4)

Secure, closed-loop smart irrigation prototype connecting an **Arduino Uno Rev3 (+ Wi-Fi Shield 101)** sensor-actuator node to a **Raspberry Pi 5** gateway running **Mosquitto (MQTT over TLSv1.2, port 8883)**, **SQLite**, and **Grafana (port 3000)**.

## Repository Structure
- `arduino/smart_irrigation/smart_irrigation.ino` — Full edge node sketch (10-sample soil averaging, DHT22/DHT11 Celsius read, 0.96" I2C OLED, Active-LOW relay/LED on `D6`, 60-entry store-and-forward ring buffer, JSON telemetry).
- `arduino/smart_irrigation/secrets.h.example` — Template for Wi-Fi & MQTT credentials (copy to `secrets.h`, ignored by Git).
- `gateway/mosquitto/net3054.conf` — Mosquitto TLSv1.2 broker config (port `8883`, `allow_anonymous false`).
- `gateway/mosquitto/acl` — Least-privilege topic ACLs for `arduino_node1` and `pi_logger`.
- `gateway/mqtt_logger.py` — `paho-mqtt` v2 TLS subscriber logging JSON payloads to SQLite with UTC ISO-8601 timestamps.
- `gateway/grafana/queries.sql` — SQL queries for the 3 Grafana dashboard panels.
- `scripts/compute_metrics.py` — Computes message loss %, sequence range, payload bytes, MB/day, and SQLite DB size for Section 8.

## Quick Start
1. Copy `arduino/smart_irrigation/secrets.h.example` to `arduino/smart_irrigation/secrets.h` and fill in your 2.4 GHz hotspot SSID, password, Pi 5 IP, and MQTT password.
2. On the Raspberry Pi 5, generate TLS certs (`ca.crt`, `server.crt`, `server.key`), create `/etc/mosquitto/passwd` for `arduino_node1` and `pi_logger`, copy `net3054.conf` and `acl` into `/etc/mosquitto/`, and restart Mosquitto.
3. Enable UFW allowing `22/tcp`, `8883/tcp`, and `3000/tcp` while denying `1883/tcp` and `23/tcp`.
4. Run `python3 gateway/mqtt_logger.py` inside a virtual environment after installing `gateway/requirements.txt`.
5. Configure Grafana (`http://<PI5_IP>:3000`) with `frser-sqlite-datasource` and paste the queries from `gateway/grafana/queries.sql`.
