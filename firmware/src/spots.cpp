#include "spots.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const Band BANDS[] = {
    {"160m", 1800, 2000},     {"80m", 3500, 4000},       {"60m", 5250, 5450},    {"40m", 7000, 7300},
    {"30m", 10100, 10150},    {"20m", 14000, 14350},     {"17m", 18068, 18168},  {"15m", 21000, 21450},
    {"12m", 24890, 24990},    {"10m", 28000, 29700},     {"6m", 50000, 54000},   {"4m", 70000, 70500},
    {"2m", 144000, 148000},   {"1.25m", 219000, 225000}, {"70cm", 420000, 450000}, {"33cm", 902000, 928000},
    {"23cm", 1240000, 1300000},
};
const int BAND_COUNT = sizeof(BANDS) / sizeof(BANDS[0]);
const char *const MODE_NAMES[MODE_COUNT] = {"CW", "SSB", "FM", "AM", "Data", "Other"};

uint32_t bandsHF() { return (1u << 10) - 1; }                        // 160m..10m
uint32_t bandsVHF() { return ((1u << BAND_COUNT) - 1) & ~bandsHF(); }  // 6m..23cm

void copyStr(char *dst, const char *src, size_t n) {
  if (!n) return;
  if (!src) src = "";
  size_t i = 0;
  for (; i + 1 < n && src[i]; i++) dst[i] = src[i];
  // don't leave a split UTF-8 sequence at the end
  while (i > 0 && ((unsigned char)dst[i - 1] & 0xC0) == 0x80) i--;
  if (i > 0 && ((unsigned char)dst[i - 1] & 0xC0) == 0xC0 && src[i]) i--;
  dst[i] = 0;
}

int bandIndex(double mhz) {
  double khz = mhz * 1000.0;
  for (int i = 0; i < BAND_COUNT; i++)
    if (khz >= BANDS[i].loKhz && khz <= BANDS[i].hiKhz) return i;
  return -1;
}

static bool ieq(const char *a, const char *b) {
  while (*a && *b) {
    if (toupper((unsigned char)*a) != toupper((unsigned char)*b)) return false;
    a++; b++;
  }
  return *a == *b;
}

ModeGroup modeGroup(const char *m) {
  if (ieq(m, "CW")) return MODE_CW;
  if (ieq(m, "SSB") || ieq(m, "USB") || ieq(m, "LSB")) return MODE_SSB;
  if (ieq(m, "FM")) return MODE_FM;
  if (ieq(m, "AM")) return MODE_AM;
  static const char *data[] = {"DATA", "FT8", "FT4", "PSK", "PSK31", "RTTY", "JS8", "DIGI", "OLIVIA", "VARAC", "MFSK"};
  for (const char *d : data)
    if (ieq(m, d)) return MODE_DATA;
  return MODE_OTHER;
}

static bool startsWithI(const char *s, const char *p) {
  while (*p) {
    if (toupper((unsigned char)*s) != toupper((unsigned char)*p)) return false;
    s++; p++;
  }
  return true;
}

// Prefix matches the start of the summit ref or of any "/"-separated callsign segment.
static bool matchesPrefixes(const char *prefixes, const char *ref, const char *call) {
  const char *p = prefixes;
  bool any = false;
  while (*p) {
    while (*p == ',' || *p == ' ') p++;
    char tok[24];
    size_t n = 0;
    while (*p && *p != ',' && n + 1 < sizeof(tok)) { if (*p != ' ') tok[n++] = *p; p++; }
    while (*p && *p != ',') p++;
    tok[n] = 0;
    if (!n) continue;
    any = true;
    if (startsWithI(ref, tok)) return true;
    const char *seg = call;
    while (*seg) {
      if (startsWithI(seg, tok)) return true;
      const char *slash = strchr(seg, '/');
      if (!slash) break;
      seg = slash + 1;
    }
  }
  return !any;
}

void cleanNote(const char *in, char *out, size_t outLen, bool *isRbn) {
  char s[160];
  copyStr(s, in ? in : "", sizeof(s));
  // ideographic space (U+3000) and other odd whitespace -> plain space
  for (char *p = s; *p; p++) {
    if ((unsigned char)p[0] == 0xE3 && (unsigned char)p[1] == 0x80 && (unsigned char)p[2] == 0x80) {
      p[0] = ' '; memmove(p + 1, p + 3, strlen(p + 3) + 1);
    } else if (*p == '\t' || *p == '\r' || *p == '\n') *p = ' ';
  }
  bool rbn = false;
  if (startsWithI(s, "[RBNHole]")) {
    rbn = true;
    // "[RBNHole] at JE2YCR 22 WPM 24 dB SNR" -> "JE2YCR 22wpm 24dB"
    char call[20];
    int wpm = 0, snr = 0;
    if (sscanf(s + 9, " at %19s %d WPM %d dB", call, &wpm, &snr) == 3) snprintf(s, sizeof(s), "%s %dwpm %ddB", call, wpm, snr);
    else memmove(s, s + 9, strlen(s + 9) + 1);
  }
  // Strip leading/trailing "[app signature]" tags such as [sotl.as], [SOTA Activator], [SOTAwatch3]
  for (;;) {
    char *p = s;
    while (*p == ' ') p++;
    if (*p == '[') {
      char *e = strchr(p, ']');
      if (e && e - p <= 40) { memmove(s, e + 1, strlen(e + 1) + 1); continue; }
    }
    size_t n = strlen(s);
    while (n && s[n - 1] == ' ') s[--n] = 0;
    if (n && s[n - 1] == ']') {
      char *b = strrchr(s, '[');
      if (b && b != s) { *b = 0; continue; }
    }
    break;
  }
  // collapse whitespace
  size_t j = 0;
  bool sp = true;
  for (size_t i = 0; s[i]; i++) {
    if (s[i] == ' ') { if (!sp) s[j++] = ' '; sp = true; }
    else { s[j++] = s[i]; sp = false; }
  }
  while (j && s[j - 1] == ' ') j--;
  s[j] = 0;
  copyStr(out, s, outLen);
  if (isRbn) *isRbn = rbn;
}

