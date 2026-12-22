#pragma once
// TFT_eSPI profile for the ST7796 on the indoor ESP32-C3
#define ST7796_DRIVER
#define TFT_MISO -1
#define TFT_MOSI 1
#define TFT_SCLK 10
#define TFT_CS 7
#define TFT_DC 8
#define TFT_RST 9
#define LOAD_GLCD
#define SPI_FREQUENCY 27000000
#define SUPPORT_TRANSACTIONS
