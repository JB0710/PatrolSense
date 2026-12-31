// A lightweight wall-clock. The board has no RTC or network, so it learns the time from the phone
// app over the companion link and then counts forward with millis(). It is lost on a power cycle
// and re-learned the next time the phone is in range. Time is kept as local Unix seconds (already
// offset for the phone's time zone), so clockNow() % 86400 is the local second-of-day.
#pragma once
#include <stdint.h>

void clockSet(uint32_t localEpoch);   // called when the phone broadcasts its time
uint32_t clockNow();                  // current local Unix seconds, or 0 if never synced
bool clockSynced();
