#include "ui.h"
#include "board.h"
#include <Arduino.h>
#include <TFT_eSPI.h>

#define RGB(r, g, b) (uint16_t)(((r) & 0xF8) << 8 | ((g) & 0xFC) << 3 | (b) >> 3)
static const uint16_t kBg = RGB(8, 10, 14), kPanel = RGB(28, 32, 40), kText = RGB(240, 242, 245),
                      kDim = RGB(150, 158, 170), kGreen = RGB(24, 150, 80), kAmber = RGB(255, 170, 0),
                      kRed = RGB(220, 24, 32), kViolet = RGB(120, 60, 200), kOff = RGB(38, 43, 52);
static const int kRowTop = 32, kRowH = 22;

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
  int x = 4 + i * 79;
  g.fillRoundRect(x, 276, 74, 40, 6, bg);
  text(g, s, x + 37, 296, MC_DATUM, fg, bg, 2);
}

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
  static int oldLit;
  const ps::Status& s = v.status;
  const Mode mode = modeOf(s);
  const bool modeNew = full || mode != oldMode;

  if (full) g.fillScreen(kBg);
  if (full || v.region != old.region || v.demo != old.demo || v.logging != old.logging || v.noCard != old.noCard) {
    g.fillRect(0, 0, 240, 22, kBg);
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
    g.fillRoundRect(0, 23, 240, 38, 8, c);
    big(g, kTitle[mode], 41, mode == M_DETECTED ? kBg : kText, c, &FreeSansBold12pt7b);
  }

  // Signal meters on both sides of the scope.
  const int level = mode == M_CAMERA ? s.cameraLevel : s.level;
  const int lit = mode == M_CLEAR ? 0 : 1 + level * 8 / 101;
  if (modeNew || lit != oldLit)
    for (int i = 0; i < 8; i++)
      for (int x : {6, 214}) g.fillRoundRect(x, 206 - i * 19, 20, 15, 3, i < lit ? c : kOff);

  char line[44] = "";
  if (mode != M_CLEAR) {
    const ps::Track& t = mode == M_CAMERA ? s.camera : s.best;
    snprintf(line, sizeof line, "%s  %d dBm", ps::vendorName(t.match.vendor), (int)t.rssi);
  }
  g.setTextPadding(236);
  text(g, line, 120, 242, MC_DATUM, kText, kBg, 2);
  line[0] = 0;
  if (mode >= M_DETECTED && s.hasCamera) snprintf(line, sizeof line, "also: %s", ps::vendorName(s.camera.match.vendor));
  else if (s.possible != ps::Vendor::None) snprintf(line, sizeof line, "possible: %s", ps::vendorName(s.possible));
  text(g, line, 120, 260, MC_DATUM, kDim, kBg, 2);
  g.setTextPadding(0);

  if (full || v.muted != old.muted || v.silent != old.silent)
    button(g, 0, v.silent ? "SOUND OFF" : v.muted ? "MUTED" : "MUTE", v.muted || v.silent ? kAmber : kPanel, v.muted || v.silent ? kBg : kText);
  if (full || (mode != M_CLEAR) != (oldMode != M_CLEAR)) button(g, 1, "IGNORE", kPanel, mode != M_CLEAR ? kText : RGB(90, 96, 108));
  if (full) button(g, 2, "MENU", kPanel, kText);
  old = v;
  oldMode = mode;
  oldLit = lit;
}

// The scope is drawn off-screen in 16 colours, then copied over in one go so it never flickers.
static const int kScope = 164, kMid = 82, kR = 79, kScopeX = 38, kScopeY = 64;
extern TFT_eSPI tft;
static TFT_eSprite scope(&tft);
enum Ink { INK_BG, INK_FACE, INK_GRID, INK_S1, INK_S2, INK_S3, INK_SWEEP, INK_YOU,
           INK_AMBER, INK_AMBER_DIM, INK_RED, INK_RED_DIM, INK_VIOLET, INK_VIOLET_DIM, INK_GREY, INK_GREY_DIM };
static const uint16_t kInk[16] = {
  kBg, RGB(8, 24, 18), RGB(28, 84, 58), RGB(10, 40, 28), RGB(14, 60, 40), RGB(20, 88, 58), RGB(70, 220, 140), kText,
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
  for (int r : {26, 52, kR}) scope.drawCircle(kMid, kMid, r, INK_GRID);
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

int uiFooterAt(int x, int y) { return y < 268 ? -1 : x < 80 ? 0 : x < 159 ? 1 : 2; }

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
    text(g, "Settings", 8, 15, ML_DATUM, kText, kBg, 4);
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
  // Reported equipment, from public records and news. It can change.
  static const char* rows[][2] = {
    {"Wichita PD", "Axon"}, {"Topeka PD", "Axon"}, {"Overland Park PD", "Axon"}, {"Leavenworth PD", "Axon"},
    {"Bonner Springs PD", "Axon"}, {"McPherson PD", "Axon"}, {"Reno Co. Sheriff", "Axon"},
    {"Goddard PD", "WatchGuard"}, {"Wildlife & Parks", "Digital Ally"}, {"KU and K-State", "Digital Ally"},
    {"Highway Patrol", "unconfirmed"}};
  for (int i = 0; i < 11; i++) {
    text(g, rows[i][0], 8, 40 + i * 18, ML_DATUM, kText, kBg, 2);
    text(g, rows[i][1], 232, 40 + i * 18, MR_DATUM, i == 10 ? kAmber : kDim, kBg, 2);
  }
  text(g, "From public reports. May be outdated.", 120, 252, MC_DATUM, kDim, kBg, 2);
  text(g, "Keep it off the windshield.", 120, 270, MC_DATUM, kDim, kBg, 2);
  text(g, "Tap or press any button to go back", 120, 302, MC_DATUM, kText, kBg, 2);
}
