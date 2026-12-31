#include "ui.h"
#include "board.h"
#include <Arduino.h>
#include <TFT_eSPI.h>
#include "icons.h"
#include "settings.h"

#define RGB(r, g, b) (uint16_t)(((r) & 0xF8) << 8 | ((g) & 0xFC) << 3 | (b) >> 3)
static const uint16_t kBg = RGB(6, 16, 34), kPanel = RGB(20, 40, 68), kLine = RGB(40, 84, 120), kCyan = RGB(90, 210, 235), kText = RGB(240, 242, 245),
                      kDim = RGB(140, 166, 190), kGreen = RGB(24, 150, 80), kAmber = RGB(255, 170, 0),
                      kRed = RGB(220, 24, 32), kViolet = RGB(120, 60, 200), kOff = RGB(24, 46, 74);
static const int kRowTop = 44, kRowH = 21;
static const int kScreenH = 320;                      // panel height in portrait (SCREEN_ROT 0/2)
static const int kVisibleRows = (kScreenH - kRowTop) / kRowH;  // menu rows that fit on screen
static int menuTop = 0;                                // index of the first visible menu row (scroll offset)

static void text(TFT_eSPI& g, const char* s, int x, int y, uint8_t datum, uint16_t fg, uint16_t bg, int font) {
  g.setTextFont(font);                 // also clears any large font set by big()
  g.setTextDatum(datum);
  g.setTextColor(fg, bg);
  g.drawString(s, x, y, font);
}
static void big(TFT_eSPI& g, const char* s, int y, uint16_t fg, uint16_t bg, const GFXfont* f) {
  g.setFreeFont(f);
  g.setTextDatum(MC_DATUM);
  g.setTextColor(fg, bg);
  g.drawString(s, 120, y);
}
static void button(TFT_eSPI& g, int i, const char* s, uint16_t bg, uint16_t fg) {
  int x = 4 + i * 118;
  g.fillRoundRect(x, 290, 114, 28, 5, bg);
  text(g, s, x + 57, 304, MC_DATUM, fg, bg, 2);
}
static void tabs(TFT_eSPI& g, int active) {
  static const char* names[] = {"RADAR", "LIST", "SETUP"};
  for (int i = 0; i < TAB_COUNT; i++) {
    const uint16_t bg = i == active ? kCyan : kPanel;
    g.fillRect(i * 80 + 1, 22, 78, 19, bg);
    text(g, names[i], i * 80 + 40, 32, MC_DATUM, i == active ? kBg : kDim, bg, 2);
  }
}
int uiTabAt(int x, int y) { return y >= 44 ? -1 : x / 80; }

void uiSplash(TFT_eSPI& g) {
  g.fillScreen(kBg);
  big(g, "PatrolSense", 130, kText, kBg, &FreeSansBold18pt7b);
  text(g, "for " PS_BOARD_NAME, 120, 165, MC_DATUM, kDim, kBg, 2);
  text(g, "Clear means nothing was heard.", 120, 220, MC_DATUM, kDim, kBg, 2);
  text(g, "It does not mean no police.", 120, 238, MC_DATUM, kDim, kBg, 2);
}

enum Mode { M_CLEAR, M_CAMERA, M_DETECTED, M_CLOSE };
static Mode modeOf(const ps::Status& s) {
  return s.state == ps::State::Close ? M_CLOSE : s.state == ps::State::Detected ? M_DETECTED
         : s.hasCamera ? M_CAMERA : M_CLEAR;
}
// True while an alert banner occupies y44-72, so the scope can sit under it.
static bool gBannerShown = false;

