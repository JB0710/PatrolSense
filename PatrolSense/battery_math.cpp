#include "battery.h"

bool batteryFromGauge(uint8_t reg, uint8_t& percent) {
  switch (reg & 0xF0) {                 // the chip's four-LED gauge, active low
    case 0x00: percent = 100; return true;
    case 0x80: percent = 75; return true;
    case 0xC0: percent = 50; return true;
    case 0xE0: percent = 25; return true;
    case 0xF0: percent = 0; return true;
    default: return false;
  }
}

bool batteryFromMillivolts(uint32_t mv, uint8_t& percent) {
  if (mv < 2800 || mv > 4400) return false;
  // Typical Li-ion curve under light load; a straight line reads far too high.
  static const uint16_t kMv[] = {3300, 3500, 3600, 3680, 3740, 3790, 3850, 3930, 4020, 4100, 4180};
  if (mv <= kMv[0]) { percent = 0; return true; }
  for (int i = 1; i < 11; i++)
    if (mv < kMv[i]) { percent = (i - 1) * 10 + 10 * (mv - kMv[i - 1]) / (kMv[i] - kMv[i - 1]); return true; }
  percent = 100;
  return true;
}
