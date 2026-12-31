#include "settings.h"
#include <Preferences.h>

Settings settings;
static const char* kSpace = "patrolsense";

static uint8_t capped(uint8_t v, uint8_t max, uint8_t fallback) { return v > max ? fallback : v; }

void settingsLoad(ps::Detector& d) {
  Preferences p;
  if (!p.begin(kSpace, true)) {            // first boot: start with max detection on
    d.cfg.sensitivity = 2;
    d.cfg.routerAlerts = true;
    return;
  }
  const bool maxApplied = p.getBool("maxdet", false);
  settings.volume = capped(p.getUChar("vol", 2), 2, 2);
  settings.brightness = capped(p.getUChar("bright", 2), 2, 2);
  settings.lights = capped(p.getUChar("lights", 1), 2, 1);
  settings.logSd = p.getBool("log", false);
  settings.hideClear = p.getBool("hideclr", false);
  settings.hideReadouts = p.getBool("hidero", true);
  if (!p.getBool("cleanv1", false)) settings.hideReadouts = true;   // one-time: switch old installs to the clean view
  d.cfg.region = p.getUChar("region", 0) == 1 ? ps::Region::AllUS : ps::Region::Kansas;
  d.cfg.sensitivity = capped(p.getUChar("sens", 2), 2, 2);
  d.cfg.closeRange = capped(p.getUChar("close", 1), 2, 1);
  d.cfg.routerAlerts = p.getBool("router", true);
  d.cfg.flockAlerts = p.getBool("flock", true);
  size_t n = p.getBytesLength("ignore");
  if (n && n <= sizeof(d.ignores) && n % 6 == 0) {
    p.getBytes("ignore", d.ignores, n);
    d.ignoreCount = n / 6;
  }
  p.end();
  if (!maxApplied) {                       // one-time: switch existing devices to max detection
    d.cfg.sensitivity = 2;
    d.cfg.routerAlerts = true;
    settingsSave(d);
    Preferences q;
    if (q.begin(kSpace, false)) { q.putBool("maxdet", true); q.end(); }
  }
}

void settingsSave(const ps::Detector& d) {
  Preferences p;
  if (!p.begin(kSpace, false)) return;
  p.putUChar("vol", settings.volume);
  p.putUChar("bright", settings.brightness);
  p.putUChar("lights", settings.lights);
  p.putBool("log", settings.logSd);
  p.putBool("hideclr", settings.hideClear);
  p.putBool("hidero", settings.hideReadouts);
  p.putBool("cleanv1", true);           // mark the clean-view migration done; the toggle now persists
  p.putUChar("region", (uint8_t)d.cfg.region);
  p.putUChar("sens", d.cfg.sensitivity);
  p.putUChar("close", d.cfg.closeRange);
  p.putBool("router", d.cfg.routerAlerts);
  p.putBool("flock", d.cfg.flockAlerts);
  if (d.ignoreCount) p.putBytes("ignore", d.ignores, d.ignoreCount * 6);
  else if (p.isKey("ignore")) p.remove("ignore");
  p.end();
}
