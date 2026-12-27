# Future work

## 1. Wearable enclosure, PCB and rechargeable battery

The present prototype uses a breadboard and separate modules, so it needs a large space. The first improvement is to pack every component into a wearable enclosure, design a PCB, and power the device from a rechargeable battery with proper charging and voltage regulation.

Fixed sensor position and firm body contact should improve heart rate, SpO2, skin temperature and fall detection quality.

## 2. Bluetooth Low Energy wearable with wall-mounted MQTT gateway

Continuous WiFi and MQTT used about 0.82 to 0.84 W in testing. That is acceptable for a USB powered prototype but too high for a small wearable device.

ESP32 was selected instead of ESP8266 partly because ESP32 supports both WiFi and Bluetooth Low Energy. In the planned architecture:

- The wearable sends summaries, status and fall alerts by BLE
- A wall-mounted mains powered unit receives BLE data
- The wall unit broadcasts live telemetry to the cloud through MQTT over WiFi

This moves energy expensive internet communication from the battery powered wearable to the gateway.

Research needed:

- BLE connection interval and sleep current
- Range through walls
- Reconnection behaviour
- Packet loss
- Alert latency
- Gateway placement
- Pairing and privacy
- Measured battery life in normal, alert and sleep states

## 3. Thesis research: early fall detection with edge ML

The broader research idea is to extend the project into a Master's thesis on early fall detection. A threshold accelerometer method detects free fall, impact, orientation change and stillness after the event begins. It cannot by itself understand instability before a fall.

The research question is whether edge ML or another suitable AI model can learn normal behaviour and detect changes that may appear before a fall or near-fall, such as unstable walking, increased sway, unusual sit-to-stand movement, corrective steps or changes in turning behaviour.

This is challenging because falls are rare and varied, real fall data are ethically sensitive, and false alarms must be controlled. Possible thesis framing:

- Pre-impact detection during a fall
- Near-fall or instability detection
- Longer-term fall-risk estimation from gait and activity changes

The work would need labelled datasets, safe simulation protocols, comparison with threshold methods, and evaluation on people and movements not used in training.
