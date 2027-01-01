#pragma once
#include "app.h"

// The passphrase: makes, changes and deletes it (Settings), and asks for it before an app with secrets opens.
class LockApp : public App {
 public:
  enum Page { HOME, ASK, NEW, AGAIN, WORK, FORGET, MESSAGE, RESTART };
  const char* name() const override { return "Passphrase"; }
  void begin(Board&, uint32_t) override { wipe(); home = List(); passed = false; page = next ? ASK : HOME; why = next ? OPENING : CHANGING; bad.clear(); }
  void end(Board&) override { wipe(); next = nullptr; }
  void ask(App* a) { next = a; }                                 // then begin()

  bool key(Board& b, const Key& k, uint32_t now) override {
    bool esc = k.code == KEY_ESC && !k.repeat, enter = k.code == KEY_ENTER && !k.repeat, sure = enter && !k.pad; LockInfo i = b.lock();
    switch (page) {
      case HOME:
        if (i.on && home.key(k, 3)) return true;
        if (!enter) return false;
        bad.clear();
        if (!i.on) page = NEW; else if (home.sel == 0) { page = ASK; why = CHANGING; } else if (home.sel == 1) { b.lockClose(); say("Locked", "until you type it again"); } else page = FORGET;
        return true;
      case ASK:
        if (esc) { if (next) return false; wipe(); page = HOME; }
        else if (sure) { if (!in.empty() && !i.wait) { if (b.lockTry(in)) page = WORK; else bad = "Storage error"; wipe(); } }
        else type(k);
        return true;
      case NEW:
        if (esc) { wipe(); page = HOME; } else if (sure) { if (!in.empty()) { first = in; in.clear(); page = AGAIN; } } else type(k);
        return true;
      case AGAIN:
        if (esc) { wipe(); page = HOME; }
        else if (sure) { if (in != first) { wipe(); bad = "Not the same. Again:"; page = NEW; } else { making = true; bool ok = b.lockMake(in); wipe(); if (ok) page = WORK; else say("Not saved", "Storage error"); } }
        else type(k);
        return true;
      case FORGET: if (esc || k.code == KEY_BACK) page = HOME; else if (sure) { b.lockForget(); page = RESTART; at = now + 1500; } return true;
      case MESSAGE: if (esc || enter) page = HOME; return true;
      default: return true;                                     // WORK, RESTART: about two seconds
    }
  }
  void tick(Board& b, uint32_t now) override {
    if (page == RESTART && (int32_t)(now - at) >= 0) { page = HOME; b.restart(); }
    if (page != WORK) return;
    b.lockWork(); LockInfo i = b.lock(); if (i.percent >= 0) return;
    if (making) { making = false; if (i.good) { page = RESTART; at = now + 1500; } else say("Not saved", "Storage error"); }
    else if (!i.good) { bad = "Wrong"; page = ASK; }
    else if (next) passed = true; else page = NEW;
  }
  void draw(Board& b, Screen& s, uint32_t now) override {
    int y = s.barH() + 2, r = s.rowH(NORMAL); LockInfo i = b.lock(); bool keys = b.keyboard().link == LINK_READY;
    switch (page) {
      case HOME:
        s.bar("Passphrase", i.on ? i.open ? "open" : "locked" : "off");
        if (i.on) { home.draw(s, 3, NORMAL, [](int n) { return std::string(n == 0 ? "Change it" : n == 1 ? "Lock now" : "Forget all secrets"); }); break; }
        s.center(y, "Enter = make one"); s.center(y + r + 3, "Locks VPN, AI chat, Files", SMALL); s.center(y + 2 * r + 2, "If you forget it:", SMALL); s.center(y + 3 * r, "set them up again.", SMALL); s.center(y + 4 * r - 2, "Your notes stay.", SMALL); break;
      case ASK:
        s.bar(next ? next->name() : "Old passphrase", "locked");
        if (i.wait) { s.center(y + r - 2, "Too many wrong tries"); s.center(y + 2 * r + 2, ("Wait " + (i.wait > 99 ? std::to_string((i.wait + 59) / 60) + " min" : std::to_string(i.wait) + " s")).c_str()); s.center(y + 4 * r, "Esc = back", SMALL); break; }
        edit(s, y + 2, in.empty() ? "" : std::string(in.size() - 1, '*') + in.back(), now);
        s.center(y + 3 * r + 1, !keys ? "Needs the keyboard" : bad.empty() ? "Passphrase?" : bad.c_str(), SMALL); s.center(y + 4 * r, "Enter = open  Esc = back", SMALL); break;
      case NEW: case AGAIN:
        s.bar(page == NEW ? "New passphrase" : "Once more", std::to_string(in.size())); edit(s, y + 2, in, now);
        s.center(y + 3 * r + 1, !keys ? "Needs the keyboard" : page == AGAIN ? "Type it again" : !bad.empty() && in.empty() ? bad.c_str() : in.size() < 8 ? "short = easy to guess" : "3-4 words are best", SMALL); s.center(y + 4 * r, "Enter = next  Esc = stop", SMALL); break;
      case WORK: { int p = i.percent < 0 ? 100 : i.percent, w = s.w() - 8; s.bar("Passphrase", ""); s.center(y + r, "One moment"); s.frame(4, y + 3 * r, w, 7); s.fill(4, y + 3 * r, w * p / 100, 7, ACCENT); break; }
      case FORGET: s.bar("Forget all", ""); s.center(y, "Deletes VPN login,"); s.center(y + r, "chat token and"); s.center(y + 2 * r, "Files password!"); s.center(y + 4 * r - 2, "Enter = delete  Esc = no", SMALL); break;
      case MESSAGE: s.bar("Passphrase", ""); s.center(y + r, big.c_str()); s.center(y + 2 * r + 2, small.c_str(), SMALL); s.center(y + 4 * r, "Enter = back", SMALL); break;
      case RESTART: s.bar("Passphrase", ""); s.center(y + r - 2, "Done. Restarting"); s.center(y + 2 * r + 3, "Keep the power on", SMALL); break;
    }
  }
  Page page = HOME; bool passed = false; App* next = nullptr; std::string in; List home;

 private:
  enum { OPENING, CHANGING } why = CHANGING; std::string first, bad, big, small; bool making = false; uint32_t at = 0;
  static void zero(std::string& s) { volatile char* p = s.empty() ? nullptr : &s[0]; for (size_t i = 0; i < s.size(); i++) p[i] = 0; s.clear(); }
  void wipe() { zero(in); zero(first); }
  void say(const char* a, const char* z) { big = a; small = z; page = MESSAGE; }
  void type(const Key& k) { if (k.code == KEY_BACK) { if (!in.empty()) in.pop_back(); } else if (k.ch >= 32 && k.ch < 127 && !k.ctrl && in.size() < 64) { if (in.capacity() < 65) in.reserve(65); in += k.ch; } }
  static void edit(Screen& s, int y, const std::string& t, uint32_t now) {        // two rows, the end is always visible
    int c = (s.w() - 4) / s.charW(NORMAL), r = s.rowH(NORMAL), first = (int)t.size() / c > 1 ? (t.size() / c - 1) * c : 0, at = t.size() - first;
    for (int i = 0; i < 2; i++) if (first + i * c < (int)t.size()) s.text(2, y + i * (r + 2), t.substr(first + i * c, c).c_str());
    if (now / 500 % 2 == 0) s.fill(2 + at % c * s.charW(NORMAL), y + at / c * (r + 2) + r - 1, s.charW(NORMAL) - 1, 2, ACCENT);
  }
};
