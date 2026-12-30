#include "settings.h"
#include <Preferences.h>

Settings settings;
static const char* kSpace = "patrolsense";

static uint8_t capped(uint8_t v, uint8_t max, uint8_t fallback) { return v > max ? fallback : v; }

void settingsLoad(ps::Detector& d) {
  Preferences p;
  if (!p.begin(kSpace, true)) return;     // first boot: keep defaults
  settings.volume = capped(p.getUChar("vol", 2), 2, 2);
  settings.brightness = capped(p.getUChar("bright", 2), 2, 2);
  settings.lights = capped(p.getUChar("lights", 1), 2, 1);
  settings.logSd = p.getBool("log", false);
  d.cfg.region = p.getUChar("region", 0) == 1 ? ps::Region::AllUS : ps::Region::Kansas;
  d.cfg.sensitivity = capped(p.getUChar("sens", 1), 2, 1);
  d.cfg.closeRange = capped(p.getUChar("close", 1), 2, 1);
  d.cfg.routerAlerts = p.getBool("router", false);
  d.cfg.flockAlerts = p.getBool("flock", true);
  size_t n = p.getBytesLength("ignore");
  if (n && n <= sizeof(d.ignores) && n % 6 == 0) {
    p.getBytes("ignore", d.ignores, n);
    d.ignoreCount = n / 6;
  }
  p.end();
}

void settingsSave(const ps::Detector& d) {
  Preferences p;
  if (!p.begin(kSpace, false)) return;
  p.putUChar("vol", settings.volume);
  p.putUChar("bright", settings.brightness);
  p.putUChar("lights", settings.lights);
  p.putBool("log", settings.logSd);
  p.putUChar("region", (uint8_t)d.cfg.region);
  p.putUChar("sens", d.cfg.sensitivity);
  p.putUChar("close", d.cfg.closeRange);
  p.putBool("router", d.cfg.routerAlerts);
  p.putBool("flock", d.cfg.flockAlerts);
  if (d.ignoreCount) p.putBytes("ignore", d.ignores, d.ignoreCount * 6);
  else if (p.isKey("ignore")) p.remove("ignore");
  p.end();
}
