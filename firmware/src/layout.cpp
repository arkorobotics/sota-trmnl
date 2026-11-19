#include "layout.h"
#include "fonts.h"
#include <stdio.h>
#include <string.h>

static const int MARGIN = 16;
static const int HEADER_H = 54;
static const int SUB_H = 28;          // filter line strip
static const int LABEL_Y = HEADER_H + SUB_H;
static const int LABEL_H = 22;
static const int TABLE_Y = LABEL_Y + LABEL_H + 2;
static const int ROW_H = 28;
static const int ROW_BASE = 21;       // baseline offset within a row
static const int FOOTER_H = 28;       // clock bar
static const int FOOTER_Y = Canvas::H - FOOTER_H;
static const int GAP = 10;
static const int TAG_H = 17;          // QRT / RBN pill height

struct Col { const char *label; int w; Align align; };
// UTC, activator, MHz, mode, summit, name, pts, note (note takes the rest)
static const Col COLS[] = {
    {"UTC", 48, LEFT},     {"ACTIVATOR", 116, LEFT}, {"MHz", 80, RIGHT}, {"MODE", 44, LEFT},
    {"SUMMIT", 130, LEFT}, {"NAME", 96, LEFT},      {"PTS", 26, RIGHT}, {"NOTE", 0, LEFT},
};
static const int NCOLS = sizeof(COLS) / sizeof(COLS[0]);

static void columnX(int *xs, int *ws) {
  int fixed = 0;
  for (int i = 0; i < NCOLS; i++) fixed += COLS[i].w;
  fixed += GAP * (NCOLS - 1);
  int x = MARGIN;
  for (int i = 0; i < NCOLS; i++) {
    xs[i] = x;
    ws[i] = COLS[i].w ? COLS[i].w : (Canvas::W - 2 * MARGIN - fixed);
    x += ws[i] + GAP;
  }
}

// Mountain mark: a tall peak with a smaller one in front, separated by a thin gap.
static void mountain(Canvas &c, int x, int y, int size, bool black) {
  int h = size, w = size * 5 / 3;
  // back peak
  c.fillTriangle(x, y + h, x + w * 2 / 5, y, x + w * 4 / 5, y + h, black);
  // front peak with a 2px halo in the background colour
  int fx0 = x + w * 2 / 5, fx1 = x + w, fpx = x + w * 7 / 10, fpy = y + h * 2 / 5;
  int g = size >= 40 ? 3 : 2;
  c.fillTriangle(fx0 - g * 2, y + h, fpx, fpy - g * 2, fx1 + g * 2, y + h, !black);
  c.fillTriangle(fx0, y + h, fpx, fpy, fx1, y + h, black);
  c.fillRect(x, y + h, w + 1, 1, black);
}

static void battery(Canvas &c, int x, int y, int pct, bool black) {
  // 24x12 body + 2x5 nub
  c.rect(x, y, 24, 12, black);
  c.fillRect(x + 24, y + 3, 2, 6, black);
  int fill = (pct * 20 + 50) / 100;
  if (fill > 20) fill = 20;
  if (fill < 0) fill = 0;
  c.fillRect(x + 2, y + 2, fill, 8, black);
}

static void header(Canvas &c, const SpotsScreen &s) {
  c.fillRect(0, 0, Canvas::W, HEADER_H, true);
  mountain(c, MARGIN, 14, 26, false);
  c.text(FONT_TITLE, MARGIN + 54, 38, "Summits on the Air", false);

  // Right side: preset pill, preset dots, battery.
  int x = Canvas::W - MARGIN;
  if (s.preset[0]) {
    int tw = c.textWidth(FONT_CHIP, s.preset);
    int pw = tw + 26, ph = 32;
    x -= pw;
    c.fillRoundRect(x, (HEADER_H - ph) / 2, pw, ph, 16, false);
    c.text(FONT_CHIP, x + 13, HEADER_H / 2 + 7, s.preset, true);
    x -= 12;
  }
  if (s.presetCount > 1) {
    for (int i = s.presetCount - 1; i >= 0; i--) {
      x -= 8;
      if (i == s.presetIndex) c.fillRect(x, HEADER_H / 2 - 3, 7, 7, false);
      else c.rect(x, HEADER_H / 2 - 3, 7, 7, false);
      x -= 4;
    }
    x -= 12;
  }
  if (s.battery >= 0) {
    x -= 26;
    battery(c, x, HEADER_H / 2 - 6, s.battery, false);
    char pct[8];
    snprintf(pct, sizeof(pct), "%d%%", s.battery);
    int pw = c.textWidth(FONT_SMALL, pct);
    x -= pw + 6;
    c.text(FONT_SMALL, x, HEADER_H / 2 + 6, pct, false);
  }
  if (s.usb) {
    // lightning bolt = on USB power / charging
    x -= 13;
    int y = HEADER_H / 2 - 8;
    c.fillTriangle(x + 6, y, x + 1, y + 9, x + 6, y + 9, false);
    c.fillTriangle(x + 4, y + 7, x + 9, y + 7, x + 3, y + 16, false);
  }
}

