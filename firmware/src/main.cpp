// SOTA spots on a TRMNL OG gen 2 — standalone firmware.
//
// Two ways of running, picked by the power setting (default: automatic):
//  * Always on (USB power): stays on Wi-Fi, checks SOTA every `pollSec`, serves
//    the settings page at http://sota-trmnl.local/ and reacts to the button instantly.
//  * Sleeping (battery): deep-sleeps and wakes every `sleepSec` (1 min) to check.
//    A wake where nothing changed is just "join Wi-Fi, check the epoch, sleep"
//    and doesn't touch the display. Pressing the button wakes it, switches
//    preset and keeps it awake for a few minutes so the settings page works.
//
// Either way the panel is redrawn only when what's on screen would change.
#include <Arduino.h>
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include "board.h"
#include <esp_attr.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <stdarg.h>
#include <sys/time.h>
#include <time.h>

#include "board.h"
#include "epd.h"
#include "layout.h"
#include "settings.h"
#include "spots_json.h"
#include "web_page.h"

static const char *SOTA_HOST = "https://api-db2.sota.org.uk";
static const int MAX_RAW = MAX_RAW_SPOTS;
static const time_t REFETCH_ANYWAY_S = 10 * 60;       // re-download even if the epoch didn't change
static const uint32_t AWAKE_AFTER_BUTTON_MS = 3 * 60 * 1000;
static const uint32_t AWAKE_AFTER_BOOT_MS = 3 * 60 * 1000;
static const uint32_t PORTAL_TIMEOUT_MS = 10 * 60 * 1000;  // on battery only
static const int LOW_BATTERY_PCT = 3;

// ---- state that survives deep sleep (RTC memory, zeroed on a cold boot) ----

struct Persist {
  uint32_t magic;
  char epoch[48];               // last SOTA spots epoch seen
  time_t lastFullFetch;
  uint32_t shownHash;           // what's on the panel now
  bool screenValid;             // `screen` describes what's on the panel
  bool messageShown;            // a full-screen message is up -> next spots draw is a full refresh
  SpotsScreen screen;           // lets a wake update the battery % without re-downloading spots
  uint32_t prevIds[MAX_ROWS];   // "new spot" tracking
  int prevCount;                // -1 = nothing to compare against
  uint32_t newIds[MAX_ROWS];
  int newCount;
  int failures;                 // consecutive SOTA fetch failures
  int wifiFails;                // consecutive Wi-Fi join failures while sleeping
  char status[64];
  uint8_t bssid[6];             // last access point, for a faster reconnect
  int32_t channel;
  bool haveBssid;
  bool lowBattery;
};
static const uint32_t MAGIC = 0x50544F53u ^ sizeof(Persist);
RTC_DATA_ATTR static Persist rtc;

// ---- event log: survives deep sleep and crash/watchdog resets (not power loss) ----

struct Event { uint32_t t; uint32_t ms; char msg[52]; };  // t = Unix time if known, else 0
struct EventLog { uint32_t magic; uint16_t head, count; Event ev[28]; };
static const uint32_t LOG_MAGIC = 0x4C4F4721u ^ sizeof(EventLog);
RTC_NOINIT_ATTR static EventLog evlog;

static void logEvent(const char *fmt, ...) {
  if (evlog.magic != LOG_MAGIC) { memset(&evlog, 0, sizeof(evlog)); evlog.magic = LOG_MAGIC; }
  Event &e = evlog.ev[evlog.head];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(e.msg, sizeof(e.msg), fmt, ap);
  va_end(ap);
  time_t now = time(nullptr);
  e.t = now > 1700000000 ? (uint32_t)now : 0;
  e.ms = millis();
  evlog.head = (evlog.head + 1) % (sizeof(evlog.ev) / sizeof(evlog.ev[0]));
  if (evlog.count < sizeof(evlog.ev) / sizeof(evlog.ev[0])) evlog.count++;
  Serial.printf("[log] %s\n", e.msg);
}

// ---- wake history: one entry per boot or wake (RTC memory: survives deep sleep, not power loss) ----

enum : uint8_t { WAKE_COLD = 0, WAKE_TIMER = 1, WAKE_BUTTON = 2 };
enum : uint8_t { WF_REDRAW = 1, WF_DOWNLOAD = 2, WF_SOTA_FAIL = 4, WF_WIFI_FAIL = 8 };
struct Wake { uint32_t t; uint16_t mv; uint16_t awakeDs; uint8_t cause, flags; uint16_t spare; };
struct WakeLog { uint32_t magic; uint16_t head, count; uint32_t sinceBoot; Wake w[120]; };
static const uint32_t WAKES_MAGIC = 0x57414B45u ^ sizeof(WakeLog);
RTC_NOINIT_ATTR static WakeLog wakes;
static Wake *curWake = nullptr;
static bool quietWake = false;  // timer wake: details go to the wake history, not the event log

static void wakeFlag(uint8_t f) { if (curWake) curWake->flags |= f; }

// ---- "last seen alive" + battery trend, in flash: survives a flat battery ----

struct Alive { uint32_t t; uint16_t mv; uint8_t cause, flags; uint32_t sinceBoot; };
struct BatPt { uint32_t t; uint16_t mv; uint16_t spare; };
struct BatLog { uint16_t head, count; BatPt p[48]; };  // one point per 15 min = 12 h
static const time_t BAT_EVERY_S = 15 * 60;
RTC_DATA_ATTR static uint32_t lastBatSlot = 0;
static Alive prevRun;              // the previous run's last record, read at a cold boot
static bool havePrevRun = false;