void uiMain(TFT_eSPI& g, const View& v, bool full) {
  static View old;
  static Mode oldMode;
  const ps::Status& s = v.status;
  const Mode mode = modeOf(s);
  const bool signal = s.hasBest && s.best.signal;
  const bool siren = v.phoneSiren;                 // a siren the paired phone's mic heard
  const bool modeNew = full || mode != oldMode || siren != old.phoneSiren || signal != (old.status.hasBest && old.status.best.signal);

  if (full) { g.fillScreen(kBg); tabs(g, TAB_RADAR); }
  if (full || v.region != old.region || v.demo != old.demo || v.logging != old.logging || v.noCard != old.noCard) {
    g.fillRect(0, 0, 204, 20, kBg);
    text(g, "PatrolSense", 8, 11, ML_DATUM, kText, kBg, 2);
    char r[24];
    snprintf(r, sizeof r, "%s%s%s", v.demo ? "DEMO  " : "", v.noCard ? "NO SD  " : v.logging ? "LOG  " : "",
             v.region == ps::Region::Kansas ? "KS" : "US");
    text(g, r, 200, 11, MR_DATUM, v.demo || v.noCard ? kAmber : kDim, kBg, 2);
  }

  if (full || v.battery != old.battery) {
    // 24 x 12 outline with a tip; fill and colour follow the level.
    const Battery& b = v.battery;
    const bool known = b.source != BatterySource::None;
    const uint16_t edge = known ? kText : RGB(90, 96, 108);
    g.fillRect(206, 2, 34, 18, kBg);
    g.drawRoundRect(208, 5, 25, 13, 2, edge);
    g.fillRect(233, 9, 2, 5, edge);
    if (!known) {
      text(g, "?", 220, 12, MC_DATUM, kDim, kBg, 1);
    } else {
      const uint16_t ink = b.charging ? RGB(60, 200, 110) : b.percent <= 25 ? kRed : kText;
      const int w = b.percent * 21 / 100;
      if (w) g.fillRect(210, 7, w, 9, ink);
      if (b.charging) {                                     // lightning bolt
        g.fillTriangle(222, 6, 216, 12, 221, 12, kText);
        g.fillTriangle(219, 17, 225, 11, 220, 11, kText);
      }
    }
  }

  static const uint16_t kColour[] = {kGreen, kViolet, kAmber, kRed};
  const uint16_t c = kColour[mode];
  const bool showSiren = siren && mode < M_DETECTED;    // phone-relayed siren, unless the DIV has its own closer alert
  if (modeNew) {
    gBannerShown = false;                              // the banner is at the bottom now; nothing covers the scope
    if (!showSiren && settings.hideClear && mode == M_CLEAR && !signal) {
      g.fillRect(0, 288, 240, 32, kBg);               // nothing in range: clear the bottom bar
    } else {
      const uint16_t bc = showSiren ? kRed : c;        // a relayed siren is red
      g.fillRect(0, 288, 240, 32, bc);
      // Name the device in range (colour still shows proximity), matching the app's banner.
      char title[28];
      if (showSiren)            snprintf(title, sizeof title, "SIREN");
      else if (signal)          snprintf(title, sizeof title, "EMERGENCY VEHICLE");
      else if (mode == M_CLEAR) snprintf(title, sizeof title, "CLEAR");
      else if (mode == M_CAMERA) snprintf(title, sizeof title, "FLOCK CAMERA");
      else snprintf(title, sizeof title, "%s", ps::vendorName(s.best.match.vendor));
      for (char* p = title; *p; p++) if (*p >= 'a' && *p <= 'z') *p -= 32;   // upper-case
      big(g, title, 305, (!showSiren && mode == M_DETECTED) ? kBg : kText, bc, &FreeSansBold9pt7b);   // 9pt keeps long titles on-screen
    }
  }
  const bool any = mode != M_CLEAR;
  const ps::Track& t = mode == M_CAMERA ? s.camera : s.best;

  // The corner readouts are part of the detailed view. The clean view (Readouts hidden - the default)
  // drops them so only the radar scope and the distance meter show. Toggle under Setup > Readouts.
  char val[16];
  if (!settings.hideReadouts) {
    if (full) {
      text(g, "TREND", 4, 88, ML_DATUM, kDim, kBg, 1);
      text(g, "SIGNAL", 236, 88, MR_DATUM, kDim, kBg, 1);
      text(g, "TRACKED", 4, 198, ML_DATUM, kDim, kBg, 1);
      text(g, "HEARD/S", 236, 198, MR_DATUM, kDim, kBg, 1);
    }
    static const char* kTrend[] = {"--", "steady", "closing", "leaving"};
    const ps::Trend tr = any ? ps::trendOf(t) : ps::Trend::Unknown;
    g.setTextPadding(48);
    text(g, kTrend[(int)tr], 4, 102, ML_DATUM, tr == ps::Trend::Closing ? kAmber : kText, kBg, 2);
    snprintf(val, sizeof val, any ? "%d dBm" : "--", (int)t.rssi);
    g.setTextPadding(52);
    text(g, val, 237, 102, MR_DATUM, kText, kBg, 2);
    g.setTextPadding(40);
    snprintf(val, sizeof val, "%d", v.tracked);
    text(g, val, 4, 213, ML_DATUM, kText, kBg, 2);
    snprintf(val, sizeof val, "%d", v.heard);
    text(g, val, 236, 213, MR_DATUM, kText, kBg, 2);
  }

  // The match name and strength, part of the detailed view. The clean view drops it entirely so the
  // screen is just the radar scope and the distance meter.
  if (!settings.hideReadouts) {
    char name[32];
    if (any) snprintf(name, sizeof name, "%s", ps::trackName(t));
    else if (s.possible != ps::Vendor::None) snprintf(name, sizeof name, "possible: %s", ps::vendorName(s.possible));
    else name[0] = 0;
    g.setTextPadding(160);
    text(g, name, 6, 233, ML_DATUM, any ? kText : kDim, kBg, 2);
    g.setTextPadding(70);
    snprintf(val, sizeof val, any ? "%d%% match" : "--", v.conf);
    text(g, val, 234, 233, MR_DATUM, any ? kText : kDim, kBg, 2);
    g.setTextPadding(0);
    const int cells = any ? (v.conf * 20 + 50) / 100 : 0;
    static int oldCells = -1;
    if (modeNew || cells != oldCells)
      for (int i = 0; i < 20; i++) g.fillRect(6 + i * 23 / 2, 244, 9, 8, i < cells ? c : kOff);
    oldCells = cells;
  }

  // Clean view: name the radio that heard the detection, in the gap below the scope.
  if (settings.hideReadouts && modeNew) {
    const char* bandTxt = !any ? "" : t.band == ps::Band::Wifi ? "WI-FI" : t.band == ps::Band::Ble ? "BLUETOOTH" : "RF";
    g.setTextPadding(150);
    text(g, bandTxt, 120, 238, MC_DATUM, c, kBg, 2);
    g.setTextPadding(0);
  }

  // Rough distance, as a band on a log scale from 5 to 1000 feet.
  static int oldLo, oldHi;
  int lo = 0, hi = 0;
  if (any) ps::distanceBand(t.rssi, lo, hi);
  auto xAt = [](int ft) { return 8 + (int)lroundf(224 * log10f(ft / 5.0f) / log10f(200)); };
  if (modeNew || lo != oldLo || hi != oldHi) {
    g.fillRect(0, 257, 240, 12, kBg);
    g.drawFastHLine(8, 266, 225, kLine);
    for (int ft : {5, 30, 100, 300, 1000}) g.drawFastVLine(xAt(ft), 262, 8, kLine);
    if (any) g.fillRoundRect(xAt(lo), 258, xAt(hi) - xAt(lo) + 1, 7, 2, c);
    oldLo = lo;
    oldHi = hi;
  }
  if (full) {
    text(g, "5", 6, 277, ML_DATUM, kDim, kBg, 1);
    text(g, "30", xAt(30), 277, MC_DATUM, kDim, kBg, 1);
    text(g, "100", xAt(100), 277, MC_DATUM, kDim, kBg, 1);
    text(g, "300", xAt(300), 277, MC_DATUM, kDim, kBg, 1);
    text(g, "~1000ft", 236, 277, MR_DATUM, kDim, kBg, 1);
  }

  old = v;
  oldMode = mode;
}

