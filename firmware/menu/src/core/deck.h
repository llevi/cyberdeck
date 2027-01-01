// The start menu. It sends keys to the open app and draws the common parts.
#pragma once
#include <stdlib.h>
#include "app_notes.h"
#include "button.h"
#include "app_scan.h"
#include "app_lora.h"
#include "app_snake.h"
#include "app_update.h"
#include "app_vpn.h"
#include "app_sdr.h"
#include "app_avr.h"
#include "app_files.h"
#include "app_lock.h"

class KeyboardApp : public App {
 public:
  const char* name() const override { return "Keyboard"; }
  void begin(Board&, uint32_t) override { confirm = false; }
  bool key(Board& b, const Key& k, uint32_t) override {
    if (k.repeat) return true;
    if (k.button && k.code == KEY_ENTER && !confirm) { confirm = true; return true; }
    if (confirm) { confirm = false; if (k.code == KEY_ENTER) b.forgetKeyboard(); return true; }
    if ((k.ch | 32) == 'f' || k.code == KEY_DEL) { confirm = true; return true; }
    return false;
  }
  void draw(Board& b, Screen& s, uint32_t now) override {
    KeyboardInfo i = b.keyboard();
    int y = s.barH() + 3, r = s.rowH(NORMAL);
    if (confirm) { s.bar("Keyboard", ""); s.center(y + r, "Forget it?"); s.center(y + 3 * r, "Enter = yes"); s.center(y + 4 * r + 1, "(PRG: double click)", SMALL); return; }
    std::string name = i.name.empty() ? "keyboard" : ascii(i.name.c_str(), s.cols(NORMAL));
    switch (i.link) {
      case LINK_READY:
        s.bar("Keyboard", "connected");
        s.center(y, name.c_str());
        s.center(y + r + 2, i.battery < 0 ? "Battery: unknown" : ("Battery: " + std::to_string(i.battery) + "%").c_str());
        s.center(y + 3 * r, "F = forget keyboard", SMALL);
        s.center(y + 4 * r, "Esc = menu", SMALL);
        break;
      case LINK_CONNECT: s.bar("Keyboard", "connecting"); s.center(y + r, name.c_str()); break;
      default:
        s.bar("Keyboard", i.link == LINK_FAILED ? "failed" : std::string(1 + now / 400 % 3, '.'));
        s.center(y, "Turn on keyboard");
        s.center(y + r, i.known ? "and press a key" : "and start pairing");
        if (!i.problem.empty()) s.center(y + 2 * r + 3, i.problem.c_str(), SMALL);
        s.center(y + 4 * r - 1, "PRG: hold=menu 2x=forget", SMALL);
    }
  }
  bool confirm = false;
};

class Deck {
 public:
  explicit Deck(Board& board) : b(board) {}
  void add(App* a, bool setting = false) { (setting ? settings : apps).push_back(a); }      // setting: in the Settings submenu
  void start(uint32_t now, App* first = nullptr) { if (first) { open(first, now); untilReady = true; } }
  void guard(LockApp* l) { lock = l; }
  App* current() const { return app; }
  void toMenu() { close(); inSettings = false; }

  void key(Key k, uint32_t now) {
    if (k.code == 0x58) k.code = KEY_ENTER;                            // Enter on the number pad
    untilReady = false;
    if (app) {
      if (!app->key(b, k, now) && (k.code == KEY_ESC || k.code == KEY_BACK) && !k.repeat) close();
      return;
    }
    if (inSettings) {
      if (sub.key(k, settings.size()) || k.repeat) return;
      if (k.code == KEY_ESC || k.code == KEY_BACK || (k.code == KEY_LEFT && !k.pad)) inSettings = false;
      else if (k.code == KEY_ENTER || (k.code == KEY_RIGHT && !k.pad)) open(settings[sub.sel], now);
      else if (k.ch >= '1' && k.ch < '1' + (int)settings.size()) { sub.sel = k.ch - '1'; open(settings[sub.sel], now); }
      return;
    }
    if (menu.key(k, count())) return;
    if (k.code == KEY_ENTER && !k.repeat) choose(now);
    else if (k.code == KEY_RIGHT && !k.repeat && !k.pad) choose(now);
    else if (k.ch >= '0' && k.ch <= '9' && !k.repeat && (k.ch + 9 - '0') % 10 < count()) { menu.sel = (k.ch + 9 - '0') % 10; choose(now); }     // 0 = the tenth
  }
  // Touchpad: movement becomes arrow keys, left button Enter, right button Esc.
  void pointer(int dx, int dy, int wheel, uint32_t buttons, uint32_t now) {
    if (now - lastMove > 300) ax = ay = 0;
    if (dx || dy) lastMove = now;
    ax += dx; ay += dy;
    for (int n = 0; n < 4 && (abs(ax) >= STEP || abs(ay) >= STEP); n++) {
      if (abs(ax) > abs(ay)) { pad(ax > 0 ? KEY_RIGHT : KEY_LEFT, now); ax -= ax > 0 ? STEP : -STEP; ay = 0; }
      else { pad(ay > 0 ? KEY_DOWN : KEY_UP, now); ay -= ay > 0 ? STEP : -STEP; ax = 0; }
    }
    for (int n = 0; n < abs(wheel) && n < 4; n++) pad(wheel > 0 ? KEY_UP : KEY_DOWN, now);
    uint32_t pressed = buttons & ~held;
    held = buttons;
    if (pressed & 1) { ax = ay = 0; pad(KEY_ENTER, now); }
    if (pressed & 2) pad(KEY_ESC, now);
  }
  void released() { held = 0; ax = ay = 0; }                          // the keyboard went away
  // PRG button: works without a keyboard.
  void button(Button::Event e, uint32_t now) {
    if (e == Button::NONE) return;
    lost = false;
    Key k; k.button = true; k.code = e == Button::CLICK ? KEY_DOWN : e == Button::DOUBLE ? KEY_ENTER : KEY_ESC;
    key(k, now);
  }

