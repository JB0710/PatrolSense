# PatrolSense Tester — Flipper Zero app

A **transmit-only** Flipper Zero app that advertises PatrolSense test beacons on the
Flipper's own BLE radio, so you can confirm the detections on your ESP32-DIV, the
Windows app, and the Android app.

It broadcasts a single, static advertisement at a time, built to match exactly what
PatrolSense looks for and nothing else. **It is not a jammer and not a BLE spammer** —
it floods nothing, connects to nothing, and only mimics the three devices below.

## What it sends

| Menu item          | Detector shows        | How it's built                                        |
|--------------------|-----------------------|-------------------------------------------------------|
| Axon body camera   | `Axon` (~80%)         | Manufacturer 0x034D + service UUID 0xFE6C             |
| Axon Signal        | `AXON SIGNAL` banner  | Service Data 0xFE6C, 24-byte message                  |
| Flock camera       | `Flock camera`        | Name `Penguin-…` + manufacturer 0x09C8                |
| Drone (Remote ID)  | `Drone`               | Service Data 0xFFFA + ODID app code 0x0D (ASTM F3411) |
| Cycle all          | each in turn          | Rotates the four every 6 seconds, hands-free          |

The Flipper main unit has **no Wi-Fi radio**, so the Wi-Fi SSID beacons stay on the
ESP32-S2 Wi-Fi board — use `../wifi_beacon_esp32s2` there.

## Using it

1. On the Flipper, make sure **Bluetooth is ON** (Settings → Bluetooth), or the
   beacon won't transmit.
2. Open **Apps → Bluetooth → PatrolSense Tester**.
3. Pick a beacon (it broadcasts until you press **Back**), or choose **Cycle all**.
4. Watch the PatrolSense device/app pick it up. Press **Back** to stop.

## Building it (Unleashed firmware)

Built with `ufbt` (the micro Flipper Build Tool):

```bash
python3 -m pip install --upgrade ufbt
# Target the Unleashed SDK:
ufbt update --channel=dev --index-url=https://up.unleashedflip.com/directory.json
# From inside this folder:
ufbt            # produces dist/patrolsense_tester.fap
ufbt launch     # build + copy to a connected Flipper and run it
```

Or drop `patrolsense_tester.fap` onto the Flipper's SD card under
`apps/Bluetooth/` with qFlipper.

> Requires the extra-beacon API, present in Unleashed (and official firmware ≥ 1.0).
> If a future SDK renames those calls, the three functions to check are
> `furi_hal_bt_extra_beacon_set_config / set_data / start`.
