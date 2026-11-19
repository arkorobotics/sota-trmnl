#include "canvas.h"
#include <string.h>

static inline int imin(int a, int b) { return a < b ? a : b; }
static inline int imax(int a, int b) { return a > b ? a : b; }

void Canvas::pixel(int x, int y, bool black) {
  if (x < cx0 || y < cy0 || x >= cx1 || y >= cy1) return;
  uint8_t &b = buf[y * STRIDE + (x >> 3)];
  uint8_t m = 0x80 >> (x & 7);
  if (black) b &= ~m; else b |= m;
}

void Canvas::fillRect(int x, int y, int w, int h, bool black) {
  int x0 = imax(x, cx0), y0 = imax(y, cy0), x1 = imin(x + w, cx1), y1 = imin(y + h, cy1);
  for (int yy = y0; yy < y1; yy++)
    for (int xx = x0; xx < x1; xx++) pixel(xx, yy, black);
}

void Canvas::rect(int x, int y, int w, int h, bool black, int t) {
  fillRect(x, y, w, t, black);
  fillRect(x, y + h - t, w, t, black);
  fillRect(x, y, t, h, black);
  fillRect(x + w - t, y, t, h, black);
}

// Quarter-circle insets for a radius r (row i -> how many pixels to skip).
static int cornerInset(int r, int i) {
  // i in [0, r): distance from the top of the corner box
  int dy = r - i;
  int x = 0;
  while ((x + 1) * (x + 1) + dy * dy <= r * r + r) x++;  // +r rounds the curve slightly outward
  return r - x;
}

void Canvas::fillRoundRect(int x, int y, int w, int h, int r, bool black) {
  r = imin(r, imin(w, h) / 2);
  for (int i = 0; i < h; i++) {
    int inset = 0;
    if (i < r) inset = cornerInset(r, i);
    else if (i >= h - r) inset = cornerInset(r, h - 1 - i);
    fillRect(x + inset, y + i, w - 2 * inset, 1, black);
  }
}

void Canvas::roundRect(int x, int y, int w, int h, int r, bool black) {
  // Outline = filled shape minus an inset filled shape (also clears the inside for legibility).
  fillRoundRect(x, y, w, h, r, black);
  fillRoundRect(x + 1, y + 1, w - 2, h - 2, r > 1 ? r - 1 : 0, !black);
}

