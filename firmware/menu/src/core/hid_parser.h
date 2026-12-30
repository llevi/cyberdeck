// Reads a HID report map and decodes input reports with it.
// No Arduino code here, so it can also be tested on a normal computer.
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <vector>

struct HidField {
  uint8_t  id;          // report id (0 = no id)
  uint16_t bit;         // position of the first element, in bits
  uint8_t  size;        // bits per element
  uint16_t count;
  bool     variable, relative, isSigned;
  int32_t  lmin, lmax;
  uint32_t umin, umax;  // usage range (page << 16 | usage), if list is empty
  std::vector<uint32_t> list;

  uint32_t usageAt(uint32_t i) const {
    if (!list.empty()) return list[i < list.size() ? i : list.size() - 1];
    if (!umin && !umax) return 0;
    uint32_t u = umin + i;
    return u > umax ? umax : u;
  }
};

struct HidEvents {
  uint8_t  keys[16]; uint8_t nKeys = 0;    // newly pressed keyboard keys
  uint8_t  mods = 0;                       // bit 0..7 = LCtrl LShift LAlt LGui RCtrl RShift RAlt RGui
  uint32_t media[4]; uint8_t nMedia = 0;   // newly pressed media/system keys
  bool     pointer = false;                // the report has X/Y or mouse buttons
  int32_t  dx = 0, dy = 0, wheel = 0, pan = 0;
  uint32_t buttons = 0;                    // bit 0 left, 1 right, 2 middle; also "finger down" on a digitizer
};

struct HidState {              // remembered between reports, one per report characteristic
  uint8_t  held[32]; uint8_t nHeld = 0;
  uint32_t heldMedia[4]; uint8_t nHeldMedia = 0;
  bool     absValid = false; int32_t ax = 0, ay = 0;
};

class HidMap {
 public:
  std::vector<HidField> fields;

  void clear() { fields.clear(); memset(bits_, 0, sizeof bits_); }

  // Returns false if the map is cut off or damaged. Fields read so far are kept.
  bool parse(const uint8_t* d, size_t n) {
    clear();
    struct G { uint32_t page = 0; int32_t lmin = 0, lmax = 0; uint32_t rawMax = 0; uint32_t size = 0, count = 0; uint8_t id = 0; } g;
    std::vector<G> stack;
    std::vector<uint32_t> usages; uint32_t umin = 0, umax = 0;
    size_t i = 0;
    while (i < n) {
      uint8_t p = d[i++];
      if (p == 0xFE) {                     // long item: skip
        if (i + 2 > n) return false;
        i += 2u + d[i];
        if (i > n) return false;
        continue;
      }
      uint8_t len = p & 3; if (len == 3) len = 4;
      if (i + len > n) return false;
      uint32_t u = 0;
      for (uint8_t k = 0; k < len; k++) u |= (uint32_t)d[i + k] << (8 * k);
      int32_t s = len == 1 ? (int8_t)u : len == 2 ? (int16_t)u : (int32_t)u;
      i += len;
      uint32_t full = len == 4 ? u : (g.page << 16 | u);
      switch (p & 0xFC) {
        case 0x04: g.page = u; break;
        case 0x14: g.lmin = s; break;
        case 0x24: g.lmax = s; g.rawMax = u; break;
        case 0x74: g.size = u; break;
        case 0x84: g.id = u; break;
        case 0x94: g.count = u; break;
        case 0xA4: if (stack.size() < 8) stack.push_back(g); break;
        case 0xB4: if (!stack.empty()) { g = stack.back(); stack.pop_back(); } break;
        case 0x08: if (usages.size() < 128) usages.push_back(full); break;
        case 0x18: umin = full; break;
        case 0x28: umax = full; break;
        case 0x80: {                       // Input
          uint32_t total = g.size * g.count;
          if (g.size > 32 || g.count > 1024 || bits_[g.id] + total > 4096) return false;
          if (!(u & 1) && g.size && g.count && fields.size() < 200) {
            HidField f;
            f.id = g.id; f.bit = bits_[g.id]; f.size = g.size; f.count = g.count;
            f.variable = u & 2; f.relative = u & 4;
            f.isSigned = g.lmin < 0; f.lmin = g.lmin;
            f.lmax = g.lmin < 0 ? g.lmax : (int32_t)g.rawMax;
            f.umin = umin; f.umax = umax; f.list = usages;
            fields.push_back(f);
          }
          bits_[g.id] += total;
        }  // fall through: main items clear the local state
        case 0x90: case 0xB0: case 0xA0: case 0xC0:
          usages.clear(); umin = umax = 0; break;
        default: break;
      }
    }
    return true;
  }

  size_t bytes(uint8_t id) const { return (bits_[id] + 7) / 8; }

  bool has(uint8_t id, uint32_t usage) const {
    for (auto& f : fields) {
      if (f.id != id) continue;
      if (!f.list.empty()) { for (auto u : f.list) if (u == usage) return true; }
      else if (f.umin && usage >= f.umin && usage <= f.umax) return true;
    }
    return false;
  }
  bool isPointer(uint8_t id) const { return has(id, 0x10030) && has(id, 0x10031); }
  bool isKeyboard(uint8_t id) const { return has(id, 0x70004); }
  bool isMedia(uint8_t id) const {
    for (auto& f : fields) if (f.id == id && (f.usageAt(0) >> 16) == 0x0C && !isPointer(id)) return true;
    return false;
  }
  bool known(uint8_t id) const { for (auto& f : fields) if (f.id == id) return true; return false; }
  bool anyPointer() const { for (auto& f : fields) if (isPointer(f.id)) return true; return false; }

