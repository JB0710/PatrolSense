// Listen-only Bluetooth LE and Wi-Fi reception. This board never transmits: it shares one 2.4 GHz
// radio between Wi-Fi promiscuous capture and a continuous BLE scan, and adding any BLE/Wi-Fi TX on
// top wedges the coexistence arbiter and freezes the device.
#pragma once
#include <stdint.h>
#include "detector.h"

struct Sighting { uint8_t mac[6]; ps::Match match; int8_t rssi; ps::Band band; };

void radioBegin();
void radioLoop(uint32_t now);         // channel hopping and scan restarts
bool radioNext(Sighting& s);          // next matching sighting, if any
uint32_t radioPackets();              // everything heard, matching or not

// Companion link, receive only. The phone app broadcasts its time and status; we never transmit.
// radioPhone fills the phone's last status byte (bit 4 = siren) if heard within a few seconds.
bool radioPhone(uint8_t& status, uint32_t now);
