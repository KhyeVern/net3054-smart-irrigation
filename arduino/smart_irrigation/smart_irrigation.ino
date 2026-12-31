#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <DHT.h>
#include <WiFi101.h>
#include <PubSubClient.h>
#include "secrets.h"

// -------- Pin Definitions --------
#define SOIL_PIN           A0
#define DHT_PIN            2
#define DHT_TYPE           DHT22   // Change to DHT11 if using the blue Keyestudio DHT11
#define RELAY_PIN          6       // Channel 1, Active-LOW (LOW = ON, HIGH = OFF)

// -------- Calibration & Thresholds --------
#define AIR_VALUE          620     // Raw ADC reading in dry air (0%)
#define WATER_VALUE        280     // Raw ADC reading in water/wet cloth (100%)
#define MOISTURE_THRESHOLD 35.0

// -------- Timing Constants (ms) --------
const unsigned long SAMPLE_INTERVAL = 5000UL;   // 5 s sampling interval
const unsigned long VALVE_PULSE     = 3000UL;   // 3 s valve ON pulse
const unsigned long VALVE_COOLDOWN  = 30000UL;  // 30 s soak cooldown

// -------- OLED Setup (0.96" I2C at 0x3C) --------
#define SCREEN_WIDTH  128
#define SCREEN_HEIGHT 64
#define OLED_ADDR     0x3C
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, -1);
bool oledOK = false;

// -------- Sensors & Networking --------
DHT dht(DHT_PIN, DHT_TYPE);
WiFiSSLClient wifiClient;
PubSubClient mqttClient(wifiClient);

// -------- Store-and-Forward Ring Buffer --------
struct Reading {
  float soil_pct;
  float temp_c;
  float hum_pct;
  int valve_state;
  unsigned long seq;
  unsigned long pub_ms;
};

// 60 entries = 5 minutes at 5 s interval (sized safely for Uno SRAM)
const size_t BUF_SIZE = 60;
Reading ringBuf[BUF_SIZE];
size_t bufHead  = 0;
size_t bufTail  = 0;
size_t bufCount = 0;

// -------- State Tracking --------
unsigned long lastSample        = 0;
unsigned long valveStart        = 0;
unsigned long lastValveCycleTime = 0;
bool isValveActive              = false;
unsigned long seqCounter        = 0;

void pushBuffer(const Reading &r) {
  ringBuf[bufHead] = r;
  bufHead = (bufHead + 1) % BUF_SIZE;
  if (bufCount == BUF_SIZE) {
    bufTail = (bufTail + 1) % BUF_SIZE; // Overwrite oldest when full
  } else {
    bufCount++;
  }
}

bool popBuffer(Reading &r) {
  if (bufCount == 0) return false;
  r = ringBuf[bufTail];
  bufTail = (bufTail + 1) % BUF_SIZE;
  bufCount--;
  return true;
}

bool publishReading(const Reading &r) {
  char payload[220];
  snprintf(
    payload, sizeof(payload),
    "{\"node_id\":\"arduino_node1\",\"seq\":%lu,\"pub_ms\":%lu,\"soil_pct\":%.1f,\"temp_c\":%.1f,\"humidity_pct\":%.1f,\"valve_state\":%d}",
    r.seq, r.pub_ms, r.soil_pct, r.temp_c, r.hum_pct, r.valve_state
  );
  return mqttClient.publish("campus/irrigation/node1/telemetry", payload, true);
}

void ensureConnections() {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.print(F("[WiFi] Connecting to "));
    Serial.println(WIFI_SSID);
    WiFi.begin(WIFI_SSID, WIFI_PASS);
    unsigned long start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 8000UL) {
      delay(500);
    }
  }
  if (WiFi.status() == WL_CONNECTED && !mqttClient.connected()) {
    mqttClient.setServer(MQTT_HOST, MQTT_PORT);
    mqttClient.setBufferSize(256);
    if (mqttClient.connect("arduino_node1", MQTT_USER, MQTT_PASS)) {
      Serial.println(F("[MQTT] Connected over TLS (port 8883)"));
      mqttClient.subscribe("campus/irrigation/node1/cmd");
    } else {
      Serial.print(F("[MQTT] Connect failed, rc="));
      Serial.println(mqttClient.state());
    }
  }
}

