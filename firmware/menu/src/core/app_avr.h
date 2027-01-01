#pragma once
#include "app.h"
#include "avr_isp.h"
#include "avr_link.h"
#include "avr_programs.h"

// Programs an ATtiny85 chip that is connected with four wires, 3V3 and GND.
class AvrApp : public App {
 public:
  enum Page { HOME, WIRES, ASK, WORK, RESULT, VOLT, LIVE, SET };
  enum Job { BUTTON, POWER, WATCH, CHECK, MEASURE, BLINK, SHOW_WIRES, JOBS };      // the same order as in the menu
  static constexpr int NOMINAL = 72090;                        // 1.1 V * 1024 * 64 readings, in mV / 1000: supply in mV = this * 1000 / sum
  const char* name() const override { return "ATtiny85"; }
  void begin(Board&, uint32_t) override { page = HOME; list = List(); }
  void end(Board&) override { isp.stop(); }
  bool key(Board& b, const Key& k, uint32_t) override {
    bool back = (k.code == KEY_ESC || k.code == KEY_BACK) && !k.repeat, enter = k.code == KEY_ENTER && !k.repeat;
    switch (page) {
      case HOME:
        if (list.key(k, JOBS)) return true;
        if (!enter) return false;
        job = (Job)list.sel; if (job == SHOW_WIRES) { page = WIRES; wires = 0; } else if (job == CHECK) work(b); else if (job == WATCH) watch(); else page = ASK;
        return true;
      case ASK: if (back) page = HOME; else if (enter && !k.pad) work(b); return true;            // it erases the chip: no touchpad tap
      case WORK: if (back) { isp.stop(); page = HOME; } return true;
      case WIRES: if (back || enter) page = HOME; else if (k.code == KEY_UP || k.code == KEY_DOWN) wires ^= 1; return true;
      case VOLT: case LIVE: if (back) page = HOME; else if (enter && sum) { from = page; page = SET; digit = 0; tooFar = false; edit = (volts() + 5) / 10; if (edit > 999) edit = 999; } return true;
      case SET: setKey(b, k, back, enter); return true;
      default: if (back || enter) page = HOME; return true;
    }
  }
  void tick(Board& b, uint32_t now) override {
    if (page == LIVE) {
      if (!shown || (asked && now - askedAt < 700)) return;
      AvrValues v; asked = true; bool ok = avrAsk(b.isp(), v) || avrAsk(b.isp(), v); askedAt = now;
      sum = 0; if (ok && sane(v.sum)) { on = v.on; power = v.power; down = v.button; take(b, v.sum, v.osc); }           // no answer: no old number either
      return;
    }
    if (page != WORK || !shown) return;                       // first show the page, then work
    isp.step();
    if (isp.state == AvrIsp::BUSY) return;
    if ((job != MEASURE && job != BUTTON && job != POWER) || isp.state != AvrIsp::OK) { page = RESULT; return; }
    if (!written) { adapt(b); return; }                       // the chip is there, and its clock is known
    if (job != MEASURE) { watch(); return; }                    // the chip runs already
    const uint8_t* e = isp.chip.ee; int n = e[0] | e[1] << 8;
    if (e[3] != marker || e[2] != (uint8_t)~(e[0] ^ e[1]) || !sane(n)) { page = RESULT; return; }
    take(b, n, isp.chip.osc); page = VOLT;
  }
  void draw(Board&, Screen& s, uint32_t) override {
    int y = s.barH() + 2, r = s.rowH(NORMAL); char t[40];
    static const char* const NAMES[] = {"Write button + LED", "Write power switch", "Button FW live", "Check chip", "Measure voltage", "Write blink test", "Wires"};
    switch (page) {
      case HOME: s.bar("ATtiny85", ""); list.draw(s, JOBS, NORMAL, [&](int n) { return std::string(NAMES[n]); }); break;
      case WIRES: {
        static const char* const W[] = {"34  > 1 RESET", "33  > 7 SCK", "48  > 6 MISO", "26  > 5 MOSI", "3V3 > 8  GND > 4"};
        if (wires) { s.bar("More legs", "2/2"); s.text(4, y + 2, "2 > button > GND"); s.text(4, y + 2 + r, "3 > 330 ohm >"); s.text(4, y + 2 + 2 * r, "    LED > GND"); s.center(y + 4 * r, "LED: long leg to 330", SMALL); break; }
        s.bar("Heltec > leg", "1/2"); for (int i = 0; i < 5; i++) s.text(4, s.barH() + 1 + i * r, W[i]); break;
      }
      case ASK: s.bar(NAMES[job], ""); s.center(y + 2, "Erases the chip."); s.center(y + r + 2, "Only 3V3, never 5V!"); s.center(y + 3 * r, "Enter = yes"); s.center(y + 4 * r + 1, "(PRG: double click)", SMALL); break;
      case WORK:
        s.bar("ATtiny85", job == BLINK || job == BUTTON || job == POWER ? "write" : job == CHECK ? "check" : "measure"); s.center(y + r / 2, job == CHECK ? "Looking for chip" : "Working");
        if (job != CHECK) { int w = s.w() - 12; s.frame(6, y + 2 * r, w, 10); s.fill(8, y + 2 * r + 2, (w - 4) * isp.percent() / 100, 6); }
        s.center(y + 4 * r, job == CHECK ? "The chip restarts" : "Keep the wires on", SMALL); shown = true; break;
      case RESULT: result(s, y, r, t, sizeof t); break;
      case VOLT:
        s.bar("Chip voltage", calibrated ? "OK" : "about"); snprintf(t, sizeof t, "ATtiny: %d.%02d V", (volts() + 5) / 1000, (volts() + 5) / 10 % 100); s.center(y + 2, t);
        s.center(y + 2 * r - 2, calibrated ? "calibrated" : "NOT CALIBRATED", SMALL); s.center(y + 3 * r - 4, calibrated ? "" : "can be 10% wrong", SMALL);
        s.center(y + 4 * r, "Enter/2x = calibrate", SMALL); break;
      case LIVE:
        shown = true; s.bar("Button FW", !sum ? (asked ? "ERROR" : "..") : calibrated ? "OK" : "about");
        if (!sum) { if (asked) { s.center(y + 4, "No answer"); s.center(y + 2 * r, "Write button FW first,", SMALL); s.center(y + 3 * r - 2, "or check the wires", SMALL); } else s.center(y + r, "Asking the chip"); s.center(y + 4 * r, "Esc / hold PRG = back", SMALL); break; }
        snprintf(t, sizeof t, "%d.%02d V  %s %s", (volts() + 5) / 1000, (volts() + 5) / 10 % 100, power ? "PWR" : "LED", on ? "ON" : "off"); s.center(y + 2, t);
        s.center(y + 2 * r - 3, down ? "button: pressed" : "button: not pressed", SMALL); s.center(y + 3 * r - 4, calibrated ? "calibrated" : "NOT CALIBRATED (10%)", SMALL);
        s.center(y + 4 * r, "Enter/2x = calibrate", SMALL); break;
      case SET: {
        s.bar("Your multimeter", ""); s.center(y, tooFar ? "Too far away: check!" : "Volts, legs 8 and 4:", SMALL);
        snprintf(t, sizeof t, "%d.%02d V", edit / 100, edit % 100); int w = s.charW(NORMAL), x = (s.w() - 6 * w) / 2; s.text(x, y + r + 2, t);
        s.fill(x + (digit ? digit + 1 : 0) * w, y + 2 * r + 2, w - 1, 2);
        s.center(y + 3 * r, "Up/Down, or type it", SMALL); s.center(y + 4 * r, "PRG: 1x +1, 2x next", SMALL); break;
      }
    }
  }
  int volts() const { return sum ? (int)((int64_t)factor * 1000 / sum) : 0; }        // mV
  Page page = HOME; List list; AvrIsp isp; Job job = BLINK; bool calibrated = false, on = false, power = false, down = false; int sum = 0, edit = 0, digit = 0;

