// PatrolSense: a listen-only police equipment alert for the CiferTech ESP32-DIV.
// It hears Bluetooth and Wi-Fi from body cameras, in-car video and Flock cameras. It never transmits.
#include <Arduino.h>
#include <TFT_eSPI.h>
#include "board.h"
#include "applog.h"
#include "detector.h"
#include "radio.h"
#include "alerts.h"
#include "input.h"
#include "settings.h"
#include "sdlog.h"
#include "battery.h"
#include "clock.h"
#include "ui.h"

#define PS_VERSION "1.7.7"

TFT_eSPI tft;
static ps::Detector detector;
static ps::Status status;
static bool muted, demo, logging, redraw = true;
static uint32_t demoStart;

enum class Screen : uint8_t { Main, List, Menu, Kansas };
static Screen screen = Screen::Main;
static int selected;
static ps::Track listed[kListRows];
static int listCount;

enum Item { I_REGION, I_SENS, I_CLOSE, I_ROUTER, I_FLOCK, I_VOLUME, I_BRIGHT, I_LIGHTS, I_CLEARBANNER, I_READOUTS, I_LOG, I_IGNORES, I_DEMO, I_KANSAS, I_COUNT };

static void setBacklight() {
  static const uint8_t duty[] = {12, 90, 255};
  ledcWrite(0, duty[settings.brightness]);
}

static void drawMenu(TFT_eSPI& g, bool full) {
  static const char* sens[] = {"Low", "Normal", "High"};
  static const char* range[] = {"Near", "Normal", "Far"};
  static const char* vol[] = {"Off", "Low", "High"};
  static const char* lights[] = {"Off", "Red/blue", "Amber/red"};
  static const char* bright[] = {"Night", "Medium", "Full"};
  Row r[I_COUNT] = {{"Region", ""}, {"Sensitivity", ""}, {"Close range", ""}, {"Router alerts", ""}, {"Flock cameras", ""}, {"Volume", ""},
                    {"Brightness", ""}, {"LED bar", ""}, {"Clear banner", ""}, {"Readouts", ""}, {"Log to SD card", ""}, {"Clear ignored", ""}, {"Demo", ""}, {"Kansas agencies", ">"}};
#define SET(i, s) strlcpy(r[i].value, s, sizeof r[i].value)
  SET(I_REGION, detector.cfg.region == ps::Region::Kansas ? "Kansas" : "All US");
  SET(I_SENS, sens[detector.cfg.sensitivity]);
  SET(I_CLOSE, range[detector.cfg.closeRange]);
  SET(I_ROUTER, detector.cfg.routerAlerts ? "On" : "Off");
  SET(I_FLOCK, detector.cfg.flockAlerts ? "On" : "Off");
  SET(I_VOLUME, PIN_BUZZER < 0 ? "no buzzer" : vol[settings.volume]);
  SET(I_BRIGHT, bright[settings.brightness]);
  SET(I_LIGHTS, PIXEL_COUNT == 0 ? "no LEDs" : lights[settings.lights]);
  SET(I_CLEARBANNER, settings.hideClear ? "Hidden" : "Shown");
  SET(I_READOUTS, settings.hideReadouts ? "Hidden" : "Shown");
  SET(I_LOG, !PS_HAS_SD ? "v2 only" : logging ? "On" : settings.logSd ? "no card" : "Off");
  snprintf(r[I_IGNORES].value, sizeof r[0].value, "%u", detector.ignoreCount);
  SET(I_DEMO, demo ? "On" : "Off");
#undef SET
  uiMenu(g, r, I_COUNT, selected, full);
}

static void go(Screen s) { screen = s; redraw = true; }

static void ignoreCurrent() {
  if (demo || (!status.hasBest && !status.hasCamera)) return;
  if (detector.ignore(status.hasBest ? status.best.mac : status.camera.mac)) settingsSave(detector);
}

