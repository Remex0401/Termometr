/***********************************************************
   Konfiguracja Blynk IoT Cloud
************************************************************/
#define BLYNK_TEMPLATE_ID   "TMPL4CCpyI19S"
#define BLYNK_TEMPLATE_NAME "Termometr"
#define BLYNK_AUTH_TOKEN "REPLACE_WITH_YOUR_TOKEN"
#include <string.h>
#include "Packet.h"
#include <Arduino.h>
#define BLYNK_PRINT Serial
#include <WiFi.h>
#include <BlynkSimpleEsp32_SSL.h>
#include <Preferences.h>

/***********************************************************
   Biblioteki sensorów i wyświetlacza
************************************************************/
#include <Wire.h>
#include <Adafruit_BMP280.h>
#include <Adafruit_AHTX0.h>
#include <TFT_eSPI.h>

/***********************************************************
   LoRa – RadioLib
   TFT i LoRa na WSPÓLNEJ magistrali SPI (SCK=10, MOSI=1, MISO=4)
   Rozróżnienie przez CS: TFT_CS=7 (User_Setup.h), LORA_CS=0
************************************************************/
#include <SPI.h>
#include <RadioLib.h>

/***********************************************************
   WiFiManager
************************************************************/
#include <WiFiManager.h>
#include <time.h>
#include "Checks.h"

/***********************************************************
   Piny I2C
************************************************************/
#define SDA_PIN 20
#define SCL_PIN 21

/***********************************************************
   Piny LoRa – MUSZĄ być takie same jak TFT (wspólna magistrala SPI)
   SCK=10, MOSI=1 → rozgałęzione do TFT i LoRa
   MISO=4         → tylko LoRa (TFT nie używa MISO)
   CS=0           → tylko LoRa (TFT ma CS=7 w User_Setup.h)
************************************************************/
static const int LORA_SCK  = 10;
static const int LORA_MISO = 4;
static const int LORA_MOSI = 1;
static const int LORA_CS   = 0;
static const int LORA_RST  = 3;
static const int LORA_DIO0 = 2;

// Parametry RF (muszą być IDENTYCZNE z nadajnikiem)
static const float   LORA_FREQ_MHZ  = 868.0;
static const float   LORA_BW_KHZ    = 125.0;
static const int     LORA_SF        = 7;
static const int     LORA_CR        = 5;
static const uint8_t LORA_SYNCWORD  = 0x12;

/***********************************************************
   Obiekty
************************************************************/
Adafruit_BMP280 bmp;
Adafruit_AHTX0  aht;
TFT_eSPI        tft = TFT_eSPI();

BlynkTimer  timer;
Preferences prefs;
WiFiManager wifiManager;

// LoRa używa domyślnego SPI – tego samego co TFT
SX1276 radio = new Module(LORA_CS, LORA_DIO0, LORA_RST, RADIOLIB_NC);
bool loraReady = false;

/***********************************************************
   Zmienne globalne
************************************************************/
float g_tempAHT  = 0;
float g_humidity = 0;
float g_pressure = 0;
float g_tempDS   = 0;
float g_batteryVoltage = NAN;

bool  g_firstPacketReceived = false;
float g_temp_offset = 0;
float g_altitude    = 355.0;

unsigned long g_lastRFMillis = 0;


// Only loop() accesses SPI, sensors and Preferences. The network task owns Blynk.
struct Readings {
  float indoor, humidity, pressure, outdoor, battery;
  uint32_t received;
  bool valid;
};
QueueHandle_t readings, altitudeUpdates, offsetUpdates;
bool onlineMode = false;
uint32_t radioAttempt = 0;
uint32_t lastGoodRx = 0;

void drawWifiStatus() {
  int16_t wifiX = 380;
  int16_t wifiY = 120;

  tft.setTextSize(3);

  if (!onlineMode) {
    tft.setCursor(wifiX, wifiY);
    tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
    tft.print("OFF");
  } else if (WiFi.status() != WL_CONNECTED) {
    tft.setCursor(wifiX, wifiY);
    tft.setTextColor(TFT_RED, TFT_BLACK);
    tft.print("Brak");
    tft.setCursor(wifiX, wifiY + 24);
    tft.print("WiFi");
  } else {
    tft.setCursor(wifiX, wifiY);
    tft.fillRect(wifiX, wifiY + 24, 100, 24, TFT_BLACK);
    tft.setTextColor(TFT_GREEN, TFT_BLACK);
    tft.print("WiFi");
  }
}

