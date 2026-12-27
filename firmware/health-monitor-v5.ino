#include <Wire.h>
#include "MAX30105.h"
#include "spo2_algorithm.h"
#include <Adafruit_MLX90614.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <WiFi.h>
#include <WebServer.h>
#include <PubSubClient.h>
#include "config.h"

// Wireless Measurements Project: integrated health monitor v5, final
// ESP32, shared I2C bus SDA GPIO 26, SCL GPIO 25, 100 kHz
// MAX30102 heart rate and SpO2, MLX90614 skin temperature,
// MPU6050 fall detection, SSD1306 OLED display, Serial CSV log.
//
// Design: non-blocking. The accelerometer is sampled every 10 ms
// so fall events are not missed, MAX30102 samples are collected
// from the FIFO as they arrive, and HR/SpO2 are calculated every
// second from a sliding 100-sample window (25 new samples each
// time). Displayed HR and SpO2 are medians of the last 5 valid
// results, which rejects single bad windows.
// v2 added a WiFi access point dashboard at 192.168.4.1.
// v3 adds MQTT over the home internet connection. The ESP32
// joins home WiFi from config.h, connects to the MQTT broker,
// publishes JSON measurements every second to
// healthmonitor/<DEVICE_ID>/data, publishes fall events
// immediately to healthmonitor/<DEVICE_ID>/fall, and uses a
// last will message on healthmonitor/<DEVICE_ID>/status.
// The access point dashboard stays available as a local fallback.
// Default broker is the HiveMQ public test broker for a demo.
// It has no privacy. Use a private cloud broker with TLS and
// credentials for real health data.
// v4 adds local alert outputs:
// - Green LED on GPIO 13 through 220 ohm, blinking at the
//   measured pulse rate while a finger is present.
// - Red LED on GPIO 32 through 220 ohm, flashing during a
//   fall alert.
// - Active buzzer driven directly by GPIO 33, beeping during
//   a fall alert to attract attention from someone nearby.
//   The same buzzer was previously used directly from
//   Raspberry Pi Pico GP18 and GND without additional
//   components, so direct 3.3 V GPIO drive is used here.
// All alert timing is non-blocking.
// v5 adds averaged HR and SpO2 display after resting readings
// on 2026-12-26 jumped between 65 and 136 bpm and SpO2
// between 83 and 99 percent. Raw algorithm values are also
// logged in CSV for analysis.
// Educational prototype only, not a medical device.

const int I2C_SDA = 26;
const int I2C_SCL = 25;
const uint8_t MPU_ADDR = 0x68;

MAX30105 particleSensor;
Adafruit_MLX90614 mlx = Adafruit_MLX90614();
Adafruit_SSD1306 display(128, 64, &Wire, -1);

bool maxOk = false;
bool mlxOk = false;
bool mpuOk = false;
bool oledOk = false;

// ---------- MAX30102 sliding window ----------
const int BUFFER_LENGTH = 100;   // 4 seconds at 25 samples/s
const int NEW_SAMPLES = 25;      // recalculate every 1 second
uint32_t irBuffer[BUFFER_LENGTH];
uint32_t redBuffer[BUFFER_LENGTH];
int samplesCollected = 0;
bool windowFull = false;
uint32_t latestIr = 0;
bool fingerPresent = false;

int32_t heartRate = 0;
int8_t validHeartRate = 0;
int32_t spo2 = 0;
int8_t validSpO2 = 0;

// Median history, last 9 valid results, then averaging
const int HISTORY = 9;
int hrHistory[HISTORY];
int hrCount = 0;
int spo2History[HISTORY];
int spo2Count = 0;
int displayHr = -1;
int displaySpo2 = -1;
int rawDisplayHr = -1;
int rawDisplaySpo2 = -1;
float averagedHr = -1;
float averagedSpo2 = -1;
int hrOutlierStreak = 0;
int spo2OutlierStreak = 0;

