// Asks the button program (avr/button.S) for its values while it runs: no reset, so the LED stays as it is.
// Leg 7 low = question. Leg 6 low = answer is ready. Then 7 bytes, a new bit after every rise of leg 7.
#pragma once
#include "avr_isp.h"

struct AvrValues { bool on = false, button = false, power = false; int sum = 0; uint8_t osc[2] = {0}; };

inline bool avrAsk(IspWire& w, AvrValues& v) {
  uint8_t b[7] = {0}; bool ok = false; w.link(true); w.waitUs(200);
  if (w.miso()) {                                              // nobody may pull leg 6 low before the question
    w.sckLow(true);
    for (int i = 0; i < 60 && w.miso(); i++) w.waitMs(2);      // the chip wakes up and measures: about 15 ms
    if (!w.miso()) {
      ok = true;
      for (int i = 0; i < 56; i++) { w.sckLow(false); w.waitUs(300); b[i / 8] = b[i / 8] << 1 | w.miso(); w.sckLow(true); w.waitUs(300); }
    }
    w.sckLow(false); w.waitUs(300);
  }
  w.link(false);
  uint8_t x = 0xFF; for (int i = 0; i < 6; i++) x ^= b[i];
  if (!ok || b[0] != 0xA5 || b[1] > 7 || b[6] != x) return false;
  v.on = b[1] & 1; v.button = b[1] & 2; v.power = b[1] & 4; v.sum = b[2] | b[3] << 8; v.osc[0] = b[4]; v.osc[1] = b[5]; return true;
}
