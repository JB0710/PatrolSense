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

// Logging must never block. When a serial port is open but nobody is reading it (e.g. the board is
// plugged into a PC with no terminal attached), its TX buffer fills and a plain print()/flush()
// stalls until the host drains it - which never happens - freezing the whole device. So we write
// only what each port can take right now and drop the rest; diagnostics are best-effort, not vital.
void logf_(const char* fmt, ...) {
  char line[200];
  va_list args;
  va_start(args, fmt);
  int n = vsnprintf(line, sizeof line, fmt, args);
  va_end(args);
  if (n <= 0) return;
  if (n > (int)sizeof line - 1) n = sizeof line - 1;
  if (Serial.availableForWrite() >= n) Serial.write((const uint8_t*)line, n);
#if defined(BOARD_DIV_V2) && !defined(PS_EMULATOR)
  if (USBSerial && USBSerial.availableForWrite() >= n) USBSerial.write((const uint8_t*)line, n);
#endif
}

void logFlush_() {
  // Intentionally empty: flush() waits for the host to drain the buffer, which hangs the device when
  // the port is open but unread. Writes drain on their own whenever a reader is actually present.
}