int medianOf(int *values, int count) {
  if (count == 0) return -1;
  int sorted[HISTORY];
  for (int i = 0; i < count; i++) sorted[i] = values[i];
  for (int i = 0; i < count - 1; i++) {
    for (int j = i + 1; j < count; j++) {
      if (sorted[j] < sorted[i]) {
        int tmp = sorted[i];
        sorted[i] = sorted[j];
        sorted[j] = tmp;
      }
    }
  }
  return sorted[count / 2];
}

void pushHistory(int *history, int &count, int value) {
  if (count < HISTORY) {
    history[count++] = value;
  } else {
    for (int i = 1; i < HISTORY; i++) history[i - 1] = history[i];
    history[HISTORY - 1] = value;
  }
}

void calculateHrSpo2() {
  maxim_heart_rate_and_oxygen_saturation(
      irBuffer, BUFFER_LENGTH, redBuffer,
      &spo2, &validSpO2, &heartRate, &validHeartRate);

  if (validHeartRate && heartRate > 40 && heartRate < 160) {
    pushHistory(hrHistory, hrCount, heartRate);
  }
  if (validSpO2 && spo2 > 70 && spo2 <= 100) {
    pushHistory(spo2History, spo2Count, spo2);
  }
  rawDisplayHr = medianOf(hrHistory, hrCount);
  rawDisplaySpo2 = medianOf(spo2History, spo2Count);

  // Averaged HR: reject a sudden jump over 25 bpm unless it
  // persists for 4 calculations, then move slowly toward it.
  if (rawDisplayHr > 0) {
    if (averagedHr < 0) {
      averagedHr = rawDisplayHr;
      hrOutlierStreak = 0;
    } else if (abs(rawDisplayHr - averagedHr) <= 25) {
      averagedHr += (rawDisplayHr - averagedHr) * 0.25;
      hrOutlierStreak = 0;
    } else if (++hrOutlierStreak >= 4) {
      averagedHr += (rawDisplayHr - averagedHr) * 0.25;
    }
    displayHr = (int)(averagedHr + 0.5);
  }

  // Averaged SpO2: reject a sudden change over 5 percent
  // unless it persists for 4 calculations.
  if (rawDisplaySpo2 > 0) {
    if (averagedSpo2 < 0) {
      averagedSpo2 = rawDisplaySpo2;
      spo2OutlierStreak = 0;
    } else if (abs(rawDisplaySpo2 - averagedSpo2) <= 5) {
      averagedSpo2 += (rawDisplaySpo2 - averagedSpo2) * 0.20;
      spo2OutlierStreak = 0;
    } else if (++spo2OutlierStreak >= 4) {
      averagedSpo2 += (rawDisplaySpo2 - averagedSpo2) * 0.20;
    }
    displaySpo2 = (int)(averagedSpo2 + 0.5);
  }
}

void shiftWindow() {
  // Drop the oldest NEW_SAMPLES samples, keep the newest 75
  for (int i = NEW_SAMPLES; i < BUFFER_LENGTH; i++) {
    irBuffer[i - NEW_SAMPLES] = irBuffer[i];
    redBuffer[i - NEW_SAMPLES] = redBuffer[i];
  }
}

