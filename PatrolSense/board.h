// Pin map, taken from the ESP32-DIV schematics and stock firmware.
#pragma once
#if defined(BOARD_DIV_V1)
  #define PS_BOARD_NAME "ESP32-DIV v1"
  #define PIN_BACKLIGHT 32
  #define SCREEN_ROT 0
  #define PIN_BUZZER    -1      // no buzzer fitted
  #define BATTERY_CHIP 0
  #define PIN_PIXELS    -1      // no RGB LEDs fitted
  #define PIXEL_COUNT   0
  #define PIN_SDA 21
  #define PIN_SCL 22
  #define TOUCH_OWN_BUS 1
  #define TOUCH_CLK 25
  #define TOUCH_DOUT 35
  #define TOUCH_DIN 32
  #define TOUCH_ROT 0
  #define TX_MIN 300
  #define TX_MAX 3800
  #define TY_MIN 300
  #define TY_MAX 3800
  #define PS_HAS_SD 0           // SD shares the touch controller's SPI port on v1
  enum { KEY_UP = 6, KEY_DOWN = 3, KEY_LEFT = 4, KEY_RIGHT = 5, KEY_SELECT = 7 };
#else
  #ifndef BOARD_DIV_V2
  #define BOARD_DIV_V2 1
  #endif
  #define PS_BOARD_NAME "ESP32-DIV v2"
  #define PIN_BACKLIGHT 7
  #define SCREEN_ROT 2
  #define PIN_BUZZER    2       // shared with the battery divider
  #define BATTERY_CHIP 1        // charger sits on the button bus and may report its level
  #define PIN_PIXELS    1
  #define PIXEL_COUNT   4
  #define PIN_SDA 8
  #define PIN_SCL 9
  #define TOUCH_OWN_BUS 0       // touch shares the display's SPI pins
  #define TOUCH_ROT 0
  #define TX_MIN 280
  #define TX_MAX 3850
  #define TY_MIN 320
  #define TY_MAX 3750
  #define PS_HAS_SD 1
  #define SD_PIN_CS 10
  #define SD_PIN_MOSI 11
  #define SD_PIN_SCK 12
  #define SD_PIN_MISO 13
  enum { KEY_UP = 7, KEY_DOWN = 5, KEY_LEFT = 3, KEY_RIGHT = 4, KEY_SELECT = 6 };
#endif