static void subheader(Canvas &c, const SpotsScreen &s) {
  int base = HEADER_H + 20;
  int right = Canvas::W - MARGIN;
  if (s.status[0]) {
    int tw = c.textWidth(FONT_SMALL, s.status);
    c.text(FONT_SMALL, right - tw, base, s.status);
    right -= tw + 6;
    right -= c.tag(FONT_TAG, right - c.tagWidth(FONT_TAG, "OFFLINE"), base - 14, TAG_H, "OFFLINE", true) + 12;
  }
  c.textFit(FONT_SMALL, MARGIN, base, right - MARGIN, s.filterLine);
  c.hline(0, LABEL_Y - 1, Canvas::W);
}

// Bottom bar: UTC and local time of this update, settings address on the right.
static void footer(Canvas &c, const SpotsScreen &s) {
  c.hline(0, FOOTER_Y, Canvas::W);
  int base = FOOTER_Y + 20;
  int x = MARGIN;
  if (s.utcTime[0]) {
    x = c.text(FONT_SMALL, x, base, "UTC ", true);
    x = c.text(FONT_ROW_BOLD, x, base + 1, s.utcTime, true);
    if (s.localTime[0]) {
      x = c.text(FONT_SMALL, x + 22, base, "Local ", true);
      x = c.text(FONT_ROW_BOLD, x, base + 1, s.localTime, true);
      if (s.localZone[0]) c.text(FONT_SMALL, x + 6, base, s.localZone, true);
    }
  }
  if (s.host[0]) c.textFit(FONT_SMALL, Canvas::W / 2, base, Canvas::W / 2 - MARGIN, s.host, RIGHT);
}

void renderSpots(Canvas &c, const SpotsScreen &s) {
  c.clear();
  c.resetClip();
  header(c, s);
  subheader(c, s);
  footer(c, s);

  int xs[NCOLS], ws[NCOLS];
  columnX(xs, ws);

  if (s.nrows == 0) {
    int cy = (TABLE_Y + FOOTER_Y) / 2;
    mountain(c, Canvas::W / 2 - 50, cy - 110, 60, true);
    if (s.loading) {
      c.textFit(FONT_MED, 0, cy + 10, Canvas::W, "Loading spots\xE2\x80\xA6", CENTER);
      c.textFit(FONT_SMALL, MARGIN, cy + 42, Canvas::W - 2 * MARGIN, s.filterLine, CENTER);
      return;
    }
    c.textFit(FONT_MED, 0, cy + 10, Canvas::W, "No spots match this preset", CENTER);
    c.textFit(FONT_SMALL, MARGIN, cy + 42, Canvas::W - 2 * MARGIN, s.filterLine, CENTER);
    c.textFit(FONT_SMALL, 0, cy + 66, Canvas::W, "Press the button for the next preset", CENTER);
    return;
  }

  // Column labels
  int ly = LABEL_Y + 16;
  for (int i = 0; i < NCOLS; i++)
    c.textFit(FONT_LABEL, xs[i], ly, ws[i], COLS[i].label, COLS[i].align, true, 1);
  c.hline(MARGIN, TABLE_Y - 2, Canvas::W - 2 * MARGIN);

  for (int r = 0; r < s.nrows && r < MAX_ROWS; r++) {
    const Row &row = s.rows[r];
    int top = TABLE_Y + r * ROW_H;
    if (top + ROW_H > FOOTER_Y - 2) break;
    int base = top + ROW_BASE;
    bool inv = row.isNew;
    bool fg = !inv;  // true = black ink
    if (inv) c.fillRoundRect(MARGIN - 8, top + 1, Canvas::W - 2 * MARGIN + 16, ROW_H - 1, 4, true);
    else if (r > 0 && !s.rows[r - 1].isNew) c.dottedHline(MARGIN, top, Canvas::W - 2 * MARGIN, 3);

    c.textFit(FONT_ROW, xs[0], base, ws[0], row.utc, LEFT, fg);

    c.textFit(FONT_ROW_BOLD, xs[1], base, ws[1], row.call, LEFT, fg);
    c.textFit(FONT_ROW, xs[2], base, ws[2], row.freq, RIGHT, fg);
    // A QRT spot takes the MODE column: the activator has gone off the air.
    int tagTop = top + (ROW_H - TAG_H) / 2 + 1;
    if (row.qrt) c.tag(FONT_TAG, xs[3], tagTop, TAG_H, "QRT", false, fg);
    else c.textFit(FONT_ROW, xs[3], base, ws[3], row.mode, LEFT, fg);
    c.textFit(FONT_ROW, xs[4], base, ws[4], row.ref, LEFT, fg);
    c.textFit(FONT_NOTE, xs[5], base, ws[5], row.summit, LEFT, fg);
    c.textFit(FONT_ROW, xs[6], base, ws[6], row.pts, RIGHT, fg);

    int nx = xs[7], nw = ws[7];
    if (row.rbn) {
      int tw = c.tag(FONT_TAG, nx, tagTop, TAG_H, "RBN", true, fg);
      nx += tw + 5;
      nw -= tw + 5;
    }
    c.textFit(FONT_NOTE, nx, base, nw, row.note, LEFT, fg);
  }
}

