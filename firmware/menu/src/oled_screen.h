// Screen on a 1-bit display with the u8g2 library.
#pragma once
#include <string.h>
#include "u8g2.h"
#include "core/screen.h"

class OledScreen : public Screen {
 public:
  explicit OledScreen(u8g2_t* display) : g(display) {}
  int w() const override { return u8g2_GetDisplayWidth(g); }
  int h() const override { return u8g2_GetDisplayHeight(g); }
  int charW(Font f) const override { return f == NORMAL ? 6 : 5; }
  int rowH(Font f) const override { return f == NORMAL ? 10 : 8; }
  void clear() override { u8g2_ClearBuffer(g); u8g2_SetFontMode(g, 1); }
  void text(int x, int y, const char* s, Font f, Ink ink) override {
    u8g2_SetFont(g, f == NORMAL ? u8g2_font_6x10_tr : u8g2_font_5x7_tr);
    u8g2_SetDrawColor(g, ink != PAPER);
    for (; *s; s++, x += charW(f)) if (x >= 0 && x < w()) u8g2_DrawGlyph(g, x, y + (f == NORMAL ? 8 : 7), *s);
  }
  void fill(int x, int y, int fw, int fh, Ink ink) override { if (fw > 0 && fh > 0) { u8g2_SetDrawColor(g, ink != PAPER); u8g2_DrawBox(g, x, y, fw, fh); } }
  void frame(int x, int y, int fw, int fh, Ink ink) override { u8g2_SetDrawColor(g, ink != PAPER); u8g2_DrawFrame(g, x, y, fw, fh); }
  // Send the picture only if it changed: less waiting for the slow display bus.
  void show() {
    const uint8_t* b = u8g2_GetBufferPtr(g);
    if (sent && !memcmp(last, b, sizeof last)) return;
    memcpy(last, b, sizeof last); sent = true;
    u8g2_SendBuffer(g);
  }

 private:
  u8g2_t* g;
  uint8_t last[1024];
  bool sent = false;
};
