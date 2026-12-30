// The Wi-Fi and Bluetooth lists. They only listen and ask "who is there?"; they never connect.
#pragma once
#include <algorithm>
#include "app.h"

inline void signalBar(Screen& s, int y, int rssi) {
  int full = s.w() - 4, v = (rssi + 100) * full / 70;                 // -100 dBm empty, -30 dBm full
  s.frame(2, y, full, 7);
  s.fill(2, y, v < 0 ? 0 : v > full ? full : v, 7, ACCENT);
}

class WifiApp : public App {
 public:
  const char* name() const override { return "Wi-Fi scan"; }
  void begin(Board& b, uint32_t) override { nets.clear(); list = List(); detail = done = false; b.wifiScan(true); }
  void end(Board& b) override { b.wifiScan(false); }
  bool key(Board&, const Key& k, uint32_t) override {
    if (detail) {
      if (k.code == KEY_ESC || k.code == KEY_BACK || k.code == KEY_ENTER || k.code == KEY_LEFT) { detail = false; return true; }
      return false;
    }
    if (list.key(k, nets.size())) return true;
    if ((k.code == KEY_ENTER || k.code == KEY_RIGHT) && !nets.empty()) { chosen = nets[list.sel]; gone = false; detail = true; return true; }
    return false;
  }
  void tick(Board& b, uint32_t) override {
    std::vector<WifiNet> fresh;
    if (!b.wifiResult(fresh)) return;
    std::stable_sort(fresh.begin(), fresh.end(), [](const WifiNet& x, const WifiNet& y) { return x.rssi > y.rssi; });
    if (list.sel > 0 && list.sel < (int)nets.size())                   // keep the same network selected
      for (size_t i = 0; i < fresh.size(); i++) if (!memcmp(fresh[i].id, nets[list.sel].id, 6)) { list.sel = i; break; }
    gone = true;
    for (auto& n : fresh) if (!memcmp(n.id, chosen.id, 6)) { chosen = n; gone = false; }
    nets = fresh; done = true;
    list.clamp(nets.size());
  }
  void draw(Board& b, Screen& s, uint32_t now) override {
    std::string state = b.wifiFailed() ? "ERROR" : done ? std::to_string(nets.size()) : std::string(1 + now / 300 % 3, '.');
    s.bar(detail ? "Wi-Fi network" : "Wi-Fi", state);
    int y = s.barH() + 2, r = s.rowH(NORMAL);
    if (detail) {
      char t[40];
      s.text(2, y, shown(chosen, s.cols(NORMAL)).c_str());
      snprintf(t, sizeof t, "Channel %d  %s", chosen.channel, chosen.lock); s.text(2, y + r, t);
      snprintf(t, sizeof t, "%02X:%02X:%02X:%02X:%02X:%02X", chosen.id[0], chosen.id[1], chosen.id[2], chosen.id[3], chosen.id[4], chosen.id[5]); s.text(2, y + 2 * r, t);
      if (gone) s.text(2, y + 3 * r, "not seen now"); else { snprintf(t, sizeof t, "%d dBm", chosen.rssi); s.text(2, y + 3 * r, t); }
      signalBar(s, y + 4 * r + 1, gone ? -100 : chosen.rssi);
      return;
    }
    if (nets.empty()) { s.center(s.h() / 2, done ? "No networks found" : "Searching..."); return; }
    int nameCols = (s.w() - 5) / s.charW(SMALL) - 12;
    list.draw(s, nets.size(), SMALL, [&](int i) {
      const WifiNet& n = nets[i];
      return pad(shown(n, nameCols), nameCols) + right(n.channel, 3) + right(n.rssi, 4) + " " + pad(n.lock, 4);
    });
  }
  static std::string shown(const WifiNet& n, size_t limit) { return n.name.empty() ? std::string("<hidden>").substr(0, limit) : ascii(n.name.c_str(), limit); }
  std::vector<WifiNet> nets;
  List list;
  bool detail = false, done = false, gone = false;
  WifiNet chosen;
};

class BluetoothApp : public App {
 public:
  const char* name() const override { return "Bluetooth scan"; }
  void begin(Board& b, uint32_t now) override { devices.clear(); list = List(); detail = false; next = now; b.btScan(true); }
  void end(Board& b) override { b.btScan(false); }
  bool key(Board&, const Key& k, uint32_t) override {
    if (detail) {
      if (k.code == KEY_ESC || k.code == KEY_BACK || k.code == KEY_ENTER || k.code == KEY_LEFT) { detail = false; return true; }
      return false;
    }
    if (list.key(k, devices.size())) return true;
    if ((k.code == KEY_ENTER || k.code == KEY_RIGHT) && !devices.empty()) { chosen = devices[list.sel]; detail = true; return true; }
    return false;
  }
  void tick(Board& b, uint32_t now) override {
    if ((int32_t)(now - next) < 0) return;
    next = now + 1000;                                                 // calmer than sorting on every packet
    std::string same = list.sel > 0 && list.sel < (int)devices.size() ? devices[list.sel].address : "";
    b.btList(devices);
    std::stable_sort(devices.begin(), devices.end(), [](const BtDevice& x, const BtDevice& y) { return x.rssi > y.rssi; });
    for (size_t i = 0; i < devices.size(); i++) {
      if (!same.empty() && devices[i].address == same) list.sel = i;
      if (devices[i].address == chosen.address) chosen = devices[i];
    }
    list.clamp(devices.size());
  }
  void draw(Board&, Screen& s, uint32_t now) override {
    s.bar(detail ? "BT device" : "Bluetooth", std::to_string(devices.size()));
    int y = s.barH() + 2, r = s.rowH(NORMAL);
    if (detail) {
      char t[40];
      s.text(2, y, chosen.name.empty() ? "<no name>" : ascii(chosen.name.c_str(), s.cols(NORMAL)).c_str());
      s.text(2, y + r, chosen.kind.empty() ? "type unknown" : chosen.kind.c_str());
      s.text(2, y + 2 * r, chosen.address.c_str());
      int32_t ago = now - chosen.seen;                                 // can be a little below 0
      snprintf(t, sizeof t, "%d dBm, %ds ago", chosen.rssi, (int)(ago < 0 ? 0 : ago / 1000)); s.text(2, y + 3 * r, t);
      signalBar(s, y + 4 * r + 1, chosen.rssi);
      return;
    }
    if (devices.empty()) { s.center(s.h() / 2, "Searching..."); return; }
    int nameCols = (s.w() - 5) / s.charW(SMALL) - 5;
    list.draw(s, devices.size(), SMALL, [&](int i) {
      const BtDevice& d = devices[i];
      std::string n = !d.name.empty() ? d.name : d.kind.empty() ? d.address : "(" + d.kind + ")";
      return pad(ascii(n.c_str(), nameCols), nameCols) + right(d.rssi, 5);
    });
  }
  std::vector<BtDevice> devices;
  List list;
  bool detail = false;
  BtDevice chosen;

 private:
  uint32_t next = 0;
};
