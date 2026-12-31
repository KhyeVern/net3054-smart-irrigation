import os
import sqlite3
import sys

db_path = sys.argv[1] if len(sys.argv) > 1 else "/home/pi/irrigation_gw/irrigation_data.db"
duration_sec = int(sys.argv[2]) if len(sys.argv) > 2 else 600  # default 10 minutes
interval_sec = 5

if not os.path.exists(db_path):
    print(f"Database not found: {db_path}")
    sys.exit(1)

conn = sqlite3.connect(db_path)
cur = conn.cursor()
cur.execute("SELECT COUNT(*), MIN(seq), MAX(seq), MIN(timestamp_utc), MAX(timestamp_utc) FROM telemetry")
count, min_seq, max_seq, min_ts, max_ts = cur.fetchone()
expected = duration_sec // interval_sec
loss_pct = ((expected - count) / expected) * 100 if expected > 0 else 0.0
db_kb = os.path.getsize(db_path) / 1024.0

# Estimate JSON payload size from the latest row
cur.execute("SELECT node_id, seq, pub_millis, soil_moisture_pct, temperature_c, humidity_pct, valve_state FROM telemetry ORDER BY id DESC LIMIT 1")
row = cur.fetchone()
if row:
    node_id, seq, pub_ms, soil, temp, hum, valve = row
    sample = f'{{"node_id":"{node_id}","seq":{seq or 1},"pub_ms":{pub_ms or 5000},"soil_pct":{soil:.1f},"temp_c":{temp:.1f},"humidity_pct":{hum:.1f},"valve_state":{valve}}}'
    b = len(sample.encode("utf-8"))
    mb_day = (b * 17280) / 1048576
else:
    b, mb_day = 0, 0.0

print(f"Rows received : {count} / {expected} expected ({duration_sec}s window)")
print(f"Message loss  : {loss_pct:.2f}%")
print(f"Seq range     : {min_seq} -> {max_seq}")
print(f"Time range    : {min_ts} -> {max_ts}")
print(f"Payload bytes : {b} B -> {mb_day:.2f} MB/day (17,280 msg/day)")
print(f"DB file size  : {db_kb:.2f} KB")
