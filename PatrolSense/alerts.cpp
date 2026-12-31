#include "alerts.h"
#include "board.h"
#include "settings.h"
#include <Arduino.h>
#if PIXEL_COUNT > 0
#include <Adafruit_NeoPixel.h>
static Adafruit_NeoPixel pixels(PIXEL_COUNT, PIN_PIXELS, NEO_GRB + NEO_KHZ800);
#endif

static const int kBuzzCh = 4;
static uint32_t beepEnd, lastBeep;
static bool beeping;
static uint32_t nextHz;                // second note of the camera chime

static void tone(uint32_t now, uint32_t hz, uint32_t ms) {
  if (PIN_BUZZER < 0 || settings.volume == 0) return;
  ledcSetup(kBuzzCh, hz, 8);
  ledcWrite(kBuzzCh, settings.volume == 1 ? 10 : 128);
  beeping = true;
  beepEnd = now + ms;
}

void alertsBegin() {
  if (PIN_BUZZER >= 0) {
    ledcSetup(kBuzzCh, 2700, 8);
    ledcAttachPin(PIN_BUZZER, kBuzzCh);
    ledcWrite(kBuzzCh, 0);
  }
#if PIXEL_COUNT > 0
  pixels.begin();
  pixels.clear();
  pixels.show();
#endif
}

uint32_t alertsBatteryPinMillivolts() {
#ifdef BOARD_DIV_V2
  if (beeping) return 0;
  ledcDetachPin(PIN_BUZZER);
  pinMode(PIN_BUZZER, INPUT);
  delay(3);                            // let the divider settle
  uint32_t sum = 0;
  for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(PIN_BUZZER);
  ledcAttachPin(PIN_BUZZER, kBuzzCh);
  ledcWrite(kBuzzCh, 0);
  return sum / 8;
#else
  return 0;
#endif
}

void alertsChirp(uint32_t now) { tone(now, 2700, 60); }

void alertsLoop(uint32_t now, const ps::Status& s, bool muted, bool phoneSiren) {
  if (beeping && (int32_t)(now - beepEnd) >= 0) {
    ledcWrite(kBuzzCh, 0);
    beeping = false;
    if (nextHz) { tone(now, nextHz, 90); nextHz = 0; }
  }
  // Cameras chime once per encounter and stay quiet while a police alert is active.
  static bool hadCamera;
  if (s.hasCamera && !hadCamera && s.state == ps::State::Clear && !muted) {
    tone(now, 1800, 90);
    nextHz = beeping ? 2400 : 0;
  }
  hadCamera = s.hasCamera;
  uint32_t gap = ps::beepInterval(s.state, s.level);
  if (gap && !muted && now - lastBeep >= gap) {
    lastBeep = now;
    bool close = s.state == ps::State::Close;
    tone(now, close ? 3100 : 2700, close ? 80 : 60);
  }
  // Companion: relay a siren the phone's microphone heard (this board has no mic of its own).
  static uint32_t sirenAt;
  if (phoneSiren && !muted && now - sirenAt >= 350) { sirenAt = now; tone(now, 3100, 90); }

#if PIXEL_COUNT > 0
  static const uint8_t kMax[] = {12, 45, 110};           // night, medium, full - halved for a softer bar
  static uint8_t pos;
  static uint32_t stepAt;
  static uint32_t shown[PIXEL_COUNT];
  uint32_t want[PIXEL_COUNT] = {0};
  const uint32_t top = kMax[settings.brightness];
  if (settings.lights && (s.state != ps::State::Clear || phoneSiren)) {
    // A single dot chases along the bar. One LED lit at a time, capped at ~18 Hz, is far
    // gentler on the shared radio than strobing all four - which is what wedged the device.
    uint32_t step = (s.state == ps::State::Close || phoneSiren) ? 45 : 70;   // fast flat chase; snappier when close/siren
    if (now - stepAt >= step) { stepAt = now; pos = (pos + 1) % PIXEL_COUNT; }
    const uint8_t lvl = (phoneSiren && s.state == ps::State::Clear) ? 80 : s.level;   // a relayed siren has no RSSI of its own
    const uint8_t b = top * ps::ledPower(lvl) / 100;
    if (settings.lights == 1) want[pos] = (pos & 1) ? pixels.Color(0, 0, b) : pixels.Color(b, 0, 0);   // red/blue chase
    else want[pos] = pixels.Color(b, b * 2 / 5, 0);      // amber chase
  } else if (settings.lights && s.hasCamera) {           // steady white
    const uint8_t b = top * ps::ledPower(s.cameraLevel) / 300;
    for (uint32_t& p : want) p = pixels.Color(b, b, b);
  }
  if (memcmp(want, shown, sizeof want)) {                // only touch the LEDs on a change
    memcpy(shown, want, sizeof want);
    for (int i = 0; i < PIXEL_COUNT; i++) pixels.setPixelColor(i, want[i]);
    pixels.show();
  }
#endif
}
