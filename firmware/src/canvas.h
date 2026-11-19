// 1-bit framebuffer and drawing primitives for an 800x480 e-ink panel.
// Pure C++ (no Arduino), so the same code renders on the device and in the
// desktop preview tool (tools/preview.cpp).
#pragma once
#include <stdint.h>
#include <stddef.h>

struct Glyph {
  uint16_t cp;     // Unicode code point
  uint32_t off;    // byte offset into Font::bits
  uint8_t w, h;    // bitmap size
  int8_t dx, dy;   // bitmap top-left relative to the pen position on the baseline
  uint8_t adv;     // horizontal advance
};

struct Font {
  const uint8_t *bits;
  const Glyph *glyphs;  // sorted by cp
  uint16_t count;
  uint8_t ascent, descent;
};

enum Align { LEFT, RIGHT, CENTER };

class Canvas {
public:
  static const int W = 800, H = 480, STRIDE = W / 8;
  uint8_t buf[STRIDE * H];  // bit = 1 -> white, MSB is the leftmost pixel (bb_epaper 1-bpp layout)

  void clear() { for (size_t i = 0; i < sizeof(buf); i++) buf[i] = 0xFF; }
  void setClip(int x0, int y0, int x1, int y1) { cx0 = x0; cy0 = y0; cx1 = x1; cy1 = y1; }
  void resetClip() { setClip(0, 0, W, H); }

  void pixel(int x, int y, bool black);
  void fillRect(int x, int y, int w, int h, bool black);
  void hline(int x, int y, int w, bool black = true) { fillRect(x, y, w, 1, black); }
  void vline(int x, int y, int h, bool black = true) { fillRect(x, y, 1, h, black); }
  void rect(int x, int y, int w, int h, bool black = true, int t = 1);
  void fillRoundRect(int x, int y, int w, int h, int r, bool black);
  void roundRect(int x, int y, int w, int h, int r, bool black = true);
  void fillTriangle(int x0, int y0, int x1, int y1, int x2, int y2, bool black);
  // Sparse dot pattern that reads as a light gray on e-ink.
  void shade(int x, int y, int w, int h, int density = 3);
  void dottedHline(int x, int y, int w, int step = 3);

  int textWidth(const Font &f, const char *utf8, int tracking = 0) const;
  // Draws at baseline y; returns x after the last glyph.
  int text(const Font &f, int x, int y, const char *utf8, bool black = true, int tracking = 0);
  // Draws text inside [x, x+w), truncating with an ellipsis if needed.
  void textFit(const Font &f, int x, int y, int w, const char *utf8, Align a = LEFT, bool black = true,
               int tracking = 0);
  // A small rounded "pill" tag (e.g. QRT, RBN) of height h, with the label centred
  // on its actual ink (not the font's ascent). Returns its width.
  int tag(const Font &f, int x, int top, int h, const char *label, bool filled, bool black = true);
  int tagWidth(const Font &f, const char *label) const { return textWidth(f, label, 1) + 8; }

private:
  int cx0 = 0, cy0 = 0, cx1 = W, cy1 = H;
};

const Glyph *findGlyph(const Font &f, uint32_t cp);
// Decodes one UTF-8 code point and advances *s.
uint32_t utf8Next(const char **s);