void updateMax30102() {
  if (!maxOk) return;
  particleSensor.check();
  while (particleSensor.available()) {
    uint32_t ir = particleSensor.getFIFOIR();
    uint32_t red = particleSensor.getFIFORed();
    particleSensor.nextSample();
    latestIr = ir;

    if (ir < 50000) {
      // No finger: reset window and history
      fingerPresent = false;
      samplesCollected = 0;
      windowFull = false;
      hrCount = 0;
      spo2Count = 0;
      displayHr = -1;
      displaySpo2 = -1;
      rawDisplayHr = -1;
      rawDisplaySpo2 = -1;
      averagedHr = -1;
      averagedSpo2 = -1;
      hrOutlierStreak = 0;
      spo2OutlierStreak = 0;
      continue;
    }
    fingerPresent = true;

    if (!windowFull) {
      irBuffer[samplesCollected] = ir;
      redBuffer[samplesCollected] = red;
      samplesCollected++;
      if (samplesCollected >= BUFFER_LENGTH) {
        windowFull = true;
        samplesCollected = 0;
        calculateHrSpo2();
        shiftWindow();
      }
    } else {
      // Window was shifted after the last calculation, so the
      // tail positions are free for the next NEW_SAMPLES samples.
      irBuffer[BUFFER_LENGTH - NEW_SAMPLES + samplesCollected] = ir;
      redBuffer[BUFFER_LENGTH - NEW_SAMPLES + samplesCollected] = red;
      samplesCollected++;
      if (samplesCollected >= NEW_SAMPLES) {
        samplesCollected = 0;
        calculateHrSpo2();
        shiftWindow();
      }
    }
  }
}

// ---------- MPU6050 direct registers ----------
bool mpuWriteReg(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool mpuReadRegs(uint8_t reg, uint8_t *buffer, uint8_t length) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)MPU_ADDR, (int)length) != length) return false;
  for (uint8_t i = 0; i < length; i++) buffer[i] = Wire.read();
  return true;
}

bool mpuInit() {
  uint8_t whoAmI = 0;
  if (!mpuReadRegs(0x75, &whoAmI, 1)) return false;
  Serial.print("MPU6050 WHO_AM_I = 0x");
  Serial.println(whoAmI, HEX);
  if (!mpuWriteReg(0x6B, 0x00)) return false;  // wake up
  delay(100);
  mpuWriteReg(0x19, 9);      // 100 Hz sample rate
  mpuWriteReg(0x1A, 0x04);   // low pass filter about 21 Hz
  mpuWriteReg(0x1C, 0x10);   // accel range plus/minus 8 g
  mpuWriteReg(0x1B, 0x08);   // gyro range plus/minus 500 deg/s
  return true;
}

// Calibration offsets measured flat on the table, 2026-12-24:
// raw ax about 0.30, ay about 0.22, az about 9.65 m/s^2.
const float AX_OFFSET = -0.30;
const float AY_OFFSET = -0.22;
const float AZ_OFFSET = 0.16;

float accelX = 0, accelY = 0, accelZ = 0, accelG = 1.0;

bool mpuReadAccel() {
  uint8_t buf[6];
  if (!mpuReadRegs(0x3B, buf, 6)) return false;
  int16_t rawX = (int16_t)((buf[0] << 8) | buf[1]);
  int16_t rawY = (int16_t)((buf[2] << 8) | buf[3]);
  int16_t rawZ = (int16_t)((buf[4] << 8) | buf[5]);
  accelX = rawX / 4096.0 * 9.81 + AX_OFFSET;
  accelY = rawY / 4096.0 * 9.81 + AY_OFFSET;
  accelZ = rawZ / 4096.0 * 9.81 + AZ_OFFSET;
  accelG = sqrt(accelX * accelX + accelY * accelY + accelZ * accelZ) / 9.81;
  return true;
}

// ---------- Fall detection ----------
// Candidate: free fall below 0.4 g or impact above 2.5 g.
// Confirm: orientation changed by more than about 45 degrees
// compared with before the event, then stillness near 1 g
// for 2 seconds. Alert stays on the display for 10 seconds.
enum FallState { FALL_IDLE, FALL_CANDIDATE, FALL_ALERT };
FallState fallState = FALL_IDLE;
unsigned long fallCandidateTime = 0;
unsigned long fallAlertTime = 0;
float gravityBeforeX = 0, gravityBeforeY = 0, gravityBeforeZ = 1;
float stillSum = 0;
int stillCount = 0;
bool fallDetected = false;

