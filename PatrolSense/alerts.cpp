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

void alertsLoop(uint32_t now, const ps::Status& s, bool muted) {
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

#if PIXEL_COUNT > 0
  static const uint8_t kMax[] = {24, 90, 220};           // night, medium, full
  static bool swapped;
  static uint32_t swapAt;
  static uint32_t shown[PIXEL_COUNT];
  uint32_t want[PIXEL_COUNT] = {0};
  const uint32_t top = kMax[settings.brightness];
  if (settings.lights && s.state != ps::State::Clear) {
    if (now - swapAt >= ps::ledInterval(s.level)) { swapAt = now; swapped = !swapped; }
    const uint8_t b = top * ps::ledPower(s.level) / 100;
    for (int i = 0; i < PIXEL_COUNT; i++) {
      const bool first = (i < PIXEL_COUNT / 2) != swapped;
      if (settings.lights == 1) want[i] = first ? pixels.Color(b, 0, 0) : pixels.Color(0, 0, b);
      else if (s.state == ps::State::Close) want[i] = swapped ? pixels.Color(b, 0, 0) : 0;
      else want[i] = pixels.Color(b, b * 2 / 5, 0);
    }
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