static void activate(int item, uint32_t now) {
  switch (item) {
    case I_REGION: detector.cfg.region = detector.cfg.region == ps::Region::Kansas ? ps::Region::AllUS : ps::Region::Kansas; break;
    case I_SENS: detector.cfg.sensitivity = (detector.cfg.sensitivity + 1) % 3; break;
    case I_CLOSE: detector.cfg.closeRange = (detector.cfg.closeRange + 1) % 3; break;
    case I_ROUTER: detector.cfg.routerAlerts = !detector.cfg.routerAlerts; break;
    case I_FLOCK: detector.cfg.flockAlerts = !detector.cfg.flockAlerts; break;
    case I_VOLUME: settings.volume = (settings.volume + 1) % 3; alertsChirp(now); break;
    case I_BRIGHT: settings.brightness = (settings.brightness + 1) % 3; setBacklight(); break;
    case I_LIGHTS: settings.lights = (settings.lights + 1) % 3; break;
    case I_CLEARBANNER: settings.hideClear = !settings.hideClear; redraw = true; break;
    case I_READOUTS: settings.hideReadouts = !settings.hideReadouts; redraw = true; break;
    case I_LOG:
      settings.logSd = PS_HAS_SD && !logging;
      if (settings.logSd) logging = logBegin(); else { logStop(); logging = false; }
      break;
    case I_IGNORES: detector.clearIgnores(); break;
    case I_DEMO:
      demo = !demo;
      demoStart = now;
      detector.reset();
      if (demo) { go(Screen::Main); return; }
      break;
    case I_KANSAS: go(Screen::Kansas); return;
    default: go(Screen::Main); return;
  }
  settingsSave(detector);
  drawMenu(tft, false);
}

static void openTab(int tab) {
  static const Screen kTabs[] = {Screen::Main, Screen::List, Screen::Menu};
  selected = 0;
  go(kTabs[(tab + TAB_COUNT) % TAB_COUNT]);
}

static void ignoreListed(int i) {
  if (demo || i < 0 || i >= listCount) return;
  if (detector.ignore(listed[i].mac)) settingsSave(detector);
  redraw = true;
}

static void handleInput(uint32_t now) {
  Key k = inputKey(now);
  int x = 0, y = 0;
  bool tap = inputTap(now, x, y);
  if (k == Key::None && !tap) return;
  if (screen == Screen::Kansas) { go(Screen::Menu); return; }

  const int tab = screen == Screen::Main ? TAB_RADAR : screen == Screen::List ? TAB_LIST : TAB_SETUP;
  if (tap && uiTabAt(x, y) >= 0) { openTab(uiTabAt(x, y)); return; }
  if (k == Key::Left) { openTab(tab - 1); return; }
  if (k == Key::Right) { openTab(tab + 1); return; }

  if (screen == Screen::Main) {
    int b = tap ? uiFooterAt(x, y) : -1;
    if (k == Key::Select || b == 0) muted = !muted;
    else if (b == 1) ignoreCurrent();
  } else if (screen == Screen::List) {
    if (tap) ignoreListed(uiListRowAt(y));
    else if (k == Key::Select) { muted = !muted; redraw = true; }   // center = mute on the list too
    else {
      selected += k == Key::Down ? 1 : -1;
      selected = constrain(selected, 0, max(0, listCount - 1));
      redraw = true;
    }
  } else if (tap) {
    int row = uiMenuRowAt(y, I_COUNT);
    if (row >= 0) { selected = row; activate(row, now); }
  } else if (k == Key::Up) { selected = (selected + I_COUNT) % (I_COUNT + 1); drawMenu(tft, false); }
  else if (k == Key::Down) { selected = (selected + 1) % (I_COUNT + 1); drawMenu(tft, false); }
  else activate(selected, now);
}

// Plays a police car, then a Flock camera, through the real detection path.
static void runDemo(uint32_t now) {
  static uint32_t last;
  if (now - last < 300) return;
  last = now;
  uint32_t t = (now - demoStart) % 66000;
  if (t > 41000 && t < 51000) {
    static const uint8_t cam[6] = {0xB4, 0x1E, 0x52, 0xDE, 0x40, 0x02};
    detector.observe(cam, ps::matchMac(cam), (int)(-58 - 30 * fabsf((float)t - 46000) / 5000), now, ps::Band::Wifi);
  }
  if (t < 3000 || t > 27000) return;
  static const uint8_t mac[6] = {0x00, 0x25, 0xDF, 0xDE, 0x40, 0x01};
  float off = fabsf((float)t - 15000) / 12000;     // 0 when closest, 1 when far
  ps::Match m = ps::matchMac(mac);
  m.signal = t > 9000 && t < 21000;                // the light bar comes on partway
  detector.observe(mac, m, (int)(-48 - 44 * off), now, ps::Band::Ble);
}

#ifdef PS_EMULATOR
#include "emulator.h"
#endif

