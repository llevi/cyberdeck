// Runs on a normal computer: checks the decoder, and writes pictures of the screens (raw 128x64 PGM).
#include <assert.h>
#include <stdlib.h>
#include <string>
#include "u8g2.h"
#include "../src/hid_parser.h"
#include "../src/ui.h"
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } n++; } while (0)
static int n = 0;
static u8g2_t g;
static void shot(const UiState& s, const char* name, uint32_t ms = 400) {
  uiDraw(&g, s, ms);
  char f[64]; snprintf(f, sizeof f, "out/%s.pgm", name);
  FILE* o = fopen(f, "wb"); fprintf(o, "P5 128 64 255\n");
  uint8_t* b = u8g2_GetBufferPtr(&g);
  for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) fputc(b[y / 8 * 128 + x] >> (y & 7) & 1 ? 255 : 0, o);
  fclose(o);
}
// keyboard id 1, mouse id 2 (3 buttons, 8-bit X/Y/wheel + pan), media id 3, 12-bit mouse id 4
static const uint8_t combo[] = {
  0x05,1,0x09,6,0xA1,1,0x85,1,0x05,7,0x19,0xE0,0x29,0xE7,0x15,0,0x25,1,0x75,1,0x95,8,0x81,2,0x95,1,0x75,8,0x81,1,
  0x95,5,0x75,1,0x05,8,0x19,1,0x29,5,0x91,2,0x95,1,0x75,3,0x91,1,0x95,6,0x75,8,0x15,0,0x26,0xFF,0,0x05,7,0x19,0,0x29,0xFF,0x81,0,0xC0,
  0x05,1,0x09,2,0xA1,1,0x85,2,0x09,1,0xA1,0,0x05,9,0x19,1,0x29,3,0x15,0,0x25,1,0x95,3,0x75,1,0x81,2,0x95,1,0x75,5,0x81,3,
  0x05,1,0x09,0x30,0x09,0x31,0x09,0x38,0x15,0x81,0x25,0x7F,0x75,8,0x95,3,0x81,6,0x05,0x0C,0x0A,0x38,2,0x95,1,0x81,6,0xC0,0xC0,
  0x05,0x0C,0x09,1,0xA1,1,0x85,3,0x15,0,0x26,0xFF,3,0x19,0,0x2A,0xFF,3,0x75,16,0x95,1,0x81,0,0xC0,
  0x05,1,0x09,2,0xA1,1,0x85,4,0x05,9,0x19,1,0x29,8,0x15,0,0x25,1,0x95,8,0x75,1,0x81,2,
  0x05,1,0x09,0x30,0x09,0x31,0x16,1,0xF8,0x26,0xFF,7,0x75,12,0x95,2,0x81,6,0xC0};
// touchscreen style (absolute) id 5; bitmap keyboard id 6; single media bits id 7
static const uint8_t other[] = {
  0x05,0x0D,0x09,5,0xA1,1,0x85,5,0x09,0x22,0xA1,2,0x09,0x42,0x15,0,0x25,1,0x75,1,0x95,1,0x81,2,0x95,7,0x81,3,
  0x05,1,0x26,0xFF,0x0F,0x75,16,0x95,1,0x09,0x30,0x81,2,0x09,0x31,0x81,2,0xC0,0xC0,
  0x05,1,0x09,6,0xA1,1,0x85,6,0x05,7,0x19,0,0x29,0x67,0x15,0,0x25,1,0x75,1,0x95,0x68,0x81,2,0xC0,
  0x05,0x0C,0x09,1,0xA1,1,0x85,7,0x15,0,0x25,1,0x75,1,0x95,2,0x09,0xE9,0x09,0xEA,0x81,2,0x95,6,0x81,3,0xC0};
