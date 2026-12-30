// What an app may draw with. Apps ask for the size and never assume 128x64, so a
// color display only needs a new class with these functions.
#pragma once
#include <stdint.h>
#include <string>

enum Font { NORMAL, SMALL };                       // both fonts have a fixed width
enum Ink { PAPER, INK, ACCENT };                   // a 1-bit display shows ACCENT as INK

class Screen {
 public:
  virtual ~Screen() {}
  virtual int w() const = 0;
  virtual int h() const = 0;
  virtual int charW(Font f) const = 0;
  virtual int rowH(Font f) const = 0;              // distance between two text rows
  virtual void clear() = 0;
  virtual void text(int x, int y, const char* s, Font f = NORMAL, Ink ink = INK) = 0;  // y = top of the row
  virtual void fill(int x, int y, int w, int h, Ink ink = INK) = 0;
  virtual void frame(int x, int y, int w, int h, Ink ink = INK) = 0;

  int cols(Font f) const { return w() / charW(f); }
  void center(int y, const char* s, Font f = NORMAL, Ink ink = INK) {
    int n = 0;
    while (s[n]) n++;
    text((w() - n * charW(f)) / 2, y, s, f, ink);
  }
  int barH() const { return rowH(NORMAL) + 1; }
  // Title bar: name on the left, a short state on the right.
  void bar(const std::string& left, const std::string& right) {
    fill(0, 0, w(), barH(), ACCENT);
    int room = cols(NORMAL) - (int)right.size() - (right.empty() ? 0 : 1);
    text(2, 1, left.substr(0, room > 0 ? room : 0).c_str(), NORMAL, PAPER);
    text(w() - 2 - (int)right.size() * charW(NORMAL), 1, right.c_str(), NORMAL, PAPER);
  }
};

// The fonts have plain ASCII only: drop the accents of Hungarian letters, "?" for the rest.
inline std::string ascii(const char* s, size_t limit = 64) {
  std::string o;
  while (*s && o.size() < limit) {
    uint8_t c = *s++;
    if (c < 0x80) { o += c >= 32 && c < 127 ? (char)c : '.'; continue; }
    uint32_t u = 0; int more = 0;
    if (c >= 0xF0 && c < 0xF8) { u = c & 7; more = 3; } else if (c >= 0xE0) { u = c & 15; more = 2; } else if (c >= 0xC0) { u = c & 31; more = 1; }
    if (!more || c >= 0xF8) { o += '?'; continue; }
    while (more && ((uint8_t)*s & 0xC0) == 0x80) { u = u << 6 | ((uint8_t)*s++ & 0x3F); more--; }
    char r = '?';
    if (!more) switch (u) {
      case 0xE1: r = 'a'; break; case 0xC1: r = 'A'; break; case 0xE9: r = 'e'; break; case 0xC9: r = 'E'; break;
      case 0xED: r = 'i'; break; case 0xCD: r = 'I'; break;
      case 0xF3: case 0xF6: case 0x151: r = 'o'; break; case 0xD3: case 0xD6: case 0x150: r = 'O'; break;
      case 0xFA: case 0xFC: case 0x171: r = 'u'; break; case 0xDA: case 0xDC: case 0x170: r = 'U'; break;
      case 0x2018: case 0x2019: r = '\''; break; case 0x2013: case 0x2014: r = '-'; break;
      case 0x201C: case 0x201D: case 0x201E: r = '"'; break; case 0x2022: r = '*'; break; case 0x2026: r = '.'; break; case 0xA0: r = ' '; break; case 0x2192: r = '>'; break;
    }
    o += r;
  }
  return o;
}
