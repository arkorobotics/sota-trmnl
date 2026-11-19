// SOTA spot model, filtering and screen-row selection. Portable C++ (no Arduino).
#pragma once
#include <stdint.h>
#include <stddef.h>

// ---- bands & modes --------------------------------------------------------

struct Band { const char *name; uint32_t loKhz, hiKhz; };
extern const Band BANDS[];
extern const int BAND_COUNT;          // real bands; bit BAND_COUNT = "other / unknown"
const uint32_t BAND_OTHER_BIT = 1u << 17;
const uint32_t BANDS_ALL = (1u << 18) - 1;
uint32_t bandsHF();                   // 160m..10m
uint32_t bandsVHF();                  // 6m and up
int bandIndex(double mhz);            // -1 if outside all bands

enum ModeGroup { MODE_CW, MODE_SSB, MODE_FM, MODE_AM, MODE_DATA, MODE_OTHER, MODE_COUNT };
extern const char *const MODE_NAMES[MODE_COUNT];
const uint8_t MODES_ALL = (1u << MODE_COUNT) - 1;
ModeGroup modeGroup(const char *mode);

// ---- filters ----------------------------------------------------------------

struct Filter {
  char name[24];
  uint32_t bands;     // bitmask over BANDS (+ BAND_OTHER_BIT)
  uint8_t modes;      // bitmask over ModeGroup
  char prefixes[64];  // comma-separated callsign or summit prefixes, "" = any
};

struct Options {
  bool collapse;      // one row per activation (activator + summit), newest spot wins
  bool hideRbn;       // hide automated RBNHole spots
  bool hideQrt;       // hide activations whose latest spot is QRT
  bool highlight;     // invert rows that are new since the previous screen
};

// One spot as delivered by the SOTA API (only the fields we use).
struct RawSpot {
  uint32_t id;
  char ts[24];         // ISO 8601 UTC, e.g. 2026-11-18T03:44:19.293Z (sorts as text)
  char activator[20];
  char spotter[20];    // "RBNHOLE" for automated spots
  float mhz;
  char mode[10];
  char ref[16];
  char summit[40];
  int16_t points;
  char type[10];       // "", NORMAL, QRT, TEST
  char comments[120];
};

// One rendered table row.
struct Row {
  uint32_t id;
  char utc[6];        // "0344"
  char call[20];
  char freq[12];      // "14.062"
  char mode[8];
  char ref[16];
  char summit[40];
  char pts[4];
  char note[120];
  bool qrt, rbn, isNew;
};

// Turn RawSpots (any order) into display rows, newest first. Returns the row count.
int selectRows(const RawSpot *spots, int n, const Filter &f, const Options &o, Row *out, int maxRows);

// Clean a spot comment for display: strips app signatures like "[sotl.as]",
// shortens RBNHole reports ("[RBNHole] at W1AW 22 WPM 24 dB SNR" -> "W1AW 22wpm 24dB").
void cleanNote(const char *in, char *out, size_t outLen, bool *isRbn);

// Human summary of a filter, e.g. "HF · CW · W7, K7 · no RBN".
void describeFilter(const Filter &f, const Options &o, char *out, size_t outLen);

void copyStr(char *dst, const char *src, size_t n);
