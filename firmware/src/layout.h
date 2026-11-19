// Screen layouts. Portable C++ (no Arduino).
#pragma once
#include "canvas.h"
#include "spots.h"

const int MAX_ROWS = 12;

struct SpotsScreen {
  char preset[24];      // active filter preset name
  int presetIndex, presetCount;
  char filterLine[160]; // describeFilter() output
  char status[64];      // "" when fine, else e.g. "SOTA unreachable since 1342Z"
  char host[40];        // shown so you know where the settings page is
  int battery;          // state of charge in percent, -1 = unknown/hide
  bool usb;             // on USB power (draws a lightning bolt)
  char utcTime[8];      // "07:52", "" = clock not set
  char localTime[8];    // "23:52", "" = no time zone
  char localZone[8];    // "PST"
  bool loading;         // preset just changed, spots not loaded yet
  Row rows[MAX_ROWS];
  int nrows;
};

void renderSpots(Canvas &c, const SpotsScreen &s);

// Full-screen message (setup instructions, errors). `lines` may contain "" for spacing.
void renderMessage(Canvas &c, const char *title, const char *const *lines, int nlines, const char *footer);

// FNV-1a hash of everything visible on a SpotsScreen; equal hash => no redraw needed.
uint32_t screenHash(const SpotsScreen &s);
