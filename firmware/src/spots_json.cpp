#include "spots_json.h"
#include <string.h>

void spotsJsonFilter(JsonDocument &filter) {
  JsonObject f = filter[0].to<JsonObject>();
  for (const char *k : {"id", "timeStamp", "activatorCallsign", "callsign", "frequency", "mode", "summitCode",
                        "summitName", "points", "type", "comments"})
    f[k] = true;
}

bool parseSpot(JsonObjectConst o, RawSpot &s) {
  memset(&s, 0, sizeof(s));
  s.id = o["id"] | 0u;
  copyStr(s.ts, o["timeStamp"] | "", sizeof(s.ts));
  copyStr(s.activator, o["activatorCallsign"] | "", sizeof(s.activator));
  copyStr(s.spotter, o["callsign"] | "", sizeof(s.spotter));
  s.mhz = o["frequency"] | 0.0f;
  copyStr(s.mode, o["mode"] | "", sizeof(s.mode));
  copyStr(s.ref, o["summitCode"] | "", sizeof(s.ref));
  copyStr(s.summit, o["summitName"] | "", sizeof(s.summit));
  s.points = o["points"] | 0;
  copyStr(s.type, o["type"] | "", sizeof(s.type));
  copyStr(s.comments, o["comments"] | "", sizeof(s.comments));
  return s.ts[0] && s.activator[0];
}

int parseSpots(JsonArrayConst arr, RawSpot *out, int max) {
  int n = 0;
  for (JsonObjectConst o : arr) {
    if (n >= max) break;
    if (parseSpot(o, out[n])) n++;
  }
  return n;
}