static const char *resetReasonName(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON: return "power-on";
    case ESP_RST_SW: return "restart";
    case ESP_RST_PANIC: return "CRASH (panic)";
    case ESP_RST_INT_WDT: return "CRASH (interrupt watchdog)";
    case ESP_RST_TASK_WDT: return "CRASH (task watchdog)";
    case ESP_RST_WDT: return "CRASH (watchdog)";
    case ESP_RST_BROWNOUT: return "power dip (brownout)";
    case ESP_RST_DEEPSLEEP: return "deep-sleep wake";
    case ESP_RST_USB: return "USB reset";
    default: return "other reset";
  }
}

// ---- state for this boot only ----

static Canvas canvas;
static Settings cfg;
static RawSpot raw[MAX_RAW];
static int rawCount = -1;           // -1 = not downloaded during this boot
static bool forceFetch = false;
static uint32_t lastPollMs = 0;
static uint32_t awakeUntil = 0;     // while sleeping on battery: stay up until then
static bool servicesUp = false;
static int batteryPct = -1;
static int batteryMv = -1;
static bool usbPower = false, charging = false;

static WebServer server(80);
static DNSServer dns;

// ------------------------------------------------------------------ power ---

#if HAS_USB_DETECT
static int readGaugeWord(uint8_t reg) {
  Wire.beginTransmission(FUEL_GAUGE_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return -1;
  if (Wire.requestFrom(FUEL_GAUGE_ADDR, 2) != 2) return -1;
  return Wire.read() | (Wire.read() << 8);
}

static void readPower() {
  usbPower = digitalRead(PIN_USB_PG) == LOW;
  charging = usbPower && digitalRead(PIN_CHG_STAT) == LOW;
  int soc = readGaugeWord(0x1C);  // StateOfCharge(), percent
  batteryPct = (soc >= 0 && soc <= 100) ? soc : -1;
  int mv = readGaugeWord(0x04);   // Voltage(), mV (for the diagnostics log)
  batteryMv = (mv >= 2500 && mv <= 5000) ? mv : -1;
}
#else
// Rough Li-ion resting-voltage curve (mV -> %). Reads high while charging.
static int voltageToPercent(int mv) {
  static const int pts[][2] = {{4180, 100}, {4100, 90}, {4000, 78}, {3900, 65}, {3800, 50},
                               {3750, 40}, {3700, 30}, {3650, 20}, {3600, 12}, {3500, 5}, {3300, 0}};
  if (mv >= pts[0][0]) return 100;
  for (unsigned i = 1; i < sizeof(pts) / sizeof(pts[0]); i++)
    if (mv >= pts[i][0])
      return pts[i][1] + (pts[i - 1][1] - pts[i][1]) * (mv - pts[i][0]) / (pts[i - 1][0] - pts[i][0]);
  return 0;
}

static void readPower() {
  usbPower = charging = false;  // the original OG can't tell
  analogRead(PIN_BATTERY);      // initialises the ADC before analogReadMilliVolts()
  int sum = 0;
  for (int i = 0; i < 8; i++) sum += analogReadMilliVolts(PIN_BATTERY);
  batteryMv = sum / 8 * 2;      // 1:2 divider
  // Round to 5% so ADC noise doesn't cause redraws.
  batteryPct = batteryMv < 2500 ? -1 : (voltageToPercent(batteryMv) + 2) / 5 * 5;
}
#endif

static bool usbNow() {
#if HAS_USB_DETECT
  return digitalRead(PIN_USB_PG) == LOW;
#else
  return false;
#endif
}

static bool sleepMode() {
  return cfg.power == POWER_SLEEP || (cfg.power == POWER_AUTO && !usbPower);
}

static void stayAwakeFor(uint32_t ms) {
  uint32_t until = millis() + ms;
  if ((int32_t)(until - awakeUntil) > 0) awakeUntil = until;
}

// ------------------------------------------------------------------ fetch ---

static bool httpGet(const String &url, HTTPClient &http, WiFiClientSecure &client) {
  client.setInsecure();  // public, read-only data; avoids shipping a CA bundle
  client.setTimeout(15);  // seconds
  http.setTimeout(15000);
  http.setConnectTimeout(10000);
  // HTTP/1.1 keep-alive: with HTTP/1.0 the server closes the connection as soon as
  // it has sent everything, and the TLS client drops whatever we hadn't read yet
  // (we parse while reading). The API sends a Content-Length, not chunked data.
  http.useHTTP10(false);
  http.setReuse(true);
  static const char *hdrs[] = {"Transfer-Encoding"};
  http.collectHeaders(hdrs, 1);
  http.setUserAgent("sota-trmnl/" FW_VERSION);
  if (!http.begin(client, url)) return false;
  int code = http.GET();
  if (code != 200) {
    logEvent("HTTP %d from %s", code, url.indexOf("epoch") >= 0 ? "epoch" : "spots");
    http.end();
    return false;
  }
  return true;
}

// The epoch changes whenever the spot list changes; it's a few bytes, so we
// check it first and skip the big download when nothing happened.
static bool fetchEpoch(String &out) {
  WiFiClientSecure client;
  HTTPClient http;
  if (!httpGet(String(SOTA_HOST) + "/api/spots/epoch", http, client)) return false;
  out = http.getString();
  http.end();
  out.trim();
  out.replace("\"", "");
  return out.length() > 0;
}

// Reads the TLS connection in blocks. Stream::read()/readBytes() on the TLS client
// can return bytes >= 0x80 as negative numbers, which look like "no data" and cut
// the download short at the first non-ASCII character (e.g. Japanese comments).
// ArduinoJson accepts any type with read() and readBytes().
struct NetReader {
  WiFiClientSecure &c;
  uint8_t buf[512];
  size_t len = 0, pos = 0;
  explicit NetReader(WiFiClientSecure &cl) : c(cl) {}
  bool fill() {
    uint32_t t0 = millis();
    while (millis() - t0 < 15000) {
      int n = c.read(buf, sizeof(buf));  // returns a count, so no sign problems
      if (n > 0) { len = n; pos = 0; return true; }
      if (!c.connected() && !c.available()) return false;
      delay(2);
    }
    return false;
  }
  int read() {
    if (pos >= len && !fill()) return -1;
    return buf[pos++];
  }
  size_t readBytes(char *out, size_t n) {
    size_t got = 0;
    while (got < n) {
      int b = read();
      if (b < 0) break;
      out[got++] = (char)b;
    }
    return got;
  }
};

// Streams the JSON array one spot at a time, so memory use doesn't grow with
// the number of spots (the original OG has no PSRAM). The API lists newest first.
static bool fetchSpots() {
  WiFiClientSecure client;
  HTTPClient http;
  String url = String(SOTA_HOST) + "/api/spots/-" + String((int)cfg.hours) + "/all/all";
  if (!httpGet(url, http, client)) return false;
  JsonDocument filterArr, filter;
  spotsJsonFilter(filterArr);
  filter.set(filterArr[0]);
  if (http.header("Transfer-Encoding").length()) {
    Serial.println("[sota] unexpected chunked response");
    http.end();
    return false;
  }
  NetReader st(client);
  // Skip to the opening "[" of the array.
  int c;
  while ((c = st.read()) >= 0 && c != '[') {}
  if (c != '[') { http.end(); return false; }
  static RawSpot tmp;
  int n = 0, objects = 0;
  bool ok = true;
  for (;;) {
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, st, DeserializationOption::Filter(filter));
    if (err) {
      // InvalidInput right away means "]" (an empty list); anything else is a broken download.
      ok = err == DeserializationError::InvalidInput && objects == 0;
      if (!ok) logEvent("spots cut off after %d: %s", objects, err.c_str());
      break;
    }
    objects++;
    if (!doc.is<JsonObject>()) Serial.printf("[sota] item %d is not an object\n", objects);
    if (n < MAX_RAW && parseSpot(doc.as<JsonObjectConst>(), tmp)) raw[n++] = tmp;
    // Next must be "," (more spots) or "]" (end). Read it ourselves rather than
    // Stream::findUntil(), so a separator is never skipped.
    int sep;
    while ((sep = st.read()) == ' ' || sep == '\n' || sep == '\r' || sep == '\t') {}
    if (sep == ',') continue;
    if (sep != ']') { Serial.printf("[sota] unexpected separator 0x%02x after %d objects\n", sep & 0xFF, objects); ok = false; }
    break;
  }
  http.end();
  Serial.printf("[sota] stream: %d objects, %d kept\n", objects, n);
  if (!ok && n == 0) {
    logEvent("spot download failed");
    wakeFlag(WF_SOTA_FAIL);
    return false;
  }
  rawCount = n;
  wakeFlag(WF_DOWNLOAD);
  if (!quietWake) logEvent("downloaded %d spots (%d h)", rawCount, cfg.hours);
  return true;
}

