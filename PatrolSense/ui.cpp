#include "ui.h"
#include "board.h"
#include <Arduino.h>
#include <TFT_eSPI.h>

#define RGB(r, g, b) (uint16_t)(((r) & 0xF8) << 8 | ((g) & 0xFC) << 3 | (b) >> 3)
static const uint16_t kBg = RGB(6, 16, 34), kPanel = RGB(20, 40, 68), kLine = RGB(40, 84, 120), kCyan = RGB(90, 210, 235), kText = RGB(240, 242, 245),
                      kDim = RGB(140, 166, 190), kGreen = RGB(24, 150, 80), kAmber = RGB(255, 170, 0),
                      kRed = RGB(220, 24, 32), kViolet = RGB(120, 60, 200), kOff = RGB(24, 46, 74);
static const int kRowTop = 44, kRowH = 21;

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

void uiMain(TFT_eSPI& g, const View& v, bool full) {
  static View old;
  static Mode oldMode;
  const ps::Status& s = v.status;
  const Mode mode = modeOf(s);
  const bool signal = s.hasBest && s.best.signal;
  const bool modeNew = full || mode != oldMode || signal != (old.status.hasBest && old.status.best.signal);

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
  static const char* kTitle[] = {"CLEAR", "FLOCK NEARBY", "SIGNAL DETECTED", "CLOSE PROXIMITY"};
  const uint16_t c = kColour[mode];
  if (modeNew) {
    g.fillRect(0, 44, 240, 34, c);
    big(g, signal ? "AXON SIGNAL" : kTitle[mode], 60, mode == M_DETECTED ? kBg : kText, c, &FreeSansBold12pt7b);
  }
  const bool any = mode != M_CLEAR;
  const ps::Track& t = mode == M_CAMERA ? s.camera : s.best;

  // Readouts in the four corners around the scope.
  char val[16];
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

  // What it is, and how sure the match is.
  char name[32];
  if (any) snprintf(name, sizeof name, "%s", ps::trackName(t));
  else if (s.possible != ps::Vendor::None) snprintf(name, sizeof name, "possible: %s", ps::vendorName(s.possible));
  else snprintf(name, sizeof name, "Nothing detected");
  g.setTextPadding(160);
  text(g, name, 6, 233, ML_DATUM, any ? kText : kDim, kBg, 2);
  g.setTextPadding(70);
  snprintf(val, sizeof val, any ? "%d%% match" : "--", v.conf);
  text(g, val, 234, 233, MR_DATUM, any ? kText : kDim, kBg, 2);
  g.setTextPadding(0);
  const int cells = any ? (v.conf * 20 + 50) / 100 : 0;
  static int oldCells;
  if (modeNew || cells != oldCells)
    for (int i = 0; i < 20; i++) g.fillRect(6 + i * 23 / 2, 244, 9, 8, i < cells ? c : kOff);
  oldCells = cells;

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

  if (full || v.muted != old.muted || v.silent != old.silent)
    button(g, 0, v.silent ? "SOUND OFF" : v.muted ? "MUTED" : "MUTE", v.muted || v.silent ? kAmber : kPanel, v.muted || v.silent ? kBg : kText);
  if (full || (mode != M_CLEAR) != (oldMode != M_CLEAR)) button(g, 1, "IGNORE", kPanel, mode != M_CLEAR ? kText : RGB(90, 96, 108));
  old = v;
  oldMode = mode;
}

// The scope is drawn off-screen in 16 colours, then copied over in one go so it never flickers.
static const int kScope = 138, kMid = 69, kR = 66, kScopeX = 51, kScopeY = 84;
extern TFT_eSPI tft;
static TFT_eSprite scope(&tft);
enum Ink { INK_BG, INK_FACE, INK_GRID, INK_S1, INK_S2, INK_S3, INK_SWEEP, INK_YOU,
           INK_AMBER, INK_AMBER_DIM, INK_RED, INK_RED_DIM, INK_VIOLET, INK_VIOLET_DIM, INK_GREY, INK_GREY_DIM };
static const uint16_t kInk[16] = {
  kBg, RGB(4, 24, 46), RGB(34, 92, 126), RGB(6, 38, 66), RGB(10, 58, 90), RGB(16, 84, 118), kCyan, kText,
  kAmber, RGB(140, 92, 0), RGB(255, 60, 66), RGB(150, 24, 30), RGB(206, 140, 255), RGB(112, 70, 150),
  RGB(170, 178, 190), RGB(92, 98, 108)};

