# PatrolSense for ESP32-DIV and Windows

An in-car alert that listens for Bluetooth and Wi-Fi from police body cameras and in-car video. It only listens and never transmits.

It can also flag Flock license plate cameras and drones that broadcast Remote ID. A [portable Windows version](#windows-version) and an [Android app](#android-version) bring the same detection to a tablet, laptop or phone.

**Clear means nothing was heard. It does not mean no police are nearby.** A car whose equipment is off, or uses signals this board can't hear, won't show. It is not a radar or laser detector.

![The Radar tab when clear, near a Flock camera, with a signal, up close and with Axon Signal, and the List tab](docs/screens.png)

## New in 1.7.0

- **Companion link.** Pair the Android or Windows app with the board and it relays what only the app can hear — a **siren** caught by the phone or PC microphone — to the ESP32-DIV, which beeps, shows a red **SIREN** banner and runs its lights. The app also sets the board's **clock** over the link, so the SD log can use real local time. The board stays listen-only: the link is one way, app to board, and the board still transmits nothing. Turn it on with **Pair with board** in the app's Setup.
- **Run in the background (Android).** A new setting keeps the phone scanning and relaying with the screen off or another app in front, using a foreground service. Grant "Allow all the time" location and the microphone when asked.
- **Cleaner board display.** The alert banner moved to the bottom so the radar scope is always fully visible, and it names the device in range (LEO Proximity, Emergency Vehicle, Flock Camera, Drone Detected, …) to match the apps. A small **WI-FI / BLUETOOTH** label shows which radio heard a detection. The LED bar is now a faster single-dot chase. The on-screen Mute/Ignore buttons were removed; the center button still mutes.
- **Matching app banners.** The Windows and Android alert banners now name the device the same way as the board, and the Windows radar uses the same detailed blip artwork (officer, car, camera, drone). The Windows app also drops the green Clear banner when nothing is in range, enlarging the scope.
- **Flipper Wi-Fi tester** now starts idle and transmits only the beacon you select, so each detection method can be tested on its own.

## New in 1.6.0

- **Drone detection.** Decodes drone Remote ID (ASTM F3411) — the identification beacon that nearly all current drones are required to broadcast. A drone shows as its own blip with a distinct alert, and the readout names it. The ESP32 reads it over **both Bluetooth and Wi-Fi**; the Windows and Android apps read it over **Bluetooth only**, because stock phones and the Windows scan API don't expose the drone data in Wi-Fi beacons. Older or deliberately non-compliant drones that don't broadcast won't show.
- The alert banner now stays on top of the radar scope instead of being clipped when the scope is enlarged, and the red proximity ring around close icons has been removed.

## New in 1.5.0

- Tactical-green radar with icon blips: a police car for an Axon Signal, an officer for a body camera, a camera for Flock. Weak or distant contacts stay as small dots.
- Settings to hide the status banner and the corner readouts (Trend/Signal/Tracked/Heard); hiding them enlarges the scope.
- The centre button mutes alerts from the Radar and List screens.
- Ships tuned to detect as much as possible: High sensitivity and vehicle-router alerts are on by default, with added Sierra Wireless and Peplink/Pepwave router prefixes. Expect more false alarms; dial sensitivity or router alerts back in Setup if it gets chatty.

## Install

1. Open **<https://jb0710.github.io/PatrolSense/>** in Chrome or Edge on a computer. Offline, download `docs/index.html` and open that instead.
2. Connect the board by USB, press **Install** and choose its port.

It picks the v1 or v2 firmware by itself. If the board doesn't answer, hold BOOT, tap RESET, release BOOT and try again. To go back to the stock firmware, use <https://cifertech.github.io/ESP32-DIV/>.

## Use

| State | Screen | LEDs (v2) | Sound (v2) |
|---|---|---|---|
| Clear | Green | Off | None |
| Flock nearby | Violet | Steady white | One two-note chime |
| Signal detected | Amber | Red and blue single-dot chase, faster as it gets stronger | Beeps, faster as it gets stronger |
| Close proximity | Red | Red and blue chase at its fastest | Rapid beeps |
| Axon Signal | Amber, or red when close | Same as above | Same as above |

**The scope.** Each dot is one device. Closer to the center means a stronger signal. **Its position around the circle is not a direction**, because the board can't sense where a signal comes from. Amber and red dots are police equipment, violet squares are Flock devices, a drone icon marks a Remote ID broadcast, and small grey dots are weak matches.

**Axon Signal** means a Bluetooth message that tells nearby Axon cameras to start recording. A patrol car can send it for 30 seconds when its light bar comes on, but other triggers send it too, so it is a hint that lights may be on, not proof. Axon rates its range at 30 feet or so. The match comes from published descriptions of the message (service data `FE6C`, 24 bytes) and **has not been checked against a real patrol car**. A device that sends it for more than 40 seconds is treated as ordinary Axon equipment.

Keep the LEDs out of view from outside the car. Red and blue flashing lights can be mistaken for police lights and may be illegal if other drivers can see them. **LED bar** in Setup switches to amber and red, or off.

**The readouts.** Trend compares the last few seconds with the ones before. Match is how sure the identification is, not how close it is. The distance bar is a wide guess from signal strength alone, so treat it as near, middling or far.

| Button | Radar | List | Setup |
|---|---|---|---|
| Left, Right | Change tab | Change tab | Change tab |
| Center | Mute until the signal clears | Ignore the chosen device from now on | Change the setting |
| Up, Down | | Choose a device | Choose a setting |

Everything also works by touch for switching tabs and on the List and Setup screens. The Radar tab no longer has on-screen Mute/Ignore buttons; the center button mutes. **Clear ignored** in Setup undoes every ignore. Turn on **Demo** in Setup to see a full approach without a real signal.

v1 boards have no buzzer or LEDs, and logging is v2 only.

## Battery meter

Top right. It turns red at 25% and shows a bolt while charging. The v2 can offer two sources, tried in order:

1. **The IP5306 charger chip**, if yours is the I2C version. It reports in 25% steps.
2. **The battery-sense pin.** The buzzer shares it and normally pulls the voltage too low to read.

A **?** means neither works on your board. The log says which source is in use. On the v2 it comes out of both USB ports, at 115200 baud. The v1 has no supported battery reading.

## Settings

- **Region:** Kansas favors Axon, WatchGuard and Digital Ally, and plays down Pro-Vision (mostly school buses) and Zepcam (European). All US treats every vendor by its standard score.
- **Sensitivity:** High also alerts on weak matches, such as Motorola radios used by businesses.
- **Close range:** the signal strength that counts as close: Near -55, Normal -65, Far -75 dBm.
- **Router alerts:** Cradlepoint vehicle routers. Off by default because buses and shops use them too.
- **Flock cameras:** alerts for Flock plate cameras and Raven audio sensors. They never count as police. Many Flock cameras no longer broadcast, so expect to miss a lot of them.
- **LED bar:** Red/blue, Amber/red or Off.
- **Log to SD card:** writes `patrolsense.csv` to the card. Times are since power-on because the board has no clock. The first partition must be FAT32. **NO SD** at the top of the screen means the card can't be read. It tries again every 20 seconds while nothing is nearby. `tools/sd_check.py` tests the card and slot from a PC.

Signal strength is only a rough guide to distance. Car bodies, buildings and antennas all change it.

## Windows version

![A siren heard by the Windows version](docs/windows.png)

Made for the Dell Pro Rugged 12 tablet, and runs on any 64-bit Windows 10 (2004 or later) or Windows 11 PC. Download the zip from [Releases](https://github.com/JB0710/PatrolSense/releases), unzip it and open `PatrolSense.exe`. Nothing is installed. Settings and logs stay in the same folder. The program isn't signed, so Windows may ask you to confirm it.

It runs full screen, and the outer edge flashes during an alert. Close it with the **Exit** button at the top right, which asks once to confirm so a stray touch while driving can't quit it. The flashing is bright, so keep it out of view from outside the car.

- **Bluetooth** does most of the work. Some Rugged 12 tablets are sold without it.
- **Wi-Fi** needs Location turned on in Windows, and only sees access points. Unlike the ESP32 version it isn't fully silent: Windows sends ordinary Wi-Fi scan requests. Turn it off in Setup if that matters.
- **Siren listening** uses the microphone. Sound is examined as it arrives and is never saved or sent. It knows the wail and the yelp. It does not look for two-tone (hi-lo) horns or the short phaser sound, and it can't tell direction or distance.
- **Pair with board** broadcasts the PC's status — a siren it hears, plus the time — to a nearby ESP32-DIV over Bluetooth, so the board can alert on a siren it has no microphone for. The PC otherwise stays listen-only.

In a test on the public [ESC-50](https://github.com/karolpiczak/ESC-50) recordings, siren listening caught 12 of 15 emergency vehicle sirens and wrongly reported 8 of 1,960 other five-second clips (cows, a cat, alarm clocks, a knock, a vacuum cleaner). Its limits were tuned on those same recordings, so expect worse on the road. It has not been tested in a moving car. Closed windows and road noise shorten its reach a lot, and music, films, car alarms and sirens on the radio can set it off. **Use your mirrors and ears first.**

## Android version

The same detector as a phone app, built from the same code as the Windows version. Download
`PatrolSense.apk` from [Releases](https://github.com/JB0710/PatrolSense/releases), allow
installing from your browser or files app, and open it. It is signed with a self-made key,
so Android will warn that it is from an unknown developer.

It needs **Nearby devices** (Bluetooth) for the main detections, **Microphone** for sirens,
and **Location** for Wi-Fi scanning (Android ties Wi-Fi scan results to location). The app
asks for these on first run; it never looks up, stores or sends your location, and siren
sound is examined as it arrives and never saved. Allow each in Android Settings if you skipped
it. It keeps the screen on and runs full screen; close it with the **Exit** button (it asks
once to confirm). Everything else works the same as on Windows, including the demo and the log.

**Pair with board** and **Run in background** are in Setup. Pairing relays a siren the phone
hears, plus the time, to a nearby ESP32-DIV over Bluetooth, so the board can alert and show it.
Run in background keeps the phone scanning and relaying with the screen off or another app in
front; it shows an ongoing notification and asks for "Allow all the time" location. With both
off, the app stops scanning shortly after it leaves the foreground, to save battery.

Minimum Android 8.0. The same caveats apply: closed windows and road noise shorten siren
range, and **Clear never means no police are nearby.**

## Testing

The [`tester/`](tester/) folder has two transmit-only beacons that make PatrolSense light up
on the bench: a Bluetooth advertiser for any Bluetooth-capable ESP32 (your ESP32-DIV can run
it), and a Wi-Fi beacon for an ESP32-S2 such as the Flipper Zero Wi-Fi dev board. They only
advertise test signals and never jam or connect to anything. See the folder's README.

## Build

`pio run -e div_v2` or `pio run -e div_v1`. The firmware in this repository was built from the same sources and settings with a separate script, so the PlatformIO setup itself is untested. Detection tests: `g++ -std=c++11 test/test_detector.cpp PatrolSense/detector.cpp PatrolSense/battery_math.cpp -o t && ./t`

Windows: with the .NET 10 SDK, run `dotnet publish -c Release` in `windows`. `PatrolSense.exe --test out.txt` runs its checks.

Android: with the .NET 10 SDK and the `android` workload, run `dotnet publish -c Release` in `android`. The signed `PatrolSense.apk` lands under `bin/Release/net10.0-android/publish/`.

Web flasher: in `web`, run `npm install`, then `python make.py`. It packs `firmware/` into `docs/index.html`.

## Credits

Pin maps come from CiferTech's ESP32-DIV project (MIT). Built with Arduino-ESP32, TFT_eSPI, NimBLE-Arduino, Adafruit NeoPixel and XPT2046_Touchscreen. The web flasher uses Espressif's esptool-js (Apache 2.0). Identifiers were cross-checked with the IEEE registry and the RF Sentinel signature list.
