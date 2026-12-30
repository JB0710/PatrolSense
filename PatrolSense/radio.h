// Listen-only Bluetooth LE and Wi-Fi reception. Nothing here transmits.
#pragma once
#include <stdint.h>
#include "detector.h"

struct Sighting { uint8_t mac[6]; ps::Match match; int8_t rssi; };

void radioBegin();
void radioLoop(uint32_t now);         // channel hopping and scan restarts
bool radioNext(Sighting& s);          // next matching sighting, if any
uint32_t radioPackets();              // everything heard, matching or not
