// Battery level, from whichever source this board actually offers.
#pragma once
#include <stdint.h>
enum class BatterySource : uint8_t { None, Chip, Voltage };
struct Battery {
  BatterySource source = BatterySource::None;
  uint8_t percent = 0;
  bool charging = false;
  bool operator!=(const Battery& o) const { return source != o.source || percent != o.percent || charging != o.charging; }
};
// Conversions, kept separate so the PC tests can cover them.
bool batteryFromGauge(uint8_t reg, uint8_t& percent);        // IP5306 register 0x78
bool batteryFromMillivolts(uint32_t cell, uint8_t& percent); // false if not a plausible Li-ion cell
#ifdef ARDUINO
void batteryLoop(uint32_t now, bool quiet);                  // quiet: no alert in progress
const Battery& battery();
#endif