// The scope is drawn off-screen in full colour, then copied over in one go so it never flickers.
static int scD = 138, scMid = 69, scR = 64, scX = 51, scY = 84;   // size/pos vary with the hide settings
extern TFT_eSPI tft;
static TFT_eSprite scope(&tft);
// Tactical-green theme.
static const uint16_t SC_FACE = RGB(3, 25, 13), SC_GDIM = RGB(13, 107, 51), SC_GRID = RGB(26, 156, 73),
                      SC_RING = RGB(31, 191, 90), SC_SWEEP = RGB(77, 255, 136),
                      SC_TR1 = RGB(6, 45, 22), SC_TR2 = RGB(10, 70, 33), SC_TR3 = RGB(16, 100, 47),
                      SC_YOU = RGB(214, 255, 228), SC_DOT = RGB(88, 192, 138), SC_CLOSE = RGB(255, 59, 48);

static void scopeLayout() {
  const bool wide = settings.hideReadouts;
  int d, x, y;
  if (wide) { d = 176; x = 32; y = 44; }   // clean: big scope fills the top (the alert banner is at the bottom now)
  else      { d = 138; x = 51; y = 84; }   // detailed: readouts around it
  scX = x; scY = y; scMid = d / 2; scR = d / 2 - 4;
  if (d != scD || !scope.created()) {
    scD = d;
    if (scope.created()) scope.deleteSprite();
    scope.setColorDepth(16);
    scope.setAttribute(PSRAM_ENABLE, false);   // keep the scope in internal RAM; this board's PSRAM can glitch
    scope.createSprite(d, d);
  }
}

