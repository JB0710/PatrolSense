#include "battery.h"
#include "alerts.h"
#include "board.h"
#include "applog.h"
#include <Arduino.h>
#include <Wire.h>

static Battery state;
const Battery& battery() { return state; }

// Read only: nothing is ever written to the charger's settings.
__attribute__((unused)) static bool chipRead(uint8_t reg, uint8_t& value) {
  static const uint8_t kChip = 0x75;    // IP5306, versions with I2C only
  Wire.beginTransmission(kChip);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0 || Wire.requestFrom(kChip, (uint8_t)1) != 1) return false;
  value = Wire.read();
  return true;
}

void batteryLoop(uint32_t now, bool quiet) {
#ifndef PS_EMULATOR
  static uint32_t at;
  static bool first = true;
  if (!first && now - at < 5000) return;
  if (!quiet && state.source != BatterySource::Chip) return;   // the voltage route borrows the buzzer pin
  at = now;
  Battery next;
  uint8_t gauge, charge;
  if (BATTERY_CHIP && chipRead(0x78, gauge) && chipRead(0x70, charge) && batteryFromGauge(gauge, next.percent)) {
    next.source = BatterySource::Chip;
    next.charging = charge & 0x08;
  } else {
    static uint8_t misses;              // give up after a few tries so the buzzer pin is left alone
    static float smooth;
    if (misses < 3) {
      uint32_t pin = alertsBatteryPinMillivolts();
      if (first) logf_("battery pin: %lu mV\n", (unsigned long)pin);
      if (batteryFromMillivolts(pin * 2, next.percent)) {
        smooth = smooth ? smooth + 0.2f * (pin * 2 - smooth) : pin * 2;
        batteryFromMillivolts(smooth, next.percent);
        next.source = BatterySource::Voltage;
        misses = 0;
      } else {
        misses++;
      }
    }
  }
  if (first || next.source != state.source) {
    static const char* names[] = {"not readable on this board", "charger chip", "voltage"};
    logf_("battery source: %s\n", names[(int)next.source]);
  }
  first = false;
  state = next;
#endif
}
