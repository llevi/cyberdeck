#pragma once
#include <algorithm>
#include "app.h"
#include "version.h"

// The picture of a running job: join Wi-Fi, look for an update, install it. stay: no restart at the end.
inline void drawNetJob(Screen& s, const NetInfo& n, const char* title, const std::string& version, bool stay, uint32_t now) {
  int y = s.barH() + 2, r = s.rowH(NORMAL), c = s.cols(NORMAL);
  std::string dots(1 + now / 400 % 3, '.');
  s.bar(title, version);
  const char *a = "", *d = "Esc = stop";
  std::string m;
  switch (n.state) {
    case NET_IDLE: case NET_JOIN: a = "Connecting"; m = dots; break;
    case NET_CHECK: a = "Looking for update"; m = dots; break;
    case NET_SAME: a = "No new version"; m = "You have the newest"; d = "Enter = back"; break;
    case NET_FOUND: a = "New version:"; m = n.version; d = "Enter = install  Esc = no"; break;
    case NET_INSTALL: a = "Installing"; m = std::to_string(n.percent) + "%"; d = "Keep the power on"; break;
    case NET_DONE: a = "Installed!"; m = stay ? "Esc = back" : "Restarting" + dots; d = ""; break;
    case NET_ERROR: a = "Did not work:"; m = n.problem; d = "Enter = back"; break;
  }
  s.center(y + 3, a); s.center(y + 3 + r + 2, ascii(m.c_str(), c).c_str());
  if (n.state == NET_INSTALL) { int w = s.w() - 8; s.frame(4, y + 3 * r, w, 7); s.fill(4, y + 3 * r, w * n.percent / 100, 7, ACCENT); }
  s.center(y + 4 * r + 1, d, SMALL);
}

// Chooses the Wi-Fi network and gets new firmware. It leaves the network when the job is done.
class UpdateApp : public App {
 public:
  enum Page { HOME, PICK, PASSWORD, WORK, FORGET };
  const char* name() const override { return "Update"; }
  void begin(Board&, uint32_t) override { page = HOME; list = List(); wipe(); }
  void end(Board& b) override { if (page == PICK) b.wifiScan(false); if (page == WORK) b.netStop(); wipe(); }

