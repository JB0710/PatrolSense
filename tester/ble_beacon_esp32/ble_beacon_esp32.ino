// PatrolSense Bluetooth tester, for any Bluetooth-capable ESP32 (ESP32, S3, C3...).
//
// TRANSMIT ONLY. It advertises, one at a time, Bluetooth signals built to match what
// PatrolSense looks for, so you can confirm the main detections on the ESP32-DIV, the
// Windows app and the Android app. It is NOT a jammer and connects to nothing.
//
// Your ESP32-DIV (ESP32-S3) can run this to test the phone and Windows apps: flash this,
// watch the apps, then reflash PatrolSense from the web installer. The Flipper's Wi-Fi
// dev board is an ESP32-S2 and has no Bluetooth, so it cannot run this one; use
// wifi_beacon_esp32s2 there instead.
//
// Flash with the Arduino IDE (ESP32 Arduino core; uses its bundled BLE library). Open the
// Serial Monitor at 115200. It cycles every 8 seconds:
//   1. Axon body camera   -> "Axon", about 80% match
//   2. Axon Signal         -> "AXON SIGNAL" banner (a light bar or other trigger)
//   3. Flock camera        -> "Flock camera"
//   4. Drone (Remote ID)   -> "Drone"
// Turn the tester off when you are done.

#include <BLEDevice.h>
#include <BLEAdvertising.h>

static BLEAdvertising* adv;

static void axonCamera() {
  BLEAdvertisementData d;
  d.setFlags(0x06);
  // Company ID 0x034D (TASER/Axon), little-endian, plus a short payload.
  d.setManufacturerData(std::string("\x4D\x03\x01\x02", 4));
  // One of Axon's 16-bit service UUIDs.
  d.setCompleteServices(BLEUUID((uint16_t)0xFE6C));
  adv->setAdvertisementData(d);
}

static void axonSignal() {
  BLEAdvertisementData d;
  d.setFlags(0x06);
  // Service data under UUID 0xFE6C with a 24-byte message: the shape of an Axon Signal broadcast.
  std::string payload(24, '\0');
  for (int i = 0; i < 24; i++) payload[i] = (char)(i + 1);
  d.setServiceData(BLEUUID((uint16_t)0xFE6C), payload);
  adv->setAdvertisementData(d);
}

static void flockCamera() {
  BLEAdvertisementData d;
  d.setFlags(0x06);
  d.setName("Penguin-0123456789");                 // a Flock battery-pack name
  d.setManufacturerData(std::string("\xC8\x09\x01", 3));   // Flock company ID 0x09C8
  adv->setAdvertisementData(d);
}

static void drone() {
  BLEAdvertisementData d;
  d.setFlags(0x06);
  // Service data under UUID 0xFFFA, starting with the ODID app code 0x0D: a drone Remote ID broadcast.
  std::string payload;
  payload += (char)0x0D;                            // ODID application code
  payload += (char)0x00;                            // Basic ID message header (type 0, version 0)
  payload += (char)0x02;                            // UA type
  payload += "1596F4T1234567";                      // a sample serial number
  d.setServiceData(BLEUUID((uint16_t)0xFFFA), payload);
  adv->setAdvertisementData(d);
}

void setup() {
  Serial.begin(115200);
  delay(300);
  BLEDevice::init("");
  adv = BLEDevice::getAdvertising();
  adv->setMinInterval(0x50);
  adv->setMaxInterval(0xA0);
  Serial.println("\nPatrolSense Bluetooth tester. Transmit only, test signals only.");
}

void loop() {
  static const struct { const char* name; void (*set)(); } modes[] = {
    {"Axon body camera", axonCamera}, {"Axon Signal", axonSignal}, {"Flock camera", flockCamera}, {"Drone (Remote ID)", drone},
  };
  for (auto& m : modes) {
    adv->stop();
    m.set();
    adv->start();
    Serial.printf("advertising: %s\n", m.name);
    delay(8000);
  }
}
