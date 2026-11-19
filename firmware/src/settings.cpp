#include "settings.h"
#include "board.h"
#include <Preferences.h>
#include <string.h>

static const char *NS = "sota";

static Filter makePreset(const char *name, uint32_t bands, uint8_t modes) {
  Filter f = {};
  copyStr(f.name, name, sizeof(f.name));
  f.bands = bands;
  f.modes = modes;
  return f;
}

void settingsDefaults(Settings &s) {
  memset(&s, 0, sizeof(s));
  s.presets[0] = makePreset("All spots", BANDS_ALL, MODES_ALL);
  s.presets[1] = makePreset("HF CW", bandsHF(), 1u << MODE_CW);
  s.presets[2] = makePreset("HF Phone", bandsHF(), (1u << MODE_SSB) | (1u << MODE_AM) | (1u << MODE_FM));
  s.presets[3] = makePreset("VHF/UHF", bandsVHF() | BAND_OTHER_BIT, MODES_ALL);
  // QTH: the bands and modes of a typical home station. Band bits index BANDS[].
  s.presets[4] = makePreset("QTH", (1u << 3) | (1u << 5) | (1u << 7) | (1u << 9) | (1u << 12) | (1u << 14),
                            (1u << MODE_CW) | (1u << MODE_SSB) | (1u << MODE_FM) | (1u << MODE_AM));
  s.active = 0;          // All spots
  s.defaultPreset = 0;
  s.opt.collapse = true;
  s.opt.hideRbn = false;
  s.opt.hideQrt = false;
  s.opt.highlight = true;
  s.pollSec = 30;
  s.hours = 12;
  s.power = HAS_USB_DETECT ? POWER_AUTO : POWER_SLEEP;  // the original OG can't detect USB power
  s.sleepSec = 60;
}

static const char *POWER_NAMES[] = {"auto", "always", "sleep"};

static void bandsToJson(uint32_t mask, JsonArray a) {
  for (int i = 0; i < BAND_COUNT; i++)
    if (mask & (1u << i)) a.add(BANDS[i].name);
  if (mask & BAND_OTHER_BIT) a.add("other");
}

static uint32_t bandsFromJson(JsonArrayConst a) {
  uint32_t m = 0;
  for (const char *n : a) {
    if (!n) continue;
    if (!strcmp(n, "other")) m |= BAND_OTHER_BIT;
    for (int i = 0; i < BAND_COUNT; i++)
      if (!strcmp(n, BANDS[i].name)) m |= 1u << i;
  }
  return m;
}

static void modesToJson(uint8_t mask, JsonArray a) {
  for (int i = 0; i < MODE_COUNT; i++)
    if (mask & (1u << i)) a.add(MODE_NAMES[i]);
}

static uint8_t modesFromJson(JsonArrayConst a) {
  uint8_t m = 0;
  for (const char *n : a)
    for (int i = 0; n && i < MODE_COUNT; i++)
      if (!strcmp(n, MODE_NAMES[i])) m |= 1u << i;
  return m;
}

void settingsToJson(const Settings &s, JsonObject o) {
  o["active"] = s.active;
  o["defaultPreset"] = s.defaultPreset;
  JsonArray ps = o["presets"].to<JsonArray>();
  for (int i = 0; i < MAX_PRESETS; i++) {
    JsonObject p = ps.add<JsonObject>();
    p["name"] = s.presets[i].name;
    bandsToJson(s.presets[i].bands, p["bands"].to<JsonArray>());
    modesToJson(s.presets[i].modes, p["modes"].to<JsonArray>());
    p["prefixes"] = s.presets[i].prefixes;
  }
  o["collapse"] = s.opt.collapse;
  o["hideRbn"] = s.opt.hideRbn;
  o["hideQrt"] = s.opt.hideQrt;
  o["highlight"] = s.opt.highlight;
  o["poll"] = s.pollSec;
  o["hours"] = s.hours;
  o["power"] = POWER_NAMES[s.power < 3 ? s.power : 0];
  o["sleepPoll"] = s.sleepSec;
  o["tz"] = s.tz;
}