 private:
  bool shown = false, written = false, asked = false, tooFar = false; uint8_t image[sizeof AVR_BUTTON], osc[2] = {0}, marker = 0; int factor = NOMINAL, wires = 0; uint32_t askedAt = 0; Page from = VOLT;
  static_assert(sizeof AVR_BLINK <= sizeof AVR_BUTTON && sizeof AVR_VOLT <= sizeof AVR_BUTTON, "image is too small");
  static bool sane(int s) { return s > 10000 && s < 64 * 1023; }                         // about 1.1 to 7 V
  static bool good(int f) { return f > NOMINAL * 85 / 100 && f < NOMINAL * 115 / 100; }   // the reference is 1.0 to 1.2 V; a little more for the multimeter
  int chipId() const { return 1 << 16 | osc[0] << 8 | osc[1]; }         // the calibration belongs to one chip; most chips differ here
  template <size_t N> size_t load(const uint16_t (&p)[N]) { for (size_t i = 0; i < 2 * N; i++) image[i] = p[i / 2] >> (i & 1 ? 8 : 0); return 2 * N; }
  void work(Board& b) {
    size_t n = job == BLINK ? load(AVR_BLINK) : 0; written = shown = false; sum = 0; page = WORK;
    isp.start(b.isp(), n ? image : nullptr, n);                // MEASURE, BUTTON and POWER look at the chip first
  }
  void watch() { page = LIVE; shown = asked = false; sum = 0; }
  void take(Board& b, int s, const uint8_t* id) {              // a new value from the chip, with the calibration of this chip
    sum = s; osc[0] = id[0]; osc[1] = id[1]; factor = b.loadNumber("avrcal"); calibrated = b.loadNumber("avrosc") == chipId() && good(factor); if (!calibrated) factor = NOMINAL;
  }
  void word(int at, uint16_t v) { image[2 * at] = v; image[2 * at + 1] = v >> 8; }
  void adapt(Board& b) {                                       // the clock of the chip is known now: finish the program and write it
    int source = isp.chip.low & 15, speed = 1;
    long hz = source == 1 ? 16500000 : source == 2 ? 8000000 : source == 3 ? 6400000 : source == 4 ? 128000 : 20000000; if (!(isp.chip.low & 0x80)) hz /= 8;
    while (speed < 7 && hz >> speed > 200000) speed++;         // the ADC wants 50 to 200 kHz
    written = true;
    if (job != MEASURE) {
      size_t n = load(AVR_BUTTON); word(3, avrLdi(20, 0xC0 | speed)); word(4, avrLdi(19, isp.chip.osc[0])); word(5, avrLdi(23, isp.chip.osc[1])); word(6, avrLdi(27, job == POWER));
      isp.start(b.isp(), image, n); return;
    }
    size_t n = load(AVR_VOLT);
    do marker = b.random(); while (marker == 0xFF || marker == isp.chip.ee[3]);       // so an old result never looks new
    word(0, avrLdi(20, 0xC0 | speed)); word(1, avrLdi(19, marker)); isp.start(b.isp(), image, n, 400);
  }
  void setKey(Board& b, const Key& k, bool back, bool enter) {
    static const int STEP[] = {100, 10, 1}; int st = STEP[digit], now = edit / st % 10;
    if (back) { page = from; return; }
    int to = -1; if (k.code == KEY_UP || (k.button && k.code == KEY_DOWN)) to = (now + 1) % 10; else if (k.code == KEY_DOWN) to = (now + 9) % 10; else if (k.ch >= '0' && k.ch <= '9') to = k.ch - '0';
    if (to >= 0) { edit += (to - now) * st; tooFar = false; if (k.ch && digit < 2) digit++; return; }
    if (k.code == KEY_LEFT && digit) digit--;
    if (k.code == KEY_RIGHT && digit < 2) digit++;
    if (!enter) return;
    if (k.button && digit < 2) { digit++; return; }
    int f = (int)((int64_t)edit * 10 * sum / 1000);
    if (!good(f)) { tooFar = true; digit = 0; return; }
    factor = f; calibrated = true; b.saveNumber("avrcal", f); b.saveNumber("avrosc", chipId()); page = from;
  }
  void result(Screen& s, int y, int r, char* t, size_t n) {
    const AvrChip& c = isp.chip; const char *big = "", *a = "", *z = ""; bool ok = isp.state == AvrIsp::OK && job != MEASURE;
    switch (isp.state) {
      case AvrIsp::OK:
        if (job == MEASURE) { big = "No result"; a = "The program did not run"; z = "or 3V3 is not stable"; break; }
        snprintf(t, n, "Fuses %02X %02X %02X", c.low, c.high, c.ext); a = t;
        if (job == BLINK) { big = "Written, checked"; a = "LED on leg 3 blinks"; z = "1 time per second"; } else { big = "ATtiny85 found"; z = (c.lock & 3) == 3 ? "not locked" : "locked: erase opens it"; }
        break;
      case AvrIsp::NO_CHIP: big = "No chip found"; a = "Check wires, 3V3, GND"; z = "and where leg 1 is"; break;
      case AvrIsp::WRONG_CHIP: big = "Not an ATtiny85"; snprintf(t, n, "It says %02X %02X %02X", c.sig[0], c.sig[1], c.sig[2]); a = t; z = "Nothing was changed"; break;
      case AvrIsp::BAD_ERASE: big = "Erase failed"; a = "Check 3V3 and wires"; break;
      case AvrIsp::BAD_VERIFY: big = "Check failed"; snprintf(t, n, "Wrong byte at %u", (unsigned)isp.badAt); a = t; z = "Try it again"; break;
      case AvrIsp::STUCK: big = "Chip stays busy"; a = "Check 3V3 and wires"; break;
      default: big = "Program too big";
    }
    s.bar("ATtiny85", ok ? "OK" : "ERROR");
    s.center(y + 4, big); s.center(y + 2 * r, a, SMALL); s.center(y + 3 * r - 2, z, SMALL); s.center(y + 4 * r, "Enter = back", SMALL);
  }
};
