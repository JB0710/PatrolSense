#include "detector.h"
#include <math.h>
#include <string.h>

namespace ps {

namespace {
struct Oui { uint8_t b[3]; Vendor v; uint8_t conf; };
// Prefixes checked against the IEEE registry, except D8:1F:65, which other
// open-source detectors attribute to Axon from field captures.
const Oui kOui[] = {
  {{0x00,0x25,0xDF}, Vendor::Axon, 75},        {{0xD8,0x1F,0x65}, Vendor::Axon, 65},
  {{0x00,0x1D,0x96}, Vendor::WatchGuard, 70},  {{0x00,0x23,0xBD}, Vendor::DigitalAlly, 70},
  {{0xFC,0x01,0x9E}, Vendor::Vievu, 75},       {{0x00,0x1B,0xBE}, Vendor::Icop, 70},
  {{0x00,0x1C,0x3F}, Vendor::IntlPolice, 75},  {{0x00,0x09,0xBC}, Vendor::Utility, 45},
  {{0x00,0x16,0xED}, Vendor::Utility, 45},     {{0x9C,0x83,0xBF}, Vendor::ProVision, 55},
  {{0x48,0x46,0x8D}, Vendor::Zepcam, 75},
  // Motorola Solutions police land-mobile radios (APX etc.); alert strongly (conf 75 - fires at any sensitivity,
  // like Axon/Flock/drone). These OUIs also cover some Motorola consumer gear, so expect the odd false positive.
  {{0x4C,0xCC,0x34}, Vendor::Motorola, 75},    {{0x00,0x04,0x7D}, Vendor::Motorola, 75},
  {{0x00,0x1F,0x92}, Vendor::Motorola, 75},    {{0x00,0x18,0x85}, Vendor::Motorola, 75},
  {{0x10,0x74,0x6F}, Vendor::Motorola, 75},    {{0xB8,0xE2,0x8C}, Vendor::Motorola, 75},
  // In-vehicle routers (Cradlepoint, Sierra Wireless, Peplink/Pepwave): common in patrol
  // cars, but also buses, RVs and shops, so they stay weak and need Router alerts on.
  {{0x00,0x30,0x44}, Vendor::Router, 35},      {{0x00,0xE0,0x1C}, Vendor::Router, 35},
  {{0x00,0xA0,0xD5}, Vendor::Router, 35},      {{0x28,0xA3,0x31}, Vendor::Router, 35},
  {{0x50,0x13,0x9D}, Vendor::Router, 35},      {{0x64,0xCE,0x6E}, Vendor::Router, 35},
  {{0x84,0xDB,0x2F}, Vendor::Router, 35},      {{0xCC,0x93,0x4A}, Vendor::Router, 35},
  {{0x00,0x11,0x6E}, Vendor::Router, 35},      {{0x10,0x56,0xCA}, Vendor::Router, 35},
  {{0xD4,0x13,0xF8}, Vendor::Router, 35},      {{0x6C,0xA3,0xD3}, Vendor::Router, 35},
  {{0xA8,0xC0,0xEA}, Vendor::Router, 35},
  // Flock's own block. The Lite-On and Silicon Labs blocks its parts also use are
  // left out because laptops and smart plugs share them.
  {{0xB4,0x1E,0x52}, Vendor::Flock, 75},
  // Flock Wi-Fi OUIs (community-confirmed via DeFlock/Flock-You). The camera's Wi-Fi wakes
  // only briefly to upload, so a hit may take time; these may need field validation.
  {{0x70,0xC9,0x4E}, Vendor::Flock, 65},       {{0x3C,0x91,0x80}, Vendor::Flock, 65},
  {{0xD8,0xF3,0xBC}, Vendor::Flock, 65},       {{0x14,0x5A,0xFC}, Vendor::Flock, 75},   // (Argus DB; e4:aa:ea:80 handled in matchMac)
  // Non-Flock ALPR / plate-reader vendors (Argus DB high-confidence set).
  {{0x0C,0xBF,0x15}, Vendor::Alpr, 70},        {{0x00,0x17,0x3D}, Vendor::Alpr, 70},     // Genetec AutoVu, Neology
  {{0x00,0x24,0xAE}, Vendor::Alpr, 70},        {{0x94,0x7B,0xBE}, Vendor::Alpr, 65},     // IDEMIA, Ubicquia
  // Gunshot acoustic sensors (ShotSpotter / SoundThinking) - Argus DB + RFSentinel.
  {{0xD4,0x11,0xD6}, Vendor::Gunshot, 75},
  // More police radio: Motorola Solutions block (Argus DB), plus Kenwood LMR.
  {{0x00,0x24,0x37}, Vendor::Motorola, 75},    {{0xE0,0xDA,0xDC}, Vendor::Radio, 45},
  // Drone / UAS maker OUIs (Argus DB) - catches a drone over Wi-Fi/BLE even without a Remote ID broadcast.
  {{0x88,0x29,0x85}, Vendor::Drone, 60},       {{0x00,0x26,0x7E}, Vendor::Drone, 60},    // DJI, Parrot
  {{0x38,0x1D,0x14}, Vendor::Drone, 60},                                                 // Skydio
};
// Full 128-bit service UUIDs, stored little-endian as they arrive on-air (reverse of the printed form).
const uint8_t kFlockUuid128[][16] = {
  {0x6F,0x2E,0x17,0xDF,0x14,0x18,0xE5,0x9F,0xA8,0x46,0x32,0x95,0x38,0xBB,0xCC,0xE8}, // e8ccbb38-9532-46a8-9fe5-1814df172e6f
  {0xF6,0x6F,0xA2,0xE9,0x7E,0x96,0x38,0xA6,0xD7,0x42,0xD2,0xAD,0xC1,0x44,0xC9,0x20}, // 20c944c1-add2-42d7-a638-967ee9a26ff6
};
const uint8_t kMotoPttUuid128[16] =
  {0x8F,0x95,0xC0,0x2A,0x87,0x0A,0xF7,0x95,0x52,0x46,0x94,0x83,0x58,0xAE,0x20,0x23}; // 2320ae58-8394-4652-95f7-0a872ac0958f

void keep(Match& best, Vendor v, uint8_t conf) {
  if (conf > best.conf) { best.vendor = v; best.conf = conf; }
}

bool contains(const uint8_t* h, size_t hl, const char* n) {
  size_t nl = strlen(n);
  for (size_t i = 0; i + nl <= hl; i++) if (!memcmp(h + i, n, nl)) return true;
  return false;
}

bool startsWith(const char* s, size_t n, const char* p) {   // p in lower case
  for (; *p; s++, n--, p++) if (!n || (*s | 0x20) != *p) return false;
  return true;
}

// Flock battery packs: "FS Ext Battery", "Penguin-<digits>", "FS-<hex>", "Flock...".
uint8_t flockName(const char* s, size_t n) {
  if (n >= 14 && !memcmp(s, "FS Ext Battery", 14)) return 80;
  size_t k = 0;
  if (n >= 12 && !memcmp(s, "Penguin-", 8)) {
    for (k = 8; k < n && s[k] >= '0' && s[k] <= '9';) k++;
    if (k == n) return 70;
  }
  if (n >= 7 && !memcmp(s, "FS-", 3)) {
    for (k = 3; k < n && ((s[k] >= '0' && s[k] <= '9') || ((s[k] | 0x20) >= 'a' && (s[k] | 0x20) <= 'f'));) k++;
    if (k == n) return 70;
  }
  return startsWith(s, n, "flock") ? 55 : 0;
}

// Flock Raven audio/gunshot services: 0x3000 (gunshot_detect) through 0x3500, on a 0x100 boundary.
bool ravenId(uint16_t u) { return u >= 0x3000 && u <= 0x3500 && (u & 0xFF) == 0; }
const uint8_t kBaseUuid[12] = {0xFB,0x34,0x9B,0x5F,0x80,0x00,0x00,0x80,0x00,0x10,0x00,0x00};
}  // namespace

bool isCamera(Vendor v) { return v == Vendor::Flock || v == Vendor::FlockAudio; }

const char* vendorName(Vendor v) {
  switch (v) {
    case Vendor::Axon: return "LEO Proximity";
    case Vendor::WatchGuard: return "WatchGuard";
    case Vendor::DigitalAlly: return "Digital Ally";
    case Vendor::Motorola: return "Motorola Radio";
    case Vendor::Utility: return "Utility BodyWorn";
    case Vendor::Vievu: return "Vievu";
    case Vendor::Icop: return "ICOP dash cam";
    case Vendor::MobileVision: return "Mobile-Vision";
    case Vendor::IntlPolice: return "Intl Police Tech";
    case Vendor::ProVision: return "Pro-Vision";
    case Vendor::Zepcam: return "Zepcam";
    case Vendor::Router: return "Vehicle router";
    case Vendor::Flock: return "Flock Camera Detected";
    case Vendor::FlockAudio: return "Flock audio sensor";
    case Vendor::Drone: return "Drone Detected";
    case Vendor::Glasses: return "Recording Glasses";
    case Vendor::Gunshot: return "Gunshot Sensor";
    case Vendor::Alpr: return "ALPR Camera Detected";
    case Vendor::Radio: return "Police Radio";
    default: return "";
  }
}

uint8_t adjustedConf(const Match& m, const Config& c) {
  int v = m.conf;
  if (m.vendor == Vendor::Router) return c.routerAlerts ? 80 : m.conf;
  if (c.region == Region::Kansas) {
    switch (m.vendor) {
      // Vendors documented at Kansas agencies.
      case Vendor::Axon: case Vendor::WatchGuard: case Vendor::DigitalAlly: v += 10; break;
      case Vendor::ProVision: v -= 15; break;   // mostly school buses
      case Vendor::Zepcam: v -= 35; break;      // European vendor
      default: break;
    }
  }
  return v < 0 ? 0 : v > 95 ? 95 : v;
}

uint8_t alertThreshold(const Config& c) {
  return c.sensitivity == 0 ? 75 : c.sensitivity == 1 ? 60 : 45;
}

int closeRssi(const Config& c) {
  return c.closeRange == 0 ? -55 : c.closeRange == 1 ? -65 : -75;
}

Match matchMac(const uint8_t mac[6]) {
  Match m;
  for (const Oui& o : kOui) if (!memcmp(mac, o.b, 3)) keep(m, o.v, o.conf);
  // L-3 Mobile-Vision holds two 36-bit blocks inside 00:50:C2.
  if (mac[0] == 0x00 && mac[1] == 0x50 && mac[2] == 0xC2) {
    uint32_t tail = ((uint32_t)mac[3] << 16 | mac[4] << 8 | mac[5]) >> 12;
    if (tail == 0x6DC || tail == 0xA4B) keep(m, Vendor::MobileVision, 70);
  }
  // Flock Safety ALPR MAC block e4:aa:ea:80:xx:xx (Argus DB).
  if (mac[0] == 0xE4 && mac[1] == 0xAA && mac[2] == 0xEA && mac[3] == 0x80) keep(m, Vendor::Flock, 70);
  return m;
}

Match matchBle(const uint8_t mac[6], const uint8_t* adv, size_t len) {
  Match m = matchMac(mac);
  const bool camera = contains(adv, len, "BWCDEVICE") || contains(adv, len, "ECIVEDCWB");
  if (camera) keep(m, Vendor::Axon, 90);
  if (contains(adv, len, "BodyWorn Remote")) keep(m, Vendor::Utility, 80);
  bool company = false, service = false, flockCid = false, raven = false, signal = false, drone = false;
  bool glasses = false, moto = false, flockBatt = false;
  uint8_t name = 0;
  for (size_t i = 0; i < len;) {
    uint8_t n = adv[i];
    if (n == 0 || i + 1 + n > len) break;
    uint8_t type = adv[i + 1];
    const uint8_t* d = adv + i + 2;
    size_t dl = n - 1;
    if (type == 0xFF && dl >= 2 && (d[0] | d[1] << 8) == 0x034D) company = true;
    if (type == 0xFF && dl >= 2 && (d[0] | d[1] << 8) == 0x09C8) flockCid = true;
    if (type == 0xFF && dl >= 2) {
      uint16_t cid = d[0] | d[1] << 8;
      if (cid == 0x0D53 || cid == 0x03C2 || cid == 0x060C) glasses = true;   // Ray-Ban/Luxottica, Snap, Vuzix (RFSentinel)
      if (cid == 0x04EC) moto = true;                                        // Motorola Solutions (RFSentinel)
    }
    if (type == 0x08 || type == 0x09) {
      uint8_t c = flockName((const char*)d, dl);
      if (c > name) name = c;
    }
    if (type == 0x06 || type == 0x07)
      for (size_t k = 0; k + 16 <= dl; k += 16) {
        if (!memcmp(d + k, kBaseUuid, 12) && !d[k + 14] && !d[k + 15] && ravenId(d[k + 12] | d[k + 13] << 8)) raven = true;
        for (const auto& fu : kFlockUuid128) if (!memcmp(d + k, fu, 16)) flockBatt = true;
        if (!memcmp(d + k, kMotoPttUuid128, 16)) moto = true;
      }
    // Published descriptions of the trigger: service data FE6C with a 24-byte message.
    if (type == 0x16 && dl == 26 && (d[0] | d[1] << 8) == 0xFE6C) signal = true;
    // Drone Remote ID (ASTM F3411): service data UUID 0xFFFA then ODID app code 0x0D.
    // One signature covers BT4 legacy and BT5 long-range advertising.
    if (type == 0x16 && dl >= 3 && (d[0] | d[1] << 8) == 0xFFFA && d[2] == 0x0D) drone = true;
    if (type == 0x02 || type == 0x03 || type == 0x16) {
      size_t end = type == 0x16 ? (dl >= 2 ? 2 : 0) : dl;   // service data: only the UUID
      for (size_t k = 0; k + 1 < end; k += 2) {
        uint16_t u = d[k] | d[k + 1] << 8;
        if (u == 0xFC81 || u == 0xFE6B || u == 0xFE6C) service = true;
        if (u == 0xFE45) glasses = true;                 // smart-glasses service UUID (RFSentinel)
        if (u == 0xFD8E || u == 0xFE04) moto = true;      // Motorola Solutions (RFSentinel)
        if (ravenId(u)) raven = true;
      }
    }
    i += 1 + n;
  }
  if (company || service) keep(m, Vendor::Axon, company && service ? 80 : 60);
  if (signal && !camera) { keep(m, Vendor::Axon, 80); m.signal = m.vendor == Vendor::Axon; }
  if (name) keep(m, Vendor::Flock, flockCid && name == 70 ? 80 : name);
  else if (flockCid) keep(m, Vendor::Flock, 40);     // a module maker other products share
  if (flockBatt) keep(m, Vendor::Flock, 80);
  if (raven) keep(m, Vendor::FlockAudio, 80);
  if (drone) keep(m, Vendor::Drone, 90);
  if (glasses) keep(m, Vendor::Glasses, 70);
  if (moto) keep(m, Vendor::Motorola, 75);   // BLE radio signatures (PTT UUID, company id): an actual radio, alert strongly
  return m;
}

Match matchSsid(const char* s, size_t n) {
  Match m;
  if (n >= 4 && s[0] == 'A' && s[1] == 'B' && s[2] >= '2' && s[2] <= '4' && s[3] == '-')
    keep(m, Vendor::Axon, 80);
  if (n >= 5 && !memcmp(s, "AXON-", 5)) keep(m, Vendor::Axon, 75);
  if (startsWith(s, n, "flock-")) keep(m, Vendor::Flock, 88);
  return m;
}

// Drone Remote ID over Wi-Fi (ASTM F3411): a vendor-specific element whose OUI is
// FA:0B:BC and OUI type 0x0D. In a beacon it is a tagged element; in a Wi-Fi NaN
// service-discovery action frame it sits inside the action body.
static bool odidWifi(const uint8_t* f, size_t len, uint8_t sub) {
  if (sub == 8 || sub == 5) {                          // beacon / probe response
    for (size_t o = 36; o + 2 <= len;) {
      uint8_t tag = f[o], tl = f[o + 1];
      if (o + 2 + (size_t)tl > len) break;
      if (tag == 0xDD && tl >= 4 && f[o + 2] == 0xFA && f[o + 3] == 0x0B && f[o + 4] == 0xBC && f[o + 5] == 0x0D)
        return true;
      o += 2 + tl;
    }
    return false;
  }
  if (sub == 13)                                       // public/NaN action frame
    for (size_t i = 24; i + 4 <= len; i++)
      if (f[i] == 0xFA && f[i + 1] == 0x0B && f[i + 2] == 0xBC && f[i + 3] == 0x0D) return true;
  return false;
}

Match matchWifi(const uint8_t* f, size_t len, bool mgmt, uint8_t mac[6]) {
  Match m;
  if (len < 24) return m;
  memcpy(mac, f + 10, 6);                              // address 2: transmitter
  m = matchMac(mac);
  uint8_t sub = f[0] >> 4;
  if (mgmt && (sub == 8 || sub == 5) && len >= 38) {   // beacon or probe response
    if (f[36] == 0 && f[37] <= 32 && 38u + f[37] <= len) {
      Match s = matchSsid((const char*)f + 38, f[37]);
      if (s) keep(m, s.vendor, s.conf);
    }
  }
  if (mgmt && odidWifi(f, len, sub)) keep(m, Vendor::Drone, 90);
  return m;
}

void Detector::reset() {
  for (Track& t : tracks_) t = Track();
  state_ = State::Clear;
}

bool Detector::isIgnored(const uint8_t mac[6]) const {
  for (int i = 0; i < ignoreCount; i++) if (!memcmp(ignores[i], mac, 6)) return true;
  return false;
}

bool Detector::ignore(const uint8_t mac[6]) {
  if (isIgnored(mac)) return true;
  if (ignoreCount >= kIgnores) return false;
  memcpy(ignores[ignoreCount++], mac, 6);
  return true;
}

void Detector::observe(const uint8_t mac[6], const Match& m, int rssi, uint32_t now, Band band) {
  if (!m || isIgnored(mac)) return;
  Track* slot = nullptr;
  for (Track& t : tracks_) if (t.used && !memcmp(t.mac, mac, 6)) { slot = &t; break; }
  if (slot && now - slot->lastSeen > kHoldMs) { *slot = Track(); }
  if (!slot) {
    slot = &tracks_[0];
    for (Track& t : tracks_) {
      if (!t.used) { slot = &t; break; }
      if (now - t.lastSeen > now - slot->lastSeen) slot = &t;   // reuse the oldest
    }
    *slot = Track();
  }
  if (!slot->used) {
    slot->used = true;
    memcpy(slot->mac, mac, 6);
    slot->rssi = slot->slow = rssi;
  } else {
    slot->rssi += 0.35f * (rssi - slot->rssi);
    slot->slow += 0.08f * (rssi - slot->slow);
  }
  if (m.conf >= slot->match.conf) slot->match = m;
  if (m.signal) {
    if (!slot->signalled || now - slot->signalLast > 20000) slot->signalFirst = now;
    slot->signalled = true;
    slot->signalLast = now;
  }
  if (slot->hits < 0xFFFF) slot->hits++;
  if (band != Band::None) slot->band = band;
  slot->lastSeen = now;
}

bool Detector::alerts(const Track& t) const {
  if (isCamera(t.match.vendor) && !cfg.flockAlerts) return false;
  uint8_t conf = adjustedConf(t.match, cfg);
  // A strong identifier alerts at once; a middling one must be heard twice.
  return conf >= alertThreshold(cfg) && (conf >= 75 || t.hits >= 2);
}

int Detector::blips(Blip* out, int max, uint32_t now) const {
  int n = 0;
  for (const Track& t : tracks_) {
    if (!t.used || n >= max || now - t.lastSeen > kHoldMs || isIgnored(t.mac)) continue;
    bool cam = isCamera(t.match.vendor);
    bool drone = t.match.vendor == Vendor::Drone;
    if (cam && !cfg.flockAlerts) continue;
    uint32_t h = 2166136261u;       // spread devices around the scope by address
    for (uint8_t b : t.mac) h = (h ^ b) * 16777619u;
    out[n].angle = (h ^ h >> 15) % 360;
    out[n].level = levelFor(t.rssi);
    out[n].kind = !alerts(t) ? BlipKind::Weak : drone ? BlipKind::Drone : cam ? BlipKind::Camera
                  : t.rssi >= closeRssi(cfg) ? BlipKind::Close : BlipKind::Police;
    const bool sig = signalActive(t, now);
    out[n].icon = out[n].kind == BlipKind::Weak ? BlipIcon::Dot
                  : drone ? BlipIcon::Drone : sig ? BlipIcon::Car : cam ? BlipIcon::Camera : BlipIcon::Officer;
    n++;
  }
  return n;
}

int Detector::list(Track* out, int max, uint32_t now) const {
  int n = 0;
  for (const Track& t : tracks_) {
    if (!t.used || now - t.lastSeen > kHoldMs || isIgnored(t.mac)) continue;
    if (isCamera(t.match.vendor) && !cfg.flockAlerts) continue;
    int i = n < max ? n : max;
    for (; i > 0 && out[i - 1].rssi < t.rssi; i--) if (i < max) out[i] = out[i - 1];
    if (i < max) { out[i] = t; out[i].signal = signalActive(t, now); if (n < max) n++; }
  }
  return n;
}

bool signalActive(const Track& t, uint32_t now) {
  return t.signalled && now - t.signalLast <= 8000 && t.signalLast - t.signalFirst <= 40000;
}

const char* trackName(const Track& t) { return t.signal ? "Axon Signal" : vendorName(t.match.vendor); }

Trend trendOf(const Track& t) {
  if (t.hits < 5) return Trend::Unknown;
  const float gap = t.rssi - t.slow;
  return gap > 2.5f ? Trend::Closing : gap < -2.5f ? Trend::Leaving : Trend::Steady;
}

void distanceBand(float rssi, int& nearFt, int& farFt) {
  // Near: a weak transmitter with a lot in the way. Far: a strong one in the open.
  float a = 3.28f * powf(10, (-59 - rssi) / 30), b = 3.28f * powf(10, (-50 - rssi) / 20);
  nearFt = a < 5 ? 5 : a > 900 ? 900 : (int)a;
  farFt = b < 10 ? 10 : b > 1000 ? 1000 : (int)b;
}

Status Detector::evaluate(uint32_t now) {
  Status s;
  const int closeAt = closeRssi(cfg);
  uint8_t possibleConf = 0;
  bool close = false;
  for (Track& t : tracks_) {
    if (!t.used) continue;
    uint32_t age = now - t.lastSeen;
    if (age > kHoldMs || isIgnored(t.mac)) { t = Track(); continue; }
    const bool cam = isCamera(t.match.vendor);
    if (cam && !cfg.flockAlerts) continue;
    if (!alerts(t)) {
      uint8_t conf = adjustedConf(t.match, cfg);
      if (conf > possibleConf) { possibleConf = conf; s.possible = t.match.vendor; }
      continue;
    }
    if (cam) {
      if (!s.hasCamera || t.rssi > s.camera.rssi) { s.camera = t; s.hasCamera = true; }
      continue;
    }
    int limit = state_ == State::Close ? closeAt - 6 : closeAt;  // stops flicker at the edge
    if (t.hits >= 2 && t.rssi >= limit && age <= kCloseHoldMs) close = true;
    const bool signal = signalActive(t, now);                    // outranks a merely stronger device
    if (!s.hasBest || (signal != s.best.signal ? signal : t.rssi > s.best.rssi)) { s.best = t; s.best.signal = signal; s.hasBest = true; }
  }
  if (s.hasBest) {
    s.state = close ? State::Close : State::Detected;
    s.level = levelFor(s.best.rssi);
  }
  if (s.hasCamera) s.cameraLevel = levelFor(s.camera.rssi);
  state_ = s.state;
  return s;
}

uint8_t levelFor(float r) {
  float v = (r + 95.0f) * 2.0f;     // -95 dBm = 0, -45 dBm = 100
  return v < 0 ? 0 : v > 100 ? 100 : (uint8_t)v;
}

uint32_t beepInterval(State s, uint8_t level) {
  if (s == State::Clear) return 0;
  if (s == State::Close) return level >= 80 ? 140 : 220;
  return 1600 - 10u * level;        // 1.6 s when faint
}

uint8_t ledPower(uint8_t level) {
  if (level > 100) level = 100;
  return 8 + 92u * level * level / 10000;   // squared, because eyes see dim steps more
}

uint32_t ledInterval(uint8_t level) {
  if (level > 100) level = 100;
  return 500 - 33u * level / 10;
}

}  // namespace ps