  void decode(uint8_t id, const uint8_t* d, size_t n, HidState& st, HidEvents& ev) const {
    // Some devices wrongly put the report id in front of the data.
    if (id && n == bytes(id) + 1 && d[0] == id) { d++; n--; }
    uint8_t now[32]; uint8_t nNow = 0;
    uint32_t med[4]; uint8_t nMed = 0;
    bool keyboard = false, media = false, gotX = false, gotY = false, absX = false, absY = false, tipSeen = false, tip = false;
    int32_t x = 0, y = 0;
    for (auto& f : fields) {
      if (f.id != id) continue;
      for (uint32_t i = 0; i < f.count; i++) {
        uint32_t at = f.bit + i * f.size;
        if (at + f.size > n * 8) break;    // report shorter than the map says
        int32_t v = get(d, at, f.size, f.isSigned);
        uint32_t u; bool on;
        if (f.variable) { u = f.usageAt(i); on = v != 0; }
        else {                             // array: the value selects the usage
          if (v < f.lmin || v > f.lmax) { u = 0; on = false; }
          else { u = f.usageAt(v - f.lmin); on = true; }
          if (!u && f.umin) u = f.umin;
        }
        uint16_t page = u >> 16, usage = u;
        if (page == 0) page = f.usageAt(0) >> 16;
        if (page == 0x07) {
          keyboard = true;
          if (!on || usage < 4) continue;  // 0 = nothing, 1..3 = error codes
          if (usage >= 0xE0 && usage <= 0xE7) ev.mods |= 1 << (usage - 0xE0);
          else if (usage < 0xE0 && nNow < sizeof now) now[nNow++] = usage;
        } else if (page == 0x09) {
          ev.pointer = true;
          if (on && usage >= 1 && usage <= 32) ev.buttons |= 1UL << (usage - 1);
        } else if (u == 0x10030 && !gotX) { gotX = true; absX = !f.relative; x = v; }
        else if (u == 0x10031 && !gotY) { gotY = true; absY = !f.relative; y = v; }
        else if (u == 0x10038) ev.wheel += v;
        else if (u == 0xC0238) ev.pan += v;
        else if (u == 0xD0042 && !tipSeen) { tipSeen = true; tip = on; }
        else if (page == 0x0C || (page == 0x01 && usage >= 0x81 && usage <= 0x83)) {
          media = true;
          if (on && usage && nMed < 4) med[nMed++] = u;
        }
      }
    }
    if (gotX || gotY) {
      ev.pointer = true;
      if (absX || absY) {                  // touchscreen style: positions, not steps
        bool down = tipSeen ? tip : true;
        if (down && st.absValid) { ev.dx = x - st.ax; ev.dy = y - st.ay; }
        st.absValid = down; st.ax = x; st.ay = y;
      } else { ev.dx = x; ev.dy = y; }
    }
    if (keyboard) {
      for (uint8_t i = 0; i < nNow; i++)
        if (!memchr(st.held, now[i], st.nHeld) && ev.nKeys < sizeof ev.keys) ev.keys[ev.nKeys++] = now[i];
      memcpy(st.held, now, nNow); st.nHeld = nNow;
    }
    if (media) {
      for (uint8_t i = 0; i < nMed; i++) {
        bool was = false;
        for (uint8_t k = 0; k < st.nHeldMedia; k++) was |= st.heldMedia[k] == med[i];
        if (!was) ev.media[ev.nMedia++] = med[i];
      }
      memcpy(st.heldMedia, med, sizeof med); st.nHeldMedia = nMed;
    }
  }

 private:
  uint32_t bits_[256] = {0};
  static int32_t get(const uint8_t* d, uint32_t at, uint8_t size, bool sign) {
    uint32_t v = 0;
    for (uint8_t b = 0; b < size; b++)
      if (d[(at + b) >> 3] >> ((at + b) & 7) & 1) v |= 1UL << b;
    if (sign && size < 32 && (v >> (size - 1) & 1)) v |= ~0UL << size;
    return (int32_t)v;
  }
};

// US layout. Returns 0 if the key makes no character.
inline char hidChar(uint8_t k, bool shift, bool caps) {
  if (k >= 4 && k <= 29) return (shift != caps ? 'A' : 'a') + k - 4;
  static const char lo[] = "1234567890\n\0\b\t -=[]\\#;'`,./", up[] = "!@#$%^&*()\n\0\b\t _+{}|~:\"~<>?";
  if (k >= 30 && k <= 56) return (shift ? up : lo)[k - 30];
  if (k >= 0x54 && k <= 0x63) return "/*-+\n1234567890."[k - 0x54];
  if (k == 0x64) return shift ? '|' : '\\';
  return 0;
}

inline const char* hidName(uint8_t k) {
  switch (k) {
    case 0x28: case 0x58: return "Enter"; case 0x29: return "Esc"; case 0x2A: return "Backspace";
    case 0x2B: return "Tab"; case 0x2C: return "Space"; case 0x39: return "CapsLock";
    case 0x46: return "PrtSc"; case 0x47: return "ScrLock"; case 0x48: return "Pause";
    case 0x49: return "Insert"; case 0x4A: return "Home"; case 0x4B: return "PgUp";
    case 0x4C: return "Delete"; case 0x4D: return "End"; case 0x4E: return "PgDn";
    case 0x4F: return "Right"; case 0x50: return "Left"; case 0x51: return "Down"; case 0x52: return "Up";
    case 0x53: return "NumLock"; case 0x65: return "Menu";
  }
  static const char* const f[] = {"F1","F2","F3","F4","F5","F6","F7","F8","F9","F10","F11","F12"};
  return k >= 0x3A && k <= 0x45 ? f[k - 0x3A] : nullptr;
}
