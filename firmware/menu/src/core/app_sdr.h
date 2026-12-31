#pragma once
#include "app.h"
#include "app_update.h"

// Starts the second program of the deck: ESP-SDR, in its own place in the flash. Every restart comes back to this menu.
class SdrApp : public App {
 public:
  enum Page { HOME, WORK, START };
  const char* name() const override { return "SDR"; }
  void begin(Board&, uint32_t) override { page = HOME; list = List(); problem.clear(); }
  void end(Board& b) override { if (page == WORK) b.netStop(); }
  bool key(Board& b, const Key& k, uint32_t now) override {
    bool back = (k.code == KEY_ESC || k.code == KEY_BACK) && !k.repeat, enter = k.code == KEY_ENTER && !k.repeat;
    if (page == START) return true;
    if (page == WORK) {
      NetState s = b.net().state;
      if (back || (enter && (s == NET_SAME || s == NET_ERROR || s == NET_DONE))) { b.netStop(); page = HOME; }
      else if (enter && !k.pad && s == NET_FOUND) b.sdrInstall();
      return true;
    }
    SdrInfo i = b.sdr();
    if (!i.place) return false;
    if (list.key(k, 2)) { problem.clear(); return true; }
    if (!enter) return false;
    if (list.sel == 0) { if (i.version.empty()) problem = "Not installed yet"; else { page = START; startAt = (now + 1500) | 1; } }
    else if (b.net().ssid.empty()) problem = "Save Wi-Fi in Update";
    else { problem.clear(); page = WORK; b.sdrCheck(); }
    return true;
  }
  void tick(Board& b, uint32_t now) override {
    if (page == START && (int32_t)(now - startAt) >= 0) { page = HOME; problem = b.startSdr(); }      // comes back only if it can't start
  }
  void draw(Board& b, Screen& s, uint32_t now) override {
    SdrInfo i = b.sdr(); int y = s.barH() + 2, r = s.rowH(NORMAL);
    std::string v = i.version.empty() ? "" : "v" + ascii(i.version.c_str(), 8);
    if (page == WORK) { drawNetJob(s, b.net(), "SDR", v, true, now); return; }
    s.bar("SDR", v);
    if (!i.place) { s.center(y + r / 2, "No place for the SDR"); s.center(y + 2 * r, "in the old flash", SMALL); s.center(y + 3 * r, "layout: see README", SMALL); return; }
    if (page == START) { s.center(y, "Starting the SDR"); s.center(y + 2 * r - 3, "Click PRG = band", SMALL); s.center(y + 3 * r - 5, "Hold 1s = picture", SMALL); s.center(y + 4 * r - 6, "Hold 3s or RST = menu", SMALL); return; }
    list.draw(s, 2, NORMAL, [&](int n) { return std::string(n ? "Check for update" : "Start"); });
    s.center(y + 2 * r + 6, problem.empty() ? "No keyboard there:" : ascii(problem.c_str(), s.cols(SMALL)).c_str(), SMALL);
    s.center(y + 3 * r + 5, problem.empty() ? "hold PRG 3s = back" : "", SMALL);
  }
  Page page = HOME; List list; std::string problem;
 private:
  uint32_t startAt = 0;
};
