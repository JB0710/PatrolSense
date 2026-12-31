// Buzzer and LED light bar.
#pragma once
#include "detector.h"
void alertsBegin();
void alertsLoop(uint32_t now, const ps::Status& s, bool muted, bool phoneSiren = false);
uint32_t alertsBatteryPinMillivolts(); // 0 if there is no pin or it is beeping
void alertsChirp(uint32_t now);       // short beep to preview the volume