  bool key(Board& b, const Key& k, uint32_t now) override {
    bool back = k.code == KEY_ESC, enter = k.code == KEY_ENTER && !k.repeat;
    switch (page) {
      case HOME: {
        if (list.key(k, 3)) return true;
        if (!enter) return false;
        bool known = !b.net().ssid.empty();
        if (list.sel == 0 && known) work(b, false);
        else if (list.sel == 2) { if (known) page = FORGET; }
        else pick(b);
        return true;
      }
      case FORGET:
        if (k.repeat) return true;
        if (enter) b.netForget();
        page = HOME;
        return true;
      case PICK:
        if (picks.key(k, nets.size())) return true;
        if ((back || k.code == KEY_BACK) && !k.repeat) { b.wifiScan(false); page = HOME; return true; }
        if (enter && !nets.empty()) {
          chosen = nets[picks.sel];
          if (!strcmp(chosen.lock, "Ent.") || !strcmp(chosen.lock, "WEP")) { message = "not supported"; return true; }
          b.wifiScan(false);
          wipe();
          if (!strcmp(chosen.lock, "open")) { b.netUse(chosen.name, ""); work(b, false); } else page = PASSWORD;
        }
        return true;
      case PASSWORD:
        if (back && !k.repeat) { wipe(); pick(b); }
        else if (k.code == KEY_BACK) { if (!password.empty()) password.pop_back(); }
        else if (enter && !k.pad) { if (password.size() >= 8) { b.netUse(chosen.name, password); wipe(); work(b, false); } }
        else if (k.ch >= 32 && k.ch < 127 && !k.ctrl && password.size() < 63) password += k.ch;
        return true;
      case WORK: {
        NetState s = b.net().state;
        if (s == NET_DONE) return true;
        if ((back || k.code == KEY_BACK) && !k.repeat) { b.netStop(); page = HOME; return true; }
        if (enter && !k.pad && s == NET_FOUND) work(b, true);           // a tap must not start it
        else if (enter && (s == NET_SAME || s == NET_ERROR)) page = HOME;
        return true;
      }
    }
    (void)now;
    return false;
  }
  void tick(Board& b, uint32_t now) override {
    if (page == PICK) {
      std::vector<WifiNet> fresh;
      if (!b.wifiResult(fresh)) return;
      std::stable_sort(fresh.begin(), fresh.end(), [](const WifiNet& x, const WifiNet& y) { return x.rssi > y.rssi; });
      std::string same = picks.sel < (int)nets.size() ? nets[picks.sel].name : "";
      nets.clear();
      for (auto& n : fresh) {                                           // one row per name; hidden ones are left out
        bool have = n.name.empty();
        for (auto& o : nets) have |= o.name == n.name;
        if (!have) nets.push_back(n);
      }
      picks.sel = 0;
      for (size_t i = 0; i < nets.size(); i++) if (nets[i].name == same) picks.sel = i;
      done = true;
    }
    if (page == WORK && b.net().state == NET_DONE) {
      if (!restartAt) restartAt = (now + 2500) | 1;
      else if ((int32_t)(now - restartAt) >= 0) { restartAt = 0; b.restart(); }
    }
  }
  void draw(Board& b, Screen& s, uint32_t now) override {
    NetInfo n = b.net();
    int y = s.barH() + 2, r = s.rowH(NORMAL), c = s.cols(NORMAL);
    switch (page) {
      case HOME:
        s.bar("Update", "v" DECK_VERSION);
        list.draw(s, 3, NORMAL, [&](int i) { return std::string(i == 0 ? "Check for update" : i == 1 ? "Choose Wi-Fi" : "Forget Wi-Fi"); });
        s.text(2, y + 4 * r - 2, n.ssid.empty() ? "No Wi-Fi saved" : ascii(("Wi-Fi: " + n.ssid).c_str(), s.cols(SMALL) - 1).c_str(), SMALL);
        break;
      case FORGET:
        s.bar("Update", "");
        s.center(y + 5, "Forget this Wi-Fi?"); s.center(y + 5 + r, ascii(n.ssid.c_str(), c).c_str()); s.center(y + 5 + 3 * r, "Enter = yes");
        break;
      case PICK:
        s.bar("Wi-Fi", message.empty() ? (b.wifiFailed() ? "ERROR" : done ? std::to_string(nets.size()) : "...") : message);
        if (nets.empty()) { s.center(s.h() / 2, done ? "No networks found" : "Searching..."); break; }
        picks.draw(s, nets.size(), NORMAL, [&](int i) { return pad(ascii(nets[i].name.c_str(), c - 6), c - 6) + " " + nets[i].lock; });
        break;
      case PASSWORD: {
        s.bar("Wi-Fi password", std::to_string(password.size()));
        s.text(2, y, ascii(chosen.name.c_str(), c - 1).c_str());
        size_t room = c - 2;                                            // long ones: show the end
        std::string shown = password.size() > room ? password.substr(password.size() - room) : password;
        s.text(2, y + r + 5, shown.c_str());
        if (now / 500 % 2 == 0) s.fill(2 + (int)shown.size() * s.charW(NORMAL), y + 2 * r + 3, s.charW(NORMAL) - 1, 2, ACCENT);
        s.center(y + 4 * r, password.size() < 8 ? "8 letters or more" : "Enter = connect", SMALL);
        break;
      }
      case WORK: {
        drawNetJob(s, n, "Update", "v" DECK_VERSION, false, now);
      }
    }
  }
  Page page = HOME;
  List list, picks;
  std::vector<WifiNet> nets;
  WifiNet chosen;
  std::string password, message;
  bool done = false;

 private:
  uint32_t restartAt = 0;
  void wipe() { password.assign(password.size(), 0); password.clear(); message = ""; }
  void pick(Board& b) { nets.clear(); picks = List(); done = false; message = ""; page = PICK; b.wifiScan(true); }
  void work(Board& b, bool install) { restartAt = 0; page = WORK; if (install) b.netInstall(); else b.netCheck(); }
};
