#include <Arduino.h>
#include <SPI.h>
#include <RadioLib.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <esp_sleep.h>

constexpr int ONE_WIRE_BUS = 17;
constexpr int BATTERY_PIN = 34;
constexpr float BATTERY_FACTOR = 2.0f;  // 100k / 100k divider
constexpr uint64_t SLEEP_SECONDS = 60;
constexpr bool DEBUG_MODE = false;

constexpr int LORA_SCK = 18, LORA_MISO = 19, LORA_MOSI = 23;
constexpr int LORA_CS = 5, LORA_RST = 14, LORA_DIO0 = 26;
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature sensors(&oneWire);
Module loraModule(LORA_CS, LORA_DIO0, LORA_RST, RADIOLIB_NC);
SX1276 radio(&loraModule);

long readBatteryMv() {
  analogReadMilliVolts(BATTERY_PIN);
  delay(10);
  uint32_t sum = 0;
  for (int i = 0; i < 16; ++i) {
    sum += analogReadMilliVolts(BATTERY_PIN);
    delay(5);
  }
  float adcMv = sum / 16.0f;
  Serial.printf("ADC: %.3f V\n", adcMv / 1000.0f);
  return lroundf(adcMv * BATTERY_FACTOR);
}

void sendReading() {
  long batteryMv = readBatteryMv();
  sensors.requestTemperatures();
  float temp = sensors.getTempCByIndex(0);
  if (!isfinite(temp) || temp < -50 || temp > 80) {
    Serial.println("DS18B20 read failed");
    return;
  }
  char packet[40];
  snprintf(packet, sizeof(packet), "TEMP=%ld;BAT=%ld",
           lroundf(temp * 100.0f), batteryMv);
  Serial.printf("TX: %s\n", packet);
  String msg(packet);
  int state = radio.transmit(msg);
  Serial.printf("TX status: %d\n", state);
}

void setup() {
  Serial.begin(115200);
  Serial.printf("Reset: %d, wake: %d\n", (int)esp_reset_reason(),
                (int)esp_sleep_get_wakeup_cause());
  analogReadResolution(12);
  analogSetPinAttenuation(BATTERY_PIN, ADC_11db);
  sensors.begin();
  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_CS);
}

void loop() {
  // MHz, kHz, SF, coding rate denominator, sync word, dBm
  int state = radio.begin(868.0, 125.0, 7, 5, 0x12, 10);
  Serial.printf("LoRa begin: %d\n", state);
  if (state == RADIOLIB_ERR_NONE) {
    sendReading();
    if (radio.sleep() != RADIOLIB_ERR_NONE) Serial.println("Radio sleep failed");
  }
  Serial.flush();
  if (DEBUG_MODE) {
    delay(5000);
    return;
  }
  esp_sleep_enable_timer_wakeup(SLEEP_SECONDS * 1000000ULL);
  esp_deep_sleep_start();
}