void updateFallDetection(unsigned long now) {
  if (fallState == FALL_IDLE) {
    if (accelG < 0.4 || accelG > 2.5) {
      fallState = FALL_CANDIDATE;
      fallCandidateTime = now;
      stillSum = 0;
      stillCount = 0;
      Serial.print("FALL_CANDIDATE,");
      Serial.print(now);
      Serial.print(",");
      Serial.println(accelG, 3);
    } else if (accelG > 0.85 && accelG < 1.15) {
      // Track resting gravity direction while calm
      float mag = sqrt(accelX * accelX + accelY * accelY + accelZ * accelZ);
      if (mag > 0) {
        gravityBeforeX = accelX / mag;
        gravityBeforeY = accelY / mag;
        gravityBeforeZ = accelZ / mag;
      }
    }
  } else if (fallState == FALL_CANDIDATE) {
    unsigned long elapsed = now - fallCandidateTime;
    if (elapsed > 500 && accelG > 0.85 && accelG < 1.15) {
      stillSum += accelG;
      stillCount++;
    }
    if (elapsed >= 3000) {
      float mag = sqrt(accelX * accelX + accelY * accelY + accelZ * accelZ);
      float dot = 1.0;
      if (mag > 0) {
        dot = (accelX / mag) * gravityBeforeX +
              (accelY / mag) * gravityBeforeY +
              (accelZ / mag) * gravityBeforeZ;
      }
      bool orientationChanged = dot < 0.7;  // more than about 45 degrees
      bool wasStill = stillCount > 50;      // about 0.5 s of still samples
      if (orientationChanged && wasStill) {
        fallState = FALL_ALERT;
        fallAlertTime = now;
        fallDetected = true;
        Serial.print("FALL_DETECTED,");
        Serial.println(now);
      } else {
        fallState = FALL_IDLE;
        Serial.print("FALL_REJECTED,");
        Serial.print(now);
        Serial.print(",dot=");
        Serial.print(dot, 3);
        Serial.print(",still=");
        Serial.println(stillCount);
      }
    }
  } else if (fallState == FALL_ALERT) {
    if (now - fallAlertTime > 10000) {
      fallState = FALL_IDLE;
      fallDetected = false;
    }
  }
}

// ---------- Temperature ----------
float skinC = NAN;
float roomC = NAN;

// ---------- Display and logging ----------
void updateDisplay() {
  if (!oledOk) return;
  display.clearDisplay();
  display.setCursor(0, 0);
  if (fallDetected) {
    display.setTextSize(2);
    display.println("FALL!");
    display.setTextSize(1);
    display.println("Check person");
  } else {
    display.println("Health monitor");
    if (!fingerPresent) {
      display.println("Place finger");
    } else {
      display.print("HR: ");
      if (displayHr > 0) {
        display.print(displayHr);
        display.println(" bpm");
      } else {
        display.println("measuring");
      }
      display.print("SpO2: ");
      if (displaySpo2 > 0) {
        display.print(displaySpo2);
        display.println(" %");
      } else {
        display.println("measuring");
      }
    }
    display.print("Skin: ");
    if (fingerPresent) {
      display.print(skinC, 1);
      display.println(" C");
    } else {
      display.println("-- C");
    }
    display.print("Accel: ");
    display.print(accelG, 2);
    display.println(" g");
  }
  display.display();
}


// ---------- WiFi dashboard ----------
WebServer server(80);

