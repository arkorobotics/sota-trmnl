#pragma once
#include <ArduinoJson.h>
#include "spots.h"

const int MAX_PRESETS = 5;

struct Settings {
  Filter presets[MAX_PRESETS];  // a preset with an empty name is unused
  int active;                   // index into presets (what's on screen now)
  int defaultPreset;            // preset shown after power-on / restart
  Options opt;
  uint16_t pollSec;             // how often to check SOTA for new spots
  uint8_t hours;                // look-back window for spots
  uint8_t power;                // PowerMode
  uint16_t sleepSec;            // wake interval while sleeping between checks
  char tz[48];                  // POSIX TZ string for the local clock, "" = UTC only
};

// AUTO: always on with USB power, sleep between checks on battery.
enum PowerMode { POWER_AUTO = 0, POWER_ALWAYS_ON = 1, POWER_SLEEP = 2 };

void settingsDefaults(Settings &s);
void settingsLoad(Settings &s);
void settingsSave(const Settings &s);
void settingsToJson(const Settings &s, JsonObject out);
// Applies whatever fields are present; returns false if the JSON is unusable.
bool settingsFromJson(Settings &s, JsonObjectConst in);

int presetCount(const Settings &s);
int presetOrdinal(const Settings &s);  // position of the active preset among used ones
void nextPreset(Settings &s);

// Wi-Fi credentials are stored separately so a settings reset doesn't drop them.
bool wifiLoad(char *ssid, size_t ssidLen, char *pass, size_t passLen);
void wifiSave(const char *ssid, const char *pass);
void wifiForget();
