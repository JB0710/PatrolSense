#include "sdlog.h"
#include "board.h"
#include "applog.h"
#include <Arduino.h>
#if PS_HAS_SD
#include <SD.h>
#include <SPI.h>
#include <driver/gpio.h>
static SPIClass bus(FSPI);
static const char* kPath = "/patrolsense.csv";
static bool ready;

bool logBegin() {
  if (ready) return true;
  // Drive the clock gently. At the ESP32-S3's default strength the clock edges
  // ring on this board, the card counts extra ticks and about 1% of replies
  // arrive shifted by a bit, at any speed. Measured on a v2 with its shield on.
  static const struct { uint32_t hz; gpio_drive_cap_t drive; } kTries[] = {
    {4000000, GPIO_DRIVE_CAP_0}, {4000000, GPIO_DRIVE_CAP_1}, {1000000, GPIO_DRIVE_CAP_0}};
  uint32_t hz = 0;
  for (const auto& t : kTries) {
    bus.begin(SD_PIN_SCK, SD_PIN_MISO, SD_PIN_MOSI, SD_PIN_CS);
    gpio_set_drive_capability((gpio_num_t)SD_PIN_SCK, t.drive);
    gpio_set_drive_capability((gpio_num_t)SD_PIN_MOSI, t.drive);
    if (SD.begin(SD_PIN_CS, bus, t.hz)) { hz = t.hz; break; }
    SD.end();
    bus.end();
    delay(20);
  }
  if (!hz) { logf_("SD: no card, or it could not be read\n"); return false; }
  bool fresh = !SD.exists(kPath);
  File f = SD.open(kPath, FILE_APPEND);
  if (!f) { logf_("SD: card found, but the log file could not be opened\n"); SD.end(); bus.end(); return false; }
  if (fresh) f.println("uptime_ms,state,vendor,mac,rssi_dbm,confidence,hits");
  f.close();
#ifndef PS_DIAG
  logf_("SD: logging, %lu MHz\n", (unsigned long)(hz / 1000000));
#endif
  return ready = true;
}

void logStop() { if (ready) { SD.end(); bus.end(); ready = false; } }

bool logReady() { return ready; }

#ifdef PS_DIAG
// Diagnostic build only: repeated card starts, then a long read. Reads only.
void sdDiag() {
  int ok = 0;
  uint32_t slowest = 0;
  for (int i = 0; i < 100; i++) {
    uint32_t t0 = millis();
    if (logBegin()) ok++;
    slowest = max(slowest, (uint32_t)(millis() - t0));
    if (i < 99) logStop();
  }
  logf_("DIAG card starts: %d of 100, slowest %lu ms\n", ok, (unsigned long)slowest);
  File f = SD.open("/kernel8.img");
  if (f) {
    static uint8_t buf[4096];
    uint32_t t0 = millis(), n = 0, sum = 0;
    int got;
    while ((got = f.read(buf, sizeof buf)) > 0) { n += got; for (int i = 0; i < got; i++) sum += buf[i]; }
    logf_("DIAG read %lu of %lu bytes, sum %lu, %lu ms\n", (unsigned long)n, (unsigned long)f.size(), (unsigned long)sum, (unsigned long)(millis() - t0));
    f.close();
  }
  logf_("DIAG end\n");
}
#endif

void logLoop(uint32_t now, const ps::Status& s) {
  static int last;
  static uint32_t at;
  if (!ready) return;
  const int code = s.state != ps::State::Clear ? (int)s.state + (s.best.signal ? 4 : 0) : s.hasCamera ? 3 : 0;
  if (code == last && (code == 0 || now - at < 5000)) return;
  last = code;
  at = now;
  static const char* kNames[] = {"clear", "detected", "close", "camera"};
  File f = SD.open(kPath, FILE_APPEND);
  if (!f) { logf_("SD: write failed, card removed?\n"); logStop(); return; }
  if (code) {
    const ps::Track& t = code == 3 ? s.camera : s.best;
    const uint8_t* m = t.mac;
    f.printf("%lu,%s,%s,%02X:%02X:%02X:%02X:%02X:%02X,%d,%u,%u\n", (unsigned long)now, kNames[code & 3],
             ps::trackName(t), m[0], m[1], m[2], m[3], m[4], m[5],
             (int)t.rssi, t.match.conf, t.hits);
  } else {
    f.printf("%lu,clear,,,,,\n", (unsigned long)now);
  }
  f.close();
}
#else
bool logBegin() { return false; }
void logStop() {}
bool logReady() { return false; }
void logLoop(uint32_t, const ps::Status&) {}
#endif