static bool clockSet() { return time(nullptr) > 1700000000; }

// ---------------------------------------------------------- diagnostics ---

static void wakeBegin(uint8_t cause) {
  if (wakes.magic != WAKES_MAGIC) { memset(&wakes, 0, sizeof(wakes)); wakes.magic = WAKES_MAGIC; }
  if (cause == WAKE_COLD) wakes.sinceBoot = 0;
  else wakes.sinceBoot++;
  const int cap = sizeof(wakes.w) / sizeof(wakes.w[0]);
  curWake = &wakes.w[wakes.head];
  memset(curWake, 0, sizeof(*curWake));
  curWake->cause = cause;
  curWake->mv = batteryMv > 0 ? batteryMv : 0;
  if (clockSet()) curWake->t = (uint32_t)time(nullptr);  // so a wake that never finishes still has a time
  wakes.head = (wakes.head + 1) % cap;
  if (wakes.count < cap) wakes.count++;
}

// Fill in the wake's time (unknown on a cold boot until NTP) and how long it has been up.
static void wakeUpdate() {
  if (!curWake) return;
  if (!curWake->t && clockSet()) curWake->t = (uint32_t)(time(nullptr) - millis() / 1000);
  uint32_t ds = millis() / 100;
  curWake->awakeDs = ds > 65535 ? 65535 : ds;
}

// Every sleep (and every 15 min while awake): store "last seen alive" in flash, plus a
// battery point per 15 min. RTC memory is lost if the battery runs flat; flash isn't.
static void diagSave(bool sleeping) {
  wakeUpdate();
  uint32_t slot = clockSet() ? (uint32_t)(time(nullptr) / BAT_EVERY_S) : 0;
  bool newSlot = slot && slot != lastBatSlot;
  if (!sleeping && !newSlot) return;
  Preferences p;
  if (!p.begin("diag", false)) return;
  Alive a = {clockSet() ? (uint32_t)time(nullptr) : 0, (uint16_t)(batteryMv > 0 ? batteryMv : 0),
             curWake ? curWake->cause : (uint8_t)WAKE_COLD, curWake ? curWake->flags : (uint8_t)0, wakes.sinceBoot};
  p.putBytes("last", &a, sizeof(a));
  if (newSlot && batteryMv > 0) {
    BatLog b;
    if (p.getBytes("bat", &b, sizeof(b)) != sizeof(b) || b.head >= 48 || b.count > 48) memset(&b, 0, sizeof(b));
    // After a restart lastBatSlot is 0: don't add a second point to the same 15 min.
    bool dup = b.count && b.p[(b.head + 47) % 48].t / BAT_EVERY_S == slot;
    if (!dup) {
      b.p[b.head] = {(uint32_t)time(nullptr), (uint16_t)batteryMv, 0};
      b.head = (b.head + 1) % 48;
      if (b.count < 48) b.count++;
      p.putBytes("bat", &b, sizeof(b));
    }
    lastBatSlot = slot;
  }
  p.end();
}

