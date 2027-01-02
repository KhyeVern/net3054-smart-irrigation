// Arduino UNO: original irrigation logic and serial telemetry.
// Cytron ESP8266 RX/TX selector: Arduino RX D10, Arduino TX D11.
#include <DHT.h>
#include <SoftwareSerial.h>
#include <Wire.h>
#include <U8x8lib.h>
#include <string.h>

constexpr uint8_t SOIL_PIN = A0;
constexpr uint8_t DHT_PIN = 2;
constexpr uint8_t DHT_TYPE = DHT11;
constexpr uint8_t VALVE_PIN = 7;
// Set to false for active-low relay modules (IN triggered by LOW); true for active-high.
constexpr bool RELAY_ACTIVE_HIGH = false;
// Calibrated from ~77% dry-air reading; replace with your measured dry/wet ADC averages.
constexpr int SOIL_DRY_RAW = 466;
constexpr int SOIL_WET_RAW = 360;
constexpr float MOISTURE_ON_PCT = 35.0f;
constexpr float MOISTURE_OFF_PCT = 40.0f;
constexpr unsigned long PUBLISH_INTERVAL_MS = 5000UL;
constexpr int SOIL_SAMPLES = 10;

DHT dht(DHT_PIN, DHT_TYPE);
SoftwareSerial espSerial(10, 11); // Arduino RX, TX
// Low-RAM OLED driver for 128x64 SSD1306 (0x3C) to avoid Uno SRAM overflow.
U8X8_SSD1306_128X64_NONAME_HW_I2C oled(U8X8_PIN_NONE);

static unsigned long lastPublishMs = 0;
static unsigned long seqCounter = 0;
static int valveState = 0;
static bool manualOverride = false;
static bool oledReady = false;

static void drawOledStats(float soilPct, float tempC, float humPct) {
  if (!oledReady) return;
  char soilBuf[8], tempBuf[8], humBuf[8], line[20];

  dtostrf(soilPct, 5, 1, soilBuf);
  dtostrf(tempC,   5, 1, tempBuf);
  dtostrf(humPct,  5, 1, humBuf);

  snprintf(line, sizeof(line), "Soil:%s%%", soilBuf);
  oled.drawString(0, 0, line);

  snprintf(line, sizeof(line), "Temp:%sC", tempBuf);
  oled.drawString(0, 2, line);

  snprintf(line, sizeof(line), "Hum :%s%%", humBuf);
  oled.drawString(0, 4, line);

  snprintf(line, sizeof(line), "V:%s %s #%lu",
    valveState ? "ON " : "OFF",
    manualOverride ? "MAN" : "AUT",
    seqCounter);
  oled.drawString(0, 6, line);
}

static void setValve(int state) {
  valveState = state ? 1 : 0;
  if (RELAY_ACTIVE_HIGH) {
    digitalWrite(VALVE_PIN, valveState ? HIGH : LOW);
  } else {
    digitalWrite(VALVE_PIN, valveState ? LOW : HIGH);
  }
}

static void handleCommand(const char* s) {
  bool accepted = true;
  if (!strcmp(s, "CMD:ON") || !strcmp(s, "CMD:1")) {
    manualOverride = true;
    setValve(1);
    Serial.println(F("# Manual ON"));
  } else if (!strcmp(s, "CMD:OFF") || !strcmp(s, "CMD:0")) {
    manualOverride = true;
    setValve(0);
    Serial.println(F("# Manual OFF"));
  } else if (!strcmp(s, "CMD:AUTO")) {
    manualOverride = false;
    Serial.println(F("# Automatic mode"));
  } else {
    accepted = false;
  }
  // Confirm the relay command reached the UNO, not just the MQTT gateway.
  if (accepted) {
    espSerial.print(F("ACK:"));
    espSerial.println(s + 4);
  }
}

// Ignore ESP diagnostic messages. Accept only complete command lines.
static void readCommands() {
  static char cmd[24];
  static uint8_t n = 0;
  static bool discard = false;
  while (espSerial.available()) {
    char c = (char)espSerial.read();
    if (c == '\r') continue;
    if (c == '\n') {
      if (!discard && n) {
        cmd[n] = '\0';
        handleCommand(cmd);
      }
      n = 0;
      discard = false;
    } else if (!discard) {
      if (n < sizeof(cmd) - 1) cmd[n++] = c;
      else discard = true;
    }
  }
}

static float readSoilPct() {
  long sum = 0;
  for (int i = 0; i < SOIL_SAMPLES; ++i) {
    sum += analogRead(SOIL_PIN);
    readCommands();
    delay(10);
  }
  const float mean = (float)sum / SOIL_SAMPLES;
  float pct = (SOIL_DRY_RAW - mean) * 100.0f / (SOIL_DRY_RAW - SOIL_WET_RAW);
  if (pct < 0.0f) pct = 0.0f;
  if (pct > 100.0f) pct = 100.0f;
  return pct;
}

void setup() {
  Serial.begin(115200); // USB Serial Monitor
  espSerial.begin(9600); // Shield serial link
  // Set the OFF level before making the relay pin an output.
  digitalWrite(VALVE_PIN, RELAY_ACTIVE_HIGH ? LOW : HIGH);
  pinMode(VALVE_PIN, OUTPUT);
  setValve(0);
  dht.begin();

  oledReady = oled.begin();
  if (oledReady) {
    oled.setFont(u8x8_font_chroma48medium8_r);
    oled.clear();
    oled.drawString(0, 0, "NODE1 BOOTING...");
  }

  Serial.println(F("# SMART IRRIGATION NODE 1 - UNO"));
  Serial.println(F("# Soil A0, DHT22 D2, relay D7, ESP D10/D11"));
}

void loop() {
  readCommands();
  unsigned long now = millis();
  if (now - lastPublishMs < PUBLISH_INTERVAL_MS) return;
  lastPublishMs = now;

  const float soilPct = readSoilPct();
  float humPct = dht.readHumidity();
  float tempC = dht.readTemperature();
  if (isnan(humPct)) humPct = -1.0f;
  if (isnan(tempC)) tempC = -1.0f;
  readCommands();

  // Preserve original automatic hysteresis and manual override behaviour.
  if (!manualOverride) {
    if (soilPct < MOISTURE_ON_PCT) setValve(1);
    else if (soilPct >= MOISTURE_OFF_PCT) setValve(0);
  }

  drawOledStats(soilPct, tempC, humPct);

  char soilStr[16], tempStr[16], humStr[16];
  dtostrf(soilPct, 1, 2, soilStr);
  dtostrf(tempC, 1, 2, tempStr);
  dtostrf(humPct, 1, 2, humStr);
  char json[192];
  int len = snprintf(json, sizeof(json),
    "{\"node_id\":\"arduino_node1\",\"seq\":%lu,\"pub_ms\":%lu,\"soil_pct\":%s,\"temp_c\":%s,\"humidity_pct\":%s,\"valve_state\":%d}",
    ++seqCounter, now, soilStr, tempStr, humStr, valveState);

  if (len > 0 && len < (int)sizeof(json)) {
    Serial.println(json);
    espSerial.println(json);
  } else {
    Serial.println(F("# Telemetry too long"));
  }
}