void uiScopeBegin() {
  scope.setColorDepth(4);
  if (scope.createSprite(kScope, kScope)) scope.createPalette(kInk, 16);
}

static void polar(int deg, float r, int& x, int& y) {     // 0 is up, clockwise
  float a = deg * DEG_TO_RAD;
  x = kMid + lroundf(sinf(a) * r);
  y = kMid - lroundf(cosf(a) * r);
}

void uiScope(TFT_eSPI& g, const Blips& b, uint32_t now) {
  if (!scope.created()) return;
  const int sweep = now % 3000 * 360 / 3000;              // one turn every three seconds
  int x, y, x2, y2;
  scope.fillSprite(INK_BG);
  scope.fillCircle(kMid, kMid, kR, INK_FACE);
  static const uint8_t kTrail[] = {INK_S1, INK_S2, INK_S3};
  for (int i = 0; i < 3; i++)                             // fading trail, faintest first
    for (int d = 0; d < 16; d += 8) {
      int from = sweep - 48 + i * 16 + d;
      polar(from, kR - 1, x, y);
      polar(from + 8, kR - 1, x2, y2);
      scope.fillTriangle(kMid, kMid, x, y, x2, y2, kTrail[i]);
    }
  for (int r : {22, 44, kR}) scope.drawCircle(kMid, kMid, r, INK_GRID);
  scope.drawFastHLine(kMid - kR, kMid, 2 * kR + 1, INK_GRID);
  scope.drawFastVLine(kMid, kMid - kR, 2 * kR + 1, INK_GRID);
  polar(sweep, kR - 1, x, y);
  scope.drawLine(kMid, kMid, x, y, INK_SWEEP);

  static const uint8_t kPaint[] = {INK_GREY, INK_AMBER, INK_RED, INK_VIOLET};   // by BlipKind; +1 is dim
  for (int pass = 0; pass < 2; pass++)                    // weak ones first, so alerts sit on top
    for (int i = 0; i < b.count; i++) {
      const ps::Blip& p = b.at[i];
      const bool weak = p.kind == ps::BlipKind::Weak;
      if (weak == (pass == 1)) continue;
      polar(p.angle, 10 + (100 - p.level) * (kR - 18) / 100.0f, x, y);
      const bool fresh = (sweep - p.angle + 360) % 360 < 200;   // brightens as the sweep passes
      const uint8_t ink = kPaint[(int)p.kind] + (fresh ? 0 : 1);
      if (p.kind == ps::BlipKind::Camera) scope.fillRect(x - 4, y - 4, 9, 9, ink);  // cameras are square
      else scope.fillCircle(x, y, weak ? 2 : 5, ink);
      if (p.kind == ps::BlipKind::Close) scope.drawCircle(x, y, 8, ink);
    }
  scope.fillCircle(kMid, kMid, 3, INK_YOU);
#ifdef PS_EMULATOR
  for (int j = 0; j < kScope; j++) for (int i = 0; i < kScope; i++) g.drawPixel(kScopeX + i, kScopeY + j, scope.readPixel(i, j));
#else
  scope.pushSprite(kScopeX, kScopeY);
#endif
}

int uiFooterAt(int x, int y) { return y < 284 ? -1 : x < 120 ? 0 : 1; }

void uiList(TFT_eSPI& g, const ps::Track* t, int count, int selected, bool full) {
  if (full) {
    g.fillScreen(kBg);
    text(g, "PatrolSense", 8, 11, ML_DATUM, kText, kBg, 2);
    tabs(g, TAB_LIST);
    text(g, "OK or tap: ignore a device", 120, 306, MC_DATUM, kDim, kBg, 2);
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
  if (full) {
    g.fillScreen(kBg);
    text(g, "PatrolSense", 8, 11, ML_DATUM, kText, kBg, 2);
    tabs(g, TAB_SETUP);
  }
  for (int i = 0; i <= count; i++) menuRow(g, i < count ? &rows[i] : nullptr, i, i == selected);
}

int uiMenuRowAt(int y, int count) {
  int i = (y - kRowTop) / kRowH;
  return y < kRowTop || i > count ? -1 : i;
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