// On a cold boot, before anything overwrites it: how did the previous run end?
static void readPrevRun() {
  Preferences p;
  if (!p.begin("diag", true)) return;
  havePrevRun = p.getBytes("last", &prevRun, sizeof(prevRun)) == sizeof(prevRun);
  p.end();
}

static void utcNow(char *out, size_t n) {
  struct tm t;
  time_t now = time(nullptr);
  if (clockSet() && gmtime_r(&now, &t)) strftime(out, n, "%H%MZ", &t);
  else copyStr(out, "", n);
}

static void poll() {
  lastPollMs = millis();
  String epoch;
  bool ok = fetchEpoch(epoch);
  bool stale = time(nullptr) - rtc.lastFullFetch > REFETCH_ANYWAY_S;
  bool haveSomething = rawCount >= 0 || rtc.screenValid;
  if (ok && !forceFetch && !stale && haveSomething && epoch == rtc.epoch) {
    rtc.failures = 0;
    rtc.status[0] = 0;
    Serial.println("[sota] no change");
    return;
  }
  if (fetchSpots()) {
    if (ok) copyStr(rtc.epoch, epoch.c_str(), sizeof(rtc.epoch));
    forceFetch = false;
    rtc.failures = 0;
    rtc.status[0] = 0;
    rtc.lastFullFetch = time(nullptr);
  } else if (++rtc.failures == 3) {
    // Only set once per outage so the screen doesn't redraw on every poll.
    char t[8];
    utcNow(t, sizeof(t));
    snprintf(rtc.status, sizeof(rtc.status), "SOTA unreachable%s%s", t[0] ? " since " : "", t);
  }
}

// ---------------------------------------------------------------- display ---

static void showMessage(const char *title, const char *const *lines, int n, const char *footer) {
  renderMessage(canvas, title, lines, n, footer);
  epdShow(canvas, true);
  wakeFlag(WF_REDRAW);
  rtc.shownHash = 0;
  rtc.messageShown = true;
}

static bool sameIds(const SpotsScreen &s) {
  if (rtc.prevCount != s.nrows) return false;
  for (int i = 0; i < s.nrows; i++)
    if (rtc.prevIds[i] != s.rows[i].id) return false;
  return true;
}

static void applyTimeZone() {
  setenv("TZ", cfg.tz[0] ? cfg.tz : "UTC0", 1);
  tzset();
}

// Fields that can change without new spots.
static void fillLiveFields(SpotsScreen &s) {
  s.utcTime[0] = s.localTime[0] = s.localZone[0] = 0;
  if (clockSet()) {
    time_t now = time(nullptr);
    struct tm t;
    gmtime_r(&now, &t);
    strftime(s.utcTime, sizeof(s.utcTime), "%H:%M", &t);
    if (cfg.tz[0]) {
      localtime_r(&now, &t);
      strftime(s.localTime, sizeof(s.localTime), "%H:%M", &t);
      strftime(s.localZone, sizeof(s.localZone), "%Z", &t);
    }
  }
  copyStr(s.status, rtc.status, sizeof(s.status));
  copyStr(s.host, HOSTNAME ".local", sizeof(s.host));
  s.battery = batteryPct;
  s.usb = usbPower;
}

static void rebuild() {
  SpotsScreen &s = rtc.screen;
  if (rawCount >= 0) {
    const Filter &f = cfg.presets[cfg.active];
    memset(&s, 0, sizeof(s));
    copyStr(s.preset, f.name, sizeof(s.preset));
    s.presetIndex = presetOrdinal(cfg);
    s.presetCount = presetCount(cfg);
    describeFilter(f, cfg.opt, s.filterLine, sizeof(s.filterLine));
    s.nrows = selectRows(raw, rawCount, f, cfg.opt, s.rows, MAX_ROWS);

    // Which rows are new? Only recomputed when the set of rows changes,
    // so the highlight stays put until the next real update.
    if (!sameIds(s)) {
      rtc.newCount = 0;
      if (rtc.prevCount >= 0 && cfg.opt.highlight) {
        for (int i = 0; i < s.nrows; i++) {
          bool seen = false;
          for (int k = 0; k < rtc.prevCount && !seen; k++) seen = rtc.prevIds[k] == s.rows[i].id;
          if (!seen && rtc.newCount < MAX_ROWS) rtc.newIds[rtc.newCount++] = s.rows[i].id;
        }
      }
      rtc.prevCount = s.nrows;
      for (int i = 0; i < s.nrows; i++) rtc.prevIds[i] = s.rows[i].id;
    }
    for (int i = 0; i < s.nrows; i++)
      for (int k = 0; k < rtc.newCount; k++)
        if (s.rows[i].id == rtc.newIds[k]) s.rows[i].isNew = true;
    rtc.screenValid = true;
  } else if (!rtc.screenValid) {
    return;  // nothing to show yet
  }
  fillLiveFields(s);

  uint32_t h = screenHash(s);
  if (h == rtc.shownHash && !rtc.messageShown) return;
  renderSpots(canvas, s);
  epdShow(canvas, rtc.messageShown);
  wakeFlag(WF_REDRAW);
  rtc.messageShown = false;
  rtc.shownHash = h;
  Serial.printf("[ui] redraw: %d rows, %d new\n", s.nrows, rtc.newCount);
}

