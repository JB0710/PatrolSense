#include "radio.h"
#include <Arduino.h>

#ifdef PS_EMULATOR
void radioBegin() {}
void radioLoop(uint32_t) {}
bool radioNext(Sighting&) { return false; }
uint32_t radioPackets() { return 0; }
#else

#include <NimBLEDevice.h>
#include <esp_wifi.h>
#include <esp_event.h>

static QueueHandle_t queue;
static volatile uint32_t packets;
// 1, 6 and 11 carry most traffic, so they are visited most often.
static const uint8_t kChannels[] = {1, 6, 11, 2, 6, 1, 11, 3, 6, 1, 11, 4, 6, 1, 11, 5,
                                    6, 1, 11, 7, 6, 1, 11, 8, 6, 1, 11, 9, 6, 1, 11, 10};

static void post(const uint8_t* mac, const ps::Match& m, int rssi) {
  Sighting s;
  memcpy(s.mac, mac, 6);
  s.match = m;
  s.rssi = rssi < -127 ? -127 : rssi > 0 ? 0 : rssi;
  xQueueSend(queue, &s, 0);           // dropped if full; another packet will follow
}

class ScanCallbacks : public NimBLEAdvertisedDeviceCallbacks {
  void onResult(NimBLEAdvertisedDevice* d) override {
    packets++;
    NimBLEAddress addr = d->getAddress();
    const uint8_t* le = addr.getNative();
    uint8_t mac[6];
    for (int i = 0; i < 6; i++) mac[i] = le[5 - i];
    ps::Match m = ps::matchBle(mac, d->getPayload(), d->getPayloadLength());
    if (m) post(mac, m, d->getRSSI());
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
  if (m) post(mac, m, p->rx_ctrl.rssi);
}

void radioBegin() {
  queue = xQueueCreate(48, sizeof(Sighting));

  esp_event_loop_create_default();
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  ESP_ERROR_CHECK(esp_wifi_init(&cfg));
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
  esp_wifi_set_mode(WIFI_MODE_NULL);  // no station, no access point: receive only
  ESP_ERROR_CHECK(esp_wifi_start());
  esp_wifi_set_ps(WIFI_PS_MIN_MODEM); // required when Bluetooth shares the radio
  wifi_promiscuous_filter_t f = {};
  f.filter_mask = WIFI_PROMIS_FILTER_MASK_MGMT | WIFI_PROMIS_FILTER_MASK_DATA;
  esp_wifi_set_promiscuous_filter(&f);
  esp_wifi_set_promiscuous_rx_cb(onWifi);
  esp_wifi_set_promiscuous(true);

  NimBLEDevice::init("");
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->setAdvertisedDeviceCallbacks(&callbacks, true);
  scan->setActiveScan(false);         // passive: sends no scan requests
  scan->setDuplicateFilter(false);
  scan->setMaxResults(0);
  scan->setInterval(100);
  scan->setWindow(65);                // leaves about a third of the airtime for Wi-Fi
  scan->start(0, nullptr, false);
}

void radioLoop(uint32_t now) {
  static uint32_t hop, check;
  static uint8_t i;
  if (now - hop >= 250) {
    hop = now;
    i = (i + 1) % sizeof(kChannels);
    esp_wifi_set_channel(kChannels[i], WIFI_SECOND_CHAN_NONE);
  }
  if (now - check >= 2000) {
    check = now;
    NimBLEScan* scan = NimBLEDevice::getScan();
    if (!scan->isScanning()) scan->start(0, nullptr, false);
  }
}

bool radioNext(Sighting& s) { return xQueueReceive(queue, &s, 0) == pdTRUE; }
uint32_t radioPackets() { return packets; }
#endif