void uiScopeBegin() { scopeLayout(); }

static void polar(int deg, float r, int& x, int& y) {     // 0 is up, clockwise
  float a = deg * DEG_TO_RAD;
  x = scMid + lroundf(sinf(a) * r);
  y = scMid - lroundf(cosf(a) * r);
}

static void blitIcon(TFT_eSprite& s, int cx, int cy, const Icon& ic) {
  for (int j = 0; j < ic.h; j++)
    for (int i = 0; i < ic.w; i++) {
      const uint16_t c = ic.data[j * ic.w + i];
      if (c != ICON_KEY) s.drawPixel(cx - ic.w / 2 + i, cy - ic.h / 2 + j, c);
    }
}

void uiScope(TFT_eSPI& g, const Blips& b, uint32_t now) {
  scopeLayout();
  if (!scope.created()) return;
  const int sweep = now % 3000 * 360 / 3000;              // one turn every three seconds
  int x, y, x2, y2;
  scope.fillSprite(kBg);                                  // match the screen so the square corners blend in
  scope.fillCircle(scMid, scMid, scR, SC_FACE);
  static const uint16_t kTrail[] = {SC_TR1, SC_TR2, SC_TR3};
  for (int i = 0; i < 3; i++)                             // fading trail, faintest first
    for (int d = 0; d < 16; d += 8) {
      int from = sweep - 48 + i * 16 + d;
      polar(from, scR - 1, x, y);
      polar(from + 8, scR - 1, x2, y2);
      scope.fillTriangle(scMid, scMid, x, y, x2, y2, kTrail[i]);
    }
  scope.drawCircle(scMid, scMid, scR / 3, SC_GDIM);
  scope.drawCircle(scMid, scMid, scR * 2 / 3, SC_GRID);
  scope.drawCircle(scMid, scMid, scR, SC_RING);
  scope.drawFastHLine(scMid - scR, scMid, 2 * scR + 1, SC_GDIM);
  scope.drawFastVLine(scMid, scMid - scR, 2 * scR + 1, SC_GDIM);
  polar(sweep, scR - 1, x, y);
  scope.drawLine(scMid, scMid, x, y, SC_SWEEP);

  for (int pass = 0; pass < 2; pass++)                    // dots first, so icons sit on top
    for (int i = 0; i < b.count; i++) {
      const ps::Blip& p = b.at[i];
      const bool dot = p.icon == ps::BlipIcon::Dot;
      if (dot == (pass == 1)) continue;
      polar(p.angle, 10 + (100 - p.level) * (scR - 20) / 100.0f, x, y);
      if (dot) { scope.fillCircle(x, y, 2, SC_DOT); continue; }
      const Icon& ic = p.icon == ps::BlipIcon::Car ? kIcon_CAR
                       : p.icon == ps::BlipIcon::Camera ? kIcon_CAM
                       : p.icon == ps::BlipIcon::Drone ? kIcon_DRONE : kIcon_COP;
      blitIcon(scope, x, y, ic);
    }
  scope.fillCircle(scMid, scMid, 3, RGB(255, 255, 255));   // "you" marker: a small white dot
  const int hide = 0;   // the alert banner is at the bottom now, so the scope is never covered
#ifdef PS_EMULATOR
  for (int j = hide; j < scD; j++) for (int i = 0; i < scD; i++) g.drawPixel(scX + i, scY + j, scope.readPixel(i, j));
#else
  if (hide) { scope.fillRect(0, 0, scD, hide, 0x0001); scope.pushSprite(scX, scY, 0x0001); }
  else scope.pushSprite(scX, scY);
#endif
}

int uiFooterAt(int, int) { return -1; }   // Mute/Ignore buttons removed; the bottom bar is the alert banner