void setup() {
  Serial.begin(9600);
  Wire.begin();

  // Active-LOW relay: drive HIGH before pinMode to keep valve OFF at boot
  digitalWrite(RELAY_PIN, HIGH);
  pinMode(RELAY_PIN, OUTPUT);

  dht.begin();

  if (display.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR)) {
    oledOK = true;
    display.clearDisplay();
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
    display.setCursor(0, 0);
    display.println(F("NET3054 Smart Irrig."));
    display.println(F("Booting..."));
    display.display();
  } else {
    Serial.println(F("[WARN] OLED not found at 0x3C"));
  }
}

void loop() {
  unsigned long currentMillis = millis();

  ensureConnections();
  mqttClient.loop();

  // 1. Stop relay after 3-second pulse
  if (isValveActive && (currentMillis - valveStart >= VALVE_PULSE)) {
    digitalWrite(RELAY_PIN, HIGH); // Active-LOW relay OFF
    isValveActive = false;
    lastValveCycleTime = currentMillis;
    Serial.println(F("[VALVE] OFF (3s pulse done, 30s cooldown started)"));
  }

  // 2. Sample sensors every 5 seconds
  if (currentMillis - lastSample >= SAMPLE_INTERVAL) {
    lastSample = currentMillis;

    // Average 10 analog soil readings
    long soilSum = 0;
    for (int i = 0; i < 10; i++) {
      soilSum += analogRead(SOIL_PIN);
      delay(2);
    }
    int soilRaw = soilSum / 10;
    float soilPct = constrain(map(soilRaw, AIR_VALUE, WATER_VALUE, 0, 100), 0.0, 100.0);

    float tempC  = dht.readTemperature(false); // false = Celsius
    float humPct = dht.readHumidity();

    // 3. Autonomous closed-loop actuation
    bool cooldownDone = (lastValveCycleTime == 0) || (currentMillis - lastValveCycleTime >= VALVE_COOLDOWN);
    if (!isValveActive && (soilPct < MOISTURE_THRESHOLD) && cooldownDone) {
      digitalWrite(RELAY_PIN, LOW); // Active-LOW relay ON
      isValveActive = true;
      valveStart = currentMillis;
      Serial.println(F("[VALVE] ON (3s pulse)"));
    }

    Reading r;
    r.soil_pct    = soilPct;
    r.temp_c      = isnan(tempC)  ? -1.0f : tempC;
    r.hum_pct     = isnan(humPct) ? -1.0f : humPct;
    r.valve_state = isValveActive ? 1 : 0;
    r.seq         = ++seqCounter;
    r.pub_ms      = currentMillis;

    // 4. Publish live or buffer offline
    if (mqttClient.connected()) {
      Reading queued;
      while (popBuffer(queued)) {
        if (!publishReading(queued)) {
          pushBuffer(queued);
          break;
        }
      }
      if (!publishReading(r)) {
        pushBuffer(r);
      }
    } else {
      pushBuffer(r);
    }

    // 5. Serial Monitor log
    Serial.print(F("SEQ="));   Serial.print(r.seq);
    Serial.print(F(" RAW="));  Serial.print(soilRaw);
    Serial.print(F(" SOIL=")); Serial.print(r.soil_pct, 1); Serial.print(F("%"));
    Serial.print(F(" T="));    Serial.print(r.temp_c, 1);   Serial.print(F("C"));
    Serial.print(F(" H="));    Serial.print(r.hum_pct, 1);  Serial.print(F("%"));
    Serial.print(F(" VALVE="));Serial.print(r.valve_state);
    Serial.print(F(" BUF="));  Serial.println(bufCount);

    // 6. Local OLED update
    if (oledOK) {
      display.clearDisplay();
      display.setCursor(0, 0);
      display.setTextSize(1);
      display.println(F("SMART IRRIGATION"));
      display.println(F("----------------"));
      display.print(F("Soil : ")); display.print(r.soil_pct, 0); display.println(F("%"));
      display.print(F("Temp : ")); display.print(r.temp_c, 1);   display.println(F(" C"));
      display.print(F("Hum  : ")); display.print(r.hum_pct, 1);  display.println(F("%"));
      display.print(F("Valve: ")); display.println(r.valve_state ? F("ON") : F("OFF"));
      display.display();
    }
  }
}
