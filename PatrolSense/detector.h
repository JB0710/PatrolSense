// Detection logic. Plain C++ with no hardware calls, so it runs in the PC tests.
#pragma once
#include <stdint.h>
#include <stddef.h>

namespace ps {

enum class State : uint8_t { Clear, Detected, Close };
enum class Region : uint8_t { Kansas, AllUS };
enum class Band : uint8_t { None, Ble, Wifi };     // which radio heard a detection
enum class Vendor : uint8_t { None, Axon, WatchGuard, DigitalAlly, Motorola, Utility,
                              Vievu, Icop, MobileVision, IntlPolice, ProVision, Zepcam, Router, Flock, FlockAudio, Drone,
                              Glasses, Gunshot, Alpr, Radio };

struct Match {
  Vendor vendor = Vendor::None;
  uint8_t conf = 0;                 // 0-100, before the region adjustment
  bool signal = false;              // looks like an Axon Signal broadcast
  explicit operator bool() const { return vendor != Vendor::None; }
};

struct Config {
  Region region = Region::Kansas;
  uint8_t sensitivity = 1;          // 0 low, 1 normal, 2 high
  uint8_t closeRange = 1;           // 0 near, 1 normal, 2 far
  bool routerAlerts = false;
  bool flockAlerts = true;
};

const char* vendorName(Vendor v);
bool isCamera(Vendor v);            // roadside equipment, not an officer or a car
uint8_t adjustedConf(const Match& m, const Config& c);
uint8_t alertThreshold(const Config& c);
int closeRssi(const Config& c);

Match matchMac(const uint8_t mac[6]);                       // mac[0] is the first printed byte
Match matchBle(const uint8_t mac[6], const uint8_t* adv, size_t len);
Match matchSsid(const char* ssid, size_t len);
// Parses a raw 802.11 frame. Fills mac with the transmitter address on a match.
Match matchWifi(const uint8_t* frame, size_t len, bool mgmt, uint8_t mac[6]);

struct Track {
  bool used = false;
  uint8_t mac[6] = {0};
  Match match;
  float rssi = -100;
  float slow = -100;                // lags behind rssi, so the gap shows the trend
  uint16_t hits = 0;
  uint32_t lastSeen = 0;
  bool signalled = false;
  uint32_t signalFirst = 0, signalLast = 0;
  bool signal = false;              // filled in by evaluate() and list()
  Band band = Band::None;           // which radio heard it (Wi-Fi / Bluetooth)
};

// Axon Signal tells nearby cameras to record when a light bar comes on, or for
// other triggers, and lasts 30 seconds. Anything that keeps sending the same
// message for longer isn't a trigger, so it goes back to being plain Axon.
bool signalActive(const Track& t, uint32_t now);
const char* trackName(const Track& t);

struct Status {
  State state = State::Clear;
  bool hasBest = false;
  Track best;
  uint8_t level = 0;                // 0-100 signal strength
  Vendor possible = Vendor::None;   // weak match, shown but silent
  bool hasCamera = false;           // a Flock device, kept apart from the police state
  Track camera;
  uint8_t cameraLevel = 0;
};

enum class Trend : uint8_t { Unknown, Steady, Closing, Leaving };
Trend trendOf(const Track& t);
// A wide band in feet. Signal strength alone can't give a real distance.
void distanceBand(float rssi, int& nearFt, int& farFt);

enum class BlipKind : uint8_t { Weak, Police, Close, Camera, Drone };
enum class BlipIcon : uint8_t { Dot, Camera, Car, Officer, Drone };
struct Blip {
  uint16_t angle;                   // 0-359, fixed per device. NOT a bearing.
  uint8_t level;                    // 0-100 signal strength
  BlipKind kind;
  BlipIcon icon;
};

class Detector {
 public:
  static const int kTracks = 32, kIgnores = 32;
  static const uint32_t kHoldMs = 12000, kCloseHoldMs = 5000;
  Config cfg;
  void observe(const uint8_t mac[6], const Match& m, int rssi, uint32_t now, Band band = Band::None);
  Status evaluate(uint32_t now);
  int blips(Blip* out, int max, uint32_t now) const;
  int list(Track* out, int max, uint32_t now) const;    // strongest first
  bool ignore(const uint8_t mac[6]);
  bool isIgnored(const uint8_t mac[6]) const;
  void clearIgnores() { ignoreCount = 0; }
  void reset();
  uint8_t ignores[kIgnores][6];
  uint8_t ignoreCount = 0;
 private:
  bool alerts(const Track& t) const;
  Track tracks_[kTracks];
  State state_ = State::Clear;
};

uint8_t levelFor(float rssi);
// Gap between beeps in ms, or 0 for silence. Shorter as the signal gets stronger.
uint32_t beepInterval(State s, uint8_t level);
uint8_t ledPower(uint8_t level);        // percent of full brightness, 8-100
// Time between red/blue swaps. Never under 170 ms, which keeps it below three
// full flashes a second, the usual photosensitivity limit.
uint32_t ledInterval(uint8_t level);

}  // namespace ps