void uiList(TFT_eSPI& g, const ps::Track* t, int count, int selected, bool full) {
  if (full) {
    g.fillScreen(kBg);
    text(g, "PatrolSense", 8, 11, ML_DATUM, kText, kBg, 2);
    tabs(g, TAB_LIST);
    text(g, "Tap a device to ignore it", 120, 306, MC_DATUM, kDim, kBg, 2);
  }
  for (int i = 0; i < kListRows; i++) {
    const int y = 48 + i * 27;
    const uint16_t bg = i < count && i == selected ? RGB(30, 80, 160) : kBg;
    g.fillRect(4, y, 232, 25, bg);
    if (i < count) {
      char v[24];
      snprintf(v, sizeof v, "%d dBm  %d%%", (int)t[i].rssi, t[i].match.conf);
      text(g, ps::trackName(t[i]), 10, y + 12, ML_DATUM, ps::isCamera(t[i].match.vendor) ? RGB(206, 140, 255) : kText, bg, 2);
      text(g, v, 230, y + 12, MR_DATUM, kDim, bg, 2);
    } else if (i == 0) {
      text(g, "Nothing detected", 120, y + 12, MC_DATUM, kDim, bg, 2);
    }
  }
}
int uiListRowAt(int y) { int i = (y - 48) / 27; return y < 48 || i >= kListRows ? -1 : i; }

static void menuRow(TFT_eSPI& g, const Row* r, int i, bool sel) {
  int y = kRowTop + i * kRowH;
  uint16_t bg = sel ? RGB(30, 80, 160) : kBg;
  g.fillRoundRect(4, y, 232, kRowH - 2, 4, bg);
  text(g, r ? r->name : "Back", 12, y + 10, ML_DATUM, kText, bg, 2);
  if (r) text(g, r->value, 228, y + 10, MR_DATUM, sel ? kText : kAmber, bg, 2);
}

void uiMenu(TFT_eSPI& g, const Row* rows, int count, int selected, bool full) {
  int total = count + 1;                 // menu items plus the trailing Back row
  int oldTop = menuTop;
  if (selected < menuTop) menuTop = selected;
  else if (selected >= menuTop + kVisibleRows) menuTop = selected - kVisibleRows + 1;
  if (menuTop > total - kVisibleRows) menuTop = total - kVisibleRows;
  if (menuTop < 0) menuTop = 0;
  if (full) {
    g.fillScreen(kBg);
    text(g, "PatrolSense", 8, 11, ML_DATUM, kText, kBg, 2);
    tabs(g, TAB_SETUP);
  } else if (menuTop != oldTop) {
    g.fillRect(0, kRowTop, 240, kScreenH - kRowTop, kBg);   // window scrolled: clear before redraw
  }
  for (int slot = 0; slot < kVisibleRows; slot++) {
    int idx = menuTop + slot;
    if (idx >= total) break;
    menuRow(g, idx < count ? &rows[idx] : nullptr, slot, idx == selected);
  }
}

int uiMenuRowAt(int y, int count) {
  if (y < kRowTop) return -1;
  int slot = (y - kRowTop) / kRowH;
  if (slot >= kVisibleRows) return -1;
  int idx = menuTop + slot;           // account for scroll offset
  return idx > count ? -1 : idx;      // idx == count is the Back row (valid)
}

void uiKansas(TFT_eSPI& g) {
  g.fillScreen(kBg);
  text(g, "Kansas", 8, 15, ML_DATUM, kText, kBg, 4);
  // Reported equipment, from public records, news and local reports. It can change.
  static const char* rows[][2] = {
    {"Wichita PD", "Axon"}, {"Topeka PD", "Axon"}, {"Overland Park PD", "Axon"}, {"Leavenworth PD", "Axon"},
    {"Bonner Springs PD", "Axon"}, {"McPherson PD", "Axon"}, {"Reno Co. Sheriff", "Axon"},
    {"Goddard PD", "WatchGuard"}, {"Wildlife & Parks", "Digital Ally"}, {"KU and K-State", "Digital Ally"},
    {"Highway Patrol", "Axon"}};
  for (int i = 0; i < 11; i++) {
    text(g, rows[i][0], 8, 40 + i * 18, ML_DATUM, kText, kBg, 2);
    text(g, rows[i][1], 232, 40 + i * 18, MR_DATUM, kDim, kBg, 2);
  }
  text(g, "Public and local reports. May be old.", 120, 252, MC_DATUM, kDim, kBg, 2);
  text(g, "Keep it off the windshield.", 120, 270, MC_DATUM, kDim, kBg, 2);
  text(g, "Tap or press any button to go back", 120, 302, MC_DATUM, kText, kBg, 2);
}
