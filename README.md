# Wireless Health Monitor

An ESP32 based wireless health monitor prototype for heart rate, blood oxygen saturation (SpO2), skin temperature, room temperature, acceleration and fall detection.

**Live dashboard:** https://sampathhm.github.io/wireless-health-monitor-dashboard/

<img src="images/architecture.png" width="760" alt="System architecture">

> Educational prototype only. This is not a medical device and must not be used for diagnosis or emergency decisions.

## What it does

- Measures heart rate and SpO2 with a MAX30102 optical sensor
- Measures skin surface and room temperature with an MLX90614 infrared sensor
- Measures acceleration with an MPU6050 and detects simulated falls
- Shows values on a local OLED display
- Blinks a green LED at the measured pulse rate
- Flashes a red LED and sounds an active buzzer during a fall alert
- Serves a local WiFi access point dashboard at `192.168.4.1`
- Publishes live telemetry by MQTT for remote viewing anywhere with internet
- Shows live cards, fall state and a 120 second heart rate history chart in the web dashboard

## Prototype

<img src="images/prototype-full.jpg" width="520" alt="Complete prototype">

<img src="images/prototype-working.jpg" width="520" alt="Working measurement">

## Mobile dashboard

Normal working state:

<p>
  <img src="images/mobile-normal.jpg" width="260" alt="Mobile dashboard normal state">
  <img src="images/mobile-normal-graph.jpg" width="260" alt="Mobile dashboard heart rate history">
</p>

Fall alert state:

<p>
  <img src="images/mobile-fall.jpg" width="260" alt="Mobile dashboard fall alert">
  <img src="images/mobile-fall-state.jpg" width="260" alt="Mobile dashboard fall state">
</p>

## Hardware

| Part | Purpose | Connection |
|---|---|---|
| ESP32-WROOM-32 | Main controller, WiFi, MQTT | I2C SDA GPIO 26, SCL GPIO 25 |
| MAX30102 | Heart rate and SpO2 | I2C address `0x57`, INT GPIO 14 |
| MLX90614 | Skin and room temperature | I2C address `0x5A` |
| MPU6050 | Acceleration and fall detection | I2C address `0x68`, INT GPIO 27, AD0 to GND |
| SSD1306 OLED | Local display | I2C address `0x3C` |
| Green LED | Pulse indicator | GPIO 13 through 220 ohm |
| Red LED | Fall indicator | GPIO 32 through 220 ohm |
| Active buzzer | Fall warning sound | GPIO 33 direct, GND |

All I2C modules share one bus at 100 kHz and are powered from 3V3 with common ground.

<img src="images/wiring-diagram.png" width="700" alt="Wiring diagram">

## Repository structure

```text
.
├── index.html                         # GitHub Pages MQTT dashboard
├── firmware/
│   ├── health-monitor-v5.ino          # Complete final ESP32 firmware
│   └── config.example.h               # Placeholder configuration example
├── docs/
│   ├── DEVELOPMENT.md                 # Development stages
│   ├── MEASUREMENTS.md                # Test results
│   └── FUTURE-WORK.md                 # Planned improvements
└── images/                            # Prototype, dashboard and test photos
```

## How to use

### 1. Prepare the firmware configuration

Copy `firmware/config.example.h` to `firmware/config.h` and fill in your own values:

```cpp
#define WIFI_SSID "your-home-wifi-name"
#define WIFI_PASSWORD "your-home-wifi-password"
#define AP_PASSWORD "choose-an-access-point-password"
#define MQTT_HOST "broker.hivemq.com"
#define MQTT_PORT 1883
#define MQTT_USERNAME ""
#define MQTT_PASSWORD ""
#define DEVICE_ID "healthmonitor1"
```

Never publish your real `config.h`.

### 2. Install Arduino libraries

Install these libraries in Arduino IDE:

- SparkFun MAX3010x Pulse and Proximity Sensor Library, which provides `MAX30105.h` and `spo2_algorithm.h`
- Adafruit MLX90614 Library
- Adafruit GFX Library
- Adafruit SSD1306
- PubSubClient

ESP32 board support must also be installed in Arduino IDE.

### 3. Upload the firmware

Open `firmware/health-monitor-v5.ino`, select your ESP32 board and serial port, then upload. Open Serial Monitor at 115200 baud to see startup messages and the CSV measurement log.

### 4. Open the local dashboard

Join the WiFi access point named `HealthMonitor` using the access point password from your `config.h`, then open:

```text
http://192.168.4.1
```

Your phone may warn that this WiFi network has no internet. That is expected in local access point mode.

### 5. Open the remote MQTT dashboard

The ESP32 also joins home WiFi and publishes MQTT messages:

```text
healthmonitor/<DEVICE_ID>/data
healthmonitor/<DEVICE_ID>/fall
healthmonitor/<DEVICE_ID>/status
```

The public dashboard subscribes through MQTT over WebSockets:

https://sampathhm.github.io/wireless-health-monitor-dashboard/

The default HiveMQ public test broker has no privacy protection. Use a private broker with TLS, username and password for real health data.

## Measurement notes

- Keep the finger still with light, steady pressure on the MAX30102.
- Treat the first 60 to 90 seconds as settling time for heart rate and SpO2.
- Skin temperature shows dashes when no finger is present, because the MLX90614 would otherwise measure room objects.
- Skin surface temperature is not core body temperature.
- Test fall detection only with safe simulation on a cushion. Do not fall with the prototype.

## Key results

- Settled heart rate commonly about 80 to 93 bpm in later resting recording, close to reference pulse readings of 86 to 90 bpm
- SpO2 mostly 95 to 100 percent after settling
- Skin temperature must be measured very close to skin, ideally touching or within about 1 cm
- Fall simulation: 3 of 3 detected, 0 false falls during walking, sitting, standing and turning
- Power: 5.14 V, 0.16 A, 0.842 W instantaneous, 0.070 Wh and 13 mAh in 5 minutes 6 seconds

Full measurement details are in [docs/MEASUREMENTS.md](docs/MEASUREMENTS.md).

<img src="images/power-testing.jpg" width="520" alt="Power measurement">

## Development story

The project started from an analog pulse sensor test, then moved to ESP32 digital sensing, integrated OLED display, local WiFi dashboard, MQTT remote dashboard, LED and buzzer alerts, and finally averaged heart rate and SpO2 display. See [docs/DEVELOPMENT.md](docs/DEVELOPMENT.md).

<img src="images/analog-setup.jpg" width="520" alt="Analog pulse sensor setup">

<img src="images/analog-plotter.png" width="620" alt="Analog pulse signal">

## Future work

1. Wearable enclosure, PCB and rechargeable battery
2. Bluetooth Low Energy wearable with a wall-mounted MQTT gateway
3. Thesis research on early fall detection with edge ML

See [docs/FUTURE-WORK.md](docs/FUTURE-WORK.md).

## Author

Sampath Herath Mudiyanselage  
Wireless Measurements Project, University of Oulu
