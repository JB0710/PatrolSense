#include "applog.h"
#include "board.h"
#include <Arduino.h>
#include <stdarg.h>
#ifdef BOARD_DIV_V2
#include <HWCDC.h>
#endif

void logInit() {
  Serial.begin(115200);
#if defined(BOARD_DIV_V2) && !defined(PS_EMULATOR)
  USBSerial.setTxTimeoutMs(0);          // never wait when nobody is listening
  USBSerial.begin();
#ifdef PS_DIAG
  delay(2500);                          // time for a PC to reopen the port
  USBSerial.setDebugOutput(true);
#endif
#endif
}

void logf_(const char* fmt, ...) {
  char line[200];
  va_list args;
  va_start(args, fmt);
  vsnprintf(line, sizeof line, fmt, args);
  va_end(args);
  Serial.print(line);
#if defined(BOARD_DIV_V2) && !defined(PS_EMULATOR)
  USBSerial.print(line);
#endif
}

void logFlush_() {
  Serial.flush();
#if defined(BOARD_DIV_V2) && !defined(PS_EMULATOR)
  USBSerial.flush();
#endif
}
