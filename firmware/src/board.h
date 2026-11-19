// Pin maps, from the official firmware's board table
// (usetrmnl/trmnl-firmware src/board_config.cpp: "og" and "og_gen2").
#pragma once

#if defined(BOARD_TRMNL_GEN2)
// TRMNL OG gen 2: ESP32-C5, 8 MB flash + PSRAM
#define PIN_EPD_SCK   6
#define PIN_EPD_MOSI  1
#define PIN_EPD_CS    4
#define PIN_EPD_RST   2
#define PIN_EPD_DC    5
#define PIN_EPD_BUSY  0
#define PIN_BUTTON    3   // active low
#define PIN_USB_PG    25  // BQ25616 charger "power good": LOW = USB power present
#define PIN_CHG_STAT  24  // BQ25616 STAT: LOW = charging
#define PIN_I2C_SDA   23  // BQ27427 fuel gauge
#define PIN_I2C_SCL   10
#define FUEL_GAUGE_ADDR 0x55
#define HAS_USB_DETECT 1
#define MAX_RAW_SPOTS 200

#else
// TRMNL OG (original): ESP32-C3, 4 MB flash, no PSRAM
#define BOARD_TRMNL_OG 1
#define PIN_EPD_SCK   7
#define PIN_EPD_MOSI  8
#define PIN_EPD_CS    6
#define PIN_EPD_RST   10
#define PIN_EPD_DC    5
#define PIN_EPD_BUSY  4
#define PIN_BUTTON    2   // active low
#define PIN_BATTERY   3   // ADC, battery voltage through a 1:2 divider
#define HAS_USB_DETECT 0
#define MAX_RAW_SPOTS 150
#endif

#define HOSTNAME      "sota-trmnl"
#define AP_SSID       "SOTA-TRMNL"
#define FW_VERSION    "1.6.1"