// A filter change shouldn't light up every row as "new".
static void filterChanged() {
  rtc.prevCount = -1;
  rtc.newCount = 0;
  forceFetch = rawCount < 0;  // after a deep sleep we need the spots again
}

// ------------------------------------------------------------------ sleep ---

[[noreturn]] static void deepSleep(uint64_t us, bool timer) {
  if (WiFi.status() == WL_CONNECTED) {
    memcpy(rtc.bssid, WiFi.BSSID(), 6);
    rtc.channel = WiFi.channel();
    rtc.haveBssid = true;
  }
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
  epdSleep();
  diagSave(true);
  Serial.printf("[sleep] %lus after %lums awake\n", timer ? (unsigned long)(us / 1000000) : 0UL, (unsigned long)millis());
  Serial.flush();
  if (timer) esp_sleep_enable_timer_wakeup(us);
  pinMode(PIN_BUTTON, INPUT);  // as in the official firmware: avoids an immediate wake
  esp_deep_sleep_enable_gpio_wakeup(1ULL << PIN_BUTTON, ESP_GPIO_WAKEUP_GPIO_LOW);
  esp_deep_sleep_start();
  for (;;) {}
}

// Sleep until the next check is due. With the clock set, wakes line up with the
// start of each interval (e.g. each minute) so the footer clock reads correctly.
[[noreturn]] static void sleepUntilNextCheck() {
  uint32_t interval = rtc.lowBattery ? 3600 : cfg.sleepSec;
  uint64_t iv = (uint64_t)interval * 1000000ULL;
  uint64_t us;
  if (clockSet()) {
    struct timeval tv;
    gettimeofday(&tv, nullptr);
    uint64_t nowUs = (uint64_t)tv.tv_sec * 1000000ULL + tv.tv_usec;
    us = ((nowUs / iv) + 1) * iv + 1000000ULL - nowUs;  // 1 s past the boundary
    if (us < 3000000ULL) us += iv;
  } else {
    uint32_t elapsed = millis() - lastPollMs;
    uint64_t ms = (uint64_t)interval * 1000;
    us = (elapsed + 5000 < ms ? ms - elapsed : 5000) * 1000ULL;
  }
  deepSleep(us, true);
}

// ----------------------------------------------------------------- button ---

static void forgetWifiAndRestart() {
  const char *lines[] = {"Restarting into Wi-Fi setup\xE2\x80\xA6"};
  showMessage("Forgetting Wi-Fi", lines, 1, "");
  wifiForget();
  delay(500);
  ESP.restart();
}

// Immediate feedback after a preset change when the spots aren't in memory
// (i.e. right after waking from deep sleep): new preset name + "Loading spots...".
static void showLoading() {
  SpotsScreen &s = rtc.screen;
  const Filter &f = cfg.presets[cfg.active];
  copyStr(s.preset, f.name, sizeof(s.preset));
  s.presetIndex = presetOrdinal(cfg);
  s.presetCount = presetCount(cfg);
  describeFilter(f, cfg.opt, s.filterLine, sizeof(s.filterLine));
  s.nrows = 0;
  s.loading = true;
  fillLiveFields(s);
  renderSpots(canvas, s);
  epdShow(canvas, false);
  s.loading = false;
  rtc.screenValid = false;  // stale until the spots are loaded
  rtc.shownHash = 0;
}

static void onShortPress() {
  quietWake = false;
  nextPreset(cfg);
  settingsSave(cfg);
  filterChanged();
  stayAwakeFor(AWAKE_AFTER_BUTTON_MS);
  logEvent("button: preset -> %s", cfg.presets[cfg.active].name);
  if (rawCount < 0) showLoading();  // spots not in memory: show the new preset right away
  if (forceFetch && WiFi.status() == WL_CONNECTED) poll();
  rebuild();
}

static void handleButton() {
  static uint32_t downAt = 0;
  static bool down = false;
  bool pressed = digitalRead(PIN_BUTTON) == LOW;
  if (pressed && !down) { down = true; downAt = millis(); }
  if (pressed && down && millis() - downAt > 5000) forgetWifiAndRestart();
  if (!pressed && down) {
    down = false;
    uint32_t held = millis() - downAt;
    if (held > 40 && held < 1500) onShortPress();
  }
}

// ------------------------------------------------------------------- web ---

static void sendScreenBmp() {
  // 1-bit BMP with a negative height (top-down rows), streamed straight from the
  // framebuffer: no 48 KB copy, which the C3's heap often can't spare.
  const int imgBytes = Canvas::STRIDE * Canvas::H;
  uint8_t hdr[62] = {0};
  auto put32 = [&](int at, uint32_t v) { for (int i = 0; i < 4; i++) hdr[at + i] = v >> (8 * i); };
  hdr[0] = 'B'; hdr[1] = 'M';
  put32(2, 62 + imgBytes); put32(10, 62); put32(14, 40); put32(18, Canvas::W); put32(22, (uint32_t)(-Canvas::H));
  hdr[26] = 1; hdr[28] = 1;  // planes, bpp
  put32(34, imgBytes); put32(46, 2);
  hdr[58] = hdr[59] = hdr[60] = 0xFF;  // palette[1] = white (palette[0] = black)
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(62 + imgBytes);
  server.send(200, "image/bmp", "");
  server.sendContent((const char *)hdr, sizeof(hdr));
  for (int off = 0; off < imgBytes; off += 4000)
    server.sendContent((const char *)canvas.buf + off, imgBytes - off < 4000 ? imgBytes - off : 4000);
}

