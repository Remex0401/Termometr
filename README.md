# Termometr • ESP32 LoRa weather station

A solar-powered outdoor thermometer sends temperature and battery voltage over 868 MHz LoRa. An indoor ESP32-C3 shows both values alongside room temperature, humidity and sea-level pressure. The display works offline. Blynk is optional.

## Firmware

| Arduino sketch | Board | Hardware |
|---|---|---|
| [Nadajnik](Nadajnik/Nadajnik.ino) | ESP32 Dev Module | DS18B20, battery divider, RFM95W |
| [Termometr](Termometr/Termometr.ino) | ESP32C3 Dev Module (SuperMini) | AHT20, BMP280, 480 × 320 ST7796 TFT, RFM95W |

Install RadioLib on both builds. The transmitter also needs OneWire and DallasTemperature. The receiver needs TFT_eSPI, Adafruit AHTX0, Adafruit BMP280 Library, WiFiManager and Blynk, including their dependencies.

### Build environment

Arduino CLI 1.6.1 and Arduino-ESP32 2.0.14 on Linux.

| Scope | Library versions |
|---|---|
| Both | RadioLib 7.1.2 |
| Outdoor | OneWire 2.3.8, DallasTemperature 3.9.0 |
| Indoor | TFT_eSPI 2.5.43, WiFiManager 2.0.17, Blynk 1.3.2, BlynkNcpDriver 0.7.0 |
| Sensors | Adafruit AHTX0 2.0.6, BMP280 Library 3.0.0, BusIO 1.17.4, Unified Sensor 1.2.0 |

The previous 433 MHz firmware cannot communicate with these LoRa nodes. Upgrade both ends together.

## Wiring

GPIO numbers refer to the ESP32 pins. Both RFM95W modules use 3.3 V, ground and an 868 MHz antenna.

| Signal | Outdoor ESP32 | Indoor ESP32-C3 |
|---|---:|---:|
| SCK | 18 | 10 |
| MISO | 19 | 4 |
| MOSI | 23 | 1 |
| NSS / CS | 5 | 0 |
| RESET | 14 | 3 |
| DIO0 | 26 | 2 |

- **Outdoor** — DS18B20 data on GPIO17 with a 4.7 kΩ pull-up to 3.3 V. GPIO34 reads the midpoint of two 100 kΩ resistors across the single-cell battery supply, with 100 nF from the midpoint to ground. Verify half the battery voltage at the midpoint before connecting it.
- **Indoor** — AHT20 and BMP280 share SDA 20 and SCL 21. The receiver tries BMP280 addresses 0x77 and 0x76.
- **Display** — use the ST7796 driver. A [TFT_eSPI profile](config/User_Setup.h) is provided for a fresh installation. Back up the library’s User_Setup.h before replacing it and check that User_Setup_Select.h selects it. A working profile with these pins can stay in place. Set TFT_SCLK to 10, TFT_MOSI to 1, TFT_MISO to -1, TFT_CS to 7, TFT_DC to 8 and TFT_RST to 9. The radio shares clock and MOSI with the display. GPIO4 connects only to the radio's MISO.

## First run

1. Open each sketch separately in Arduino IDE. Enable USB CDC On Boot on the C3 for serial logs. Flash the receiver first, then the transmitter. Both use 115200 baud.
2. Check for `LoRa begin: 0` on both boards. The transmitter sends one packet and sleeps for 60 seconds. The receiver refreshes the screen every 3 seconds and marks outdoor readings stale after 150 seconds.
3. With the default placeholder, Wi-Fi stays off and the TFT shows `OFF`. For cloud access, follow the instructions below.

The receiver checks DIO0 every 200 ms. Failed radio initialization or receive restart triggers a retry after 15 seconds. After 180 seconds without a valid frame, the receiver reinitializes the radio if DIO0 is low. Neither a router nor an internet connection is required to receive measurements.

## Radio protocol

Both radios use point-to-point LoRa at 868.0 MHz, 125 kHz bandwidth, SF7, CR 4/5 and sync word `0x12`. Transmit power is 10 dBm.

`TEMP=-250;BAT=3615` represents −2.50 °C and 3.615 V. Both sketches accept outdoor temperatures from −50 to +80 °C. Older `TEMP=-250` packets still work. Missing or stale voltage appears as `--.--V`. Voltage is green from 3.60 V, yellow from 3.30 V and red below 3.30 V. These colors indicate voltage only.

## Optional Blynk integration

Leave `BLYNK_AUTH_TOKEN` set to `"REPLACE_WITH_YOUR_TOKEN"` for local use. To enable Blynk, enter your device token in `Termometr/Termometr.ino`, verify the template ID and name, then upload the sketch. Restore the placeholder before staging any changes.

Create a **Virtual Pin** datastream called **Battery voltage** on **V6** in the Termometr template. Select **Double**, range **0–5**, unit **V**, and three decimal places. Save and apply the template, then link a value widget or chart to V6.

If saved Wi-Fi credentials fail at boot, the receiver offers `Termometr_AP` once after 30 seconds. The random password appears in the serial monitor at 115200 baud. Join within 180 seconds and open http://192.168.4.1/ if needed. Restart the receiver to reopen setup when disconnected. Later outages trigger station reconnects without reopening the portal.

A separate FreeRTOS task handles Wi-Fi, NTP and Blynk TLS on port 443. The receiver waits for a valid clock before connecting. It uploads the latest snapshot about five seconds after connection and every five minutes thereafter. There is no offline backlog. Missing readings are skipped. Cloud widgets may retain their last reported values.

| Pin | Direction | Measurement or setting |
|---|---|---|
| V0 | Upload | Indoor humidity (%) |
| V1 | Upload | Corrected indoor temperature (°C) |
| V2 | Upload | Fresh outdoor temperature (°C) |
| V3 | Upload | Sea-level pressure (hPa) |
| V4 | Download | Elevation (−500 to 9000 m, default 355) |
| V5 | Download | Indoor offset (−10 to +10 °C, default 0) |
| V6 | Upload | Fresh battery voltage (V), when present |

V4 and V5 are synced on connection and saved locally. Check both values before connecting a new device.

## Enclosure

[Case](Thermometer_case.stl) · [Rear panel](Back_clossing_panel.stl)

![Original project illustration](https://github.com/user-attachments/assets/866dac20-b533-4d30-ba3f-3720d1d2d021)
<img width="1330" height="1260" alt="image" src="https://github.com/user-attachments/assets/f6f764ff-a7cf-4e46-a3f3-cb5df6358e8d" />


