// PatrolSense Wi-Fi tester, for the Flipper Zero Wi-Fi dev board (ESP32-S2).
//
// TRANSMIT ONLY. It broadcasts a few Wi-Fi beacon frames whose network names and MAC
// addresses match the signatures PatrolSense watches for, so you can confirm the Wi-Fi
// path lights up on the ESP32-DIV, the Windows app and the Android app. It is NOT a
// jammer: it only advertises test networks, the same thing any Wi-Fi access point does.
//
// The ESP32-S2 has no Bluetooth, so this exercises the Wi-Fi path only. Most police
// equipment is heard over Bluetooth, so also run ble_beacon_esp32 on a Bluetooth-capable
// board to test the main detections.
//
// Flash with the Arduino IDE: board "ESP32S2 Dev Module", then open the Serial Monitor
// at 115200. Keep it near the device under test. One beacon per network, cycled on
// channels 1, 6 and 11. Turn the tester off when you are done.

#include <WiFi.h>
#include <esp_wifi.h>

struct Fake { const char* ssid; uint8_t bssid[6]; const char* note; };

// Each name or MAC matches a PatrolSense signature. The "-TEST" names make clear these are not real.
static const Fake kList[] = {
  {"AB3-TEST01",    {0x00, 0x25, 0xDF, 0x10, 0x20, 0x01}, "Axon body camera Wi-Fi (name + Axon MAC)"},
  {"AXON-TEST",     {0x00, 0x25, 0xDF, 0x10, 0x20, 0x02}, "Axon device hotspot"},
  {"Flock-TE5701",  {0xB4, 0x1E, 0x52, 0x10, 0x20, 0x03}, "Flock camera setup AP"},
  {"PS-ROUTER-TEST",{0x00, 0x30, 0x44, 0x10, 0x20, 0x04}, "Vehicle-router MAC (turn Router alerts on to see it)"},
};
static const int kCount = sizeof(kList) / sizeof(kList[0]);

// A standard beacon frame. Only the source/BSSID (offsets 10 and 16) and the SSID (from 38) change.
static uint8_t head[38] = {
  0x80, 0x00, 0x00, 0x00,                          // management, beacon
  0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF,              // to: broadcast
  0x00, 0x25, 0xDF, 0x00, 0x00, 0x01,              // from  (overwritten)
  0x00, 0x25, 0xDF, 0x00, 0x00, 0x01,              // BSSID (overwritten)
  0x00, 0x00,                                      // sequence
  0x83, 0x51, 0xF7, 0x8F, 0x0F, 0x00, 0x00, 0x00,  // timestamp
  0x64, 0x00,                                      // beacon interval
  0x01, 0x04,                                      // capabilities (ESS)
  0x00, 0x00,                                      // SSID tag: type 0, length set below
};
// Supported rates, then the DS channel (last byte, set per channel).
static uint8_t tail[] = { 0x01, 0x08, 0x82, 0x84, 0x8B, 0x96, 0x24, 0x30, 0x48, 0x6C, 0x03, 0x01, 0x06 };

static uint8_t pkt[128];

static void beacon(const Fake& f, uint8_t channel) {
  memcpy(pkt, head, sizeof(head));
  memcpy(pkt + 10, f.bssid, 6);
  memcpy(pkt + 16, f.bssid, 6);
  int sl = strlen(f.ssid);
  pkt[37] = sl;
  memcpy(pkt + 38, f.ssid, sl);
  int n = 38 + sl;
  memcpy(pkt + n, tail, sizeof(tail));
  pkt[n + sizeof(tail) - 1] = channel;             // DS parameter: current channel
  n += sizeof(tail);
  esp_wifi_80211_tx(WIFI_IF_AP, pkt, n, false);
}

void setup() {
  Serial.begin(115200);
  delay(300);
  WiFi.mode(WIFI_MODE_APSTA);
  WiFi.softAP("PS-TESTER", nullptr, 6);            // a real AP must be up before raw frames are allowed
  esp_wifi_set_ps(WIFI_PS_NONE);
  Serial.println("\nPatrolSense Wi-Fi tester (ESP32-S2). Transmit only, test networks only.");
  for (int i = 0; i < kCount; i++) Serial.printf("  %-15s %s\n", kList[i].ssid, kList[i].note);
}

void loop() {
  static const uint8_t channels[] = {1, 6, 11};
  for (uint8_t c : channels) {
    esp_wifi_set_channel(c, WIFI_SECOND_CHAN_NONE);
    for (int round = 0; round < 12; round++) {     // ~1.2 s per channel, so a phone scan catches it
      for (int i = 0; i < kCount; i++) beacon(kList[i], c);
      delay(100);
    }
  }
}
