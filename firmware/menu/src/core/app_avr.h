#pragma once
#include "app.h"
#include "avr_blink.h"
#include "avr_isp.h"

// Programs an ATtiny85 chip that is connected with four wires, 3V3 and GND.
class AvrApp : public App {
 public:
  enum Page { HOME, WIRES, ASK, WORK, RESULT };
  const char* name() const override { return "ATtiny85"; }
  void begin(Board&, uint32_t) override { page = HOME; list = List(); }
  void end(Board&) override { isp.stop(); }
  bool key(Board& b, const Key& k, uint32_t) override {
    bool back = (k.code == KEY_ESC || k.code == KEY_BACK) && !k.repeat, enter = k.code == KEY_ENTER && !k.repeat;
    switch (page) {
      case HOME:
        if (list.key(k, 3)) return true;
        if (!enter) return false;
        if (list.sel == 0) page = ASK; else if (list.sel == 1) work(b, false); else page = WIRES;
        return true;
      case ASK: if (back) page = HOME; else if (enter && !k.pad) work(b, true); return true;      // it erases the chip: no touchpad tap
      case WORK: if (back) { isp.stop(); page = HOME; } return true;
      default: if (back || enter) page = HOME; return true;
    }
  }
  void tick(Board&, uint32_t) override {
    if (page != WORK) return;
    if (!shown) return;                                       // first show the page, then work
    isp.step();
    if (isp.state != AvrIsp::BUSY) page = RESULT;
  }
  void draw(Board&, Screen& s, uint32_t) override {
    int y = s.barH() + 2, r = s.rowH(NORMAL); char t[40];
    switch (page) {
      case HOME: s.bar("ATtiny85", ""); list.draw(s, 3, NORMAL, [&](int n) { return std::string(n == 0 ? "Write blink test" : n == 1 ? "Check chip" : "Wires"); }); s.center(y + 3 * r + 5, "Leg 3 + 330 ohm + LED", SMALL); break;
      case WIRES: {
        static const char* const W[] = {"34  > 1 RESET", "33  > 7 SCK", "48  > 6 MISO", "26  > 5 MOSI", "3V3 > 8  GND > 4"};
        s.bar("Heltec > leg", ""); for (int i = 0; i < 5; i++) s.text(4, s.barH() + 1 + i * r, W[i]); break;
      }
      case ASK: s.bar("Write blink test", ""); s.center(y + 2, "Everything on the"); s.center(y + r + 2, "chip is erased!"); s.center(y + 3 * r, "Enter = yes"); s.center(y + 4 * r + 1, "(PRG: double click)", SMALL); break;
      case WORK:
        s.bar("ATtiny85", writing ? "write" : "check"); s.center(y + r / 2, writing ? "Working" : "Looking for chip");
        if (writing) { int w = s.w() - 12; s.frame(6, y + 2 * r, w, 10); s.fill(8, y + 2 * r + 2, (w - 4) * isp.percent() / 100, 6); }
        s.center(y + 4 * r, "Keep the wires on", SMALL); shown = true; break;
      case RESULT: result(s, y, r, t, sizeof t); break;
    }
  }
  Page page = HOME; List list; AvrIsp isp;

 private:
  bool writing = false, shown = false; uint8_t image[sizeof AVR_BLINK];
  void work(Board& b, bool write) {
    for (size_t i = 0; i < sizeof image; i++) image[i] = AVR_BLINK[i / 2] >> (i & 1 ? 8 : 0);
    writing = write; shown = false; page = WORK; isp.start(b.isp(), write ? image : nullptr, sizeof image);
  }
  void result(Screen& s, int y, int r, char* t, size_t n) {
    const AvrChip& c = isp.chip; const char *big = "", *a = "", *z = "";
    switch (isp.state) {
      case AvrIsp::OK:
        snprintf(t, n, "Fuses %02X %02X %02X", c.low, c.high, c.ext); a = t;
        if (writing) { big = "Written, checked"; a = "The LED must blink:"; z = "1 time per second"; } else { big = "ATtiny85 found"; z = (c.lock & 3) == 3 ? "not locked" : "locked: erase opens it"; }
        break;
      case AvrIsp::NO_CHIP: big = "No chip found"; a = "Check wires, 3V3, GND"; z = "and where leg 1 is"; break;
      case AvrIsp::WRONG_CHIP: big = "Not an ATtiny85"; snprintf(t, n, "It says %02X %02X %02X", c.sig[0], c.sig[1], c.sig[2]); a = t; z = "Nothing was changed"; break;
      case AvrIsp::BAD_ERASE: big = "Erase failed"; a = "Check 3V3 and wires"; break;
      case AvrIsp::BAD_VERIFY: big = "Check failed"; snprintf(t, n, "Wrong byte at %u", (unsigned)isp.badAt); a = t; z = "Try it again"; break;
      case AvrIsp::STUCK: big = "Chip stays busy"; a = "Check 3V3 and wires"; break;
      default: big = "Program too big";
    }
    s.bar("ATtiny85", isp.state == AvrIsp::OK ? "OK" : "ERROR");
    s.center(y + 4, big); s.center(y + 2 * r, a, SMALL); s.center(y + 3 * r - 2, z, SMALL); s.center(y + 4 * r, "Enter = back", SMALL);
  }
};