static void sendSettings() {
  // Someone is using the settings page. The page's background refresh sends ?poll=1 and
  // doesn't count, or an open (even hidden) tab would keep the device awake forever.
  if (!server.hasArg("poll")) stayAwakeFor(2 * 60 * 1000);
  JsonDocument doc;
  JsonObject o = doc.to<JsonObject>();
  settingsToJson(cfg, o);
  JsonObject d = o["device"].to<JsonObject>();
  d["ip"] = WiFi.localIP().toString();
  d["ssid"] = WiFi.SSID();
  d["rssi"] = WiFi.RSSI();
  d["battery"] = batteryPct;
  d["batteryMv"] = batteryMv;
  d["usbDetect"] = (bool)HAS_USB_DETECT;
  d["usb"] = usbPower;
  d["charging"] = charging;
  d["sleeping"] = sleepMode();
  d["awakeFor"] = sleepMode() ? (int)((int32_t)(awakeUntil - millis()) / 1000) : -1;
  d["version"] = FW_VERSION;
  d["lastFetch"] = lastPollMs ? (int)((millis() - lastPollMs) / 1000) : -1;
  d["rows"] = rtc.screen.nrows;
  d["status"] = rtc.status;
  d["hash"] = rtc.shownHash;
  String out;
  serializeJson(doc, out);
  server.send(200, "application/json", out);
}

static void startServices() {
  if (servicesUp) return;
  servicesUp = true;
  // No over-the-air updates: firmware can only be installed over USB.
  MDNS.begin(HOSTNAME);  // sota-trmnl.local
  MDNS.addService("http", "tcp", 80);

  server.on("/", HTTP_GET, [] {
    stayAwakeFor(2 * 60 * 1000);
    server.send(200, "text/html; charset=utf-8", SETTINGS_HTML);
  });
  server.on("/api/settings", HTTP_GET, sendSettings);
  server.on("/api/settings", HTTP_POST, [] {
    JsonDocument doc;
    if (deserializeJson(doc, server.arg("plain"))) { server.send(400, "text/plain", "bad JSON"); return; }
    int oldHours = cfg.hours;
    Settings next = cfg;
    if (!settingsFromJson(next, doc.as<JsonObjectConst>())) { server.send(400, "text/plain", "bad settings"); return; }
    cfg = next;
    settingsSave(cfg);
    applyTimeZone();
    filterChanged();
    if (cfg.hours != oldHours) forceFetch = true;
    sendSettings();
    if (forceFetch) poll();
    rebuild();
  });
  server.on("/api/refresh", HTTP_POST, [] {
    server.send(204);
    forceFetch = true;
    poll();
    rebuild();
  });
  server.on("/api/forget-wifi", HTTP_POST, [] {
    server.send(204);
    delay(200);
    forgetWifiAndRestart();
  });
  server.on("/api/log", HTTP_GET, [] {
    JsonDocument doc;
    wakeUpdate();
    doc["now"] = (uint32_t)time(nullptr);
    doc["uptimeMs"] = millis();
    doc["sinceBoot"] = wakes.sinceBoot;  // wakes since the last cold boot
    if (havePrevRun) {
      JsonObject pr = doc["prevRun"].to<JsonObject>();
      pr["t"] = prevRun.t;
      pr["mv"] = prevRun.mv;
      pr["wakes"] = prevRun.sinceBoot;
    }
    // Newest last: [unix time, battery mV, awake 0.1 s, cause 0=cold 1=timer 2=button, flags]
    JsonArray wa = doc["wakes"].to<JsonArray>();
    const int wcap = sizeof(wakes.w) / sizeof(wakes.w[0]);
    for (int i = 0; i < wakes.count; i++) {
      const Wake &w = wakes.w[(wakes.head - wakes.count + i + wcap) % wcap];
      JsonArray r = wa.add<JsonArray>();
      r.add(w.t); r.add(w.mv); r.add(w.awakeDs); r.add(w.cause); r.add(w.flags);
    }
    {
      Preferences p;
      BatLog b;
      if (p.begin("diag", true)) {
        if (p.getBytes("bat", &b, sizeof(b)) == sizeof(b) && b.head < 48 && b.count <= 48) {
          JsonArray ba = doc["battery"].to<JsonArray>();
          for (int i = 0; i < b.count; i++) {
            const BatPt &pt = b.p[(b.head - b.count + i + 48) % 48];
            JsonArray r = ba.add<JsonArray>();
            r.add(pt.t); r.add(pt.mv);
          }
        }
        p.end();
      }
    }
    JsonArray a = doc["events"].to<JsonArray>();
    const int cap = sizeof(evlog.ev) / sizeof(evlog.ev[0]);
    for (int i = 0; i < evlog.count; i++) {
      const Event &e = evlog.ev[(evlog.head - evlog.count + i + cap) % cap];
      JsonObject o = a.add<JsonObject>();
      o["t"] = e.t;
      o["msg"] = e.msg;
    }
    String out;
    serializeJson(doc, out);
    server.send(200, "application/json", out);
  });
  server.on("/screen.bmp", HTTP_GET, [] {
    // After a deep sleep the framebuffer is empty until something is drawn.
    if (rtc.screenValid && rawCount < 0) renderSpots(canvas, rtc.screen);
    sendScreenBmp();
  });
  server.begin();
}

// ------------------------------------------------------------ Wi-Fi setup ---

static String htmlEscape(const String &s) {
  String o;
  for (char c : s) {
    if (c == '&') o += "&amp;"; else if (c == '<') o += "&lt;"; else if (c == '>') o += "&gt;";
    else if (c == '"') o += "&quot;"; else o += c;
  }
  return o;
}

