// Log lines, sent to the serial chip (left USB port) and, on the v2, to the
// ESP32-S3's own USB port (right) as well.
#pragma once
void logInit();
void logf_(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void logFlush_();
