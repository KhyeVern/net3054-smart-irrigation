-- Panel 1: Soil Moisture (%) (Time series, add 35% threshold line)
SELECT strftime('%s', timestamp_utc) * 1000 AS time, soil_moisture_pct AS value
FROM telemetry
ORDER BY timestamp_utc ASC;

-- Panel 2: Ambient Temperature (C) & Humidity (%) (Time series)
SELECT strftime('%s', timestamp_utc) * 1000 AS time, temperature_c AS temp_c, humidity_pct AS hum_pct
FROM telemetry
ORDER BY timestamp_utc ASC;

-- Panel 3: Simulated Valve State (State timeline: 0 = OFF, 1 = ON)
SELECT strftime('%s', timestamp_utc) * 1000 AS time, valve_state
FROM telemetry
ORDER BY timestamp_utc ASC;
