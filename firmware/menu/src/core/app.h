// Keys, the services of the board, and the base class of every app.
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include <string.h>
#include <stdio.h>
#include "screen.h"
#include "lora.h"
#include "avr_isp.h"
#include "dav.h"

enum : uint8_t {  // HID usage numbers
  KEY_ENTER = 0x28, KEY_ESC = 0x29, KEY_BACK = 0x2A, KEY_TAB = 0x2B, KEY_SPACE = 0x2C,
  KEY_HOME = 0x4A, KEY_PGUP = 0x4B, KEY_DEL = 0x4C, KEY_END = 0x4D, KEY_PGDN = 0x4E,
  KEY_RIGHT = 0x4F, KEY_LEFT = 0x50, KEY_DOWN = 0x51, KEY_UP = 0x52,
};
struct Key {
  uint8_t code = 0;
  char    ch = 0;           // typed character, 0 if none
  bool    ctrl = false;     // Ctrl, Alt or Win is held
  bool    repeat = false;   // the key is held down
  bool    pad = false;      // made from the touchpad
  bool    button = false;   // made from the PRG button: click = Down, double click = Enter, long press = Esc
};

struct WifiNet { std::string name; uint8_t id[6] = {0}; int rssi = 0, channel = 0; const char* lock = ""; };
struct BtDevice { std::string name, address, kind; int rssi = 0; uint32_t seen = 0; };
struct NoteInfo { int id; std::string title; };
enum Link { LINK_SEARCH, LINK_CONNECT, LINK_PASSKEY, LINK_READY, LINK_FAILED };
struct KeyboardInfo { Link link = LINK_SEARCH; std::string name, problem; uint32_t passkey = 0; int battery = -1; bool known = false; };

// Wi-Fi is on only while one of these jobs runs: join the network, then look for or install an update.
enum NetState { NET_IDLE, NET_JOIN, NET_CHECK, NET_SAME, NET_FOUND, NET_INSTALL, NET_DONE, NET_ERROR };
struct NetInfo { NetState state = NET_IDLE; std::string ssid, version, problem; int percent = 0; };  // ssid: the saved network

struct SdrInfo { bool place = false; std::string version; };   // place: this flash layout has room for it; version empty = not installed

// Files on a WebDAV server. Wi-Fi is on from the first job until filesStop, or 5 minutes without a job.
enum FileState { FILE_IDLE, FILE_JOIN, FILE_WORK, FILE_DONE, FILE_EXISTS, FILE_ERROR };
struct FilesInfo { FileState state = FILE_IDLE; std::string problem, url, user; unsigned freeK = 0, lowK = 0; };      // KB of memory: free with the connection open, and the lowest
struct FileJob { enum Op { LIST, GET, PUT } op = LIST; std::string path, text; bool force = false; };      // force: replace a file that is there

// The passphrase lock. on: there is a passphrase; open: typed in since the start; wait: seconds until the next try; percent < 0: nothing runs.
struct LockInfo { bool on = false, open = false, good = false; int percent = -1; uint32_t wait = 0; };