  void tick(uint32_t now) {
    bool ready = b.keyboard().link == LINK_READY;
    if (ready) lost = false; else if (wasReady) lost = true;
    wasReady = ready;
    if (untilReady && b.keyboard().link == LINK_READY) toMenu();       // first start: menu as soon as it works
    if (app) app->tick(b, now);
    if (lock && app == lock && lock->passed) { App* a = lock->next; close(); open(a, now); }
  }
  void draw(Screen& s, uint32_t now) {
    s.clear();
    KeyboardInfo i = b.keyboard();
    if (i.link == LINK_PASSKEY) {
      char t[8]; snprintf(t, sizeof t, "%06u", (unsigned)i.passkey);
      s.bar("Pairing", "");
      int y = s.barH() + 5, r = s.rowH(NORMAL);
      s.center(y, "Type on the keyboard:"); s.center(y + r + 5, t); s.center(y + 3 * r, "then press Enter");
      return;
    }
    if (app) {
      app->draw(b, s, now);
      if (lost && app->name() != std::string("Keyboard")) {  // tell why nothing reacts
        int h = s.rowH(SMALL) + 1;
        s.fill(0, s.h() - h, s.w(), h, INK);
        s.center(s.h() - h + 1, "Keyboard lost. Use PRG", SMALL, PAPER);
      }
      return;
    }
    std::string state = i.link == LINK_READY ? (i.battery < 0 ? "ok" : std::to_string(i.battery) + "%") : i.link == LINK_CONNECT ? "connecting" : "no keyboard";
    s.bar(inSettings ? "Settings" : "Deck", state);
    if (inSettings) { sub.draw(s, settings.size(), NORMAL, [&](int n) { return std::to_string(n + 1) + " " + settings[n]->name(); }); return; }
    menu.draw(s, count(), NORMAL, [&](int n) { return std::to_string(n + 1) + " " + (n < (int)apps.size() ? apps[n]->name() : "Settings"); });
  }
  List menu, sub; bool inSettings = false;

 private:
  static constexpr int STEP = 45;
  Board& b;
  std::vector<App*> apps, settings;
  App* app = nullptr;
  bool untilReady = false, wasReady = false, lost = false;
  int ax = 0, ay = 0;
  uint32_t lastMove = 0, held = 0;
  int count() const { return apps.size() + !settings.empty(); }       // "Settings" is the last line
  void close() { if (app) { app->end(b); app = nullptr; } untilReady = false; }
  void choose(uint32_t now) { if (menu.sel < (int)apps.size()) open(apps[menu.sel], now); else { inSettings = true; sub = List(); } }
  void open(App* a, uint32_t now) {
    if (lock && a->secret() && b.lock().on && !b.lock().open) { lock->ask(a); a = lock; }
    app = a; a->begin(b, now);
  }
  LockApp* lock = nullptr;
  void pad(uint8_t code, uint32_t now) { Key k; k.code = code; k.pad = true; key(k, now); }
};

// Repeats a key while it is held down (Bluetooth keyboards leave this to the computer).
struct Repeater {
  Key key; uint32_t next = 0; bool on = false;
  void press(const Key& k, uint32_t now) { key = k; key.repeat = true; on = true; next = now + 450; }
  void check(bool stillHeld) { if (!stillHeld) on = false; }
  bool due(uint32_t now) { if (!on || (int32_t)(now - next) < 0) return false; next = now + 70; return true; }
};
