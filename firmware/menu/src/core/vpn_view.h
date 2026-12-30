// The picture of the VPN mode, apart from the network code, so that the PC test can draw it too.
#pragma once
#include "app.h"

struct VpnView {
  KeyboardInfo kb;
  std::string state = "off", address, answer, input;     // address: the tailnet IP, or what Wi-Fi is doing
  bool online = false, showQr = true;
  int direct = 0, relay = 0;                             // devices that we reach directly / through a relay (DERP)
  unsigned freeK = 0, bigK = 0, lowK = 0;
  int qrSize = 0; std::vector<bool> qr;                  // the login link, empty = no login needed
};
inline void drawVpn(Screen& s, const VpnView& v, uint32_t now) {
  s.clear();
  int r = s.rowH(NORMAL), y = s.barH() + 1;
  if (v.kb.link == LINK_PASSKEY) {
    char t[8]; snprintf(t, sizeof t, "%06u", (unsigned)v.kb.passkey);
    s.bar("Pairing", ""); s.center(y + 4, "Type on the keyboard:"); s.center(y + r + 9, t); s.center(y + 3 * r + 4, "then press Enter"); return;
  }
  if (v.qrSize && v.showQr) {
    int side = s.h(), k = (side - 4) / v.qrSize, m = (side - v.qrSize * k) / 2, x = side + 3;
    if (k > 0) {
      s.fill(0, 0, side, side, INK);                     // white around it, as phones expect
      for (int i = 0; i < v.qrSize * v.qrSize; i++) if (v.qr[i]) s.fill(m + i % v.qrSize * k, m + i / v.qrSize * k, k, k, PAPER);
      s.text(x, 1, "Scan &"); s.text(x, 1 + r, "log in");
      s.text(x, 1 + 3 * r, "Click =", SMALL); s.text(x, 1 + 3 * r + s.rowH(SMALL), "status", SMALL); s.text(x, s.h() - s.rowH(SMALL), "Hold=menu", SMALL);
      return;
    }
  }
  s.bar("VPN", v.state);
  s.text(2, y, v.address.substr(0, s.cols(NORMAL) - 1).c_str());
  std::string kb = v.kb.link == LINK_READY ? "" : "no keyboard";
  if (v.online) s.text(2, y + r, (std::to_string(v.direct) + " direct, " + std::to_string(v.relay) + " relay").c_str());
  else if (!kb.empty()) s.text(2, y + r, kb.c_str());
  s.text(2, y + 2 * r, (v.answer.empty() ? v.qrSize ? "Click PRG = QR code" : "Esc, hold PRG = menu" : ascii(v.answer.c_str())).substr(0, s.cols(NORMAL) - 1).c_str());
  size_t room = s.cols(NORMAL) - 3;
  s.text(2, y + 3 * r, (">" + (v.input.size() > room ? v.input.substr(v.input.size() - room) : v.input) + (now / 500 % 2 ? "_" : "")).c_str());
  char m[40]; snprintf(m, sizeof m, "KB: %u, big %u, low %u", v.freeK, v.bigK, v.lowK);
  s.text(2, s.h() - s.rowH(SMALL), m, SMALL);
}