const char DASHBOARD_HTML[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>Health Monitor</title>
<style>
body{font-family:Arial,sans-serif;background:#101418;color:#e8eef2;margin:0;padding:20px}
h1{font-size:22px}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(150px,1fr));gap:12px}
.card{background:#1b222a;border-radius:12px;padding:16px}
.label{color:#9fb3c8;font-size:13px;text-transform:uppercase}
.value{font-size:34px;font-weight:bold;margin-top:6px}
.unit{font-size:15px;color:#9fb3c8}
#fall{display:none;background:#b00020;color:white;padding:16px;border-radius:12px;font-size:24px;font-weight:bold;margin-bottom:12px}
small{color:#9fb3c8}
</style></head><body>
<h1>Wireless Health Monitor</h1>
<div id="fall">FALL DETECTED, check the person</div>
<div class="grid">
<div class="card"><div class="label">Heart rate</div><div class="value"><span id="hr">--</span> <span class="unit">bpm</span></div></div>
<div class="card"><div class="label">SpO2</div><div class="value"><span id="spo2">--</span> <span class="unit">%</span></div></div>
<div class="card"><div class="label">Skin temp</div><div class="value"><span id="skin">--</span> <span class="unit">C</span></div></div>
<div class="card"><div class="label">Room temp</div><div class="value"><span id="room">--</span> <span class="unit">C</span></div></div>
<div class="card"><div class="label">Acceleration</div><div class="value"><span id="accel">--</span> <span class="unit">g</span></div></div>
<div class="card"><div class="label">Finger</div><div class="value" id="finger">--</div></div>
</div>
<p><small>ESP32 access point dashboard, updates every second. Educational prototype, not a medical device.</small></p>
<script>
async function update(){
  try{
    const r=await fetch('/data');
    const d=await r.json();
    document.getElementById('hr').textContent=d.hr>0?d.hr:'--';
    document.getElementById('spo2').textContent=d.spo2>0?d.spo2:'--';
    document.getElementById('skin').textContent=d.finger?d.skin.toFixed(1):'--';
    document.getElementById('room').textContent=d.room.toFixed(1);
    document.getElementById('accel').textContent=d.accel_g.toFixed(2);
    document.getElementById('finger').textContent=d.finger?'Yes':'No';
    document.getElementById('fall').style.display=d.fall?'block':'none';
  }catch(e){}
}
setInterval(update,1000);update();
</script></body></html>
)rawliteral";

void startDashboard() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAP("HealthMonitor", AP_PASSWORD);
  Serial.print("WiFi access point: HealthMonitor, password set in config.h, open http://");
  Serial.println(WiFi.softAPIP());

  server.on("/", []() {
    server.send_P(200, "text/html", DASHBOARD_HTML);
  });
  server.on("/data", []() {
    String json = "{";
    json += "\"hr\":" + String(displayHr) + ",";
    json += "\"spo2\":" + String(displaySpo2) + ",";
    json += "\"skin\":" + String(skinC, 2) + ",";
    json += "\"room\":" + String(roomC, 2) + ",";
    json += "\"accel_g\":" + String(accelG, 3) + ",";
    json += "\"ax\":" + String(accelX, 2) + ",";
    json += "\"ay\":" + String(accelY, 2) + ",";
    json += "\"az\":" + String(accelZ, 2) + ",";
    json += "\"ir\":" + String(latestIr) + ",";
    json += "\"finger\":" + String(fingerPresent ? "true" : "false") + ",";
    json += "\"fall\":" + String(fallDetected ? "true" : "false");
    json += "}";
    server.send(200, "application/json", json);
  });
  server.begin();
}


// ---------- MQTT over home internet ----------
WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);
String topicData;
String topicFall;
String topicStatus;
unsigned long lastMqttAttempt = 0;
unsigned long lastMqttPublish = 0;
bool lastFallPublished = false;

String measurementJson() {
  String json = "{";
  json += "\"hr\":" + String(displayHr) + ",";
  json += "\"spo2\":" + String(displaySpo2) + ",";
  json += "\"skin\":" + String(skinC, 2) + ",";
  json += "\"room\":" + String(roomC, 2) + ",";
  json += "\"accel_g\":" + String(accelG, 3) + ",";
  json += "\"ax\":" + String(accelX, 2) + ",";
  json += "\"ay\":" + String(accelY, 2) + ",";
  json += "\"az\":" + String(accelZ, 2) + ",";
  json += "\"ir\":" + String(latestIr) + ",";
  json += "\"finger\":" + String(fingerPresent ? "true" : "false") + ",";
  json += "\"fall\":" + String(fallDetected ? "true" : "false") + ",";
  json += "\"uptime_ms\":" + String(millis());
  json += "}";
  return json;
}

void startHomeWifiAndMqtt() {
  topicData = String("healthmonitor/") + DEVICE_ID + "/data";
  topicFall = String("healthmonitor/") + DEVICE_ID + "/fall";
  topicStatus = String("healthmonitor/") + DEVICE_ID + "/status";

  WiFi.mode(WIFI_AP_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  Serial.print("Connecting to home WiFi ");
  Serial.print(WIFI_SSID);
  unsigned long start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 15000) {
    delay(250);
    Serial.print(".");
  }
  Serial.println();
  if (WiFi.status() == WL_CONNECTED) {
    Serial.print("Home WiFi connected, ESP32 IP: ");
    Serial.println(WiFi.localIP());
  } else {
    Serial.println("Home WiFi not connected yet, will keep trying. Access point dashboard still works.");
  }

  mqttClient.setServer(MQTT_HOST, MQTT_PORT);
  mqttClient.setBufferSize(512);
  Serial.print("MQTT broker: ");
  Serial.print(MQTT_HOST);
  Serial.print(":");
  Serial.println(MQTT_PORT);
  Serial.print("MQTT data topic: ");
  Serial.println(topicData);
}

void maintainMqtt(unsigned long now) {
  if (WiFi.status() != WL_CONNECTED) return;

  if (!mqttClient.connected()) {
    if (now - lastMqttAttempt < 5000) return;
    lastMqttAttempt = now;
    Serial.print("Connecting to MQTT broker... ");
    String clientId = String("healthmonitor-") + DEVICE_ID;
    bool ok;
    if (String(MQTT_USERNAME).length() > 0) {
      ok = mqttClient.connect(clientId.c_str(), MQTT_USERNAME, MQTT_PASSWORD,
                              topicStatus.c_str(), 1, true, "offline");
    } else {
      ok = mqttClient.connect(clientId.c_str(), topicStatus.c_str(), 1, true, "offline");
    }
    if (ok) {
      Serial.println("connected");
      mqttClient.publish(topicStatus.c_str(), "online", true);
    } else {
      Serial.print("failed, state=");
      Serial.println(mqttClient.state());
      return;
    }
  }

  mqttClient.loop();

  // Publish fall change immediately
  if (fallDetected != lastFallPublished) {
    lastFallPublished = fallDetected;
    String payload = fallDetected ? "FALL_DETECTED" : "fall_cleared";
    mqttClient.publish(topicFall.c_str(), payload.c_str(), true);
    Serial.print("MQTT fall event published: ");
    Serial.println(payload);
  }

  // Publish measurements every second
  if (now - lastMqttPublish >= 1000) {
    lastMqttPublish = now;
    mqttClient.publish(topicData.c_str(), measurementJson().c_str(), false);
  }
}


// ---------- Alert outputs: LEDs and buzzer ----------
const int PULSE_LED_PIN = 13;
const int FALL_LED_PIN = 32;
const int BUZZER_PIN = 33;

unsigned long lastPulseBlink = 0;
unsigned long pulseLedOnTime = 0;
bool pulseLedOn = false;

void setupAlertOutputs() {
  pinMode(PULSE_LED_PIN, OUTPUT);
  pinMode(FALL_LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(PULSE_LED_PIN, LOW);
  digitalWrite(FALL_LED_PIN, LOW);
  digitalWrite(BUZZER_PIN, LOW);
}

void updateAlertOutputs(unsigned long now) {
  // Green LED blinks once per heartbeat at the measured rate.
  if (fingerPresent && displayHr > 0) {
    unsigned long beatInterval = 60000UL / displayHr;
    if (!pulseLedOn && now - lastPulseBlink >= beatInterval) {
      lastPulseBlink = now;
      pulseLedOnTime = now;
      pulseLedOn = true;
      digitalWrite(PULSE_LED_PIN, HIGH);
    }
    if (pulseLedOn && now - pulseLedOnTime >= 120) {
      pulseLedOn = false;
      digitalWrite(PULSE_LED_PIN, LOW);
    }
  } else {
    pulseLedOn = false;
    digitalWrite(PULSE_LED_PIN, LOW);
    lastPulseBlink = now;
  }

  // Red LED flashes and buzzer beeps during the fall alert.
  if (fallDetected) {
    bool phase = (now / 250) % 2 == 0;  // 250 ms on, 250 ms off
    digitalWrite(FALL_LED_PIN, phase ? HIGH : LOW);
    digitalWrite(BUZZER_PIN, phase ? HIGH : LOW);
  } else {
    digitalWrite(FALL_LED_PIN, LOW);
    digitalWrite(BUZZER_PIN, LOW);
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);
  Wire.begin(I2C_SDA, I2C_SCL);
  Wire.setClock(100000);

  Serial.println();
  Serial.println("Health monitor v5 starting...");
  setupAlertOutputs();

  oledOk = display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  Serial.print("OLED: ");
  Serial.println(oledOk ? "OK" : "NOT FOUND");
  if (oledOk) {
    display.setTextSize(1);
    display.setTextColor(SSD1306_WHITE);
  }

  maxOk = particleSensor.begin(Wire, I2C_SPEED_STANDARD);
  Serial.print("MAX30102: ");
  Serial.println(maxOk ? "OK" : "NOT FOUND");
  if (maxOk) particleSensor.setup(20, 4, 2, 100, 411, 4096);

  mlxOk = mlx.begin(0x5A, &Wire);
  Serial.print("MLX90614: ");
  Serial.println(mlxOk ? "OK" : "NOT FOUND");

  mpuOk = mpuInit();
  Serial.print("MPU6050: ");
  Serial.println(mpuOk ? "OK" : "FAILED");

  startDashboard();
  startHomeWifiAndMqtt();

  Serial.println("time_ms,ir,hr_bpm,spo2_pct,skin_C,room_C,ax,ay,az,accel_g,fall,raw_hr_bpm,raw_spo2_pct");
}

unsigned long lastAccelRead = 0;
unsigned long lastTempRead = 0;
unsigned long lastDisplayUpdate = 0;
unsigned long lastLog = 0;

void loop() {
  unsigned long now = millis();

  updateMax30102();
  server.handleClient();
  maintainMqtt(now);
  updateAlertOutputs(now);

  if (mpuOk && now - lastAccelRead >= 10) {
    lastAccelRead = now;
    if (mpuReadAccel()) updateFallDetection(now);
  }

  if (mlxOk && now - lastTempRead >= 1000) {
    lastTempRead = now;
    skinC = mlx.readObjectTempC();
    roomC = mlx.readAmbientTempC();
  }

  if (now - lastDisplayUpdate >= 500) {
    lastDisplayUpdate = now;
    updateDisplay();
  }

  if (now - lastLog >= 1000) {
    lastLog = now;
    Serial.print(now);
    Serial.print(",");
    Serial.print(latestIr);
    Serial.print(",");
    Serial.print(displayHr);
    Serial.print(",");
    Serial.print(displaySpo2);
    Serial.print(",");
    Serial.print(skinC, 2);
    Serial.print(",");
    Serial.print(roomC, 2);
    Serial.print(",");
    Serial.print(accelX, 2);
    Serial.print(",");
    Serial.print(accelY, 2);
    Serial.print(",");
    Serial.print(accelZ, 2);
    Serial.print(",");
    Serial.print(accelG, 3);
    Serial.print(",");
    Serial.print(fallDetected ? 1 : 0);
    Serial.print(",");
    Serial.print(rawDisplayHr);
    Serial.print(",");
    Serial.println(rawDisplaySpo2);
  }
}