void renderMessage(Canvas &c, const char *title, const char *const *lines, int nlines, const char *footer) {
  c.clear();
  c.resetClip();
  c.fillRect(0, 0, Canvas::W, 10, true);
  int y = 70;
  mountain(c, Canvas::W / 2 - 58, y, 70, true);
  y += 70 + 64;
  c.textFit(FONT_BIG, MARGIN, y, Canvas::W - 2 * MARGIN, title, CENTER);
  y += 22;
  for (int i = 0; i < nlines; i++) {
    // A line starting with '*' is emphasised (e.g. the Wi-Fi network name)
    bool em = lines[i][0] == '*';
    y += em ? 40 : 34;
    c.textFit(em ? FONT_TITLE : FONT_MED, MARGIN, y, Canvas::W - 2 * MARGIN, lines[i] + (em ? 1 : 0), CENTER);
  }
  if (footer && footer[0]) {
    c.hline(MARGIN, Canvas::H - 40, Canvas::W - 2 * MARGIN);
    c.textFit(FONT_SMALL, MARGIN, Canvas::H - 16, Canvas::W - 2 * MARGIN, footer, CENTER);
  }
}

static uint32_t fnv(uint32_t h, const void *data, size_t n) {
  const uint8_t *p = (const uint8_t *)data;
  for (size_t i = 0; i < n; i++) { h ^= p[i]; h *= 16777619u; }
  return h;
}
static uint32_t fnvs(uint32_t h, const char *s) { return fnv(h, s, strlen(s) + 1); }

uint32_t screenHash(const SpotsScreen &s) {
  uint32_t h = 2166136261u;
  h = fnvs(h, s.preset);
  h = fnv(h, &s.presetIndex, sizeof(s.presetIndex));
  h = fnv(h, &s.presetCount, sizeof(s.presetCount));
  h = fnvs(h, s.filterLine);
  h = fnvs(h, s.status);
  h = fnvs(h, s.host);
  h = fnv(h, &s.battery, sizeof(s.battery));
  h = fnv(h, &s.usb, sizeof(s.usb));
  h = fnvs(h, s.utcTime);
  h = fnvs(h, s.localTime);
  h = fnvs(h, s.localZone);
  h = fnv(h, &s.nrows, sizeof(s.nrows));
  for (int i = 0; i < s.nrows; i++) {
    const Row &r = s.rows[i];
    h = fnv(h, &r.id, sizeof(r.id));
    h = fnvs(h, r.call); h = fnvs(h, r.freq); h = fnvs(h, r.mode); h = fnvs(h, r.ref);
    h = fnvs(h, r.note);
    uint8_t flags = r.qrt | (r.rbn << 1) | (r.isNew << 2);
    h = fnv(h, &flags, 1);
  }
  return h;
}
