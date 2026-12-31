# PatrolSense testers

Small transmit-only beacons that make PatrolSense light up, so you can confirm it works
without waiting to pass real police equipment. They only advertise test signals, the same
way an ordinary Wi-Fi access point or Bluetooth tag does. **Neither one jams or blocks
anything, and neither connects to anything.**

These sketches are built from published signature formats and have **not been tested on real
hardware**, so treat a first run as a shakedown. Turn a tester off when you are done.

## Which one to use

| Tester | Board | Tests |
|---|---|---|
| `ble_beacon_esp32` | Any Bluetooth-capable ESP32 (ESP32, S3, C3). Your ESP32-DIV can run it. | Bluetooth: Axon body camera, Axon Signal, Flock camera, Drone Remote ID |
| `wifi_beacon_esp32s2` | ESP32-S2, including the Flipper Zero Wi-Fi dev board | Wi-Fi: Axon and Flock Wi-Fi, vehicle-router MAC, Drone Remote ID (vendor element) |

A matching Flipper Zero app (`flipper_patrolsense`) runs the Bluetooth beacons — Axon, Axon
Signal, Flock, Drone — on the Flipper's own radio. The Flipper's main unit has no Wi-Fi, so to
test the Wi-Fi path flash `wifi_beacon_esp32s2` to its Wi-Fi dev board.

The Flipper Wi-Fi dev board is an ESP32-S2 and has **no Bluetooth**, so it can only run the
Wi-Fi tester. To test the Bluetooth detections, flash `ble_beacon_esp32` to a Bluetooth-capable
board. Your ESP32-DIV is one: flash the tester, watch the Windows or Android app react, then
reflash PatrolSense from <https://jb0710.github.io/PatrolSense/>.

## Flashing

Both are Arduino sketches. Install the ESP32 Arduino core, pick the matching board
(`ESP32S2 Dev Module` or your ESP32 board), flash, and open the Serial Monitor at 115200.
Keep the tester near the device under test.

## What you should see

- **Bluetooth tester:** the app cycles through "Axon" (~80% match), the amber "AXON SIGNAL"
  banner, "Flock camera", and "Drone", about 8 seconds each.
- **Wi-Fi tester:** within a scan or two, "Axon", "Flock camera" and "Drone" appear over Wi-Fi.
  The router entry only shows if you turn on **Router alerts** in Setup.

Drone Remote ID is read over both Bluetooth and Wi-Fi on the ESP32-DIV; the Windows and Android
apps read it over Bluetooth only.

If nothing shows: check Bluetooth is on (and, for the Wi-Fi tester, that Location is on for
the Windows or Android app), and that you are within a few feet.
