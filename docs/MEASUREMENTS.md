# Measurements and test results

## Heart rate and SpO2

Early integrated tests settled around 78 to 83 bpm with SpO2 stable at 99 percent. A longer resting recording showed important settling behaviour. In the averaged recording, early heart rate values were too high while the average moved away from wrong first windows. After about 1 to 1.5 minutes, SpO2 stayed mostly between 95 and 100 percent and heart rate commonly moved to about 80 to 93 bpm.

Reference pulse readings on the same evening were 86 to 90 bpm from a smartwatch and a CONTEC blood pressure monitor pulse reading. These agree well with the prototype after settling.

Practical conclusion: treat the first 60 to 90 seconds as settling time, not as a final measurement.

## Skin temperature distance test

Approximate MLX90614 object temperature by distance:

| Position | Reading |
|---|---:|
| Touching or almost touching | mean 27.6 °C, peak 27.85 °C |
| About 1 cm | 26.9 °C |
| About 2 cm | 24.7 °C |
| About 3 cm | 23.5 °C |
| Room objects | about 22.8 to 24.7 °C |

Conclusion: the sensor must be mounted very close to skin in a wearable enclosure, ideally touching through an opening or within about 1 cm.

## Fall detection

Safe cushion simulation only:

| Test | Result |
|---|---|
| Simulated falls | 3 of 3 detected |
| Candidate magnitudes | 0.353 g, 0.367 g, 0.282 g |
| MQTT fall event | Published each time |
| Normal walking, sitting, standing, turning | 0 false falls |
| Movement candidates rejected | 3 |

## Wireless interfaces

Local access point dashboard and MQTT dashboard were verified on phone and laptop. The final mobile dashboard showed normal state and fall alert state clearly, with live MQTT status, device online state, measurement cards, fall banner and 120 second heart rate history.

## Power consumption

USB tester reset and measured for 5 minutes 6 seconds while the complete prototype was running:

| Value | Result |
|---|---:|
| Voltage | 5.14 V |
| Current | 0.16 A |
| Instantaneous power | 0.842 W |
| Accumulated energy | 0.070 Wh |
| Accumulated charge | 13 mAh |
| Average power from energy | about 0.82 W |

This is good for a USB powered prototype with sensors, OLED, local access point, home WiFi and MQTT running together. It is still high for a small wearable battery device, which motivates the BLE gateway future work.