int main() {
  HidMap m; HidState k, p, q, md;
  CHECK(m.parse(combo, sizeof combo));
  CHECK(m.isKeyboard(1) && !m.isPointer(1) && m.isPointer(2) && !m.isKeyboard(2) && m.isMedia(3) && !m.isMedia(2) && m.isPointer(4) && m.anyPointer());
  CHECK(m.bytes(1) == 8 && m.bytes(2) == 5 && m.bytes(3) == 2 && m.bytes(4) == 4);
  auto D = [&](uint8_t id, HidState& s, std::vector<uint8_t> d) { HidEvents e; m.decode(id, d.data(), d.size(), s, e); return e; };
  HidEvents e = D(1, k, {2,0,0x0B,0,0,0,0,0}); CHECK(e.nKeys == 1 && e.keys[0] == 0x0B && e.mods == 2 && !e.pointer && hidChar(0x0B, true, false) == 'H');
  e = D(1, k, {0,0,0x0B,0x0C,0,0,0,0}); CHECK(e.nKeys == 1 && e.keys[0] == 0x0C);       // H still held: not new
  e = D(1, k, {0,0,1,1,1,1,1,1}); CHECK(e.nKeys == 0);
  e = D(1, k, {0,0,0,0,0,0,0,0}); CHECK(e.nKeys == 0);
  e = D(1, k, {1,0,0,4,0,0,0,0,0}); CHECK(e.nKeys == 1 && e.keys[0] == 4 && e.mods == 0); // extra id byte in front
  e = D(2, p, {1,5,0xFB,0xFF,0}); CHECK(e.pointer && e.dx == 5 && e.dy == -5 && e.wheel == -1 && e.buttons == 1 && e.pan == 0);
  e = D(2, p, {4,0,0,0,2}); CHECK(e.buttons == 4 && e.pan == 2);
  e = D(4, q, {2,0xFF,0x0F,0x80}); CHECK(e.buttons == 2 && e.dx == -1 && e.dy == -2048);
  e = D(3, md, {0xE9,0}); CHECK(e.nMedia == 1 && e.media[0] == 0xC00E9 && !e.pointer);
  e = D(3, md, {0xE9,0}); CHECK(e.nMedia == 0);
  e = D(2, p, {1}); CHECK(e.buttons == 1 && e.dx == 0);                                // short report
  e = D(2, p, {}); CHECK(e.nKeys == 0);
  e = D(99, p, {1,2,3}); CHECK(!e.pointer && !m.known(99));
  HidMap o; HidState a, b, c; CHECK(o.parse(other, sizeof other)); m = o;
  CHECK(m.isPointer(5) && m.isKeyboard(6) && m.isMedia(7));
  e = D(5, a, {1,100,0,50,0}); CHECK(e.pointer && e.dx == 0 && e.dy == 0);
  e = D(5, a, {1,110,0,45,0}); CHECK(e.dx == 10 && e.dy == -5);
  e = D(5, a, {0,110,0,45,0}); CHECK(e.dx == 0);
  e = D(5, a, {1,0,2,0,2}); CHECK(e.dx == 0 && e.dy == 0);                              // new touch: no jump
  e = D(6, b, {0x10,0,0,0,0,0,0,0,0,0,0,0,0}); CHECK(e.nKeys == 1 && e.keys[0] == 4);
  e = D(7, c, {2}); CHECK(e.nMedia == 1 && e.media[0] == 0xC00EA);
  const char* want = "abcdefghijklmnopqrstuvwxyz1234567890"; for (int i = 0; i < 36; i++) CHECK(hidChar(4 + i, false, false) == want[i]);
  CHECK(hidChar(0x28,0,0)=='\n' && hidChar(0x29,0,0)==0 && hidChar(0x2A,0,0)=='\b' && hidChar(0x2C,0,0)==' ' && hidChar(0x2D,1,0)=='_' && hidChar(0x38,1,0)=='?' && hidChar(0x37,0,0)=='.' && hidChar(0x33,1,0)==':' && hidChar(0x31,0,0)=='\\' && hidChar(0x63,0,0)=='.' && hidChar(0x62,0,0)=='0' && hidChar(4,1,1)=='a');
  srand(1);                                                                            // damaged input must never crash
  for (int r = 0; r < 200000; r++) {
    std::vector<uint8_t> x(combo, combo + sizeof combo);
    if (r & 1) for (int j = 0; j < 6; j++) x[rand() % x.size()] = rand(); else { x.resize(rand() % 120); for (auto& v : x) v = rand(); }
    HidMap z; z.parse(x.data(), x.size()); HidState s;
    for (int j = 0; j < 4; j++) { uint8_t d[64]; for (auto& v : d) v = rand(); HidEvents ev; z.decode(rand() % 6, d, rand() % 65, s, ev); }
  }
  u8g2_Setup_ssd1306_i2c_128x64_noname_f(&g, U8G2_R0, u8x8_dummy_cb, u8x8_dummy_cb);
  UiState s; shot(s, "1-searching", 1200);
  snprintf(s.name, 32, "BLUETOOTH KEYBOARD"); s.phase = CONNECTING; shot(s, "2-connecting");
  s.phase = PASSKEY; s.passkey = 48213; shot(s, "3-passkey");
  s.phase = READY; s.padInMap = true; shot(s, "4-connected");
  s.battery = 85; for (char ch : std::string("Hello Vicamama!\nThis is a test of the smal\bll keyboard")) s.typeChar(ch);
  s.padSeen = true; for (int i = 0; i < 20; i++) s.pointer(8, -4, 0, 0, 5000); s.pointer(12, -3, 1, 1, 5000); s.pointer(12, -3, 0, 0, 5005);
  CHECK(s.pressed(0, 5200) && !s.pressed(0, 5400)); shot(s, "5-typing", 5200);
  UiState f; snprintf(f.name, 32, "BLUETOOTH KEYBOARD"); f.phase = FAILED; snprintf(f.note, 32, "pairing failed"); shot(f, "6-failed");
  UiState w; w.phase = READY; w.battery = 100; for (int i = 0; i < 60; i++) w.typeChar('W'); w.typeChar('\b'); w.pointer(-2047, -2047, -1, 7, 900); w.padSeen = true; w.padCount = 1234567; shot(w, "7-extreme", 1000);
  UiState z; z.phase = READY; snprintf(z.lastKey, 14, "Backspace"); z.otherCount = 12; shot(z, "8-no-touchpad", 100);
  printf("all %d checks passed\n", n);
}
