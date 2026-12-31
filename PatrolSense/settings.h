#pragma once
#include "detector.h"
struct Settings {
  uint8_t volume = 2;       // 0 off, 1 low, 2 high
  uint8_t brightness = 2;   // 0 night, 1 medium, 2 full
  uint8_t lights = 1;       // 0 off, 1 red and blue, 2 amber and red
  bool logSd = false;
  bool hideClear = false;    // hide the green CLEAR banner on the radar screen
  bool hideReadouts = true;  // clean view by default: hide the corner readouts + match name/strength
};
extern Settings settings;
void settingsLoad(ps::Detector& d);
void settingsSave(const ps::Detector& d);