static int cmpTsDesc(const void *a, const void *b) {
  const RawSpot *x = *(const RawSpot *const *)a, *y = *(const RawSpot *const *)b;
  int c = strcmp(y->ts, x->ts);
  if (c) return c;
  return (y->id > x->id) - (y->id < x->id);
}

static void formatFreq(float mhz, char *out, size_t n) {
  if (mhz <= 0) { copyStr(out, "", n); return; }
  // 3 decimals shows 1 kHz resolution: 14.062, 144.300, 7.0325 -> 7.033
  snprintf(out, n, "%.3f", mhz);
}

int selectRows(const RawSpot *spots, int n, const Filter &f, const Options &o, Row *out, int maxRows) {
  if (n <= 0) return 0;
  const RawSpot **order = (const RawSpot **)malloc(sizeof(RawSpot *) * n);
  if (!order) return 0;
  for (int i = 0; i < n; i++) order[i] = &spots[i];
  qsort(order, n, sizeof(order[0]), cmpTsDesc);

  int count = 0;
  for (int i = 0; i < n && count < maxRows; i++) {
    const RawSpot &s = *order[i];
    if (ieq(s.type, "TEST") || ieq(s.spotter, "DEPRECATED")) continue;

    // Collapse: only the newest spot of each activation counts; older ones are skipped,
    // and a QRT as the newest spot hides the whole activation if hideQrt is on.
    if (o.collapse) {
      bool seen = false;
      for (int k = 0; k < i && !seen; k++)
        seen = ieq(order[k]->activator, s.activator) && ieq(order[k]->ref, s.ref) && !ieq(order[k]->type, "TEST");
      if (seen) continue;
    }
    bool qrt = ieq(s.type, "QRT");
    if (o.hideQrt && qrt) continue;
    bool rbn = ieq(s.spotter, "RBNHOLE");
    if (o.hideRbn && rbn) continue;

    int bi = bandIndex(s.mhz);
    uint32_t bbit = bi < 0 ? BAND_OTHER_BIT : (1u << bi);
    if (!(f.bands & bbit)) continue;
    if (!(f.modes & (1u << modeGroup(s.mode)))) continue;
    if (!matchesPrefixes(f.prefixes, s.ref, s.activator)) continue;

    Row &r = out[count++];
    memset(&r, 0, sizeof(r));
    r.id = s.id;
    // "2026-11-18T03:44:19Z" -> "0344"
    if (strlen(s.ts) >= 16) { r.utc[0] = s.ts[11]; r.utc[1] = s.ts[12]; r.utc[2] = s.ts[14]; r.utc[3] = s.ts[15]; }
    copyStr(r.call, s.activator, sizeof(r.call));
    formatFreq(s.mhz, r.freq, sizeof(r.freq));
    copyStr(r.mode, s.mode, sizeof(r.mode));
    for (char *p = r.mode; *p; p++) *p = toupper((unsigned char)*p);
    copyStr(r.ref, s.ref, sizeof(r.ref));
    copyStr(r.summit, s.summit, sizeof(r.summit));
    if (s.points > 0) snprintf(r.pts, sizeof(r.pts), "%d", s.points);
    bool noteRbn = false;
    cleanNote(s.comments, r.note, sizeof(r.note), &noteRbn);
    r.rbn = rbn || noteRbn;
    r.qrt = qrt;
  }
  free(order);
  return count;
}

static void append(char *out, size_t n, const char *s) {
  size_t l = strlen(out);
  if (l + 1 < n) copyStr(out + l, s, n - l);
}

void describeFilter(const Filter &f, const Options &o, char *out, size_t n) {
  out[0] = 0;
  uint32_t real = f.bands & ((1u << BAND_COUNT) - 1);
  if ((f.bands & BANDS_ALL) == BANDS_ALL || real == (uint32_t)((1u << BAND_COUNT) - 1)) append(out, n, "All bands");
  else if (real == bandsHF()) append(out, n, "HF");
  else if (real == bandsVHF()) append(out, n, "VHF/UHF");
  else if (!real) append(out, n, "No bands");
  else {
    int listed = 0;
    for (int i = 0; i < BAND_COUNT; i++) {
      if (!(real & (1u << i))) continue;
      if (listed) append(out, n, " ");
      append(out, n, BANDS[i].name);
      listed++;
    }
  }
  append(out, n, "  \xC2\xB7  ");
  if ((f.modes & MODES_ALL) == MODES_ALL) append(out, n, "All modes");
  else if (!(f.modes & MODES_ALL)) append(out, n, "No modes");
  else {
    int listed = 0;
    for (int i = 0; i < MODE_COUNT; i++) {
      if (!(f.modes & (1u << i))) continue;
      if (listed) append(out, n, " ");
      append(out, n, MODE_NAMES[i]);
      listed++;
    }
  }
  if (f.prefixes[0]) {
    append(out, n, "  \xC2\xB7  ");
    append(out, n, f.prefixes);
  }
  if (o.hideRbn) append(out, n, "  \xC2\xB7  no RBN");
}