void Canvas::fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, bool black) {
  // sort by y
  if (y0 > y1) { int t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
  if (y1 > y2) { int t = y1; y1 = y2; y2 = t; t = x1; x1 = x2; x2 = t; }
  if (y0 > y1) { int t = y0; y0 = y1; y1 = t; t = x0; x0 = x1; x1 = t; }
  for (int y = y0; y <= y2; y++) {
    float xa = (y2 == y0) ? x0 : x0 + (float)(x2 - x0) * (y - y0) / (y2 - y0);
    float xb;
    if (y < y1) xb = (y1 == y0) ? x0 : x0 + (float)(x1 - x0) * (y - y0) / (y1 - y0);
    else xb = (y2 == y1) ? x1 : x1 + (float)(x2 - x1) * (y - y1) / (y2 - y1);
    if (xa > xb) { float t = xa; xa = xb; xb = t; }
    fillRect((int)(xa + 0.5f), y, (int)(xb + 0.5f) - (int)(xa + 0.5f) + 1, 1, black);
  }
}

void Canvas::shade(int x, int y, int w, int h, int density) {
  for (int yy = y; yy < y + h; yy++) {
    if ((yy - y) % density != 1) continue;
    int phase = ((yy - y) / density) % 2 ? density / 2 + 1 : 0;
    for (int xx = x + phase; xx < x + w; xx += density + 1) pixel(xx, yy, true);
  }
}

void Canvas::dottedHline(int x, int y, int w, int step) {
  for (int xx = x; xx < x + w; xx += step) pixel(xx, y, true);
}

uint32_t utf8Next(const char **s) {
  const unsigned char *p = (const unsigned char *)*s;
  uint32_t c = *p;
  int n = 0;
  if (c < 0x80) n = 0;
  else if ((c & 0xE0) == 0xC0) { c &= 0x1F; n = 1; }
  else if ((c & 0xF0) == 0xE0) { c &= 0x0F; n = 2; }
  else if ((c & 0xF8) == 0xF0) { c &= 0x07; n = 3; }
  else { *s += 1; return 0xFFFD; }
  p++;
  for (int i = 0; i < n; i++) {
    if ((*p & 0xC0) != 0x80) { *s = (const char *)p; return 0xFFFD; }
    c = (c << 6) | (*p++ & 0x3F);
  }
  *s = (const char *)p;
  return c;
}

const Glyph *findGlyph(const Font &f, uint32_t cp) {
  int lo = 0, hi = f.count - 1;
  while (lo <= hi) {
    int mid = (lo + hi) / 2;
    if (f.glyphs[mid].cp == cp) return &f.glyphs[mid];
    if (f.glyphs[mid].cp < cp) lo = mid + 1; else hi = mid - 1;
  }
  return nullptr;
}

int Canvas::textWidth(const Font &f, const char *s, int tracking) const {
  int w = 0, n = 0;
  while (*s) {
    const Glyph *g = findGlyph(f, utf8Next(&s));
    if (!g) continue;
    w += g->adv + tracking;
    n++;
  }
  return n ? w - tracking : 0;
}

int Canvas::text(const Font &f, int x, int y, const char *s, bool black, int tracking) {
  while (*s) {
    const Glyph *g = findGlyph(f, utf8Next(&s));
    if (!g) continue;
    const uint8_t *bits = f.bits + g->off;
    int stride = (g->w + 7) / 8;
    for (int r = 0; r < g->h; r++)
      for (int c = 0; c < g->w; c++)
        if (bits[r * stride + (c >> 3)] & (0x80 >> (c & 7))) pixel(x + g->dx + c, y + g->dy + r, black);
    x += g->adv + tracking;
  }
  return x;
}

void Canvas::textFit(const Font &f, int x, int y, int w, const char *s, Align a, bool black, int tracking) {
  if (w <= 0 || !*s) return;
  int tw = textWidth(f, s, tracking);
  if (tw <= w) {
    int dx = a == RIGHT ? w - tw : a == CENTER ? (w - tw) / 2 : 0;
    text(f, x + dx, y, s, black, tracking);
    return;
  }
  // Truncate at a code point boundary so that text + "…" fits.
  static const char *ELL = "\xE2\x80\xA6";
  int ew = textWidth(f, ELL);
  char tmp[256];
  size_t n = strlen(s);
  if (n >= sizeof(tmp)) n = sizeof(tmp) - 1;
  memcpy(tmp, s, n);
  tmp[n] = 0;
  while (n > 0) {
    // drop one code point
    do { n--; } while (n > 0 && ((unsigned char)tmp[n] & 0xC0) == 0x80);
    while (n > 0 && tmp[n - 1] == ' ') n--;
    tmp[n] = 0;
    if (textWidth(f, tmp, tracking) + ew <= w) break;
  }
  int end = text(f, x, y, tmp, black, tracking);
  text(f, end, y, ELL, black);
}

int Canvas::tag(const Font &f, int x, int top, int h, const char *label, bool filled, bool black) {
  // Vertical ink extent of the label relative to the baseline.
  int inkTop = 0, inkBottom = 0;
  bool any = false;
  for (const char *p = label; *p;) {
    const Glyph *g = findGlyph(f, utf8Next(&p));
    if (!g || !g->h) continue;
    if (!any || g->dy < inkTop) inkTop = g->dy;
    if (!any || g->dy + g->h > inkBottom) inkBottom = g->dy + g->h;
    any = true;
  }
  int inkH = inkBottom - inkTop;
  int baseline = top + (h - inkH + 1) / 2 - inkTop;
  int w = tagWidth(f, label);
  if (filled) {
    fillRoundRect(x, top, w, h, 3, black);
    text(f, x + 4, baseline, label, !black, 1);
  } else {
    roundRect(x, top, w, h, 3, black);
    text(f, x + 4, baseline, label, black, 1);
  }
  return w;
}
