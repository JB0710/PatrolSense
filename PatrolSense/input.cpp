#include "input.h"
#include "board.h"
#include "applog.h"
#include <Arduino.h>
#include <Wire.h>
#include <SPI.h>
#include <TFT_eSPI.h>
#include <XPT2046_Touchscreen.h>

extern TFT_eSPI tft;
static uint8_t expander;                // I2C address of the PCF8574, 0 if missing
static XPT2046_Touchscreen touch(TOUCH_CS);
#if TOUCH_OWN_BUS
static SPIClass touchBus(VSPI);
#endif

void inputBegin() {
#ifndef PS_EMULATOR
  Wire.begin(PIN_SDA, PIN_SCL);
  Wire.setTimeOut(20);
  for (uint8_t a = 0x20; a <= 0x27 && !expander; a++) {
    Wire.beginTransmission(a);
    Wire.write(0xFF);                   // all pins as inputs with weak pull-ups
    if (Wire.endTransmission() == 0) expander = a;
  }
  logf_("buttons: %s\n", expander ? "found" : "NOT FOUND, touch only");
#if TOUCH_OWN_BUS
  touchBus.begin(TOUCH_CLK, TOUCH_DOUT, TOUCH_DIN, TOUCH_CS);
  touch.begin(touchBus);
#else
  touch.begin(tft.getSPIinstance());
#endif
  touch.setRotation(TOUCH_ROT);
#endif
}

Key inputKey(uint32_t now) {
  static uint8_t stable = 0xFF, last = 0xFF;
  static uint32_t changed, polled;
  if (!expander || now - polled < 10) return Key::None;
  polled = now;
  if (Wire.requestFrom(expander, (uint8_t)1) != 1) return Key::None;
  uint8_t v = Wire.read();
  if (v != last) { last = v; changed = now; return Key::None; }
  if (now - changed < 25 || v == stable) return Key::None;
  uint8_t pressed = stable & ~v;        // active low
  stable = v;
  if (pressed & (1 << KEY_UP)) return Key::Up;
  if (pressed & (1 << KEY_DOWN)) return Key::Down;
  if (pressed & (1 << KEY_LEFT)) return Key::Left;
  if (pressed & (1 << KEY_RIGHT)) return Key::Right;
  if (pressed & (1 << KEY_SELECT)) return Key::Select;
  return Key::None;
}

bool inputTap(uint32_t now, int& x, int& y) {
#ifdef PS_EMULATOR
  return false;
#else
  static bool down;
  static uint32_t polled, released;
  if (now - polled < 20) return false;
  polled = now;
  TS_Point p = touch.getPoint();
  if (p.z < 500) {
    if (down) { down = false; released = now; }
    return false;
  }
  if (down || now - released < 80) return false;
  down = true;
  x = constrain(map(p.x, TX_MIN, TX_MAX, 0, 239), 0, 239);
  y = constrain(map(p.y, TY_MAX, TY_MIN, 0, 319), 0, 319);
  return true;
#endif
}
