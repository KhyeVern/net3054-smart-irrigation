# NET3054 — Smart Irrigation for a Campus Garden (Group 4)

Closed-loop, TLS-secured smart irrigation prototype for NET3054 (Sunway University), pairing an **Arduino Uno Rev3 + Wi-Fi Shield 101** edge node with a **Raspberry Pi 5** gateway running **Eclipse Mosquitto (TLSv1.2 on port 8883)**, **SQLite**, and **Grafana (port 3000)**.

## Team & Deliverables
- **Group 4:** Ng Khye Vern (24012791), Soh Yu Pei (25048539), Jevin John Joshy (24141707), Cai Jing Qi (23123920)
- **Demo Video:** `<add link>`
- **Report:** `Smart irrigation for a campus garden`

## Hardware & Pinout
| Component | Connection / Notes |
| --- | --- |
| Capacitive Soil Moisture Sensor V1.2 | `A0` (10-sample average, 2 ms settle, mapped `AIR_VALUE`–`WATER_VALUE` to `0–100%`) |
| DHT22 (or DHT11) | `D2`, Celsius (`readTemperature(false)`) |
| 0.96" I2C OLED (`0x3C`) | `SDA` / `SCL` (`A4` / `A5`) |
| 5V Relay Module (Ch 1, Active-LOW) | `D6` (`LOW` = ON for 3 s pulse, 30 s cooldown; drives status LED on bench) |
| Raspberry Pi 5 Gateway | Isolated 2.4 GHz hotspot IP (`<PI5_IP>`) |

## Telemetry & Storage Schema
- **Topic:** `campus/irrigation/node1/telemetry`
- **JSON Payload:** `node_id`, `seq`, `pub_ms`, `soil_pct`, `temp_c`, `humidity_pct`, `valve_state`
- **SQLite (`irrigation_data.db` -> `telemetry`):** `id`, `timestamp_utc`, `node_id`, `soil_moisture_pct` (mapped from `soil_pct`), `temperature_c`, `humidity_pct`, `valve_state`, `seq`, `pub_millis`

## Repository Layout
- `arduino/smart_irrigation/smart_irrigation.ino` — Edge firmware with 60-entry offline ring buffer (~5 min at 5 s intervals)
- `arduino/smart_irrigation/secrets.h.example` — Credential template (copy to `secrets.h`; ignored by Git)
- `gateway/mosquitto/net3054.conf` — TLSv1.2 listener on `8883`, `allow_anonymous false`, ACLs
- `gateway/mosquitto/acl` — Least-privilege topic rules for `arduino_node1` and `pi_logger`
- `gateway/mqtt_logger.py` — `paho-mqtt` v2 TLS subscriber and SQLite logger
- `gateway/grafana/queries.sql` — SQL queries for the 3 Grafana panels
- `scripts/compute_metrics.py` — Computes received count, loss %, `seq` span, payload bytes, `MB/day`, and DB size

## Setup & Deployment
1. **Arduino credentials:** Copy `arduino/smart_irrigation/secrets.h.example` to `secrets.h` and set Wi-Fi SSID/password, `<PI5_IP>`, and `arduino_node1` credentials. Flash `smart_irrigation.ino` (adjust `DHT_TYPE` if needed).
2. **TLS certificates on Pi 5:** Generate `ca.crt`, `server.crt` (with `subjectAltName=IP:<PI5_IP>`), and `server.key`; copy to `/etc/mosquitto/ca_certificates/` and `/etc/mosquitto/certs/`.
3. **Broker auth & configs:** Create `/etc/mosquitto/passwd` (`arduino_node1`, `pi_logger`), copy `net3054.conf` to `/etc/mosquitto/conf.d/` and `acl` to `/etc/mosquitto/acl`, then restart `mosquitto`.
4. **Firewall (UFW):** Allow `22/tcp`, `8883/tcp`, and `3000/tcp`; deny `1883/tcp` and `23/tcp`; enable UFW.
5. **Logger:** Install `gateway/requirements.txt` in a venv and run `gateway/mqtt_logger.py` with `MQTT_HOST`, `MQTT_USER`, `MQTT_PASS`, and `DB_PATH` set.
6. **Grafana:** Install `frser-sqlite-datasource`, point it to `irrigation_data.db`, and build the 3 panels using `gateway/grafana/queries.sql`.

## Verification & Report Metrics
- **Auth check:** Run `mosquitto_sub` with invalid credentials against port `8883` and confirm rejection.
- **Network checks:** Capture `tcp.port == 8883` in Wireshark (TLSv1.2) and run `nmap -sV -p 1883,8883,22,23,3000 <PI5_IP>`.
- **10-minute run:** `python3 scripts/compute_metrics.py /home/pi/irrigation_gw/irrigation_data.db 600`

## Known Limitations
- Bench testing uses a relay-switched LED rather than a pressurized valve/pump.
- Uno + Wi-Fi Shield 101 lacks hardware root-of-trust/OTA signing; self-signed CA requires manual rotation.
