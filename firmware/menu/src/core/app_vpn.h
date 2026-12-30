#pragma once
#include "app.h"

// The start page of the VPN mode. Tailscale needs most of the memory, so the deck restarts into it (see vpn.cpp).
class VpnApp : public App {
 public:
  const char* name() const override { return "AI chat, VPN"; }
  void begin(Board&, uint32_t) override { startAt = 0; }
  bool key(Board& b, const Key& k, uint32_t now) override {
    if (startAt) return true;
    if (k.code != KEY_ENTER || k.repeat || b.net().ssid.empty()) return false;
    startAt = (now + 400) | 1;
    return true;
  }
  void tick(Board& b, uint32_t now) override { if (startAt && (int32_t)(now - startAt) >= 0) { startAt = 0; b.startVpn(); } }
  void draw(Board& b, Screen& s, uint32_t) override {
    int y = s.barH() + 2, r = s.rowH(NORMAL); std::string wifi = b.net().ssid, bad = b.vpnProblem();
    s.bar("VPN", "Tailscale");
    if (startAt) { s.center(y + 2 * r, "Restarting..."); return; }
    if (wifi.empty()) { s.center(y + r, "No Wi-Fi saved."); s.center(y + 2 * r, "Choose it in Update"); s.center(y + 4 * r, "Esc = menu", SMALL); return; }
    s.center(y, ascii(wifi.c_str(), s.cols(NORMAL)).c_str());
    s.center(y + r + 3, "Enter = connect");
    s.center(y + 3 * r - 2, bad.empty() ? "The menu apps stop." : "Last time it stopped:", SMALL);
    s.center(y + 4 * r - 3, bad.empty() ? "Esc brings them back." : ascii(bad.c_str(), s.cols(SMALL)).c_str(), SMALL);
  }
 private:
  uint32_t startAt = 0;
};
