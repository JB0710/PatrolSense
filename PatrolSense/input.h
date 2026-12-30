#pragma once
#include <stdint.h>
enum class Key : uint8_t { None, Up, Down, Left, Right, Select };
void inputBegin();
Key inputKey(uint32_t now);                         // one event per press
bool inputTap(uint32_t now, int& x, int& y);        // one event per touch
