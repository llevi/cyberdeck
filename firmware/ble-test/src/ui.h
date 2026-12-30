// Everything that is drawn on the 128x64 OLED (plain u8g2 C calls, testable on a computer).
#pragma once
#include <stdio.h>
#include <string.h>

enum Phase { SEARCHING, CONNECTING, PAIRING, PASSKEY, READING, READY, FAILED };

struct UiState {
  Phase    phase = SEARCHING;
  char     name[32] = "";
  char     note[32] = "";       // small extra line on the waiting screens
  uint32_t passkey = 0;
  int      battery = -1;        // -1 = not known
  char     line[2][22] = {"", ""};
  char     lastKey[14] = "";
  bool     padInMap = false;    // the keyboard says it has a pointer
  bool     padSeen = false;     // a pointer report really arrived
  uint32_t padCount = 0, otherCount = 0;
  float    cx = 0.5f, cy = 0.5f;  // cursor, 0..1
  int      dx = 0, dy = 0, wheel = 0;
  uint32_t buttons = 0;
  uint32_t btnMs[3] = {0, 0, 0}, wheelMs = 0;  // last time seen, so a very short tap stays visible

  void pointer(int x, int y, int w, uint32_t b, uint32_t ms) {
    move(x, y); buttons = b; padCount++;
    for (int i = 0; i < 3; i++) if (b >> i & 1) btnMs[i] = ms ? ms : 1;
    if (w) { wheel = w; wheelMs = ms ? ms : 1; }
  }
  bool pressed(int i, uint32_t ms) const { return (buttons >> i & 1) || (btnMs[i] && (int32_t)(ms - btnMs[i]) < 300); }
  void typeChar(char c) {
    if (c == '\b') {
      size_t n = strlen(line[1]);
      if (n) line[1][n - 1] = 0;
      else { memcpy(line[1], line[0], sizeof line[0]); line[0][0] = 0; }
      return;
    }
    if (c == '\t') c = ' ';
    if (c == '\n' || strlen(line[1]) >= 21) { memcpy(line[0], line[1], sizeof line[0]); line[1][0] = 0; }
    if (c >= 32) { size_t n = strlen(line[1]); line[1][n] = c; line[1][n + 1] = 0; }
  }
  void clearText() { line[0][0] = line[1][0] = lastKey[0] = 0; }
  void move(int x, int y) {
    dx = x; dy = y;
    cx += x / 600.0f; cy += y / 300.0f;
    if (cx < 0) cx = 0;
    if (cx > 1) cx = 1;
    if (cy < 0) cy = 0;
    if (cy > 1) cy = 1;
  }
  void newLink() {
    battery = -1; padInMap = padSeen = false; padCount = otherCount = 0;
    dx = dy = wheel = 0; buttons = 0; btnMs[0] = btnMs[1] = btnMs[2] = wheelMs = 0; cx = cy = 0.5f; passkey = 0; note[0] = lastKey[0] = 0;
  }
};

inline void uiCenter(u8g2_t* g, int y, const char* s) {
  u8g2_DrawStr(g, (128 - (int)u8g2_GetStrWidth(g, s)) / 2, y, s);
}

inline void uiButton(u8g2_t* g, int x, const char* s, bool on) {
  if (on) u8g2_DrawBox(g, x, 54, 14, 10); else u8g2_DrawFrame(g, x, 54, 14, 10);
  u8g2_SetDrawColor(g, on ? 0 : 1);
  u8g2_DrawStr(g, x + 5, 62, s);
  u8g2_SetDrawColor(g, 1);
}

inline void uiDraw(u8g2_t* g, const UiState& s, uint32_t ms) {
  char b[40];
  u8g2_ClearBuffer(g);
  u8g2_SetFontMode(g, 1);
  u8g2_SetDrawColor(g, 1);

  // top bar: state on the left, battery on the right
  static const char* const st[] = {"SEARCHING", "CONNECTING", "PAIRING", "PAIRING", "READING", "CONNECTED", "FAILED"};
  u8g2_DrawBox(g, 0, 0, 128, 11);
  u8g2_SetDrawColor(g, 0);
  u8g2_SetFont(g, u8g2_font_6x10_tr);
  snprintf(b, sizeof b, "%s%.*s", st[s.phase], s.phase == SEARCHING ? (int)(ms / 400 % 4) : 0, "...");
  u8g2_DrawStr(g, 2, 9, b);
  if (s.phase == READY) {
    if (s.battery >= 0) snprintf(b, sizeof b, "bat %d%%", s.battery); else snprintf(b, sizeof b, "bat ?");
    u8g2_DrawStr(g, 126 - u8g2_GetStrWidth(g, b), 9, b);
  }
  u8g2_SetDrawColor(g, 1);

  if (s.phase != READY) {
    if (s.phase == SEARCHING) {
      uiCenter(g, 25, "Turn on the keyboard");
      uiCenter(g, 37, "and start pairing");
    } else if (s.phase == PASSKEY) {
      uiCenter(g, 23, "Type on the keyboard:");
      u8g2_SetFont(g, u8g2_font_10x20_tr);
      snprintf(b, sizeof b, "%06lu", (unsigned long)s.passkey);
      uiCenter(g, 42, b);
      u8g2_SetFont(g, u8g2_font_6x10_tr);
      uiCenter(g, 56, "then press Enter");
    } else {
      snprintf(b, sizeof b, "%.21s", s.name[0] ? s.name : "keyboard");
      uiCenter(g, 30, b);
    }
    if (s.phase != PASSKEY && s.note[0]) {
      u8g2_SetFont(g, u8g2_font_5x7_tr);
      snprintf(b, sizeof b, "%.25s", s.note);
      uiCenter(g, 58, b);
    }
    return;
  }

  u8g2_DrawStr(g, 1, 21, s.line[0]);
  u8g2_DrawStr(g, 1, 32, s.line[1]);
  if (ms / 400 % 2) u8g2_DrawBox(g, 1 + 6 * strlen(s.line[1]), 31, 5, 2);

  // touchpad: box with a cursor on the left, numbers and buttons on the right
  u8g2_DrawFrame(g, 0, 35, 60, 29);
  int px = 3 + (int)(s.cx * 53), py = 38 + (int)(s.cy * 22);
  u8g2_SetFont(g, u8g2_font_5x7_tr);
  if (s.padSeen) {
    u8g2_DrawHLine(g, px - 2, py, 5);
    u8g2_DrawVLine(g, px, py - 2, 5);
  } else {
    u8g2_DrawStr(g, 8, 47, "touchpad");
    u8g2_DrawStr(g, s.padInMap ? 7 : 5, 57, s.padInMap ? "not moved" : "not listed");
  }
  if (s.padSeen) snprintf(b, sizeof b, "x%+d y%+d", s.dx, s.dy);
  else snprintf(b, sizeof b, "key:%.8s", s.lastKey);
  u8g2_DrawStr(g, 64, 43, b);
  if (s.padSeen) {
    snprintf(b, sizeof b, "n %lu", (unsigned long)s.padCount);
    u8g2_DrawStr(g, 64, 52, b);
  } else if (s.otherCount) {
    snprintf(b, sizeof b, "other %lu", (unsigned long)s.otherCount);
    u8g2_DrawStr(g, 64, 52, b);
  }
  uiButton(g, 64, "L", s.pressed(0, ms));
  uiButton(g, 80, "M", s.pressed(2, ms));
  uiButton(g, 96, "R", s.pressed(1, ms));
  if (s.wheelMs && (int32_t)(ms - s.wheelMs) < 500) u8g2_DrawStr(g, 115, 62, s.wheel > 0 ? "^" : "v");
}
