# Development stages

## Stage 0: Analog pulse sensor base test

The project started with an analog heart rate sensor module. The pulse waveform was viewed in Serial Plotter and an LED was lit for each heart pulse. This confirmed the basic optical pulse sensing idea before moving to digital sensors.

## Stage 1: ESP32 and MAX30102

The first digital sketch used MAX30102 heart rate and SpO2 measurement. The contact signal was strong, but calculated values were unstable, with heart rate jumping widely. This showed that signal processing and settling behaviour would be important.

## Stage 2: Shared I2C sensor bus

MAX30102, MLX90614, MPU6050 and SSD1306 OLED were connected on one I2C bus, SDA GPIO 26 and SCL GPIO 25 at 100 kHz. The 100 kHz speed was chosen because MLX90614 needs a slower bus than fast I2C devices.

## Stage 3: Integrated firmware

The integrated firmware became non-blocking:

- Accelerometer sampled every 10 ms
- MAX30102 samples collected from FIFO as they arrive
- Heart rate and SpO2 calculated every second from a sliding 100 sample window
- Temperature read once per second
- OLED updated twice per second
- CSV log printed once per second

## Stage 4: Fall detection

Fall detection uses three signs together:

1. Candidate event: acceleration below 0.4 g or impact above 2.5 g
2. Orientation change after about 3 seconds
3. Stillness after the event

This confirmation stage reduces false alarms from normal handling.

## Stage 5: Local WiFi dashboard

The ESP32 creates a WiFi access point named `HealthMonitor` and serves a dashboard at `192.168.4.1`. This works near the device without home WiFi or internet.

## Stage 6: MQTT remote dashboard

The ESP32 joins home WiFi and publishes JSON telemetry every second by MQTT. Fall events are published immediately. A retained status topic with last will shows whether the device is online. The GitHub Pages dashboard subscribes through MQTT over WebSockets.

## Stage 7: Local alert outputs

A green LED blinks at the measured pulse rate. A red LED flashes and an active buzzer beeps during a fall alert. Skin temperature display was corrected to show dashes when no finger is present.

## Stage 8: Averaged heart rate and SpO2

Resting tests showed early displayed values could jump because the first algorithm windows were wrong. Firmware v5 therefore uses median history, outlier rejection and exponential averaging. Raw values remain in the CSV log for analysis. The first 60 to 90 seconds should be treated as settling time.
