#include "radio.h"
#include <Arduino.h>

#ifdef PS_EMULATOR
void radioBegin() {}
void radioLoop(uint32_t) {}
bool radioNext(Sighting&) { return false; }
uint32_t radioPackets() { return 0; }
bool radioPhone(uint8_t&, uint32_t) { return false; }
#else

#include <NimBLEDevice.h>
#include <esp_wifi.h>
#include <esp_event.h>
#include "clock.h"

static QueueHandle_t queue;
static volatile uint32_t packets;
// 1, 6 and 11 carry most traffic, so they are visited most often.
static const uint8_t kChannels[] = {1, 6, 11, 2, 6, 1, 11, 3, 6, 1, 11, 4, 6, 1, 11, 5,
                                    6, 1, 11, 7, 6, 1, 11, 8, 6, 1, 11, 9, 6, 1, 11, 10};

static void post(const uint8_t* mac, const ps::Match& m, int rssi, ps::Band band) {
  Sighting s;
  memcpy(s.mac, mac, 6);
  s.match = m;
  s.rssi = rssi < -127 ? -127 : rssi > 0 ? 0 : rssi;
  s.band = band;
  xQueueSend(queue, &s, 0);           // dropped if full; another packet will follow
}

// --- companion link, receive only (the board never transmits) ---
static volatile uint8_t gPhoneStatus;
static volatile uint32_t gPhoneSeen;

// The phone app broadcasts manufacturer data FF FF 'P' 'S' 'C' 'O' <status> [<localEpoch:4 LE>].
// The epoch (if present) sets our wall-clock; the status byte carries the phone's siren flag.
static bool phoneBeacon(const uint8_t* p, size_t len, uint8_t& st, uint32_t& epoch) {
  epoch = 0;
  for (size_t i = 0; i + 1 < len;) {
    uint8_t n = p[i];
    if (!n || i + 1 + n > len) break;
    if (p[i + 1] == 0xFF && n >= 8 && p[i + 2] == 0xFF && p[i + 3] == 0xFF &&
        p[i + 4] == 'P' && p[i + 5] == 'S' && p[i + 6] == 'C' && p[i + 7] == 'O') {
      st = p[i + 8];
      if (n >= 12)
        epoch = (uint32_t)p[i + 9] | (uint32_t)p[i + 10] << 8 | (uint32_t)p[i + 11] << 16 | (uint32_t)p[i + 12] << 24;
      return true;
    }
    i += 1 + n;
  }
  return false;
}

class ScanCallbacks : public NimBLEAdvertisedDeviceCallbacks {
  void onResult(NimBLEAdvertisedDevice* d) override {
    packets++;
    const uint8_t* pl = d->getPayload();
    size_t pll = d->getPayloadLength();
    uint8_t st;
    uint32_t ep;
    if (phoneBeacon(pl, pll, st, ep)) {        // the phone, not a detectable device
      gPhoneStatus = st;
      gPhoneSeen = millis();
      if (ep) clockSet(ep);
      return;
    }
    NimBLEAddress addr = d->getAddress();
    const uint8_t* le = addr.getNative();
    uint8_t mac[6];
    for (int i = 0; i < 6; i++) mac[i] = le[5 - i];
    ps::Match m = ps::matchBle(mac, pl, pll);
    if (m) post(mac, m, d->getRSSI(), ps::Band::Ble);
  }
};
static ScanCallbacks callbacks;

static void onWifi(void* buf, wifi_promiscuous_pkt_type_t type) {
  if (type != WIFI_PKT_MGMT && type != WIFI_PKT_DATA) return;
  packets++;
  const wifi_promiscuous_pkt_t* p = (const wifi_promiscuous_pkt_t*)buf;
  size_t len = p->rx_ctrl.sig_len;
  if (len < 28) return;
  uint8_t mac[6];
  ps::Match m = ps::matchWifi(p->payload, len - 4, type == WIFI_PKT_MGMT, mac);
  if (m) post(mac, m, p->rx_ctrl.rssi, ps::Band::Wifi);
}

// The ESP32-S3 shares one 2.4 GHz radio between Wi-Fi capture and the BLE scan. Running both at once
// is unstable under heavy traffic: the coexistence arbiter eventually wedges and the display freezes.
// So we time-slice. Each phase owns the radio alone: capture Wi-Fi with the BLE scan stopped, then
// scan BLE with Wi-Fi capture off, and swap every kPhaseMs. Tracks are held long enough that a device
// seen in one phase stays on screen through the next.
static const uint32_t kPhaseMs = 2000;  // shorter phases: the companion link (phone status/siren relay) lands sooner
static bool blePhase;                   // false = Wi-Fi capture phase, true = BLE scan phase
static uint32_t phaseAt;

// Until the phone sets the clock (only in the first ~30 s after boot), bias toward BLE so the time
// sync lands fast; after that, or once synced, return to a balanced split so Wi-Fi detection isn't
// starved when no phone is paired.
static bool syncBias() { return !clockSynced() && millis() < 30000; }
static uint32_t wifiPhaseMs() { return syncBias() ? 1000 : kPhaseMs; }
static uint32_t blePhaseMs()  { return syncBias() ? 3500 : kPhaseMs; }

void radioBegin() {
  queue = xQueueCreate(48, sizeof(Sighting));

  esp_event_loop_create_default();
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&cfg));
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
  esp_wifi_set_mode(WIFI_MODE_NULL);  // no station, no access point: receive only
  ESP_ERROR_CHECK(esp_wifi_start());
  esp_wifi_set_ps(WIFI_PS_MIN_MODEM); // required while the Bluetooth controller is also up
  wifi_promiscuous_filter_t f = {};
  f.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA;
  esp_wifi_set_promiscuous_filter(&f);
  esp_wifi_set_promiscuous_rx_cb(onWifi);

  NimBLEDevice::init("");
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->setAdvertisedDeviceCallbacks(&callbacks, true);
  scan->setActiveScan(false);         // passive: sends no scan requests
  scan->setDuplicateFilter(false);
  scan->setMaxResults(0);
  scan->setInterval(100);
  scan->setWindow(90);                // BLE owns the airtime during its phase

  esp_wifi_set_promiscuous(true);     // start in the Wi-Fi phase; BLE scan stays stopped
  blePhase = false;
  phaseAt = millis();
}

void radioLoop(uint32_t now) {
  static uint32_t hop;
  static uint8_t i;
  NimBLEScan* scan = NimBLEDevice::getScan();
  if (!blePhase) {
    if (now - hop >= 250) {           // Wi-Fi phase: hop channels
      hop = now;
      i = (i + 1) % sizeof(kChannels);
      esp_wifi_set_channel(kChannels[i], WIFI_SECOND_CHAN_NONE);
    }
    if (now - phaseAt >= wifiPhaseMs()) {  // hand the radio to BLE
      esp_wifi_set_promiscuous(false);
      scan->start(0, nullptr, false);
      blePhase = true;
      phaseAt = now;
    }
  } else if (now - phaseAt >= blePhaseMs()) {   // BLE phase done: hand the radio back to Wi-Fi
    scan->stop();
    esp_wifi_set_promiscuous(true);
    blePhase = false;
    phaseAt = now;
  }
}

bool radioNext(Sighting& s) { return xQueueReceive(queue, &s, 0) == pdTRUE; }
uint32_t radioPackets() { return packets; }

// The phone's last status byte, if its beacon was heard within the last few seconds.
bool radioPhone(uint8_t& status, uint32_t now) {
  if (!gPhoneSeen || now - gPhoneSeen > 6000) return false;
  status = gPhoneStatus;
  return true;
}
#endif
