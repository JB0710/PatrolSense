#pragma once
#include "detector.h"
bool logBegin();                       // false if there is no card or no slot
void logStop();
bool logReady();                       // false again if the card is pulled out
void logLoop(uint32_t now, const ps::Status& s);
