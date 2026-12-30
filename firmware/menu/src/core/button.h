// One button for everything: click, double click, long press.
#pragma once
#include <stdint.h>

struct Button {
  enum Event { NONE, CLICK, DOUBLE, LONG };
  static constexpr uint32_t STEADY = 20, GAP = 300, HOLD = 600;        // milliseconds
  Event update(bool down, uint32_t now) {
    if (down != raw) { raw = down; edge = now; }
    if (raw != pressed && now - edge >= STEADY) {                       // contacts bounce for a moment
      pressed = raw;
      if (pressed) { since = now; used = false; }
      else if (!used) { released = now; if (++clicks == 2) { clicks = 0; return DOUBLE; } }
    }
    if (pressed && !used && now - since >= HOLD) { used = true; clicks = 0; return LONG; }
    if (!pressed && !raw && clicks == 1 && now - released >= GAP) { clicks = 0; return CLICK; }
    return NONE;
  }
 private:
  bool raw = false, pressed = false, used = false;
  int clicks = 0;
  uint32_t edge = 0, since = 0, released = 0;
};
