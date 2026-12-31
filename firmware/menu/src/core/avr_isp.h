// Programs an ATtiny85 over its ISP pins (datasheet: "Serial Programming"). Knows nothing about the board or the screen.
// It never writes fuses or lock bits, so it can't lock you out of the chip. Used by app_avr.h; any other image works too.
#pragma once
#include <stddef.h>
#include <stdint.h>

// The four wires. The test on the PC has a pretend chip behind it.
class IspWire {
 public:
  virtual ~IspWire() {}
  virtual void hold(bool on) = 0;           // true: RESET, SCK and MOSI low. false: all four are inputs, so the chip runs
  virtual void reset(bool low) = 0;         // low, or let go (the chip pulls it up itself)
  virtual uint8_t swap(uint8_t out) = 0;    // 8 bits, highest first, slow enough for a chip at 128 kHz
  virtual void waitMs(int ms) = 0;
  // For avr_link.h, while the chip runs. Nothing is ever driven high here: the pull-ups do it.
  virtual void link(bool on) = 0;           // true: SCK let go, MISO is an input with pull-up. false: all four are inputs
  virtual void sckLow(bool low) = 0;
  virtual bool miso() = 0;
  virtual void waitUs(int us) = 0;
};

struct AvrChip { uint8_t sig[3] = {0}, low = 0, high = 0, ext = 0, lock = 0, osc[2] = {0}, ee[4] = {0}; };   // osc: factory numbers, a little different in every chip; ee: start of the EEPROM

class AvrIsp {
 public:
  enum State { IDLE, BUSY, OK, NO_CHIP, WRONG_CHIP, BAD_ERASE, BAD_VERIFY, STUCK, TOO_BIG };
  static constexpr int PAGE = 64, FLASH = 8192;
  static constexpr uint8_t TINY85[3] = {0x1E, 0x93, 0x0B};

  // image = nullptr: only read the chip. The image must stay in memory until the end.
  // runMs > 0: let the new program run that long, then read the start of the EEPROM again.
  void start(IspWire& wire, const uint8_t* image, size_t size, int runMs = 0) {
    stop(); w = &wire; data = image; len = image ? size : 0; at = 0; job = ENTER; run = runMs; chip = AvrChip(); badAt = 0;
    state = len > FLASH ? TOO_BIG : BUSY;
  }
  // One short piece of work (at most about 0.2 s), so the caller can draw in between.
  void step() {
    if (state != BUSY) return;
    switch (job) {
      case ENTER:
        held = true;
        if (!enter()) { finish(NO_CHIP); break; }
        for (int i = 0; i < 3; i++) chip.sig[i] = cmd(0x30, 0, i, 0);
        for (int i = 0; i < 3; i++) if (chip.sig[i] != TINY85[i]) { finish(WRONG_CHIP); return; }
        chip.low = cmd(0x50, 0, 0, 0); chip.high = cmd(0x58, 0x08, 0, 0); chip.ext = cmd(0x50, 0x08, 0, 0); chip.lock = cmd(0x58, 0, 0, 0);
        for (int i = 0; i < 2; i++) chip.osc[i] = cmd(0x38, 0, i, 0);
        eeprom();
        if (!data) { finish(OK); break; }
        job = ERASE; break;
      case ERASE:
        cmd(0xAC, 0x80, 0, 0); w->waitMs(10);
        if (!ready()) { finish(STUCK); break; }
        if (!enter()) { finish(NO_CHIP); break; }              // the lock bits change only after a new start
        for (int i = 0; i < PAGE; i++) if (read(i) != 0xFF) { badAt = i; finish(BAD_ERASE); return; }
        job = WRITE; at = 0; break;
      case WRITE:
        if (at >= len) { job = VERIFY; at = 0; break; }
        for (int i = 0; i < PAGE; i++) cmd(i & 1 ? 0x48 : 0x40, 0, i / 2, at + i < len ? data[at + i] : 0xFF);   // low byte first
        cmd(0x4C, at / 2 >> 8, at / 2 & 0xE0, 0); w->waitMs(6);
        if (!ready()) { finish(STUCK); break; }
        at += PAGE; break;
      case VERIFY:
        for (int i = 0; i < PAGE && at < len; i++, at++) if (read(at) != data[at]) { badAt = at; finish(BAD_VERIFY); return; }
        if (at < len) break;
        if (run <= 0) { finish(OK); break; }
        w->hold(false); held = false; job = RUN; break;
      case RUN: w->waitMs(20); run -= 20; if (run <= 0) job = RESULT; break;
      case RESULT:
        held = true;
        if (!enter()) { finish(NO_CHIP); break; }
        eeprom(); finish(OK); break;
    }
  }
  void stop() { if (held) { w->hold(false); held = false; } if (state == BUSY) state = IDLE; }     // safe at any time
  int percent() const { return !len ? 0 : job > VERIFY ? 100 : job == VERIFY ? 50 + at * 50 / len : job == WRITE ? (at < len ? at : len) * 50 / len : 0; }

  State state = IDLE; AvrChip chip; size_t badAt = 0;

 private:
  enum Job { ENTER, ERASE, WRITE, VERIFY, RUN, RESULT };
  IspWire* w = nullptr; const uint8_t* data = nullptr; size_t len = 0, at = 0; Job job = ENTER; int run = 0; bool held = false;
  uint8_t cmd(uint8_t a, uint8_t b, uint8_t c, uint8_t d) { w->swap(a); w->swap(b); w->swap(c); return w->swap(d); }
  uint8_t read(size_t a) { return cmd(a & 1 ? 0x28 : 0x20, a / 2 >> 8, a / 2 & 0xFF, 0); }
  void eeprom() { for (int i = 0; i < 4; i++) chip.ee[i] = cmd(0xA0, 0, i, 0); }
  bool ready() { for (int i = 0; i < 20; i++) { if (!(cmd(0xF0, 0, 0, 0) & 1)) return true; w->waitMs(2); } return false; }
  bool enter() {
    w->hold(true);
    for (int i = 0; i < 4; i++) {
      w->reset(false); w->waitMs(1); w->reset(true); w->waitMs(25);        // a pulse on RESET while SCK is low, then at least 20 ms
      w->swap(0xAC); w->swap(0x53); uint8_t echo = w->swap(0); w->swap(0);
      if (echo == 0x53) return true;                                       // the chip repeats the second byte
    }
    return false;
  }
  void finish(State s) { state = s; w->hold(false); held = false; }
};