[[noreturn]] static void runPortal() {
  const char *lines[] = {"1. On your phone, join the Wi-Fi network", "*" AP_SSID, "",
                         "2. A setup page opens (or browse to 192.168.4.1)"};
  showMessage("Wi-Fi setup", lines, 4, "Hold the button for 5 s at any time to return here");

  WiFi.mode(WIFI_AP_STA);
  int n = WiFi.scanNetworks();
  String options;
  for (int i = 0; i < n; i++) {
    String ssid = WiFi.SSID(i);
    if (!ssid.length() || options.indexOf(">" + htmlEscape(ssid) + "<") >= 0) continue;
    options += "<option>" + htmlEscape(ssid) + "</option>";
  }
  WiFi.softAP(AP_SSID);
  IPAddress ip = WiFi.softAPIP();
  dns.start(53, "*", ip);

  static String page;
  page = String(PORTAL_HTML_HEAD);
  page += "<label>Network</label><select name=\"ssid\" onchange=\"o.value=this.value\">" + options +
          "</select><label>…or type its name</label><input id=\"o\" name=\"other\" autocomplete=\"off\">";
  page += PORTAL_HTML_TAIL;

  server.on("/wifi", HTTP_POST, [] {
    String ssid = server.arg("other");
    if (!ssid.length()) ssid = server.arg("ssid");
    if (!ssid.length()) { server.send(400, "text/plain", "Pick a network"); return; }
    wifiSave(ssid.c_str(), server.arg("pass").c_str());
    rtc.haveBssid = false;
    server.send(200, "text/html",
                "<meta name=viewport content='width=device-width'><body style='font:16px sans-serif;padding:24px'>"
                "<h2>Saved</h2><p>The TRMNL is restarting and joining <b>" + htmlEscape(ssid) +
                "</b>. Its settings page will be at <b>http://" HOSTNAME ".local/</b></p>");
    delay(1500);
    ESP.restart();
  });
  server.onNotFound([] {  // captive portal: send every request to the form
    if (server.uri() == "/") { server.send(200, "text/html; charset=utf-8", page); return; }
    server.sendHeader("Location", "http://192.168.4.1/", true);
    server.send(302, "text/plain", "");
  });
  server.begin();
  Serial.println("[wifi] setup portal running on " AP_SSID);
  uint32_t started = millis();
  for (;;) {
    dns.processNextRequest();
    server.handleClient();
    delay(2);
    // Don't run the access point until the battery is empty.
    if (millis() - started > PORTAL_TIMEOUT_MS && !usbNow()) {
      const char *l[] = {"Setup timed out to save battery.", "Press the button to start again."};
      showMessage("Wi-Fi setup", l, 2, "");
      deepSleep(0, false);
    }
  }
}

static bool connectWifi(const char *ssid, const char *pass) {
  WiFi.mode(WIFI_STA);
  WiFi.setHostname(HOSTNAME);
  // Reusing the last access point's channel/BSSID skips the scan (~1 s on every wake).
  if (rtc.haveBssid) {
    WiFi.begin(ssid, pass, rtc.channel, rtc.bssid);
    uint32_t start = millis();
    while (WiFi.status() != WL_CONNECTED && millis() - start < 6000) delay(20);
    if (WiFi.status() == WL_CONNECTED) return true;
    rtc.haveBssid = false;
    WiFi.disconnect();
  }
  WiFi.begin(ssid, pass);
  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - start < 20000) {
    handleButton();
    delay(50);
  }
  return WiFi.status() == WL_CONNECTED;
}

// ------------------------------------------------------------ setup/loop ---