void setup() {
  logInit();
  logf_("\nPatrolSense %s, %s\n", PS_VERSION, PS_BOARD_NAME);
#ifdef BOARD_DIV_V2
  // Keep the shield's radios idle: chip selects high, transmit enables low.
  for (int p : {4, 48, 21, 5}) { pinMode(p, OUTPUT); digitalWrite(p, HIGH); }
  for (int p : {15, 47, 14}) { pinMode(p, OUTPUT); digitalWrite(p, LOW); }
#endif
  settingsLoad(detector);
#ifdef PS_EMULATOR
  emulatorRun();
#endif
  ledcSetup(0, 5000, 8);
  ledcAttachPin(PIN_BACKLIGHT, 0);
  setBacklight();
  tft.init();
  tft.setRotation(SCREEN_ROT);
  uiSplash(tft);
  uiScopeBegin();
  inputBegin();
  alertsBegin();
#ifdef PS_DIAG
  void sdDiag();
  sdDiag();
#endif
  if (settings.logSd) logging = logBegin();
  radioBegin();
  logf_("listening, free memory %u\n", ESP.getFreeHeap());
  delay(1500);
}

void loop() {
  uint32_t now = millis();
  bool sigFirst = false;
  static bool sigPrev = false;
  radioLoop(now);
  Sighting s;
  for (int i = 0; i < 48 && radioNext(s); i++)
    if (!demo) detector.observe(s.mac, s.match, s.rssi, now, s.band);
  if (demo) runDemo(now);
  handleInput(now);

  uint8_t phone;
  bool phoneSiren = radioPhone(phone, now) && (phone & 16);   // relay a siren the phone's mic heard

  static uint32_t frame;
  static ps::State last = ps::State::Clear;
  if (redraw || now - frame >= 100) {
    frame = now;
    status = detector.evaluate(now);
    { bool sn = status.hasBest && status.best.signal; sigFirst = sn && !sigPrev; sigPrev = sn; }
    if (sigFirst) { logFlush_(); delay(4); }   // settle the first Axon-Signal frame (prevents the USB-console crash)
    if (status.state != last) {
      static const char* names[] = {"clear", "detected", "close"};
      logf_("%lu %s %s %d dBm\n", (unsigned long)now, names[(int)status.state],
                    status.hasBest ? ps::trackName(status.best) : "-", status.hasBest ? (int)status.best.rssi : 0);
      last = status.state;
    }
    if (!status.hasBest && !status.hasCamera) muted = false;   // mute lasts for one encounter
    static bool camera;
    if (status.hasCamera != camera) {
      camera = status.hasCamera;
      logf_("%lu %s %s\n", (unsigned long)now, camera ? "camera" : "camera gone", camera ? ps::vendorName(status.camera.match.vendor) : "");
    }
    bool full = redraw;
    redraw = false;
    if (screen == Screen::Main) {
      static ps::Track all[ps::Detector::kTracks];
      static uint32_t heardAt, heardBefore;
      static int heard;
      if (now - heardAt >= 1000) {
        const uint32_t p = radioPackets();
        heard = heardAt ? (p - heardBefore) * 1000 / (now - heardAt) : 0;
        heardBefore = p;
        heardAt = now;
      }
      View v = {status, detector.cfg.region, muted, settings.volume == 0 || PIN_BUZZER < 0, demo, logging, settings.logSd && !logging, battery(), heard, detector.list(all, ps::Detector::kTracks, now),
                status.hasBest ? ps::adjustedConf(status.best.match, detector.cfg) : status.hasCamera ? status.camera.match.conf : (uint8_t)0, phoneSiren};
      uiMain(tft, v, full);
    } else if (screen == Screen::List) {
      static uint32_t listAt;
      if (full || now - listAt >= 1000) {
        listAt = now;
        listCount = detector.list(listed, kListRows, now);
        for (int i = 0; i < listCount; i++) listed[i].match.conf = ps::adjustedConf(listed[i].match, detector.cfg);
        if (selected >= listCount) selected = max(0, listCount - 1);
        uiList(tft, listed, listCount, selected, full);
      }
    } else if (full) {
      if (screen == Screen::Menu) drawMenu(tft, true); else uiKansas(tft);
    }
    if (!demo) logLoop(now, status);
    logging = logReady();
    // Look for a card again now and then, but only when nothing is happening,
    // because a failed attempt pauses the screen for a moment.
    static uint32_t cardAt;
    if (settings.logSd && !logging && !demo && screen == Screen::Main && !status.hasBest && !status.hasCamera && now - cardAt >= 20000) {
      cardAt = millis();
      logging = logBegin();
    }
  }
  batteryLoop(now, !status.hasBest && !status.hasCamera);

  static uint32_t scopeAt;
  if (screen == Screen::Main && now - scopeAt >= 66) {
    scopeAt = now;
    static Blips blips;
    blips.count = detector.blips(blips.at, ps::Detector::kTracks, now);
    uiScope(tft, blips, now);
  }
  alertsLoop(now, status, muted, phoneSiren);
  delay(2);
}