/***********************************************************
   Blynk
************************************************************/
BLYNK_WRITE(V4) {
  float value;
  if (parseSetting(param.asStr(), -500, 9000, value))
    xQueueOverwrite(altitudeUpdates, &value);
}

BLYNK_WRITE(V5) {
  float value;
  if (parseSetting(param.asStr(), -10, 10, value))
    xQueueOverwrite(offsetUpdates, &value);
}

void applySetting(QueueHandle_t queue, float &current, const char *key) {
  float value;
  if (xQueueReceive(queue, &value, 0) != pdTRUE || value == current) return;
  current = value;
  if (prefs.begin("MojeUstawienia", false)) {
    prefs.putFloat(key, current);
    prefs.end();
  }
}

BLYNK_CONNECTED() {
  Serial.println("Blynk połączony – synchronizuję V4, V5");
  Blynk.syncVirtual(V4);
  Blynk.syncVirtual(V5);
}

/***********************************************************
   Re-init czujników
************************************************************/
bool ahtReady = false, bmpReady = false;

bool initBmp() {
  if (!bmp.begin(0x77) && !bmp.begin(0x76)) return false;
  bmp.setSampling(Adafruit_BMP280::MODE_NORMAL, Adafruit_BMP280::SAMPLING_X1,
                  Adafruit_BMP280::SAMPLING_X1, Adafruit_BMP280::FILTER_OFF,
                  Adafruit_BMP280::STANDBY_MS_1000);
  return true;
}

void readSensorsI2C() {
  if (!ahtReady) ahtReady = aht.begin();
  sensors_event_t humidity{}, temperature{};
  if (ahtReady && aht.getEvent(&humidity, &temperature) &&
      temperature.temperature >= -50 && temperature.temperature <= 80 &&
      humidity.relative_humidity >= 0 && humidity.relative_humidity <= 100) {
    g_tempAHT = temperature.temperature;
    g_humidity = humidity.relative_humidity;
  } else {
    ahtReady = false;
    g_tempAHT = g_humidity = NAN;
  }
  if (!bmpReady) bmpReady = initBmp();
  float p = bmpReady ? bmp.readPressure() / 100.0f : NAN;
  bmpReady = p >= 900 && p <= 1100;
  g_pressure = bmpReady ? bmp.seaLevelForAltitude(g_altitude, p) : NAN;
}

bool freshPacket() {
  return g_firstPacketReceived && isFresh(millis(), g_lastRFMillis);
}

void initRadio() {
  radioAttempt = millis();
  int st = radio.begin(LORA_FREQ_MHZ, LORA_BW_KHZ, LORA_SF, LORA_CR, LORA_SYNCWORD);
  Serial.printf("LoRa begin: %d\n", st);
  if (st == RADIOLIB_ERR_NONE) st = radio.startReceive();
  loraReady = st == RADIOLIB_ERR_NONE;
  if (loraReady) lastGoodRx = millis();
  else Serial.printf("LoRa RX error: %d\n", st);
}

void pollLoraOnce() {
  uint32_t now = millis();
  if (g_firstPacketReceived && !isFresh(now, g_lastRFMillis)) g_firstPacketReceived = false;
  if (!loraReady) {
    if (now - radioAttempt >= 15000UL) initRadio();
    return;
  }

  if (digitalRead(LORA_DIO0) == LOW) {
    if (now - lastGoodRx > 180000UL) initRadio();
    return;
  }


  String msg;
  int st = radio.readData(msg);

  if (st == RADIOLIB_ERR_NONE && msg.length() > 0) {
    Serial.print("LoRa odebrano: ");
    Serial.println(msg);
    Serial.print("RSSI: ");
    Serial.print(radio.getRSSI());
    Serial.print(" dBm, SNR: ");
    Serial.print(radio.getSNR());
    Serial.println(" dB");

    long temp, mv;
    if (parsePacket(msg.c_str(), temp, mv)) {
      g_tempDS = temp / 100.0f;
      g_batteryVoltage = mv ? mv / 1000.0f : NAN;
      g_firstPacketReceived = true;
      g_lastRFMillis = lastGoodRx = millis();
    }
  } else if (st != RADIOLIB_ERR_NONE) {
    Serial.print("LoRa readData błąd: ");
    Serial.println(st);
  }

  int rx = radio.startReceive();
  if (rx != RADIOLIB_ERR_NONE) {
    Serial.printf("LoRa restart failed: %d\n", rx);
    radioAttempt = millis();
    loraReady = false;
  }
}

