// Emulator test build only: draws each screen in memory and prints it over serial.
#pragma once
static void dump(TFT_eSprite& s, const char* name) {
  Serial.printf("\n@@%s\n", name);
  char line[240 * 4 + 1];
  for (int y = 0; y < 320; y++) {
    for (int x = 0; x < 240; x++) sprintf(line + x * 4, "%04x", s.readPixel(x, y));
    Serial.println(line);
  }
}

static void emulatorRun() {
  TFT_eSprite s(&tft);
  s.setColorDepth(16);
  if (!s.createSprite(240, 320)) { s.setColorDepth(8); if (!s.createSprite(240, 320)) { Serial.println("@@NOMEM"); for (;;) delay(1000); } }
  uiScopeBegin();
  static Blips bl;
  auto shot = [&](const char* name, View& v, uint32_t t, bool full) {
    v.status = detector.evaluate(t);
    bl.count = detector.blips(bl.at, ps::Detector::kTracks, t);
    static ps::Track all[ps::Detector::kTracks];
    v.tracked = detector.list(all, ps::Detector::kTracks, t);
    v.conf = v.status.hasBest ? ps::adjustedConf(v.status.best.match, detector.cfg) : v.status.hasCamera ? v.status.camera.match.conf : 0;
    uiMain(s, v, full);
    uiScope(s, bl, t);
    dump(s, name);
  };
  static const uint8_t mac[6] = {0x00, 0x25, 0xDF, 1, 2, 3}, router[6] = {0x00, 0x30, 0x44, 1, 2, 3}, cam[6] = {0xB4, 0x1E, 0x52, 1, 2, 3};
  View v = {ps::Status(), detector.cfg.region, false, false, false, false, false, Battery(), 47, 0, 0};
  auto batt = [&](uint8_t p, bool c) { v.battery.source = BatterySource::Chip; v.battery.percent = p; v.battery.charging = c; };
  shot("clear", v, 400, true);
  detector.observe(cam, ps::matchMac(cam), -66, 1000);
  batt(75, false);
  shot("camera", v, 1400, false);
  detector.observe(router, ps::matchMac(router), -80, 2000);
  for (int i = 0; i < 4; i++) detector.observe(mac, ps::matchMac(mac), -76, 2000 + i);
  batt(25, false);
  shot("detected", v, 2300, false);
  for (int i = 0; i < 20; i++) detector.observe(mac, ps::matchMac(mac), -52, 2400 + i);
  batt(100, false);
  v.muted = true;
  v.noCard = true;
  shot("close", v, 2700, false);
  { ps::Match m = ps::matchMac(mac); m.signal = true; detector.observe(mac, m, -60, 2750); }
  v.muted = false;
  v.noCard = false;
  shot("signal", v, 2780, false);
  v.logging = true;
  batt(50, true);
  listCount = detector.list(listed, kListRows, 2800);
  for (int i = 0; i < listCount; i++) listed[i].match.conf = ps::adjustedConf(listed[i].match, detector.cfg);
  uiList(s, listed, listCount, 1, true); dump(s, "list");
  uiMain(s, v, true);
  shot("clear_again", v, 60000, false);
  selected = 1; drawMenu(s, true); dump(s, "menu");
  uiKansas(s); dump(s, "kansas");
  Serial.println("@@END");
  for (;;) delay(1000);
}