void setup() {
  Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
  // Don't stall on logging when a computer is attached but nothing reads the port.
  // Not 0: HWCDC::write() counts down `tries` from this value and only gives up when it
  // reaches 0, so 0 wraps around and write() spins forever once its buffer is full
  // (the TRMNL hangs after joining Wi-Fi whenever it's plugged into a computer).
  Serial.setTxTimeoutMs(1);
#endif
  pinMode(PIN_BUTTON, INPUT_PULLUP);
#if HAS_USB_DETECT
  pinMode(PIN_USB_PG, INPUT);
  pinMode(PIN_CHG_STAT, INPUT);
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
#endif

  esp_sleep_wakeup_cause_t cause = esp_sleep_get_wakeup_cause();
  bool timerWake = cause == ESP_SLEEP_WAKEUP_TIMER;
  bool buttonWake = cause == ESP_SLEEP_WAKEUP_GPIO;
  bool coldBoot = !timerWake && !buttonWake;
  bool rtcFresh = rtc.magic != MAGIC;
  if (rtcFresh) {
    memset(&rtc, 0, sizeof(rtc));
    rtc.magic = MAGIC;
    rtc.prevCount = -1;
    rtc.messageShown = true;  // first spots screen gets a full refresh
  }

  epdInit();
  settingsLoad(cfg);
  applyTimeZone();
  readPower();
  Serial.printf("\n[boot] sota-trmnl %s, %s wake, preset '%s', %s, battery %d%%\n", FW_VERSION,
                timerWake ? "timer" : buttonWake ? "button" : "cold", cfg.presets[cfg.active].name,
                usbPower ? "USB" : "battery", batteryPct);

  wakeBegin(timerWake ? WAKE_TIMER : buttonWake ? WAKE_BUTTON : WAKE_COLD);
  quietWake = timerWake;
  if (timerWake) {
    if (rtcFresh) logEvent("timer wake, but RTC state was LOST");
  } else {
    logEvent("boot: %s, v%s", buttonWake ? "button wake" : resetReasonName(esp_reset_reason()), FW_VERSION);
  }
  if (coldBoot) {
    readPrevRun();
    if (havePrevRun) logEvent("previous run ended at %u mV, %lu wakes in", prevRun.mv, (unsigned long)prevRun.sinceBoot);
  }

  if (buttonWake) {
    // The press that woke us: long hold = forget Wi-Fi, otherwise next preset.
    uint32_t t = millis();
    while (digitalRead(PIN_BUTTON) == LOW && millis() - t < 5000) delay(10);
    if (millis() - t >= 5000) forgetWifiAndRestart();
    nextPreset(cfg);
    settingsSave(cfg);
    filterChanged();
    stayAwakeFor(AWAKE_AFTER_BUTTON_MS);
    logEvent("button: preset -> %s", cfg.presets[cfg.active].name);
    showLoading();  // before Wi-Fi, so the press shows up within ~2 s
  }
  if (coldBoot) {
    stayAwakeFor(AWAKE_AFTER_BOOT_MS);
    // Power-on / restart starts on the default preset (the button still cycles).
    if (cfg.active != cfg.defaultPreset) {
      cfg.active = cfg.defaultPreset;
      settingsSave(cfg);
    }
  }

  char ssid[33], pass[65];
  if (!wifiLoad(ssid, sizeof(ssid), pass, sizeof(pass))) runPortal();

  if (coldBoot) {
    const char *lines[] = {"Joining Wi-Fi\xE2\x80\xA6", ssid};
    showMessage("Summits on the Air", lines, 2, "");
  }
  int attempt = 0;
  while (!connectWifi(ssid, pass)) {
    attempt++;
    char l1[80];
    snprintf(l1, sizeof(l1), "Can't join \xE2\x80\x9C%s\xE2\x80\x9D", ssid);
    logEvent("Wi-Fi: can't join (attempt %d)", attempt);
    wakeFlag(WF_WIFI_FAIL);
    if (sleepMode()) {
      // Show the error once (not on every wake), then keep trying on the normal schedule.
      if (++rtc.wifiFails == 3 || coldBoot) {
        const char *lines[] = {l1, "Will keep trying while asleep\xE2\x80\xA6"};
        showMessage("No Wi-Fi", lines, 2, "Hold the button for 5 s to change Wi-Fi settings");
      }
      lastPollMs = millis();
      sleepUntilNextCheck();
    }
    const char *lines[] = {l1, "Retrying every minute\xE2\x80\xA6"};
    if (attempt == 1) showMessage("No Wi-Fi", lines, 2, "Hold the button for 5 s to change Wi-Fi settings");
    uint32_t until = millis() + 60000;
    while (millis() < until) { handleButton(); delay(50); }
    readPower();
  }
  rtc.wifiFails = 0;
  Serial.printf("[wifi] connected in %lu ms, IP %s\n", (unsigned long)millis(), WiFi.localIP().toString().c_str());
  // configTzTime (not configTime) so the local time zone isn't overwritten.
  configTzTime(cfg.tz[0] ? cfg.tz : "UTC0", "pool.ntp.org", "time.google.com");
  if (coldBoot) {  // give NTP a moment so the first screen has the clock
    for (int i = 0; i < 30 && !clockSet(); i++) delay(100);
  }

  if (sleepMode() && !usbPower && batteryPct >= 0 && batteryPct <= LOW_BATTERY_PCT) {
    if (!rtc.lowBattery) {
      rtc.lowBattery = true;
      const char *lines[] = {"Plug in USB power to keep showing spots."};
      showMessage("Battery low", lines, 1, "Checking again every hour");
    }
    lastPollMs = millis();
    sleepUntilNextCheck();
  }
  if (rtc.lowBattery) { rtc.lowBattery = false; rtc.messageShown = true; }

  if (!sleepMode() || (int32_t)(awakeUntil - millis()) > 0) startServices();

  poll();
  if (rawCount < 0 && !rtc.screenValid && coldBoot) {
    const char *lines[] = {"Can't reach api-db2.sota.org.uk", "Retrying\xE2\x80\xA6"};
    showMessage("No data yet", lines, 2, HOSTNAME ".local");
  }
  rebuild();
}

void loop() {
  if (servicesUp) {
    server.handleClient();
  }
  handleButton();

  // Battery / USB changes (e.g. plugging in switches to always-on in auto mode).
  static uint32_t lastPower = 0;
  if (millis() - lastPower > 10000) {
    lastPower = millis();
    int oldPct = batteryPct;
    bool oldUsb = usbPower;
    readPower();
    if (oldUsb != usbPower) Serial.printf("[power] now on %s\n", usbPower ? "USB" : "battery");
    if (!sleepMode()) startServices();
    if (oldPct != batteryPct || oldUsb != usbPower) rebuild();
  }

  if (sleepMode() && (int32_t)(millis() - awakeUntil) >= 0) sleepUntilNextCheck();

  // Keep the footer clock current while awake.
  static int lastMinute = -1;
  if (clockSet()) {
    int minute = (int)(time(nullptr) / 60);
    if (minute != lastMinute) {
      if (lastMinute >= 0) rebuild();
      lastMinute = minute;
      diagSave(false);  // writes only once per 15 min while awake
    }
  }

  uint32_t interval = (uint32_t)(sleepMode() ? cfg.sleepSec : cfg.pollSec) * 1000;
  if (millis() - lastPollMs >= interval) {
    if (WiFi.status() != WL_CONNECTED) WiFi.reconnect();
    poll();
    rebuild();
  }
  delay(5);
}