/***********************************************************
   TFT – etykiety statyczne
************************************************************/
void drawStaticLabels() {
  tft.fillScreen(TFT_BLACK);
  tft.setTextSize(4);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);

  tft.setCursor(1, 10);
  tft.print("Dane wewnetrzne:");

  tft.setCursor(1, 110);
  tft.print("Barometr:");

  tft.setCursor(1, 210);
  tft.print("Temperatura zew:");
}

/***********************************************************
   TFT – dane dynamiczne
************************************************************/
void drawBatteryStatus() {
  const int x = 245;
  const int y = 120;
  tft.fillRect(x, y, 130, 24, TFT_BLACK);
  tft.setTextSize(3);
  tft.setCursor(x, y);

  if (isnan(g_batteryVoltage) || !freshPacket()) {
    tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
    tft.print("--.--V");
    return;
  }

  uint16_t color = g_batteryVoltage >= 3.6f ? TFT_GREEN :
                   g_batteryVoltage >= 3.3f ? TFT_YELLOW : TFT_RED;
  tft.setTextColor(color, TFT_BLACK);
  tft.printf("%.2fV", g_batteryVoltage);
}

void updateDynamicData() {
  int valueX   = 1;
  int yTemp    = 60;
  int yHum     = 60;
  int yPres    = 160;
  int yTempZew = 260;
  int h        = 40;

  tft.fillRect(valueX, yTemp,    220, h, TFT_BLACK);
  tft.fillRect(230,    yHum,     250, h, TFT_BLACK);
  tft.fillRect(valueX, yPres,    300, h, TFT_BLACK);
  tft.fillRect(valueX, yTempZew, 420, h, TFT_BLACK);

  tft.setTextSize(4);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);

  tft.setCursor(valueX, yTemp);
  if (ahtReady) tft.printf("%.2f C", g_tempAHT + g_temp_offset);
  else tft.print("--");

  tft.setCursor(230, yHum);
  if (ahtReady) tft.printf("%.1f %%", g_humidity);
  else tft.print("--");

  tft.setCursor(valueX, yPres);
  if (bmpReady) tft.printf("%.0f hPa", g_pressure);
  else tft.print("--");

  tft.setCursor(valueX, yTempZew);
  if (!freshPacket()) {
    tft.setTextColor(TFT_RED, TFT_BLACK);
    tft.print("Brak polaczenia");
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
  } else {
    tft.printf("%.2f C", g_tempDS);
  }

  drawBatteryStatus();
  drawWifiStatus();
}

void updateTFT() {
  if (onlineMode) {
    applySetting(altitudeUpdates, g_altitude, "altitude");
    applySetting(offsetUpdates, g_temp_offset, "temp_offset");
  }
  readSensorsI2C();
  updateDynamicData();
  if (onlineMode) {
    Readings data{g_tempAHT + g_temp_offset, g_humidity, g_pressure,
                  g_tempDS, g_batteryVoltage, g_lastRFMillis, freshPacket()};
    xQueueOverwrite(readings, &data);
  }
}

void sendDataBlynk() {
  Readings data;
  if (xQueuePeek(readings, &data, 0) != pdTRUE) return;
  if (isfinite(data.humidity)) Blynk.virtualWrite(V0, data.humidity);
  if (isfinite(data.indoor)) Blynk.virtualWrite(V1, data.indoor);
  if (isfinite(data.pressure)) Blynk.virtualWrite(V3, data.pressure);
  if (data.valid && isFresh(millis(), data.received)) {
    Blynk.virtualWrite(V2, data.outdoor);
    if (isfinite(data.battery)) Blynk.virtualWrite(V6, data.battery);
  }
}

