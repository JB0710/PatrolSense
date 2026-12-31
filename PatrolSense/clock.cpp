#include "clock.h"
#include <Arduino.h>

static uint32_t base;      // local Unix seconds at the moment of the last sync
static uint32_t baseAt;    // millis() at that moment
static bool synced;

void clockSet(uint32_t localEpoch) {
  if (localEpoch < 1700000000UL) return;   // sanity: ignore obviously bogus values (before ~Nov 2023)
  base = localEpoch;
  baseAt = millis();
  synced = true;
}

uint32_t clockNow() {
  return synced ? base + (millis() - baseAt) / 1000 : 0;
}

bool clockSynced() { return synced; }