bool settingsFromJson(Settings &s, JsonObjectConst o) {
  if (o.isNull()) return false;
  JsonArrayConst ps = o["presets"];
  if (!ps.isNull()) {
    for (int i = 0; i < MAX_PRESETS; i++) {
      JsonObjectConst p = ps[i];
      if (p.isNull()) continue;  // e.g. settings saved before this slot existed: keep the default
      copyStr(s.presets[i].name, p["name"] | "", sizeof(s.presets[i].name));
      s.presets[i].bands = bandsFromJson(p["bands"]);
      s.presets[i].modes = modesFromJson(p["modes"]);
      copyStr(s.presets[i].prefixes, p["prefixes"] | "", sizeof(s.presets[i].prefixes));
    }
  }
  s.opt.collapse = o["collapse"] | s.opt.collapse;
  s.opt.hideRbn = o["hideRbn"] | s.opt.hideRbn;
  s.opt.hideQrt = o["hideQrt"] | s.opt.hideQrt;
  s.opt.highlight = o["highlight"] | s.opt.highlight;
  int poll = o["poll"] | (int)s.pollSec;
  s.pollSec = poll < 15 ? 15 : poll > 3600 ? 3600 : poll;
  int hours = o["hours"] | (int)s.hours;
  s.hours = hours < 1 ? 1 : hours > 48 ? 48 : hours;
  const char *pw = o["power"] | "";
  for (int i = 0; i < 3; i++)
    if (!strcmp(pw, POWER_NAMES[i])) s.power = i;
  if (!HAS_USB_DETECT && s.power == POWER_AUTO) s.power = POWER_SLEEP;
  int sp = o["sleepPoll"] | (int)s.sleepSec;
  s.sleepSec = sp < 30 ? 30 : sp > 3600 ? 3600 : sp;
  if (!o["tz"].isNull()) copyStr(s.tz, o["tz"] | "", sizeof(s.tz));
  s.active = o["active"] | s.active;
  if (s.active < 0 || s.active >= MAX_PRESETS || !s.presets[s.active].name[0]) {
    s.active = 0;
    for (int i = 0; i < MAX_PRESETS; i++)
      if (s.presets[i].name[0]) { s.active = i; break; }
  }
  s.defaultPreset = o["defaultPreset"] | s.defaultPreset;
  if (s.defaultPreset < 0 || s.defaultPreset >= MAX_PRESETS || !s.presets[s.defaultPreset].name[0])
    s.defaultPreset = s.active;
  if (!presetCount(s)) {  // never leave the device with nothing to show
    s.presets[0] = makePreset("All spots", BANDS_ALL, MODES_ALL);
    s.active = s.defaultPreset = 0;
  }
  return true;
}

void settingsLoad(Settings &s) {
  settingsDefaults(s);
  Preferences p;
  if (!p.begin(NS, true)) return;
  String cfg = p.getString("cfg", "");
  p.end();
  if (!cfg.length()) return;
  JsonDocument doc;
  if (deserializeJson(doc, cfg)) return;
  settingsFromJson(s, doc.as<JsonObjectConst>());
}

void settingsSave(const Settings &s) {
  JsonDocument doc;
  settingsToJson(s, doc.to<JsonObject>());
  String cfg;
  serializeJson(doc, cfg);
  Preferences p;
  p.begin(NS, false);
  p.putString("cfg", cfg);
  p.end();
}

int presetCount(const Settings &s) {
  int n = 0;
  for (int i = 0; i < MAX_PRESETS; i++) n += s.presets[i].name[0] != 0;
  return n;
}

int presetOrdinal(const Settings &s) {
  int n = 0;
  for (int i = 0; i < s.active; i++) n += s.presets[i].name[0] != 0;
  return n;
}

void nextPreset(Settings &s) {
  for (int k = 1; k <= MAX_PRESETS; k++) {
    int i = (s.active + k) % MAX_PRESETS;
    if (s.presets[i].name[0]) { s.active = i; return; }
  }
}

bool wifiLoad(char *ssid, size_t ssidLen, char *pass, size_t passLen) {
  Preferences p;
  if (!p.begin(NS, true)) return false;
  String a = p.getString("ssid", ""), b = p.getString("pass", "");
  p.end();
  copyStr(ssid, a.c_str(), ssidLen);
  copyStr(pass, b.c_str(), passLen);
  return ssid[0] != 0;
}

void wifiSave(const char *ssid, const char *pass) {
  Preferences p;
  p.begin(NS, false);
  p.putString("ssid", ssid);
  p.putString("pass", pass);
  p.end();
}

void wifiForget() {
  Preferences p;
  p.begin(NS, false);
  p.remove("ssid");
  p.remove("pass");
  p.end();
}
