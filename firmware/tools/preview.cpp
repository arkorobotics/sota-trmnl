// Desktop preview: renders the exact firmware layout from a saved SOTA JSON file.
//
//   tools/preview.sh [spots.json]       -> preview.png
//
// Options (env vars): BANDS=HF|VHF|all|"20m 40m"  MODES="CW SSB"  NEW=2  SCREEN=spots|setup|wifi
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <vector>

#include "../src/layout.h"
#include "../src/spots_json.h"

static const char *env(const char *k, const char *d) { const char *v = getenv(k); return v && *v ? v : d; }

static void writePbm(const Canvas &c, const char *path) {
  FILE *f = fopen(path, "wb");
  fprintf(f, "P4\n%d %d\n", Canvas::W, Canvas::H);
  // PBM: 1 = black, our buffer: 1 = white
  for (size_t i = 0; i < sizeof(c.buf); i++) fputc(~c.buf[i] & 0xFF, f);
  fclose(f);
}

int main(int argc, char **argv) {
  static Canvas canvas;
  const char *out = argc > 2 ? argv[2] : "preview.pbm";
  std::string screen = env("SCREEN", "spots");

  if (screen == "setup") {
    const char *lines[] = {"1. On your phone, join the Wi-Fi network", "*SOTA-TRMNL", "",
                           "2. A setup page opens (or browse to 192.168.4.1)"};
    renderMessage(canvas, "Wi-Fi setup", lines, 4, "Hold the button for 5 s at any time to return here");
    writePbm(canvas, out);
    return 0;
  }
  if (screen == "wifi") {
    const char *lines[] = {"Can't join \xE2\x80\x9CHomeNet\xE2\x80\x9D", "Retrying every minute\xE2\x80\xA6"};
    renderMessage(canvas, "No Wi-Fi", lines, 2, "Hold the button for 5 s to change Wi-Fi settings");
    writePbm(canvas, out);
    return 0;
  }

  // Load spots JSON
  const char *in = argc > 1 ? argv[1] : "spots.json";
  FILE *f = fopen(in, "rb");
  if (!f) { perror(in); return 1; }
  std::string data;
  char tmp[4096];
  size_t n;
  while ((n = fread(tmp, 1, sizeof(tmp), f)) > 0) data.append(tmp, n);
  fclose(f);

  JsonDocument filter, doc;
  spotsJsonFilter(filter);
  if (deserializeJson(doc, data, DeserializationOption::Filter(filter))) { fprintf(stderr, "bad json\n"); return 1; }
  std::vector<RawSpot> raw(400);
  int count = parseSpots(doc.as<JsonArrayConst>(), raw.data(), (int)raw.size());

  Filter flt = {};
  copyStr(flt.name, env("PRESET", "All spots"), sizeof(flt.name));
  std::string bands = env("BANDS", "all");
  if (bands == "all") flt.bands = BANDS_ALL;
  else if (bands == "HF") flt.bands = bandsHF();
  else if (bands == "VHF") flt.bands = bandsVHF();
  else for (int i = 0; i < BAND_COUNT; i++) if (strstr((" " + bands + " ").c_str(), (std::string(" ") + BANDS[i].name + " ").c_str())) flt.bands |= 1u << i;
  std::string modes = env("MODES", "all");
  if (modes == "all") flt.modes = MODES_ALL;
  else for (int i = 0; i < MODE_COUNT; i++) if (strstr(modes.c_str(), MODE_NAMES[i])) flt.modes |= 1u << i;
  copyStr(flt.prefixes, env("PREFIXES", ""), sizeof(flt.prefixes));
  Options opt = {true, env("HIDE_RBN", "")[0] == '1', env("HIDE_QRT", "")[0] == '1', true};
  opt.collapse = env("COLLAPSE", "1")[0] == '1';

  static SpotsScreen s;
  memset(&s, 0, sizeof(s));
  copyStr(s.preset, flt.name, sizeof(s.preset));
  s.presetIndex = 0;
  s.presetCount = 4;
  describeFilter(flt, opt, s.filterLine, sizeof(s.filterLine));
  copyStr(s.status, env("STATUS", ""), sizeof(s.status));
  copyStr(s.host, "sota-trmnl.local", sizeof(s.host));
  s.battery = atoi(env("BATTERY", "-1"));
  s.usb = env("USB", "")[0] == '1';
  copyStr(s.utcTime, env("UTC_TIME", "07:52"), sizeof(s.utcTime));
  copyStr(s.localTime, env("LOCAL_TIME", "23:52"), sizeof(s.localTime));
  copyStr(s.localZone, env("LOCAL_ZONE", "PST"), sizeof(s.localZone));
  s.nrows = selectRows(raw.data(), count, flt, opt, s.rows, MAX_ROWS);
  if (env("LOADING", "")[0] == '1') { s.nrows = 0; s.loading = true; }
  int nNew = atoi(env("NEW", "0"));
  for (int i = 0; i < nNew && i < s.nrows; i++) s.rows[i].isNew = true;
  renderSpots(canvas, s);
  writePbm(canvas, out);
  printf("%d raw spots, %d rows, hash %08x\n", count, s.nrows, screenHash(s));
  return 0;
}
