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
// CONTROL: the board also listens on its UART (the pins wired to the Flipper GPIO
// header) for a single-character command, so the PatrolSense Flipper app can turn the
// Wi-Fi test on/off and pick one beacon at a time:
//   '0' off (default on boot)   '1' Axon body cam   '2' Axon hotspot
//   '3' Flock camera            '4' Vehicle router  '5' Drone (Wi-Fi Remote ID)
//   '6' all beacons
// You can send the same characters from the Arduino Serial Monitor to drive it by hand.
//
// LED (addressable RGB on GPIO18): solid green when powered and idle, flashing red while a
// Wi-Fi test is transmitting. If your board's LED stays dark, change LED_PIN below to 12.
//
// Flash with the Arduino IDE: board "ESP32S2 Dev Module" (same settings you used before),
// then open the Serial Monitor at 115200. Keep it near the device under test. One beacon
// per network, cycled on channels 1, 6 and 11.

#include <WiFi.h>
#include <esp_wifi.h>

// Addressable RGB status LED. GPIO18 on the Flipper Wi-Fi dev board and most ESP32-S2
// dev boards; a few boards wire it to GPIO12 instead, so change this if the LED stays dark.
#define LED_PIN 18

struct Fake { const char* ssid; uint8_t bssid[6]; const char* note; const uint8_t* ie; int ieLen; };

// Drone Remote ID (ASTM F3411) as a Wi-Fi vendor-specific element: OUI FA:0B:BC, type 0x0D.
// PatrolSense looks for exactly this element in beacons, so a short message is enough.
static const uint8_t odid_ie[] = {
  0xDD, 0x0A, 0xFA, 0x0B, 0xBC, 0x0D,  // Vendor element, len 10: OUI FA:0B:BC + ASTM type 0x0D
  0x00, 0x00, 0x02, 0x00, 0x00, 0x00,  // short ODID Basic ID message
};

// Each name, MAC or element matches a PatrolSense signature. The "-TEST" names make clear these are not real.
// The command byte '1'..'5' selects one entry by its position in this list; '6' sends all of them.
static const Fake kList[] = {
  {"AB3-TEST01",    {0x00, 0x25, 0xDF, 0x10, 0x20, 0x01}, "Axon body camera Wi-Fi (name + Axon MAC)"},
  {"AXON-TEST",     {0x00, 0x25, 0xDF, 0x10, 0x20, 0x02}, "Axon device hotspot"},
  {"Flock-TE5701",  {0xB4, 0x1E, 0x52, 0x10, 0x20, 0x03}, "Flock camera setup AP"},
  {"PS-ROUTER-TEST",{0x00, 0x30, 0x44, 0x10, 0x20, 0x04}, "Vehicle-router MAC (turn Router alerts on to see it)"},
  {"DRONE-TEST",    {0x06, 0x05, 0x04, 0x03, 0x02, 0x01}, "Drone Remote ID over Wi-Fi (vendor element)", odid_ie, sizeof(odid_ie)},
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

// Commands can arrive on two paths, so we listen on both:
//  - Serial          : the native USB (Arduino Serial Monitor), when USB CDC On Boot is enabled.
//  - CmdSerial (UART1): the Flipper GPIO link. On the Flipper Wi-Fi dev board the Flipper's TX reaches
//    the ESP32-S2 on GPIO44 (UART0 RX). We read it RX-only on a separate UART so there's no TX pin
//    conflict, which makes the Flipper menu work regardless of the USB CDC On Boot setting.
HardwareSerial CmdSerial(1);

// 0 = off. 1..kCount = one beacon by list position. kCount+1 = all beacons.
// Default is OFF so you can test one detection method at a time: the board stays idle on power-up and
// only transmits the beacon the Flipper selects (or '6' for all). Send a UART command '1'..'6' to start,
// '0' to stop. (If you run the board standalone with no controller, send '6' from the Serial Monitor.)
static const int MODE_OFF = 0;
static const int MODE_ALL = kCount + 1;
static int gMode = MODE_OFF;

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
  if (f.ie) { memcpy(pkt + n, f.ie, f.ieLen); n += f.ieLen; }   // optional vendor element (drone Remote ID)
  esp_wifi_80211_tx(WIFI_IF_AP, pkt, n, false);
}

static void reportMode() {
  if (gMode == MODE_OFF)      Serial.println("MODE 0: off (no test beacons)");
  else if (gMode == MODE_ALL) Serial.println("MODE 6: all beacons");
  else Serial.printf("MODE %d: %s (%s)\n", gMode, kList[gMode - 1].ssid, kList[gMode - 1].note);
}

// Read any pending command bytes from USB or the Flipper UART. '0'..'6' set the mode.
static void applyCmd(int c) {
  if (c >= '0' && c <= '0' + MODE_ALL) { gMode = c - '0'; reportMode(); }
}
static void pollCommands() {
  while (Serial.available())    applyCmd(Serial.read());
  while (CmdSerial.available()) applyCmd(CmdSerial.read());
}

// ---- RGB status LED (addressable, on LED_PIN). Defined here, after struct Fake, so the
// Arduino auto-prototype pass doesn't emit beacon()'s prototype before Fake is known. ----

static void ledGreen() { neopixelWrite(LED_PIN, 0, 40, 0); }   // powered and idle

// Call repeatedly while transmitting; blinks the LED red at about 2.5 Hz.
static void ledTxBlink() {
  static uint32_t last = 0;
  static bool on = false;
  uint32_t now = millis();
  if(now - last >= 200) { last = now; on = !on; neopixelWrite(LED_PIN, on ? 90 : 0, 0, 0); }
}

void setup() {
  Serial.begin(115200);
  CmdSerial.begin(115200, SERIAL_8N1, 44, -1);     // RX-only on GPIO44 (Flipper UART link); no TX pin to avoid conflict
  delay(300);
  WiFi.mode(WIFI_MODE_APSTA);
  WiFi.softAP("PS-TESTER", nullptr, 6);            // a real AP must be up before raw frames are allowed
  esp_wifi_set_ps(WIFI_PS_NONE);
  Serial.println("\nPatrolSense Wi-Fi tester (ESP32-S2). Transmit only, test networks only.");
  Serial.println("Commands: 0 off  1 Axon-cam  2 Axon-hotspot  3 Flock  4 Router  5 Drone  6 all");
  for (int i = 0; i < kCount; i++) Serial.printf("  %d  %-15s %s\n", i + 1, kList[i].ssid, kList[i].note);
  reportMode();                                    // starts Off
  ledGreen();                                      // green = powered and idle
}

void loop() {
  pollCommands();
  if (gMode == MODE_OFF) { ledGreen(); delay(50); return; }   // off: green, send nothing

  static const uint8_t channels[] = {1, 6, 11};
  for (uint8_t c : channels) {
    esp_wifi_set_channel(c, WIFI_SECOND_CHAN_NONE);
    for (int round = 0; round < 12; round++) {     // ~1.2 s per channel, so a phone scan catches it
      pollCommands();                              // stay responsive to new commands mid-cycle
      if (gMode == MODE_OFF) { ledGreen(); return; }  // an off command arrived
      if (gMode == MODE_ALL) { for (int i = 0; i < kCount; i++) beacon(kList[i], c); }
      else                   { beacon(kList[gMode - 1], c); }
      ledTxBlink();                                // red flash while transmitting
      delay(100);
    }
  }
}