// Everything an app wants from the board. The PC test has its own version.
class Board {
 public:
  virtual ~Board() {}
  virtual KeyboardInfo keyboard() = 0;
  virtual void forgetKeyboard() = 0;
  virtual void wifiScan(bool on) = 0;
  virtual bool wifiResult(std::vector<WifiNet>& list) = 0;  // true once for every finished scan
  virtual bool wifiFailed() = 0;
  virtual void btScan(bool on) = 0;
  virtual void btList(std::vector<BtDevice>& list) = 0;
  virtual NetInfo net() = 0;
  virtual void netUse(const std::string& ssid, const std::string& password) = 0;  // saved after it worked once
  virtual void netForget() = 0;
  virtual void netCheck() = 0;
  virtual void netInstall() = 0;
  virtual void netStop() = 0;
  virtual void restart() = 0;
  virtual void startVpn() = 0;                                 // restarts into the VPN mode (vpn.cpp)
  virtual SdrInfo sdr() = 0;
  virtual void sdrCheck() = 0;                                 // like netCheck and netInstall, but for the SDR program
  virtual void sdrInstall() = 0;
  virtual std::string startSdr() = 0;                          // restarts into the SDR, or says why not
  virtual LockInfo lock() = 0;
  virtual bool lockTry(const std::string& pass) = 0;           // starts; then lockWork until percent < 0, "good" says if it was right
  virtual bool lockMake(const std::string& pass) = 0;          // the same; restart after it
  virtual void lockWork() = 0;
  virtual void lockClose() = 0;
  virtual void lockForget() = 0;
  virtual FilesInfo files() = 0;
  virtual void filesServer(const std::string& url, const std::string& user, const std::string& password) = 0;    // saves it
  virtual void filesStart(const FileJob& job) = 0;
  virtual void filesTake(DavList& list, std::string& text) = 0;  // the result of a job that is done
  virtual void filesAck() = 0;                                 // seen: back to FILE_IDLE
  virtual void filesStop() = 0;
  virtual std::string vpnProblem() = 0;                        // why the last VPN run ended by itself, or empty
  virtual bool storageOk() = 0;
  virtual std::vector<NoteInfo> notes() = 0;
  virtual bool loadNote(int id, std::string& text) = 0;
  virtual bool saveNote(int& id, const std::string& text) = 0;  // id 0 = new note; gets its number
  virtual bool deleteNote(int id) = 0;
  virtual void printNotes() = 0;                               // to the serial port
  virtual int  loadNumber(const char* name) = 0;
  virtual void saveNumber(const char* name, int value) = 0;
  virtual std::string loadText(const char* name) = 0;
  virtual void saveText(const char* name, const std::string& text) = 0;
  virtual bool loraStart(const LoraConfig& c) = 0;             // starts to listen; false = no radio
  virtual void loraStop() = 0;
  virtual bool loraReceive(LoraPacket& p) = 0;
  virtual int  loraSend(const std::string& data) = 0;          // 1 started, 0 channel busy, -1 error
  virtual bool loraSending() = 0;
  virtual int  loraLevel(uint32_t hz) = 0;                     // dBm
  virtual void loraProbe(const LoraConfig& c) = 0;             // look for chirps with these settings; needs loraStart after it
  virtual int  loraProbed() = 0;                               // -1 still looking, 0 nothing, 1 chirps
  virtual IspWire& isp() = 0;                                  // the wires to an ATtiny85
  virtual uint32_t random() = 0;
};

class App {
 public:
  virtual ~App() {}
  virtual const char* name() const = 0;
  virtual bool secret() const { return false; }                 // needs the passphrase, if there is one
  virtual void begin(Board&, uint32_t) {}
  virtual void end(Board&) {}
  virtual bool key(Board&, const Key&, uint32_t) { return false; }  // false: not used, so Esc leaves the app
  virtual void tick(Board&, uint32_t) {}
  virtual void draw(Board&, Screen&, uint32_t) = 0;
};

// Selection and scrolling, shared by all lists.
struct List {
  int sel = 0, top = 0;
  void clamp(int n) { if (sel >= n) sel = n - 1; if (sel < 0) sel = 0; }
  bool key(const Key& k, int n, int page = 5) {
    switch (k.code) {
      case KEY_UP: sel = sel > 0 ? sel - 1 : (k.repeat || k.pad ? 0 : n - 1); break;
      case KEY_DOWN: sel = sel < n - 1 ? sel + 1 : (k.repeat || k.pad ? n - 1 : 0); break;
      case KEY_PGUP: sel -= page; break;
      case KEY_PGDN: sel += page; break;
      case KEY_HOME: sel = 0; break;
      case KEY_END: sel = n - 1; break;
      default: return false;
    }
    clamp(n);
    return true;
  }
  template <class Row> void draw(Screen& s, int n, Font f, Row row) {
    clamp(n);
    int y0 = s.barH() + 1, rows = (s.h() - y0) / s.rowH(f);
    if (rows < 1) rows = 1;
    if (sel < top) top = sel;
    if (sel >= top + rows) top = sel - rows + 1;
    if (top > n - rows) top = n - rows;
    if (top < 0) top = 0;
    bool more = n > rows;
    for (int i = 0; i < rows && top + i < n; i++) {
      int y = y0 + i * s.rowH(f);
      bool on = top + i == sel;
      if (on) s.fill(0, y, s.w() - (more ? 3 : 0), s.rowH(f), ACCENT);
      s.text(2, y, row(top + i).c_str(), f, on ? PAPER : INK);
    }
    if (more) {
      int space = s.h() - y0, size = space * rows / n < 4 ? 4 : space * rows / n;
      s.fill(s.w() - 2, y0 + (space - size) * top / (n - rows), 2, size);
    }
  }
};

inline std::string pad(std::string s, size_t n) { s.resize(n, ' '); return s; }
inline std::string right(int v, size_t n) { std::string s = std::to_string(v); return s.size() < n ? std::string(n - s.size(), ' ') + s : s; }