// DNS, TLS and WiFiManager can wait without holding up the display or LoRa.
void networkTask(void *) {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin();
  wifiManager.setConfigPortalBlocking(false);
  wifiManager.setSaveConnectTimeout(10);
  wifiManager.setConfigPortalTimeout(180);
  Blynk.config(BLYNK_AUTH_TOKEN);
  uint32_t wifiAttempt = millis(), portalStart = 0;
  uint32_t cloudAttempt = 0, lastUpload = 0;
  bool portalOffered = false, hadWifi = false, firstUpload = true;
  char password[17];

  for (;;) {
    delay(25);
    uint32_t now = millis();
    if (wifiManager.getConfigPortalActive()) {
      if (now - portalStart >= 180000UL || WiFi.status() == WL_CONNECTED) {
        wifiManager.stopConfigPortal();
        wifiAttempt = now;
      } else {
        wifiManager.process();
        continue;
      }
    }
    if (WiFi.status() != WL_CONNECTED) {
      if (hadWifi) {
        hadWifi = false;
        Blynk.disconnect();
        wifiAttempt = now;
      }
      if (now - wifiAttempt >= 30000UL) {
        wifiAttempt = now;
        if (!portalOffered) {
          portalOffered = true;
          portalStart = now;
          snprintf(password, sizeof(password), "%08lx%08lx",
                   (unsigned long)esp_random(), (unsigned long)esp_random());
          Serial.printf("Termometr_AP (180s), password: %s\n", password);
          wifiManager.startConfigPortal("Termometr_AP", password);
        } else {
          WiFi.reconnect();
        }
      }
      continue;
    }
    if (!hadWifi) {
      hadWifi = true;
      portalOffered = true;
      configTime(0, 0, "pool.ntp.org", "time.google.com");
      cloudAttempt = now - 30000UL;
    }
    if (time(nullptr) < 1704067200) continue;
    if (!Blynk.connected()) {
      if (now - cloudAttempt < 30000UL) continue;
      bool ok = Blynk.connect(5000);
      cloudAttempt = millis();
      if (!ok) continue;
      firstUpload = true;
      lastUpload = millis();
    }
    Blynk.run();
    if (Blynk.connected() && millis() - lastUpload >= (firstUpload ? 5000UL : 300000UL)) {
      sendDataBlynk();
      firstUpload = false;
      lastUpload = millis();
    }
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);

  // ==== Preferences ====
  prefs.begin("MojeUstawienia", false);
  g_altitude    = prefs.getFloat("altitude",    355.0);
  g_temp_offset = prefs.getFloat("temp_offset", 0.0);
  prefs.end();
  if (!isfinite(g_altitude) || g_altitude < -500 || g_altitude > 9000) g_altitude = 355;
  if (!isfinite(g_temp_offset) || fabsf(g_temp_offset) > 10) g_temp_offset = 0;
  Serial.printf("Preferences: altitude=%.1f, offset=%.2f\n", g_altitude, g_temp_offset);

  // ==== I2C + czujniki ====
  Wire.setPins(SDA_PIN, SCL_PIN);
  Wire.begin();

  // Deselect both SPI devices before starting the bus.
  pinMode(TFT_CS, OUTPUT);
  digitalWrite(TFT_CS, HIGH);
  pinMode(LORA_CS, OUTPUT);
  digitalWrite(LORA_CS, HIGH);
  SPI.begin(LORA_SCK, LORA_MISO, LORA_MOSI, LORA_CS);

  // ==== LoRa ====
  Serial.println("Init LoRa...");

  pinMode(LORA_DIO0, INPUT);

  initRadio();

  // ==== TFT – inicjalizacja PO LoRa ====
  Serial.println("TFT init...");
  tft.init();
  tft.setRotation(1);
  drawStaticLabels();
  updateTFT();
  Serial.println("TFT OK");

  timer.setInterval(200L, pollLoraOnce);
  timer.setInterval(3000L, updateTFT);

  if (tokenConfigured(BLYNK_AUTH_TOKEN)) {
    readings = xQueueCreate(1, sizeof(Readings));
    altitudeUpdates = xQueueCreate(1, sizeof(float));
    offsetUpdates = xQueueCreate(1, sizeof(float));
    onlineMode = readings && altitudeUpdates && offsetUpdates &&
        xTaskCreate(networkTask, "network", 12288, nullptr, 1, nullptr) == pdPASS;
    if (!onlineMode) Serial.println("Network task unavailable, local mode");
  }
  Serial.println(onlineMode ? "Network enabled" : "Local mode");
}

void loop() {
  timer.run();
  delay(2);
}
