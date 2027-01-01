#include <map>
#include <set>
// Runs on a PC: checks menu, apps and storage, and writes pictures of the screens to out/.
#include <Arduino.h>
#include <LittleFS.h>
#include <esp_partition.h>
#include "u8g2.h"
#include "../src/core/deck.h"
#include "../src/core/update.h"
#include "../src/core/vpn_view.h"
#include "../src/core/chat.h"
#include "../src/oled_screen.h"
#include "../src/storage.h"
std::string serialOut; FakeSerial Serial; FakeFs LittleFS; uint8_t flashStart[8192];
static int n = 0;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } n++; } while (0)

// A small AVR: the instructions, ADC, EEPROM, watchdog clock, sleep and pin change interrupt that our programs use. run() goes on where it stopped.
struct MiniAvr {
  double mhz = 1, vcc = 3.3, ref = 1.1; uint8_t* ee = nullptr; int changes = 0, firstMs = -1, slept = -1, writes = 0, wakes = 0; double adcKhz = 0, awake = 0; bool bad = false;
  uint8_t r[32] = {0}, io[64] = {0}, ram[0x260] = {0}, ext = 0xFF; int pc = 0, conv = 0, low = 0x25F; double ms = 0, due = 0, adc = 0, eeDone = 0, armed = -1; bool C = false, Z = false, T = false, I = false, asleep = false, just = false;
  uint8_t pins() const { return (io[0x17] & io[0x18]) | (~io[0x17] & ext); }          // outputs, or what is outside
  bool out(int leg) const { return !(io[0x17] >> leg & 1) || (io[0x18] >> leg & 1); }  // a leg that is let go is pulled up by the other side
  void outside(int leg, bool level) { uint8_t was = pins(); ext = level ? ext | 1 << leg : ext & ~(1 << leg); if ((was ^ pins()) & io[0x15]) io[0x3A] |= 0x20; }
  int sp() const { return io[0x3D] | io[0x3E] << 8; } void sp(int v) { io[0x3D] = v; io[0x3E] = v >> 8; if (v < low) low = v; if (v > 0x25F || v < 0x60) bad = true; }
  void push(int v) { if (sp() < 0x62) { bad = true; return; } ram[sp()] = v; ram[sp() - 1] = v >> 8; sp(sp() - 2); } int pop() { int s = sp() + 2; if (s > 0x25F) { bad = true; return 0; } sp(s); return ram[s] | ram[s - 1] << 8; }
  void run(const uint8_t* f, double limit) {
    while (ms < limit && !bad) {
      bool irq = (io[0x3A] & 0x20) && (io[0x3B] & 0x20);
      if (asleep) { if (!I || !irq) { ms = limit; return; } asleep = false; wakes++; ms += 0.006 / mhz; }
      if (I && irq && !just) { io[0x3A] &= ~0x20; I = false; push(pc); pc = 2; }
      just = false;
      unsigned o = f[pc * 2] | f[pc * 2 + 1] << 8; pc++; ms += 0.0015 / mhz; awake += 0.0015 / mhz; int d = o >> 4 & 31, s = (o >> 5 & 16) | (o & 15), a = (o >> 5 & 0x30) | (o & 15), h = 16 + (o >> 4 & 15), K = (o >> 4 & 0xF0) | (o & 15), p = o >> 3 & 31, bit = 1 << (o & 7), top = o & 0xF000;
      if (due && ms >= due) { io[0x21] |= 0x80; due = 0; if (io[0x21] & 0x40) due = ms + ((io[0x21] & 0x27) == 5 ? 500 : 16); }
      if (adc && ms >= adc) { adc = 0; conv++; int v = ref * 1024 / vcc + 0.5; if (conv < 20) v = v * 7 / 10; if (v > 1023) v = 1023; io[4] = v; io[5] = v >> 8; io[6] &= ~0x40; }     // the reference needs time to settle
      if (eeDone && ms >= eeDone) { eeDone = 0; io[0x1C] &= ~2; }
      if (o == 0x94F8) I = false;
      else if (o == 0x9478) { I = true; just = true; }
      else if (o == 0x94E8) T = false; else if (o == 0x9468) T = true;
      else if (o == 0x95A8) {}
      else if (o == 0x9508) pc = pop(); else if (o == 0x9518) { pc = pop(); I = true; }
      else if (o == 0x9588) { if (io[0x35] != 0x30 || eeDone || (io[6] & 0x80) || (I && (io[0x21] & 0x40))) bad = true; slept = ms; asleep = true; conv = 0; }
      else if (top == 0xE000) r[h] = K;
      else if (top == 0x3000) { C = r[h] < K; Z = r[h] == K; }
      else if (top == 0x5000) { C = r[h] < K; r[h] -= K; Z = !r[h]; }
      else if (top == 0x4000) { int v = r[h] - K - C; r[h] = v; C = v < 0; Z = Z && !r[h]; }
      else if (top == 0x6000) { r[h] |= K; Z = !r[h]; } else if (top == 0x7000) { r[h] &= K; Z = !r[h]; }
      else if ((o & 0xFE00) == 0x9600) { int q = 24 + (o >> 3 & 6), k = (o >> 2 & 0x30) | (o & 15), v = r[q] | r[q + 1] << 8; v += o & 0x100 ? -k : k; C = v < 0 || v > 65535; r[q] = v; r[q + 1] = v >> 8; Z = !(v & 65535); }
      else if ((o & 0xFC00) == 0x1400) { C = r[d] < r[s]; Z = r[d] == r[s]; } else if ((o & 0xFC00) == 0x0400) { int v = r[d] - r[s] - C; C = v < 0; Z = Z && !(v & 255); }
      else if ((o & 0xFC00) == 0x0C00) { int v = r[d] + r[s]; r[d] = v; C = v > 255; Z = !r[d]; }
      else if ((o & 0xFC00) == 0x1C00) { int v = r[d] + r[s] + C; r[d] = v; C = v > 255; Z = !r[d]; }
      else if ((o & 0xFC00) == 0x1000) { if (r[d] == r[s]) pc++; } else if ((o & 0xFE0F) == 0x9402) r[d] = r[d] << 4 | r[d] >> 4; else if ((o & 0xFE0F) == 0x9406) { C = r[d] & 1; r[d] >>= 1; Z = !r[d]; }
      else if ((o & 0xFC00) == 0x2C00) r[d] = r[s];
      else if ((o & 0xFC00) == 0x2400) { r[d] ^= r[s]; Z = !r[d]; }
      else if ((o & 0xFE0F) == 0x9400) { r[d] = ~r[d]; Z = !r[d]; C = true; }
      else if ((o & 0xFE0F) == 0x9403) { r[d]++; Z = !r[d]; }
      else if ((o & 0xFE0F) == 0x940A) { r[d]--; Z = !r[d]; }
      else if (top == 0xF000 && !(o & 0x800)) { int b3 = o & 7; bool v = b3 == 0 ? C : b3 == 1 ? Z : T; if (b3 != 0 && b3 != 1 && b3 != 6) bad = true; if (v != !!(o & 0x400)) pc += (int)(o << 22) >> 25; }
      else if ((o & 0xF800) == 0xB800) {
        if (a == 0x21) { bool flag = io[a] & 0x80 & ~r[d]; io[a] = (r[d] & 0x7F) | flag << 7; if (!(r[d] & 0x08)) due = !(r[d] & 0x40) ? 0 : due ? due : ms + ((r[d] & 0x27) == 5 ? 500 : 16); }
        else if (a == 0x3A) io[a] &= ~r[d];
        else { io[a] = r[d]; if (a == 6 && (r[d] & 0xC0) == 0xC0) { adcKhz = mhz * 1000 / (1 << (r[d] & 7)); adc = ms + 13 / adcKhz; if (io[7] != 0x0C) bad = true; } }
      }
      else if ((o & 0xF800) == 0xB000) r[d] = a == 0x16 ? pins() : io[a];
      else if ((o & 0xFF00) == 0x9A00) {
        if (p == 0x16) { io[0x18] ^= bit; if (bit == 16 && (io[0x17] & 16)) { if (!changes++) firstMs = ms; } else bad = true; }
        else if (p == 0x1C && bit == 4) armed = ms;
        else if (p == 0x1C && bit == 2) { if (armed < 0 || ms - armed > 0.004 / mhz || eeDone || io[0x1F] || !ee) { bad = true; return; } ee[io[0x1E]] = io[0x1D]; writes++; io[0x1C] |= 2; eeDone = ms + 3.4; armed = -1; }
        else io[p] |= bit;
      }
      else if ((o & 0xFF00) == 0x9800) io[p] &= ~bit;
      else if ((o & 0xFF00) == 0x9900) { if (!((p == 0x16 ? pins() : io[p]) & bit)) pc++; } else if ((o & 0xFF00) == 0x9B00) { if ((p == 0x16 ? pins() : io[p]) & bit) pc++; }
      else if ((o & 0xFE08) == 0xFE00) { if (r[d] >> (o & 7) & 1) pc++; } else if ((o & 0xFE08) == 0xFC00) { if (!(r[d] >> (o & 7) & 1)) pc++; }
      else if (top == 0xC000 || top == 0xD000) { if (top == 0xD000) push(pc); pc += (int)(o << 20) >> 20; }
      else bad = true;
      if (pc < 0 || pc > 4095) bad = true;
    }
  }
};
// A pretend ATtiny85: understands the serial programming commands of the datasheet.
struct FakeTiny : IspWire {
  uint8_t flash[8192], page[64], sig[3] = {0x1E, 0x93, 0x0B}, in[4] = {0}; bool absent = false, held = false, low = false, sync = false, worn = false, busy = false; int stuckBit = -1, k = 0, low_ = 0x62, runs = 0, erases = 0, writes = 0, fuseWrites = 0, holds = 0, frees = 0, waited = 0, noErase = 0, lazy = 0; uint8_t ee[256], osc[2] = {0x5A, 0x61}; double vcc = 3.3, ref = 1.1; bool keepEe = false, dead = false, freed = false; int freeMs = 0; MiniAvr cpu;
  FakeTiny() { for (int i = 0; i < 8192; i++) flash[i] = i * 7; memset(page, 0xFF, 64); memset(ee, 0xFF, 256); }
  // The chip lives on between the calls when the button program is in it. link: the deck talks to it.
  MiniAvr live; bool alive = false, linked = false, cut = false; double t0 = 0; int links = 0, unlinks = 0;
  void pass(double ms) { if (alive) { t0 += ms; live.vcc = vcc; live.ref = ref; if (t0 > 0) live.run(flash, t0); } }
  void link(bool on) override { on ? links++ : unlinks++; linked = on; live.outside(2, true); } void sckLow(bool l) override { if (!linked) abort(); if (!cut) live.outside(2, !l); }
  bool miso() override { return !alive || cut || absent || t0 <= 0 || live.out(1); } void waitUs(int us) override { pass(us / 1000.0); }
  void hold(bool on) override { if (on) alive = false; else if (!dead && flash[0] == 0x02 && flash[1] == 0xC0) { alive = true; t0 = -70; live = MiniAvr(); live.mhz = ((low_ & 15) == 1 ? 16.5 : 8) / (low_ & 0x80 ? 1 : 8); }
    if (on && freed && freeMs >= 100 && !dead) { runs++; cpu = MiniAvr(); cpu.mhz = ((low_ & 15) == 1 ? 16.5 : 8) / (low_ & 0x80 ? 1 : 8); cpu.vcc = vcc; cpu.ref = ref; cpu.ee = ee; cpu.run(flash, freeMs - 70); } freed = !on; freeMs = 0;      // 70 ms: the start delay of the chip
    on ? holds++ : frees++; held = on; low = on; sync = false; k = 0; }
  void reset(bool l) override { low = l; k = 0; if (lazy && l) lazy--; sync = l && !lazy; waited = 0; }
  void waitMs(int ms) override { waited += ms; if (freed) freeMs += ms; pass(ms); busy = false; }
  uint8_t swap(uint8_t v) override {
    if (absent || !held || !low || !sync || waited < 20) return 0xFF;
    uint8_t out = k ? in[k - 1] : 0; in[k] = v; int w = (in[1] & 15) << 8 | in[2];
    if (k == 3) switch (in[0]) {
      case 0x30: out = sig[in[2] & 3]; break; case 0x50: out = in[1] ? 0xFF : low_; break; case 0x58: out = in[1] ? 0xDF : 0xFF; break;
      case 0x38: out = osc[in[2] & 1]; break; case 0xA0: out = ee[in[2]]; break;
      case 0x20: out = flash[w * 2 % 8192]; break; case 0x28: out = flash[(w * 2 + 1) % 8192]; break; case 0xF0: out = busy; break;
      case 0x40: page[(w & 31) * 2] = v; break; case 0x48: page[(w & 31) * 2 + 1] = v; break;
      case 0x4C: writes++; for (int i = 0; i < 64; i++) { flash[(w & ~31) * 2 + i] &= page[i]; if (stuckBit == (w & ~31) * 2 + i) flash[stuckBit] ^= 1; } memset(page, 0xFF, 64); busy = true; break;
      case 0xAC: if (in[1] == 0x80) { erases++; if (!noErase) memset(flash, 0xFF, 8192); if (!keepEe) memset(ee, 0xFF, 256); busy = true; } else if (in[1] != 0x53) fuseWrites++; break;
    }
    k = (k + 1) & 3; return out;
  }
};
struct FakeBoard : Board {
  FakeTiny tiny; IspWire& isp() override { return tiny; }
  KeyboardInfo kb; bool wifiOn = false, btOn = false, fresh = false, fail = false; int forgot = 0; uint32_t seed = 1;
  std::vector<WifiNet> nets; std::vector<BtDevice> devs;
  KeyboardInfo keyboard() override { return kb; }
  void forgetKeyboard() override { forgot++; }
  void wifiScan(bool on) override { wifiOn = on; }
  bool wifiResult(std::vector<WifiNet>& l) override { if (!wifiOn || !fresh) return false; fresh = false; l = nets; return true; }
  bool wifiFailed() override { return fail; }
  void btScan(bool on) override { btOn = on; }
  void btList(std::vector<BtDevice>& l) override { l = devs; }
  NetInfo ni; std::string useName, usePass; int checks = 0, installs = 0, stops = 0, restarts = 0;
  NetInfo net() override { return ni; }
  void netUse(const std::string& s, const std::string& p) override { useName = s; usePass = p; }
  void netForget() override { ni.ssid.clear(); }
  void netCheck() override { checks++; ni.state = NET_JOIN; } void netInstall() override { installs++; ni.state = NET_INSTALL; }
  void netStop() override { stops++; ni.state = NET_IDLE; } void restart() override { restarts++; } int vpns = 0; std::string vpnBad; void startVpn() override { vpns++; } std::string vpnProblem() override { return vpnBad; }
  SdrInfo sd; int sdrChecks = 0, sdrInstalls = 0, sdrStarts = 0; std::string sdrBad; SdrInfo sdr() override { return sd; } void sdrCheck() override { sdrChecks++; ni.state = NET_JOIN; } void sdrInstall() override { sdrInstalls++; ni.state = NET_INSTALL; } std::string startSdr() override { sdrStarts++; return sdrBad; }
  // a small server: "/a/" = folder, everything else = file
  std::map<std::string, std::string> disk; FilesInfo fi; FileJob fj; DavList fl; std::string ft, fpass; int fileJobs = 0, fileStops = 0; bool online = false;
  FilesInfo files() override { return fi; } void filesServer(const std::string& u, const std::string& n, const std::string& p) override { fi.url = u; fi.user = n; fpass = p; }
  void filesStart(const FileJob& j) override { fj = j; fileJobs++; online = true; fi.state = FILE_JOIN; } void filesStop() override { fileStops++; online = false; fi.state = FILE_IDLE; fl = DavList(); ft.clear(); } void filesAck() override { fi.state = FILE_IDLE; }
  void filesTake(DavList& l, std::string& t) override { l = fl; t = ft; fi.state = FILE_IDLE; }
  void filesWork(const char* bad = nullptr) {
    if (fi.state != FILE_JOIN) return; fl = DavList(); ft.clear(); fi.state = FILE_DONE;
    if (bad) { fi.state = FILE_ERROR; fi.problem = bad; return; }
    if (fj.op == FileJob::GET) ft = disk[fj.path]; else if (fj.op == FileJob::PUT) { if (!fj.force && disk.count(fj.path)) fi.state = FILE_EXISTS; else disk[fj.path] = fj.text; }
    else for (auto& f : disk) if (f.first.size() > fj.path.size() && !f.first.compare(0, fj.path.size(), fj.path)) { std::string r = f.first.substr(fj.path.size()); size_t p = r.find('/'); if (p != std::string::npos && p + 1 != r.size()) continue; DavEntry e; e.dir = p != std::string::npos; e.name = r.substr(0, p); e.size = f.second.size(); fl.items.push_back(e); }
  }
  LockInfo lk; std::string lockPass, lockTyped; int lockLeft = 0; bool lockMaking = false, lockBad = false; int forgets = 0;      // a small lock
  LockInfo lock() override { return lk; } bool lockTry(const std::string& p) override { if (lockBad) return false; lockTyped = p; lockMaking = false; lockLeft = 3; lk.percent = 0; lk.good = false; return true; } bool lockMake(const std::string& p) override { if (lockBad || (lk.on && !lk.open)) return false; lockTyped = p; lockMaking = true; lockLeft = 3; lk.percent = 0; lk.good = false; return true; }
  void lockWork() override { if (lk.percent < 0) return; lk.percent += 33; if (--lockLeft) return; lk.percent = -1; if (lockMaking) { lockPass = lockTyped; lk.on = lk.open = lk.good = true; } else if ((lk.good = lockTyped == lockPass)) lk.open = true; }
  void lockClose() override { lk.open = false; } void lockForget() override { lk = LockInfo(); forgets++; }
  bool storageOk() override { return storageReady(); }
  std::vector<NoteInfo> notes() override { return storageNotes(); }
  bool loadNote(int id, std::string& t) override { return storageLoad(id, t); }
  bool saveNote(int& id, const std::string& t) override { return storageSave(id, t); }
  bool deleteNote(int id) override { return storageDelete(id); }
  void printNotes() override { storagePrint(); }
  int loadNumber(const char* s) override { return storageNumber(s); }
  void saveNumber(const char* s, int v) override { storageSetNumber(s, v); }
  std::string loadText(const char* s) override { return storageText(s); }
  void saveText(const char* s, const std::string& t) override { storageSetText(s, t); }
  int flat = 0; bool radio = false, noRadio = false, sendingNow = false; int busyTimes = 0; LoraConfig cfg = SNIFF[0]; std::vector<LoraPacket> air; std::vector<std::string> sentData;
  bool loraStart(const LoraConfig& c) override { cfg = c; return radio = !noRadio; }
  void loraStop() override { radio = false; }
  bool loraReceive(LoraPacket& p) override { if (!radio || air.empty()) return false; p = air[0]; air.erase(air.begin()); return true; }
  int loraSend(const std::string& s) override { if (!radio) return -1; if (busyTimes) { busyTimes--; return 0; } sentData.push_back(s); return 1; }
  bool loraSending() override { return sendingNow; }
  LoraConfig real = {nullptr, KIND_OTHER, 0, 0, 0, 0, 0, 0}; int probes = 0, falseHits = 0; bool probing = false;      // "real": the network in the room
  void loraProbe(const LoraConfig& c) override { cfg = c; probes++; probing = true; }
  int loraProbed() override { if (probes % 3 == 0 && probing) { probing = false; return -1; } if (falseHits && ++falseHits % 40 == 0) return 1; return real.sf && lookalike(cfg, real) && abs((int)(cfg.hz - real.hz)) <= 30000; }
  int loraLevel(uint32_t hz) override { return radio ? flat ? flat : (hz > 869400000 && hz < 869550000 ? -62 : hz > 868050000 && hz < 868200000 ? -95 : -123 + (int)(random() % 5)) : -127; }
  uint32_t random() override { return seed = seed * 1103515245u + 12345u, seed >> 8; }
};

// A screen that only checks: everything must be drawn inside, in any size.
struct BigScreen : Screen {
  int W, H, bad = 0; BigScreen(int w, int h) : W(w), H(h) {}
  int w() const override { return W; } int h() const override { return H; }
  int charW(Font f) const override { return f == NORMAL ? 12 : 8; } int rowH(Font f) const override { return f == NORMAL ? 20 : 14; }
  void clear() override {}
  void box(int x, int y, int bw, int bh) { if (x < 0 || y < 0 || x + bw > W || y + bh > H) { bad++; printf("outside: %d %d %d %d\n", x, y, bw, bh); } }
  void text(int x, int y, const char* s, Font f, Ink) override { box(x, y, strlen(s) * charW(f), rowH(f)); }
  void fill(int x, int y, int a, int b, Ink) override { box(x, y, a, b); } void frame(int x, int y, int a, int b, Ink) override { box(x, y, a, b); }
};

static u8g2_t g; static uint32_t now = 1000;
static FakeBoard b; static NotesApp notes; static WifiApp wifi; static BluetoothApp bt; static LoraApp lora; static SnakeApp snake; static KeyboardApp kbApp; static UpdateApp upd; static VpnApp vpn; static SdrApp sdrApp; static AvrApp avrApp; static FilesApp filesApp; static LockApp lockApp;
static Deck* d; static OledScreen* s; static BigScreen big(320, 240);
static void shot(const char* name, bool both = true) {
  if (both) { d->draw(big, now); CHECK(big.bad == 0); }
  d->draw(*s, now);
  char f[64]; snprintf(f, sizeof f, "out/%s.pgm", name);
  FILE* o = fopen(f, "wb"); fprintf(o, "P5 128 64 255\n"); uint8_t* p = u8g2_GetBufferPtr(&g);
  for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) fputc(p[y / 8 * 128 + x] >> (y & 7) & 1 ? 255 : 0, o);
  fclose(o);
}
static void press(uint8_t code, char ch = 0, bool rep = false, bool ctrl = false) { Key k; k.code = code; k.ch = ch; k.repeat = rep; k.ctrl = ctrl; d->key(k, now); now += 20; d->tick(now); }
static void type(const char* t) { for (; *t; t++) *t == '\n' ? press(KEY_ENTER) : press(4, *t); }
static void menuOpen(char c) { d->toMenu(); if (strchr("670", c)) { press(0x1E, '9'); CHECK(d->inSettings && !d->current()); press(0x1E, c == '7' ? '1' : c == '6' ? '2' : '3'); } else press(0x1E, c == '8' ? '6' : c == '9' ? '7' : c == 'f' ? '8' : c); }      // 6 keyboard, 7 update, 0 ATtiny: in Settings now
static void avrOpen(AvrApp::Job j); static void filesTest();
static WifiNet net(const char* name, int rssi, int ch, const char* lock, uint8_t id) { WifiNet w; w.name = name; w.rssi = rssi; w.channel = ch; w.lock = lock; w.id[5] = id; return w; }

static void storageTest() {
  memcpy(flashStart + 8, "littlefs", 8); LittleFS.files["/n/00001.txt"] = "precious"; LittleFS.hasDir = true;
  storageBegin(); CHECK(!storageReady() && LittleFS.formats == 0 && LittleFS.files.size() == 1);   // damaged: never format
  int id = 0; CHECK(!storageSave(id, "x") && id == 0 && !storageDelete(1) && storageNotes().empty());
  memset(flashStart, 0, 8192); memcpy(flashStart + 4096 + 8, "littlefs", 8); storageBegin(); CHECK(LittleFS.formats == 0);
  memset(flashStart, 0xFF, 8192); LittleFS.files.clear(); storageBegin(); CHECK(storageReady() && LittleFS.formats == 1);
  storageBegin(); CHECK(LittleFS.formats == 1);
  CHECK(storageSave(id, "\n  Milk\nBread") && id == 1); int id2 = 0; CHECK(storageSave(id2, "two") && id2 == 2);
  auto l = storageNotes(); CHECK(l.size() == 2 && l[0].id == 2 && l[1].title == "Milk");
  LittleFS.space = 3; CHECK(!storageSave(id, "much longer text")); LittleFS.space = 1 << 20;        // flash full: old text stays
  std::string t; CHECK(storageLoad(1, t) && t == "\n  Milk\nBread");
  serialOut.clear(); storagePrint(); CHECK(serialOut.find("Bread") != std::string::npos && serialOut.find("two") != std::string::npos);
  CHECK(storageDelete(1) && storageDelete(2) && storageNotes().empty() && storageNumber("snake") == 0);
}
static void wrapTest() {
  srand(5);
  for (int i = 0; i < 20000; i++) {
    std::string t; int len = rand() % 90, cols = 4 + rand() % 20;
    for (int j = 0; j < len; j++) t += "ab \n"[rand() % 10 < 7 ? rand() % 2 : 2 + rand() % 2];
    auto r = wrapText(t, cols); int at = 0;
    for (auto& x : r) { if (x.start < at || x.len < 0 || x.len > cols || x.start + x.len > len) { printf("wrap error\n"); exit(1); } for (; at < x.start; at++) if (t[at] != ' ' && t[at] != '\n') { printf("lost letter\n"); exit(1); } at = x.start + x.len; }
    if (at != len && !(at == len - 1 && t[at] == ' ')) { printf("lost end\n"); exit(1); }
  }
  n++;
}
static std::string hex(const char* h) { std::string o; for (; h[0] && h[1]; h += 2) { char t[3] = {h[0], h[1], 0}; o += (char)strtol(t, nullptr, 16); } return o; }
static void loraCoreTest() {
  // air times from the Semtech formula, worked out by hand
  LoraConfig c = SNIFF[4]; CHECK(airTime(c, 51) == 103); c.sf = 12; CHECK(airTime(c, 51) == 2466 && airTime(c, 64) == 2794); c.sf = 9; CHECK(airTime(c, 10) >= 144 && airTime(c, 10) <= 145);
  AirBudget a; uint32_t t = 5, used = 0; std::vector<std::pair<uint32_t, uint32_t>> sent; a.update(t);
  for (; t < 3 * 3600000u; t += 37) if (a.take(700, t)) sent.push_back({t, 700});
  for (size_t i = 0, j = 0; j < sent.size(); j++) { used += 700; while (sent[j].first - sent[i].first > 3600000u) { used -= 700; i++; } if (used > 360000) { printf("too much air time\n"); exit(1); } } n++;
  AirBudget w; w.last = 0xFFFFFF00u; w.left = 0; w.update(0x100); CHECK(w.left == 512 / 12);                                  // the clock runs over
  DeckFrame f, g; f.type = 'M'; f.from = 0xBEEF; f.number = 200; f.name = "Anna"; f.text = "hi there"; CHECK(readFrame(packFrame(f), g) && g.from == 0xBEEF && g.number == 200 && g.name == "Anna" && g.text == "hi there");
  f.type = 'R'; f.to = 0x8001; f.rssi = -131; f.snr = -7; CHECK(readFrame(packFrame(f), g) && g.to == 0x8001 && g.rssi == -128 && g.snr == -7);
  CHECK(!readFrame("DK", g) && !readFrame(std::string("DK\1M\0\0\0\7ab", 10), g) && !readFrame("hello world", g));
  std::vector<std::string> l;
  CHECK(explain(hex("ffffffff78563412efbeadde630800aa0102030405"), KIND_MESHTASTIC, l) == "!12345678>all" && l[3] == "Hops left 3 of 3" && l[5] == "Encrypted: 5 bytes");
  l.clear(); CHECK(explain(hex("40F17DBE4900020001954378762B11FF0D"), KIND_LORAWAN, l) == "Up 49be7df1" && l[2] == "Counter 2" && l[3] == "Port 1, encrypted");
  l.clear(); CHECK(explain(hex("00DC0000D07ED5B3701E6FEDF57CEEAF00C886030AF2C9"), KIND_LORAWAN, l) == "Join ee7cf5ed6f1e" && l[1] == "Join 70b3d57ed00000dc" && l[2] == "Dev 00afee7cf5ed6f1e");
  std::string ad = hex("1100") + std::string(32, '\x5a') + std::string(68, 1) + hex("91") + std::string(8, 2) + "Budapest\xC3\xA9"; l.clear(); CHECK(explain(ad, KIND_MESHCORE, l) == "Advert Budapeste");
  srand(4); for (int i = 0; i < 200000; i++) { std::string d = i % 3 == 0 ? ad : i % 3 == 1 ? packFrame(f) : std::string(rand() % 60, 0); for (auto& ch : d) if (i % 3 == 2 || rand() % 12 == 0) ch = rand(); d.resize(rand() % (d.size() + 1)); l.clear(); explain(d, (LoraKind)(rand() % 4), l); hexLines(d, 6, l); }
}
static void run(LoraApp& x, FakeBoard& bx, LoraApp& y, FakeBoard& by, int ms, bool link = true) {      // two decks in one room
  for (int i = 0; i < ms; i += 20) {
    now += 20; x.tick(bx, now); y.tick(by, now);
    for (auto& s : bx.sentData) if (link && by.radio) by.air.push_back({s, -71, 8.5f, true}); bx.sentData.clear();
    for (auto& s : by.sentData) if (link && bx.radio) bx.air.push_back({s, -74, 7.2f, true}); by.sentData.clear();
  }
}
static void loraAppTest() {
  static FakeBoard far; static LoraApp other; far.seed = 99;
  LittleFS.files.erase("/lora_id"); menuOpen('4'); CHECK(d->current() == &lora && b.radio && b.cfg.kind == KIND_DECK); shot("50-lora");
  LittleFS.files.erase("/lora_id"); other.begin(far, now); CHECK(other.id && other.id != lora.id); other.me = "Bela";
  // nothing is sent before the antenna question is answered
  far.air.push_back({packFrame([] { DeckFrame f; f.type = 'P'; f.from = 1; f.number = 1; return f; }()), -50, 5, true}); run(lora, b, other, far, 2000); CHECK(far.sentData.empty() && other.budget.left == AirBudget::FULL);
  press(KEY_ENTER); CHECK(lora.page == LoraApp::ASK); shot("51-antenna"); d->pointer(0, 0, 0, 1, now); d->pointer(0, 0, 0, 0, now); CHECK(!lora.canSend); press(KEY_ESC); CHECK(lora.page == LoraApp::HOME && !lora.canSend);
  press(KEY_ENTER); press(KEY_ENTER); CHECK(lora.page == LoraApp::CHAT && lora.canSend); shot("52-chat-empty");
  type("Hello deck!"); shot("53-typing"); press(KEY_ENTER); run(lora, b, other, far, 7000); CHECK(other.chat.size() == 1 && other.chat[0].text == "Hello deck!" && other.unread == 1 && lora.chat[0].state == LoraApp::SILENT);
  other.canSend = true; type("Are you there?"); press(KEY_ENTER); b.busyTimes = 3; run(lora, b, other, far, 4000); CHECK(lora.chat[1].state == LoraApp::ARRIVED);
  Key e; e.code = KEY_ENTER; other.key(far, e, now); CHECK(other.page == LoraApp::CHAT && other.unread == 0); for (char ch : std::string("Yes! The range is really good here in the garden.")) { Key k; k.code = 4; k.ch = ch; other.key(far, k, now); } other.key(far, e, now); run(lora, b, other, far, 3000);
  CHECK(lora.chat.size() == 3 && lora.chat[2].who == "Bela" && other.chat[2].state == LoraApp::ARRIVED); type("Super"); shot("54-chat");
  press(KEY_UP); press(KEY_UP); press(KEY_UP); press(KEY_UP); shot("55-chat-up"); type(std::string(200, 'w').c_str()); CHECK(lora.input.size() == 100); shot("56-long"); press(KEY_ENTER); run(lora, b, other, far, 7000, false); CHECK(lora.chat.back().state == LoraApp::SILENT); shot("57-no-answer");
  press(KEY_ESC); CHECK(lora.page == LoraApp::HOME);
  press(KEY_DOWN); press(KEY_ENTER); CHECK(lora.page == LoraApp::PING); press(KEY_ENTER); run(lora, b, other, far, 3000); CHECK(lora.sent == 1 && lora.answers == 1);
  press(4, 'a'); run(lora, b, other, far, 21000); CHECK(lora.sent == 4 && lora.answers == 4); run(lora, b, other, far, 21000, false); CHECK(lora.answers == 4); shot("58-ping"); press(KEY_ESC); CHECK(!lora.autoPing);
  // sniffer
  press(KEY_DOWN); press(KEY_ENTER); CHECK(lora.page == LoraApp::SNIFFER && b.cfg.kind == KIND_DECK && b.cfg.sync == 0x12 && b.cfg.sf == 9); shot("58b-mydecks"); press(9, 's'); CHECK(b.cfg.sf == 11); press(9, 's'); CHECK(b.cfg.sf == 7 && b.cfg.hz == 869475000); { DeckFrame f; f.type = 'M'; f.from = 0xABCD; f.name = "Deck2"; f.text = "Catch me!"; b.air.push_back({packFrame(f), -40, 9, true}); d->tick(now); CHECK(lora.heard[0].title == "Deck2: Catch me!"); shot("58c-caught"); press(9, 'c'); } press(KEY_RIGHT); CHECK(b.cfg.kind == KIND_MESHTASTIC && b.cfg.sync == 0x2B); shot("59-sniffer");
  b.air.push_back({hex("ffffffff78563412efbeadde630800aa0102030405"), -104, -11.5f, true}); d->tick(now); b.air.push_back({"noise", -119, -18, false}); d->tick(now); CHECK(lora.heard.size() == 2 && lora.heard[1].title == "!12345678>all");
  press(KEY_LEFT); press(KEY_LEFT); CHECK(b.cfg.kind == KIND_LORAWAN && b.cfg.sync == 0x34); press(9, 'f'); CHECK(b.cfg.hz == 868300000); press(9, 's'); CHECK(b.cfg.sf == 8); b.air.push_back({hex("40F17DBE4900020001954378762B11FF0D"), -97, 3, true}); d->tick(now);
  press(KEY_LEFT); b.air.push_back({hex("1100") + std::string(32, 'Z') + std::string(68, 1) + hex("81") + "Budapest-01", -88, 6, true}); d->tick(now); shot("60-heard");
  press(KEY_ENTER); shot("61-detail"); press(KEY_DOWN); press(KEY_DOWN); press(KEY_DOWN); press(KEY_DOWN); shot("62-hex"); press(KEY_ESC);
  press(4, 'a'); size_t kinds = 0; uint32_t seen = 0; for (int i = 0; i < 15000; i++) { now += 20; d->tick(now); if (!(seen >> b.cfg.kind & 1)) { seen |= 1 << b.cfg.kind; kinds++; } } CHECK(lora.hopping && kinds == 4 && b.sentData.empty()); shot("63-auto"); press(KEY_ESC); CHECK(b.cfg.kind == KIND_DECK);
  // spectrum, settings, broken radio
  press(KEY_DOWN); press(KEY_ENTER); d->draw(*s, now); for (int i = 0; i < 100; i++) d->tick(now += 12); CHECK(lora.page == LoraApp::SPECTRUM); shot("64-spectrum"); auto lit = [] { int c = 0; uint8_t* p = u8g2_GetBufferPtr(&g); for (int x = 0; x < 128; x++) for (int y = 40; y < 55; y++) c += p[y / 8 * 128 + x] >> (y & 7) & 1; return c; }; CHECK(lit() > 200);
  b.flat = -119; press(KEY_ENTER); for (int i = 0; i < 100; i++) d->tick(now += 12); shot("64b-quiet"); CHECK(lit() > 200); b.flat = -127; press(KEY_ENTER); for (int i = 0; i < 100; i++) d->tick(now += 12); shot("64c-no-data"); b.flat = 0; press(KEY_ENTER); for (int i = 0; i < 30; i++) d->tick(now += 12);
  auto wait = [](int ms) { for (int i = 0; i < ms; i += 5) d->tick(now += 5); };
  d->draw(*s, now); now += 2000; shot("64d-hint"); b.falseHits = 1; press(9, 's'); CHECK(lora.page == LoraApp::SNIFFER && lora.hunting && lora.huntHz > 869350000 && lora.huntHz < 869600000); wait(3000); shot("64e-hunt"); CHECK(!lora.locked && b.probes > 100); b.falseHits = 0;
  { std::set<std::string> seen; b.real = deckChannel(1); b.real.hz = 869500000; for (int i = 0; i < 200 && !lora.locked; i++) wait(5); CHECK(lora.locked); for (int i = 0; i < 580; i++) { wait(100); if (lora.locked) seen.insert(std::string(b.cfg.name) + std::to_string(b.cfg.sf)); } CHECK(seen.count("My decks9") && seen.count("Meshtastic11") && seen.size() == 2); b.real.sf = 0; wait(5000); CHECK(!lora.locked); wait(61000); }
  b.real = deckChannel(2); wait(500); CHECK(lora.locked && b.cfg.sf == 11 && b.cfg.kind == KIND_DECK && b.cfg.sync == 0x12); shot("64f-found");
  { DeckFrame f; f.type = 'P'; f.from = 0xABCD; b.air.push_back({packFrame(f), -40, 9, true}); wait(100); CHECK(lora.heard.size() == 1 && lora.heard[0].title == "ABCD ping"); } shot("64g-packet"); wait(500000); CHECK(lora.locked); wait(110000); CHECK(!lora.locked);
  press(KEY_ESC); CHECK(lora.page == LoraApp::SPECTRUM && !lora.hunting); for (int i = 0; i < 30; i++) d->tick(now += 12);
  for (int i = 0; i < 12; i++) press(KEY_LEFT); CHECK(lora.page == LoraApp::SPECTRUM); shot("64h-line"); b.real = SNIFF[4]; b.real.sf = 10; press(9, 's'); CHECK(lora.huntHz > 868000000 && lora.huntHz < 868250000); wait(600); CHECK(lora.locked && b.cfg.kind == KIND_LORAWAN && b.cfg.hz == 868100000 && b.cfg.sf == 10); wait(61000); int k = b.probes; wait(50000); CHECK(!lora.locked && b.probes > k + 1000); wait(15000); CHECK(lora.locked); press(KEY_ESC);
  press(KEY_ENTER); for (int i = 0; i < 30; i++) d->tick(now += 12); for (int i = 0; i < 40; i++) press(KEY_LEFT); b.real = {nullptr, KIND_OTHER, lora.huntHz, 125000, 8, 5, 0x34, 8}; press(9, 's'); b.real.hz = lora.huntHz + 35000; wait(700); CHECK(lora.locked && b.cfg.kind == KIND_OTHER && b.cfg.sync == 0x12); wait(20100); CHECK(b.cfg.sync == 0x34 && b.cfg.kind == KIND_LORAWAN); wait(20100); CHECK(b.cfg.sync == 0x2B); CHECK(b.sentData.empty()); press(KEY_ESC); b.real.sf = 0; for (int i = 0; i < 30; i++) d->tick(now += 12); press(KEY_ESC);
  // auto watch: nobody touches the deck
  press(KEY_DOWN); b.sentData.clear(); press(KEY_ENTER); CHECK(lora.page == LoraApp::WATCH && lora.watching); shot("80-watch"); wait(1000); CHECK(lora.phase == LoraApp::HUNT); shot("81-watch-hunt");
  b.real = SNIFF[4]; b.real.sf = 10; { std::set<int> phases, kinds; int caught = 0; uint32_t from = now; for (int i = 0; i < 12000; i++) { wait(50); phases.insert(lora.phase); if (lora.phase == LoraApp::LISTEN) kinds.insert(b.cfg.kind); if (b.cfg.kind == KIND_LORAWAN && b.cfg.sf == 10 && lora.locked && i % 100 == 0) { b.air.push_back({hex("40F17DBE4900020001954378762B11FF0D"), -97, 3, true}); caught++; } if (lora.spots.size() == 2 && caught >= 3) break; }
    CHECK(caught && lora.packets >= 1 && now - from < 600000); wait(1800000); CHECK(lora.page == LoraApp::WATCH && phases.size() >= 2 && lora.found.size() == 1 && lora.spots.size() == 2); }
  CHECK(lora.log[0].title == "Up 49be7df1"); shot("82-watch-dark"); int had = lora.packets; press(KEY_ENTER); CHECK(lora.page == LoraApp::WATCH); shot("83-watch-list"); press(KEY_ENTER); CHECK(lora.page == LoraApp::DETAIL); shot("84-watch-packet"); press(KEY_ESC); CHECK(lora.page == LoraApp::WATCH && lora.watching);
  while (d->draw(*s, now), lora.page == LoraApp::WATCH) { for (int i = 0; i < (int)lora.log.size(); i++) press(KEY_DOWN); press(KEY_ENTER); } CHECK(lora.lines[1].substr(0, 4) == "Seen"); shot("85-watch-signal"); press(KEY_ESC);
  { std::set<int> kinds; int listening = 0, longest = 0, run = 0; for (int i = 0; i < 36000; i++) { wait(100); bool l = lora.phase == LoraApp::LISTEN; if (l) { kinds.insert(b.cfg.kind); listening++; } run = l ? 0 : run + 1; longest = std::max(longest, run); } CHECK(kinds.size() == 4 && listening > 6000 && longest < 5000); }
  for (int i = 0; i < 200; i++) { while (lora.phase == LoraApp::SCAN) wait(100); b.air.push_back({std::string(255, 'x'), -90, 1, true}); wait(5); } CHECK(lora.log.size() == 60 && lora.packets >= had + 190); CHECK(b.sentData.empty()); b.real.sf = 0;
  press(4, 'c'); if (lora.packets) press(4, 'c'); CHECK(lora.log.empty() && lora.spots.empty()); press(KEY_ESC); CHECK(lora.page == LoraApp::HOME && !lora.watching && b.cfg.kind == KIND_DECK);
  press(KEY_DOWN); press(KEY_ENTER); shot("65-settings"); press(KEY_ENTER); for (int i = 0; i < 12; i++) press(KEY_BACK, 0); type("Levi deck 12"); CHECK(lora.edit.size() == 10); shot("66-name"); press(KEY_ENTER); press(KEY_DOWN); press(KEY_ENTER); CHECK(lora.speed == 2); press(KEY_ESC); CHECK(b.cfg.sf == 11);
  d->toMenu(); CHECK(!d->current() && !b.radio); b.noRadio = true; menuOpen('4'); CHECK(lora.page == LoraApp::BROKEN); shot("67-no-radio"); press(KEY_ESC); CHECK(!d->current()); b.noRadio = false;
  LoraApp again; again.begin(b, now); CHECK(again.me == "Levi deck " && again.speed == 2 && again.id == other.id && !again.canSend);
}
static std::string clicks(std::vector<int> times) {                    // down, up, down, up ... in milliseconds
  Button x; std::string out; uint32_t t = 0xFFFFFE00u; bool down = false; x.update(false, t);
  times.push_back(1500);
  for (int len : times) { for (int i = 0; i < len; i += 5) { t += 5; auto e = x.update(down, t); if (e) out += "?CDL"[e]; } down = !down; }
  return out;
}
static void buttonTest() {
  CHECK(clicks({50, 80}) == "C" && clicks({50, 80, 150, 80}) == "D" && clicks({50, 80, 500, 80}) == "CC" && clicks({50, 900}) == "L" && clicks({50, 5000}) == "L");
  CHECK(clicks({50, 80, 150, 900}) == "L" && clicks({50, 80, 150, 80, 150, 80}) == "DC" && clicks({50, 80, 100, 80, 100, 80, 100, 80}) == "DD");
  CHECK(clicks({50, 10}) == "" && clicks({50, 5, 5, 5, 5, 80, 5, 5}) == "C" && clicks({50, 900, 100, 80}) == "LC" && clicks({50, 80, 280, 80}) == "D");
}
static void oneButtonTest() {                                             // the second deck: no keyboard at all
  auto C = [] { d->button(Button::CLICK, now); now += 400; d->tick(now); }; auto D = [] { d->button(Button::DOUBLE, now); now += 400; d->tick(now); }; auto L = [] { d->button(Button::LONG, now); now += 700; d->tick(now); };
  d->toMenu(); b.kb.link = LINK_SEARCH; d->tick(now); C(); while (d->menu.sel != 3) C();
  lora.canSend = false; lora.chat.clear(); D(); CHECK(d->current() == &lora && lora.page == LoraApp::HOME); shot("70-prg-lora");
  D(); CHECK(lora.page == LoraApp::ASK); shot("71-prg-antenna"); L(); CHECK(lora.page == LoraApp::HOME && !lora.canSend); D(); D(); CHECK(lora.page == LoraApp::CHAT && lora.canSend);
  for (int i = 0; i < 9; i++) { DeckFrame f; f.type = 'M'; f.from = 7; f.number = i; f.name = "Levi"; f.text = "Message number " + std::to_string(i); b.air.push_back({packFrame(f), -29, 9, true}); } d->tick(now); shot("72-prg-chat", false); auto pic = [] { return std::string((char*)u8g2_GetBufferPtr(&g), 1024); }; std::string newest = pic();
  D(); CHECK(lora.chat.size() == 9 && lora.input.empty()); for (int i = 0; i < 4; i++) { C(); shot("73-prg-older", false); CHECK(pic() != newest); } C(); d->draw(*s, now); CHECK(pic() == newest); L(); CHECK(lora.page == LoraApp::HOME);
  C(); D(); CHECK(lora.page == LoraApp::PING); b.sentData.clear(); D(); now += 500; d->tick(now); d->tick(now += 600); CHECK(!b.sentData.empty()); C(); CHECK(lora.autoPing); C(); CHECK(!lora.autoPing); shot("74-prg-ping"); L();
  C(); D(); CHECK(lora.page == LoraApp::SNIFFER && lora.hopping); shot("75-prg-sniffer"); L(); C(); D(); CHECK(lora.page == LoraApp::SPECTRUM); for (int i = 0; i < 20; i++) d->tick(now += 12); C(); for (int i = 0; i < 20; i++) d->tick(now += 12); D(); CHECK(lora.page == LoraApp::SNIFFER && lora.hunting); L(); CHECK(lora.page == LoraApp::SPECTRUM); L(); C(); D(); CHECK(lora.page == LoraApp::WATCH); shot("86-prg-watch");
  now += 130000; d->tick(now); L(); CHECK(lora.page == LoraApp::WATCH); L(); CHECK(lora.page == LoraApp::HOME && !lora.watching); L(); CHECK(!d->current() && !b.radio);
  LittleFS.files["/n/00099.txt"] = "Line one\nLine two\nLine three"; while (d->menu.sel != 0) C(); D(); C(); D(); CHECK(notes.editing && notes.id == 99); std::string was = notes.text; for (int i = 0; i < 9; i++) { C(); D(); } CHECK(notes.text == was && !notes.dirty); L(); CHECK(!notes.editing && d->current() == &notes); L(); CHECK(!d->current());
  while (d->menu.sel != 8) C(); b.ni = NetInfo(); b.ni.ssid = "Home"; int installs = b.installs; D(); CHECK(d->inSettings); D(); D(); CHECK(upd.page == UpdateApp::WORK); b.ni.state = NET_FOUND; D(); CHECK(b.installs == installs + 1); L(); L(); b.ni = NetInfo(); CHECK(!d->current());
  b.kb.link = LINK_READY; d->tick(now);
}
static void updateTest() {
  int v[3]; CHECK(versionNumbers(DECK_VERSION, v));
  CHECK(isNewer("1.10", "1.9") && isNewer("2", "1.9.9") && isNewer("1.1.1", "1.1") && !isNewer("1.1", "1.1.0") && !isNewer("1.0", "1.1") && !isNewer("1.x", "1.0") && !isNewer("", "1") && !isNewer("1..2", "1") && !isNewer("99999", "1"));
  std::string sha(64, 'a'), base = "{\n \"board\": \"heltec-v3\", \"version\":\"1.2\", \"file\" : \"deck-menu-1.2.bin\", \"size\": 1000000, \"sha256\": \"" + sha + "\"\n}";
  UpdateInfo u; CHECK(!readUpdate(base, "heltec-v3", 3342336, u) && u.version == "1.2" && u.file == "deck-menu-1.2.bin" && u.size == 1000000 && u.sha256 == sha);
  CHECK(readUpdate(base, "other", 3342336, u) && readUpdate(base, "heltec-v3", 999999, u) && readUpdate("", "heltec-v3", 9, u) && readUpdate("<html>", "heltec-v3", 9, u));
  auto bad = [&](const char* a, const char* b) { std::string t = base; t.replace(t.find(a), strlen(a), b); return readUpdate(t, "heltec-v3", 3342336, u) != nullptr; };
  CHECK(bad("deck-menu", "../deck") && bad("deck-menu", "https://x/") && bad("deck-menu", "a b") && bad("aaaa", "aaa") && bad("aaaa", "AAAA") && bad("1000000", "-5") && bad("1000000", "99999999999") && bad("\"1.2\"", "1.2x") && bad("deck-menu-1.2.bin", ""));
  srand(3); for (int i = 0; i < 100000; i++) { std::string t = base; for (int j = rand() % 5; j >= 0; j--) t[rand() % t.size()] = rand(); if (rand() % 4 == 0) t.resize(rand() % t.size()); if (!readUpdate(t, "heltec-v3", 3342336, u) && (u.file.find('/') != std::string::npos || u.size > 3342336 || u.sha256.size() != 64)) { printf("bad update accepted\n"); exit(1); } }
}
static void updateAppTest() {
  b.nets = {net("Guest", -40, 1, "open", 1), net("", -41, 1, "WPA2", 2), net("Otthon-2.4G", -50, 6, "WPA2", 3), net("Otthon-2.4G", -60, 11, "WPA2", 4), net("Office", -70, 6, "Ent.", 5)};
  menuOpen('7'); shot("30-update"); press(KEY_ENTER); CHECK(upd.page == UpdateApp::PICK && b.wifiOn); b.fresh = true; d->tick(now); CHECK(upd.nets.size() == 3); shot("31-pick");
  press(KEY_END); press(KEY_ENTER); CHECK(upd.page == UpdateApp::PICK); shot("32-ent"); press(KEY_UP); press(KEY_ENTER); CHECK(upd.page == UpdateApp::PASSWORD && !b.wifiOn);
  type("Abc 12"); press(KEY_ENTER); CHECK(b.checks == 0); type("#x"); press(KEY_BACK); type("yz"); shot("33-password"); press(KEY_ENTER);
  CHECK(b.useName == "Otthon-2.4G" && b.usePass == "Abc 12#yz" && b.checks == 1 && upd.password.empty()); shot("34-connecting");
  b.ni.ssid = "Otthon-2.4G"; b.ni.state = NET_CHECK; shot("35-check"); b.ni.state = NET_SAME; shot("36-same"); press(KEY_ENTER); CHECK(upd.page == UpdateApp::HOME); shot("37-known");
  press(KEY_HOME); press(KEY_ENTER); CHECK(b.checks == 2 && upd.page == UpdateApp::WORK); b.ni.state = NET_FOUND; b.ni.version = "1.2"; shot("38-found");
  press(KEY_ENTER, 0, true); d->pointer(0, 0, 0, 1, now); d->pointer(0, 0, 0, 0, now); CHECK(b.installs == 0); press(KEY_ENTER); CHECK(b.installs == 1); b.ni.percent = 62; shot("39-install");
  press(KEY_ENTER); CHECK(b.installs == 1); b.ni.state = NET_DONE; d->tick(now); shot("40-done"); press(KEY_ESC); CHECK(upd.page == UpdateApp::WORK && b.restarts == 0); now += 2600; d->tick(now); CHECK(b.restarts == 1);
  d->toMenu(); b.ni.state = NET_IDLE; menuOpen('7'); press(KEY_ENTER); b.ni.state = NET_ERROR; b.ni.problem = "check the password"; shot("41-error"); press(KEY_ENTER);
  press(KEY_ENTER); int st = b.stops; d->toMenu(); CHECK(b.stops == st + 1);                                      // leaving stops the job
  menuOpen('7'); press(KEY_DOWN); press(KEY_ENTER); b.fresh = true; d->tick(now); press(KEY_HOME); press(KEY_ENTER); CHECK(b.useName == "Guest" && b.usePass.empty() && upd.page == UpdateApp::WORK); press(KEY_ESC);
  press(KEY_DOWN); press(KEY_DOWN); press(KEY_END); press(KEY_ENTER); CHECK(upd.page == UpdateApp::FORGET); shot("42-forget"); press(KEY_ESC); CHECK(!b.ni.ssid.empty()); press(KEY_ENTER); press(KEY_ENTER); CHECK(b.ni.ssid.empty());
  menuOpen('7'); press(KEY_DOWN); press(KEY_ENTER); CHECK(b.wifiOn); d->toMenu(); CHECK(!b.wifiOn);
}
static void vpnTest() {
  b.vpns = 0; b.kb.link = LINK_READY; b.ni = NetInfo(); menuOpen('8'); CHECK(d->current() == &vpn); shot("90-vpn-no-wifi"); press(KEY_ENTER); now += 1000; d->tick(now); CHECK(b.vpns == 0);
  b.ni.ssid = "Otthon-2.4G"; shot("91-vpn"); press(KEY_ENTER, 0, true); now += 1000; d->tick(now); CHECK(b.vpns == 0);
  press(KEY_ENTER); shot("92-vpn-restart"); press(KEY_ESC); CHECK(d->current() == &vpn && b.vpns == 0); now += 500; d->tick(now); d->tick(now); CHECK(b.vpns == 1);
  b.vpnBad = "crash: ts started"; menuOpen('8'); shot("93-vpn-crash"); b.vpnBad.clear(); press(KEY_ESC); CHECK(!d->current());
  VpnView v; auto pic = [&](const char* name) {
    drawVpn(big, v, now); CHECK(big.bad == 0); drawVpn(*s, v, now); char f[64]; snprintf(f, sizeof f, "out/%s.pgm", name); FILE* o = fopen(f, "wb"); fprintf(o, "P5 128 64 255\n"); uint8_t* p = u8g2_GetBufferPtr(&g);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) fputc(p[y / 8 * 128 + x] >> (y & 7) & 1 ? 255 : 0, o); fclose(o); };
  v.address = "Joining Wi-Fi"; v.state = "waiting"; v.freeK = 214; v.bigK = 168; v.lowK = 206; pic("94-vpn-joining");
  v.kb.link = LINK_PASSKEY; v.kb.passkey = 4711; pic("95-vpn-passkey"); v.kb.link = LINK_READY;
  for (int n : {21, 25, 29, 33, 37, 41}) { v.qrSize = n; v.qr.assign(n * n, false); for (int i = 0; i < n * n; i++) v.qr[i] = i * 7 % 3 == 0; v.state = "log in"; pic("96-vpn-login"); }
  v.showQr = false; pic("97-vpn-login-status"); v.qrSize = 0;
  v.online = true; v.state = "online"; v.address = "100.127.255.254"; v.direct = 12; v.relay = 3; v.freeK = 110; v.bigK = 32; v.lowK = 72; pic("98-vpn-online"); v.answer = "200 1234B 250ms"; v.input = "get 100.101.102.103:8000/long/path"; pic("99-vpn-get");
  v.answer = std::string(90, 'x'); v.address = std::string(60, 'y'); v.input = std::string(160, 'z'); pic("99b-vpn-long");
}
static void avrOpen(AvrApp::Job j) { menuOpen('0'); CHECK(avrApp.list.sel == 0); for (int i = 0; i < j; i++) press(KEY_DOWN); press(KEY_ENTER); }
static void avrRun() { CHECK(avrApp.page == AvrApp::WORK); for (int i = 0; i < 400 && avrApp.page == AvrApp::WORK; i++) { d->draw(*s, now); now += 20; d->tick(now); } }
static void avrTest() {
  FakeTiny& t = b.tiny; CHECK(!t.held && t.fuseWrites == 0); t = FakeTiny(); b.kb.link = LINK_READY; int ms;      // the random keys have used it already
  menuOpen('0'); CHECK(d->current() == &avrApp); shot("b0-avr"); press(KEY_END); press(KEY_ENTER); shot("b1-avr-wires"); press(KEY_DOWN); shot("b1b-avr-wires"); press(KEY_ESC); CHECK(avrApp.page == AvrApp::HOME);
  avrOpen(AvrApp::CHECK); shot("b2-avr-check"); avrRun(); CHECK(avrApp.isp.state == AvrIsp::OK && t.erases == 0 && !t.held); shot("b3-avr-found"); press(KEY_ENTER);
  avrOpen(AvrApp::BLINK); CHECK(avrApp.page == AvrApp::ASK && t.holds == t.frees); shot("b4-avr-ask"); d->pointer(0, 0, 0, 1, now); d->pointer(0, 0, 0, 0, now); CHECK(avrApp.page == AvrApp::ASK); press(KEY_ESC); CHECK(avrApp.page == AvrApp::HOME && t.erases == 0);
  // the whole way with the PRG button only
  auto btn = [&](Button::Event e) { d->button(e, now); }; btn(Button::DOUBLE); btn(Button::DOUBLE); shot("b5-avr-write"); avrRun(); CHECK(avrApp.isp.state == AvrIsp::OK && t.erases == 1 && t.writes == 1 && !t.held); shot("b6-avr-ok");
  MiniAvr m; m.run(t.flash, 10000); int c = m.changes; ms = m.firstMs; CHECK(!m.bad); CHECK(c >= 19 && c <= 20 && ms >= 490 && ms <= 510); for (int i = 30; i < 8192; i++) if (t.flash[i] != 0xFF) { CHECK(false); break; }
  btn(Button::LONG); CHECK(avrApp.page == AvrApp::HOME); btn(Button::LONG); CHECK(!d->current() && d->inSettings);
  // everything that can go wrong
  auto bad = [&](AvrIsp::State want, const char* pic) { avrOpen(AvrApp::BLINK); press(KEY_ENTER); avrRun(); CHECK(avrApp.page == AvrApp::RESULT && avrApp.isp.state == want && !t.held); shot(pic); };
  int e = t.erases; t.absent = true; bad(AvrIsp::NO_CHIP, "b7-avr-no-chip"); t.absent = false; t.sig[1] = 0x92; bad(AvrIsp::WRONG_CHIP, "b8-avr-wrong"); CHECK(t.erases == e); t.sig[1] = 0x93;
  t.stuckBit = 21; bad(AvrIsp::BAD_VERIFY, "b9-avr-verify"); CHECK(avrApp.isp.badAt == 21); t.stuckBit = -1; t.noErase = 1; bad(AvrIsp::BAD_ERASE, "ba-avr-erase"); t.noErase = 0;
  t.lazy = 3; bad(AvrIsp::OK, "bb-avr-third-try");                                                                       // the chip answers only after some pulses
  avrOpen(AvrApp::BLINK); press(KEY_ENTER); d->draw(*s, now); d->tick(now); CHECK(t.held); d->toMenu(); CHECK(!t.held);      // left in the middle
  AvrIsp p; static uint8_t full[8192]; for (int i = 0; i < 8192; i++) full[i] = random() >> 3; p.start(t, full, 8192); while (p.state == AvrIsp::BUSY) { int q = p.percent(); p.step(); CHECK(p.percent() >= q && p.percent() <= 100); }
  CHECK(p.state == AvrIsp::OK && !memcmp(full, t.flash, 8192)); p.start(t, full, 65); while (p.state == AvrIsp::BUSY) p.step(); CHECK(p.state == AvrIsp::OK && t.flash[64] == full[64] && t.flash[65] == 0xFF);
  p.start(t, full, 8193); CHECK(p.state == AvrIsp::TOO_BIG && !t.held); CHECK(t.fuseWrites == 0 && !t.held);
}
static void voltTest() {
  FakeTiny& t = b.tiny; t = FakeTiny(); b.kb.link = LINK_READY; auto btn = [&](Button::Event e) { d->button(e, now); };
  auto go = [&] { avrOpen(AvrApp::MEASURE); CHECK(avrApp.page == AvrApp::ASK && avrApp.job == AvrApp::MEASURE); press(KEY_ENTER); avrRun(); CHECK(!t.held && t.fuseWrites == 0); };
  b.saveNumber("avrcal", 0); b.saveNumber("avrosc", 0); t.vcc = 3.28; t.ref = 1.16;                            // the reference of this chip is 5 % off
  go(); CHECK(avrApp.page == AvrApp::VOLT && !avrApp.calibrated && t.erases == 1 && t.runs == 1); CHECK(!t.cpu.bad && t.cpu.slept > 0 && t.cpu.slept < 100 && t.cpu.writes == 4 && t.cpu.adcKhz == 125);
  CHECK(abs(avrApp.volts() - 3110) < 12); shot("c0-avr-volt-raw");
  press(KEY_ENTER); CHECK(avrApp.page == AvrApp::SET && avrApp.edit == 311); shot("c1-avr-set"); press(4, '3'); press(4, '2'); press(4, '8'); CHECK(avrApp.edit == 328); shot("c2-avr-set-typed"); press(KEY_ENTER);
  CHECK(avrApp.page == AvrApp::VOLT && avrApp.calibrated && abs(avrApp.volts() - 3280) <= 1); shot("c3-avr-volt-ok"); press(KEY_ESC);
  for (double v : {1.9, 2.4, 2.75, 3.0, 3.31, 5.0}) { t.vcc = v; go(); CHECK(avrApp.page == AvrApp::VOLT && avrApp.calibrated && abs(avrApp.volts() - v * 1000) < v * 6); }       // stays right at other voltages
  t.osc[0]++; go(); CHECK(!avrApp.calibrated); t.osc[0]--; go(); CHECK(avrApp.calibrated);                      // another chip
  // calibrate with PRG only: click = +1, double click = next number
  t.vcc = 3.28; b.saveNumber("avrosc", 0); go(); btn(Button::DOUBLE); CHECK(avrApp.edit == 311); btn(Button::DOUBLE); btn(Button::CLICK); btn(Button::DOUBLE); for (int i = 0; i < 7; i++) btn(Button::CLICK); CHECK(avrApp.edit == 328); btn(Button::DOUBLE); CHECK(avrApp.page == AvrApp::VOLT && avrApp.calibrated && abs(avrApp.volts() - 3280) <= 1);
  int keep = b.loadNumber("avrcal"); btn(Button::DOUBLE); btn(Button::CLICK); btn(Button::DOUBLE); btn(Button::DOUBLE); btn(Button::DOUBLE); CHECK(avrApp.page == AvrApp::SET && b.loadNumber("avrcal") == keep); shot("c4-avr-set-far"); btn(Button::LONG); CHECK(avrApp.page == AvrApp::VOLT); btn(Button::LONG);
  // never an old value as a new one: the EEPROM survives the erase and the program does not run
  t.keepEe = true; t.dead = true; for (int i = 0; i < 300; i++) { go(); CHECK(avrApp.page == AvrApp::RESULT); } shot("c5-avr-no-result"); t.dead = false; go(); CHECK(avrApp.page == AvrApp::VOLT); t.keepEe = false;
  t.ee[0] = 0; t.absent = true; go(); CHECK(avrApp.page == AvrApp::RESULT && avrApp.isp.state == AvrIsp::NO_CHIP); t.absent = false;
  t.low_ = 0xE2; go(); CHECK(avrApp.page == AvrApp::VOLT && t.cpu.adcKhz == 125); t.low_ = 0xE1; go(); CHECK(avrApp.page == AvrApp::VOLT && t.cpu.adcKhz > 100 && t.cpu.adcKhz < 200);   // other clocks (Digispark)
  t.low_ = 0x62; avrOpen(AvrApp::MEASURE); press(KEY_ENTER); for (int i = 0; i < 12; i++) { d->draw(*s, now); d->tick(now); } CHECK(avrApp.page == AvrApp::WORK); press(KEY_ESC); CHECK(!t.held && avrApp.page == AvrApp::HOME); d->toMenu();
}
static void tinyButtonTest() {
  FakeTiny& t = b.tiny; t = FakeTiny(); b.kb.link = LINK_READY; b.saveNumber("avrosc", 0); t.vcc = 3.35; t.ref = 1.07; MiniAvr& m = t.live;
  auto leg = [&] { return !!(m.io[0x18] & 16); }; auto driven = [&] { return !!(m.io[0x17] & 16); }; auto led = [&] { return driven() && leg(); }; auto power = [&] { return driven() && !leg(); };       // PNP: low = on
  auto bounce = [&](bool to) { int e = random() % 7 * 2; for (int i = 0; i < e; i++) { m.outside(3, i & 1 ? !to : to); t.pass((random() % 300) / 100.0); } m.outside(3, to); };
  auto push = [&](int ms) { bounce(false); t.pass(ms); }; auto let = [&](int ms) { bounce(true); t.pass(ms); };
  auto wait = [&](int ms) { for (int i = 0; i < ms; i += 20) { now += 20; t.pass(20); d->tick(now); d->draw(*s, now); } };
  auto glitches = [&](int ms, bool rest) { for (int i = 0; i < ms; i += 50) { m.outside(3, !rest); t.pass(1 + random() % 40); m.outside(3, rest); t.pass(9); } };           // noise, up to 40 ms long
  avrOpen(AvrApp::WATCH); CHECK(avrApp.page == AvrApp::LIVE); wait(100); CHECK(!avrApp.sum); shot("d0-avr-no-answer"); press(KEY_ENTER); CHECK(avrApp.page == AvrApp::LIVE); press(KEY_ESC);
  avrOpen(AvrApp::BUTTON); CHECK(avrApp.page == AvrApp::ASK); shot("d1-avr-ask"); press(KEY_ENTER); avrRun(); CHECK(avrApp.page == AvrApp::LIVE && t.erases == 1 && !t.held && t.fuseWrites == 0 && t.alive);
  wait(1500); CHECK(avrApp.sum && !avrApp.on && !avrApp.power && !avrApp.down && !avrApp.calibrated && m.adcKhz == 125 && !m.bad); shot("d2-avr-live");
  push(200); CHECK(led()); wait(800); CHECK(avrApp.on && avrApp.down); shot("d3-avr-live-on"); let(300); CHECK(led()); wait(800); CHECK(avrApp.on && !avrApp.down);
  press(KEY_ENTER); CHECK(avrApp.page == AvrApp::SET); press(4, '3'); press(4, '3'); press(4, '5'); press(KEY_ENTER); CHECK(avrApp.page == AvrApp::LIVE && avrApp.calibrated && abs(avrApp.volts() - 3350) <= 1); shot("d4-avr-live-ok");
  t.vcc = 2.9; wait(900); CHECK(avrApp.calibrated && abs(avrApp.volts() - 2900) < 20 && avrApp.on); t.vcc = 3.35;                                     // it is a new value, and the LED did not change
  press(KEY_ESC); CHECK(!t.linked && t.links == t.unlinks);
  // LED version: every press changes it, noise does not
  push(80); CHECK(!led()); let(400); push(80); CHECK(led()); let(400); glitches(3000, true); CHECK(led()); t.pass(400); push(500); CHECK(!led()); glitches(2000, false); let(500); CHECK(!led()); push(80); let(400); CHECK(led());
  push(4800); CHECK(!led()); t.pass(600); let(400); CHECK(!led()); push(4800); CHECK(led()); t.pass(400); CHECK(!led()); t.pass(20000); let(500); CHECK(!led());
  push(80); m.outside(3, true); t.pass(80); CHECK(led()); m.outside(3, false); t.pass(90); m.outside(3, true); t.pass(100); CHECK(led()); t.pass(400); push(100); CHECK(!led()); let(400); push(100); let(400); CHECK(led());        // the second press came too soon
  double was = m.awake; CHECK(m.asleep); t.pass(60000); CHECK(m.awake == was && m.asleep && led() && !m.bad);                                          // a minute asleep, the LED stays on
  // the deck disappears in the middle, or holds the wire low for ever: the button still works, and the next question too
  t.link(true); t.sckLow(true); t.pass(40); for (int i = 0; i < 9; i++) { t.sckLow(false); t.pass(.3); t.sckLow(true); t.pass(.3); } t.pass(1500); CHECK(t.miso() && m.asleep); push(100); let(100); CHECK(!led()); t.sckLow(false); t.pass(5); t.link(false); AvrValues v; CHECK(avrAsk(t, v) && !v.on && v.osc[0] == 0x5A && v.osc[1] == 0x61);
  int c0 = m.conv; t.pass(300); was = m.awake; m.outside(2, false); t.pass(.3); m.outside(2, true); t.pass(400); CHECK(m.asleep && m.awake - was < 3 && c0 >= 0 && avrAsk(t, v)); CHECK(m.low > 0x240);          // noise on leg 7 is no question
  for (int i = 0; i < 300; i++) { bool on = led(); if (random() & 1) { push(70 + random() % 100); let(random() % 90 + 350); on = !on; } CHECK(led() == on); t.pass((random() % 1000) / 37.0); CHECK(avrAsk(t, v) && v.on == on && !m.bad); }
  // the wire breaks: no old number on the screen
  avrOpen(AvrApp::WATCH); wait(900); CHECK(avrApp.sum); t.cut = true; wait(900); CHECK(!avrApp.sum); t.cut = false; wait(900); CHECK(avrApp.sum && avrApp.calibrated); d->toMenu();
  // power version, for a transistor in the plus wire: leg 3 low = on
  avrOpen(AvrApp::POWER); shot("d5-avr-ask-power"); press(KEY_ENTER); avrRun(); wait(1500); CHECK(avrApp.sum && avrApp.power && !avrApp.on && driven() && leg() && !power()); shot("d6-avr-power-off"); push(100); let(100); wait(800); CHECK(power() && avrApp.on); shot("d7-avr-power-on"); d->toMenu();
  push(800); let(400); CHECK(power()); glitches(5000, true); CHECK(power()); t.pass(400); for (int i = 0; i < 20; i++) { push(70 + random() % 700); let(70 + random() % 400); CHECK(power()); }      // short presses and noise never cut the power
  t.pass(400); push(950); CHECK(power()); t.pass(150); CHECK(!power()); t.pass(10000); CHECK(!power()); let(500); CHECK(!power());                       // 1 second: off, and it stays off
  glitches(3000, true); CHECK(!power()); t.pass(400); push(100); CHECK(power()); t.pass(4700); CHECK(power()); t.pass(400); CHECK(!power()); let(500); CHECK(!power()); // switched on and held on: off after 5 seconds
  push(100); let(400); CHECK(power()); m.outside(3, false); for (int i = 0; i < 12; i++) { t.pass(90); m.outside(3, true); t.pass(5); m.outside(3, false); } CHECK(!power()); let(500);                 // a bad contact during the long press does not matter
  // every start: never a short "on" at leg 3, off, and a held button does nothing until it is released
  for (int i = 0; i < 40; i++) { bool heldDown = i & 1; t.t0 = 0; t.live = MiniAvr(); if (heldDown) m.outside(3, false); for (int k = 0; k < 400; k++) { t.pass(k < 200 ? .01 : 5); CHECK(!power()); } if (heldDown) { t.pass(6000); CHECK(!power()); } let(400); CHECK(!power() && m.asleep); push(100); let(400); CHECK(power() && m.asleep && !m.bad); }
  for (uint8_t f : {0xE2, 0xE1}) for (AvrApp::Job j : {AvrApp::BUTTON, AvrApp::POWER}) { t.low_ = f; avrOpen(j); press(KEY_ENTER); avrRun(); wait(1500); auto on = [&] { return j == AvrApp::POWER ? power() : led(); }; CHECK(avrApp.sum && avrApp.calibrated && abs(avrApp.volts() - 3350) < 20 && !m.bad && !on()); push(100); CHECK(on()); let(400); CHECK(on()); push(5300); let(400); CHECK(!on() && !m.bad); d->toMenu(); }     // faster clocks
}
static void sdrTest() {
  b.kb.link = LINK_READY; b.ni = NetInfo(); b.sd = SdrInfo(); menuOpen('9'); CHECK(d->current() == &sdrApp); shot("a0-sdr-old-layout"); press(KEY_ENTER); CHECK(sdrApp.page == SdrApp::HOME); press(KEY_ESC); CHECK(!d->current());
  b.sd.place = true; menuOpen('9'); press(KEY_ENTER); shot("a1-sdr-empty"); CHECK(sdrApp.page == SdrApp::HOME && b.sdrStarts == 0);
  press(KEY_DOWN); press(KEY_ENTER); CHECK(b.sdrChecks == 0); shot("a2-sdr-no-wifi"); b.ni.ssid = "Otthon-2.4G"; press(KEY_ENTER); CHECK(b.sdrChecks == 1); b.ni.state = NET_FOUND; b.ni.version = "1.0"; shot("a3-sdr-found");
  int in = b.installs, re = b.restarts; d->pointer(0, 0, 0, 1, now); d->pointer(0, 0, 0, 0, now); CHECK(b.sdrInstalls == 0); press(KEY_ENTER); CHECK(b.sdrInstalls == 1 && b.installs == in); b.ni.percent = 40; shot("a4-sdr-install");
  b.ni.state = NET_DONE; now += 9000; d->tick(now); d->tick(now); CHECK(b.restarts == re); shot("a5-sdr-done"); b.sd.version = "1.0"; press(KEY_ENTER); CHECK(sdrApp.page == SdrApp::HOME); shot("a6-sdr");
  press(KEY_HOME); press(KEY_ENTER, 0, true); CHECK(sdrApp.page == SdrApp::HOME); press(KEY_ENTER); shot("a7-sdr-start"); CHECK(b.sdrStarts == 0); b.sdrBad = "The SDR is damaged"; now += 1600; d->tick(now); d->tick(now); CHECK(b.sdrStarts == 1 && sdrApp.page == SdrApp::HOME); shot("a8-sdr-damaged");
  press(KEY_ESC); CHECK(!d->current()); b.ni = NetInfo();
}
static void chatTest() {
  // the text format
  CHECK(jsonQuote("a\"b\\c\nd") == "\"a\\\"b\\\\c\\u000ad\""); std::string t;
  CHECK(jsonFind("{\"text\": \"a\\n\\\"b\\\" \\u00e1\\ud83d\\ude00\"}", "text", t) && t == "a\n\"b\" \xC3\xA1\xF0\x9F\x98\x80");
  CHECK(jsonFind("{\"x\":\"text\",\"y\":{\"text\":\"no\"},\"z\":[1,\"text\"],\"text\" : \"yes\"}", "text", t) && t == "yes");
  CHECK(!jsonFind("{\"text\":5}", "text", t) && !jsonFind("", "text", t) && !jsonFind("{\"text\"", "text", t) && !jsonFind("<html>\"text\":\"a\"", "text", t));
  t.clear(); CHECK(!jsonFind("{\"text\":\"half", "text", t) && t == "half");
  std::string round = "q\"\\\x01 \xC5\x91 }{"; CHECK(jsonFind("{\"text\":" + jsonQuote(round) + "}", "text", t) && t == round);
  CHECK(relayAddress("http://10.0.0.5:8080/") == "10.0.0.5:8080" && relayAddress("relay-1.x") == "relay-1.x" && relayAddress("a b").empty() && relayAddress("a\r\nX: y").empty() && relayAddress("").empty() && relayAddress("https://a").empty());
  CHECK(goodId("aB-9_.") && !goodId("a/b") && !goodId("") && !goodId("a\r\n"));
  { HttpAnswer h; std::string w = "HTTP/1.1 202 Accepted\r\nCONTENT-length: 5\r\n\r\n12345"; for (size_t i = 0; i < w.size(); i++) CHECK(h.feed(&w[i], 1) == (i + 1 == w.size())); CHECK(h.status == 202 && h.body == "12345"); }
  { HttpAnswer h; std::string w(20000, 'x'); CHECK(h.feed(w.data(), w.size()) && h.status == 0 && h.raw.size() == HttpAnswer::MAX); }
  { srand(5); for (int k = 0; k < 20000; k++) { std::string w; for (int i = rand() % 60; i--;) w += "{}[]\"\\:u,tex d8c0\n"[rand() % 19]; jsonFind(w, "text", t); } }
  // a pretend relay
  struct Step { std::string bad; int status; std::string body; }; std::vector<Step> plan; std::vector<std::string> heads; std::string sent; uint32_t clock = 0xFFFFF000;      // the clock starts again from 0 during the test
  auto run = [&](std::vector<Step> p) { plan = p; heads.clear(); size_t i = 0;
    return askRelay("hi \"x\"", "tok", t, [&](const std::string& h, const std::string& d, HttpAnswer& a) { heads.push_back(h); if (!d.empty()) sent = d; Step s = i < plan.size() ? plan[i++] : plan.back(); a.status = s.status; a.body = s.body; clock += 100; return s.bad; },
      [&] { return clock; }, [&](uint32_t ms) { clock += ms; }); };
  Step ok{"", 202, "{\"id\":\"q7\"}"}, wait{"", 202, "{}"};
  CHECK(run({ok, wait, {"no connection", 0, ""}, {"", 502, ""}, {"", 200, "{\"text\":\"Hello\"}"}}) && t == "Hello" && heads.size() == 5 && sent == "{\"text\":\"hi \\\"x\\\"\"}");
  CHECK(heads[0] == "POST /ask HTTP/1.0\r\nX-Deck-Token: tok\r\n" && heads[4] == "GET /answer/q7 HTTP/1.0\r\nX-Deck-Token: tok\r\n");
  CHECK(!run({{"", 401, ""}}) && t.find("token") != std::string::npos && heads.size() == 1); CHECK(!run({{"", 429, ""}}) && t.find("limit") != std::string::npos);
  CHECK(!run({{"no route", 0, ""}}) && t == "Relay: no route."); CHECK(!run({ok, {"", 404, ""}}) && t.find("lost") != std::string::npos); CHECK(!run({{"", 202, "{\"id\":\"../x\"}"}}) && heads.size() == 1);
  CHECK(!run({ok, wait}) && t == "No answer, try again." && heads.size() > 18 && heads.size() < 22);
  // the picture
  Chat c; std::string in; bool relay = false; auto pic = [&](const char* name) {
    { Chat other = c; other.draw(big, "", in, relay, now); CHECK(big.bad == 0); } c.draw(*::s, "", in, relay, now); char f[64]; snprintf(f, sizeof f, "out/%s.pgm", name); FILE* o = fopen(f, "wb"); fprintf(o, "P5 128 64 255\n"); uint8_t* p = u8g2_GetBufferPtr(&g);
    for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) fputc(p[y / 8 * 128 + x] >> (y & 7) & 1 ? 255 : 0, o); fclose(o); };
  pic("9a-chat-no-relay"); relay = true; pic("9b-chat-empty"); in = "/token abcdef"; pic("9c-chat-token"); in.clear();
  c.thinking = true; c.since = now - 7000; c.add(Chat::ME, "What is the capital of Hungary?"); pic("9d-chat-thinking"); c.thinking = false;
  c.add(Chat::AI, "The capital of Hungary is Budapest.\n\nIt has about 1.7 million people. The Danube divides it into Buda and Pest. \xC3\x81rv\xC3\xADz!\n"); c.draw(*::s, "", in, relay, now); int first = c.top; pic("9e-chat-answer"); CHECK(first == 2);
  c.key(KEY_END); pic("9f-chat-answer-end"); CHECK(c.top > first); int end = c.top; c.key(KEY_DOWN); pic("9f-chat-answer-end"); CHECK(c.top == end); c.key(KEY_HOME); pic("9g-chat-top"); CHECK(c.top == 0); CHECK(!c.key(4));
  c.add(Chat::NOTE, relayProblem(429)); in = std::string(500, 'w'); pic("9h-chat-limit");
  for (int i = 0; i < 40; i++) c.add(Chat::AI, std::string(i * 131, 'y')); size_t sum = 0; for (auto& m : c.msgs) sum += m.text.size(); CHECK(c.msgs.size() <= 12 && sum <= 6000); pic("9i-chat-full"); c.add(Chat::AI, ""); CHECK(c.msgs.back().text == "(empty)");
}
static void lockOpen() { d->toMenu(); press(0x1E, '9'); press(0x1E, '4'); CHECK(d->current() == &lockApp && lockApp.page == LockApp::HOME); }
static void lockTest() {
  b.kb.link = LINK_READY; b.lk = LockInfo(); b.ni = NetInfo(); auto work = [&] { for (int i = 0; i < 4; i++) { now += 100; d->tick(now); } }; int re = b.restarts;
  menuOpen('f'); CHECK(d->current() == &filesApp); lockOpen(); shot("f0-lock-off"); press(KEY_ENTER); CHECK(lockApp.page == LockApp::NEW); press(KEY_ENTER); CHECK(lockApp.page == LockApp::NEW); type("ab"); shot("f1-lock-short"); type("c defgh ijkl mnop qrst uvwx"); shot("f2-lock-long"); press(KEY_ENTER); CHECK(lockApp.page == LockApp::AGAIN && lockApp.in.empty()); shot("f3-lock-again"); type("x\n"); CHECK(lockApp.page == LockApp::NEW && !b.lk.on); shot("f4-lock-differ");
  type("milk\nmilk"); press(KEY_ENTER, 0, true); CHECK(lockApp.page == LockApp::AGAIN); press(KEY_ENTER); CHECK(lockApp.page == LockApp::WORK && lockApp.in.empty()); shot("f5-lock-work"); press(KEY_ESC); CHECK(lockApp.page == LockApp::WORK); work(); CHECK(b.lk.on && b.lockPass == "milk" && lockApp.page == LockApp::RESTART && b.restarts == re); shot("f6-lock-done"); now += 1600; d->tick(now); CHECK(b.restarts == re + 1);
  // after the restart: only Files asks
  b.lk.open = false; for (char c : {'1', '2', '5', '7', '8', '9'}) { menuOpen(c); CHECK(d->current() && d->current() != &lockApp); } menuOpen('f'); CHECK(d->current() == &lockApp && lockApp.page == LockApp::ASK); shot("f7-lock-ask"); type("mil"); shot("f8-lock-typing"); press(KEY_ENTER); work(); CHECK(d->current() == &lockApp && lockApp.page == LockApp::ASK && lockApp.in.empty() && !b.lk.open); shot("f9-lock-wrong");
  b.lk.wait = 30; shot("fa-lock-wait"); type("milk\n"); CHECK(lockApp.page == LockApp::ASK && !b.lk.open); b.lk.wait = 1800; shot("fb-lock-wait-min"); b.lk.wait = 0; press(KEY_ESC); CHECK(!d->current() && lockApp.in.empty()); menuOpen('f'); CHECK(lockApp.in.empty()); type("milk\n"); work(); CHECK(d->current() == &filesApp && b.lk.open); press(KEY_ESC); CHECK(!d->current()); menuOpen('f'); CHECK(d->current() == &filesApp);
  // change: the old one first, also while open
  lockOpen(); shot("fc-lock-on"); press(KEY_ENTER); CHECK(lockApp.page == LockApp::ASK); shot("fd-lock-old"); type("no\n"); work(); CHECK(lockApp.page == LockApp::ASK); type("milk\n"); work(); CHECK(lockApp.page == LockApp::NEW); type("tea\ntea\n"); work(); CHECK(b.lockPass == "tea" && lockApp.page == LockApp::RESTART); now += 1600; d->tick(now);
  b.lockBad = true; lockOpen(); press(KEY_ENTER); type("tea\n"); CHECK(lockApp.page == LockApp::ASK && lockApp.in.empty()); b.lockBad = false;
  lockOpen(); press(KEY_DOWN); press(KEY_ENTER); CHECK(!b.lk.open && lockApp.page == LockApp::MESSAGE); shot("fe-locked"); press(KEY_ENTER); press(KEY_END); press(KEY_ENTER); CHECK(lockApp.page == LockApp::FORGET && !b.forgets); shot("ff-forget"); press(KEY_ESC); CHECK(!b.forgets); press(KEY_ENTER); d->button(Button::LONG, now); CHECK(!b.forgets); press(KEY_ENTER); press(KEY_ENTER); CHECK(b.forgets == 1 && !b.lk.on && lockApp.page == LockApp::RESTART); now += 1600; d->tick(now); CHECK(b.restarts == re + 3); menuOpen('f'); CHECK(d->current() == &filesApp);
  b.lk.on = true; b.kb.link = LINK_SEARCH; menuOpen('f'); shot("fg-lock-no-keyboard"); d->button(Button::LONG, now); CHECK(!d->current()); b.kb.link = LINK_READY; b.lk = LockInfo(); d->toMenu();
}
static void filesTest() {
  LittleFS.mountable = true; storageBegin(); for (auto& x : b.notes()) b.deleteNote(x.id); b.kb.link = LINK_READY; b.ni = NetInfo(); int id = 0; CHECK(b.saveNote(id, "Shopping: milk?\nbread"));
  auto done = [&](const char* bad = nullptr) { b.filesWork(bad); d->tick(now); }; auto find = [&](const char* n) { press(KEY_HOME); for (size_t i = 0; i < filesApp.files.items.size(); i++) if (filesApp.files.items[i].name == n) { for (size_t j = 0; j <= i; j++) press(KEY_DOWN); return true; } return false; };
  b.disk = {{"/Zebra.txt", "z"}, {"/\xC3\xA1rak.txt", "\xEF\xBB\xBF" "T\xC3\xB6rt\xC3\xA9nelem\r\n\tk\xC3\xA9t sor\r\nv\xC3\xA9ge"}, {"/big.bin", std::string(16001, 'x')}, {"/pic.png", std::string(900, '\0')}, {"/docs/", ""}, {"/docs/inner/", ""}, {"/docs/inner/deep.txt", "deep"}, {"/docs/long.txt", ""}, {"/Books/", ""}, {"/empty.txt", ""}};
  for (int i = 1; i < 200; i++) b.disk["/docs/long.txt"] += "Line " + std::to_string(i) + " of a long text\n";
  menuOpen('f'); CHECK(d->current() == &filesApp && !b.fileJobs); shot("e00-files"); press(KEY_ENTER); CHECK(filesApp.page == FilesApp::MESSAGE && !b.fileJobs); shot("e00b-no-wifi"); press(KEY_ENTER); b.ni.ssid = "Home";
  // set up
  press(KEY_ENTER); CHECK(filesApp.page == FilesApp::SETUP && filesApp.in[0] == "https://"); press(KEY_ENTER); CHECK(filesApp.field == 0); shot("e01-setup-bad"); type("box.example.com/deck\n"); CHECK(filesApp.field == 1); type("u\n"); shot("e01b-password-https"); press(KEY_ESC); CHECK(b.fi.url.empty()); press(KEY_ENTER); for (int i = 0; i < 8; i++) press(KEY_BACK);
  type("http://192.168.1.20:8080/dav/notes"); shot("e02-setup"); press(KEY_ENTER); CHECK(filesApp.field == 1); type("deck\n"); CHECK(filesApp.field == 2 && b.fi.url.empty()); type("se cret"); shot("e03-password"); press(KEY_ENTER);
  CHECK(filesApp.page == FilesApp::HOME && b.fi.url == "http://192.168.1.20:8080/dav/notes" && b.fi.user == "deck" && b.fpass == "se cret" && filesApp.in[2].empty()); b.fi.freeK = 91; b.fi.lowK = 58; shot("e04-files-ready");
  press(KEY_DOWN); press(KEY_ENTER); CHECK(filesApp.page == FilesApp::SETUP && filesApp.in[2].empty() && filesApp.in[1] == "deck"); type("x"); press(KEY_ESC); CHECK(filesApp.page == FilesApp::HOME && b.fi.url.back() == 's'); press(KEY_HOME);
  // look around
  press(KEY_ENTER); CHECK(filesApp.page == FilesApp::WAIT && b.online); shot("e05-join"); done("wrong user or password"); CHECK(filesApp.page == FilesApp::MESSAGE && !b.online); shot("e06-error"); press(KEY_ENTER); CHECK(filesApp.page == FilesApp::HOME);
  press(KEY_ENTER); done(); CHECK(filesApp.page == FilesApp::FOLDER && filesApp.files.items.size() == 7); shot("e07-root"); { const char* want[] = {"Books", "docs", "\xC3\xA1rak.txt", "big.bin", "empty.txt", "pic.png", "Zebra.txt"}; for (int i = 0; i < 7; i++) CHECK(filesApp.files.items[i].name == want[i]); }
  CHECK(find("docs")); press(KEY_ENTER); CHECK(b.fj.path == "/docs/"); press(KEY_ESC); CHECK(filesApp.page == FilesApp::FOLDER && filesApp.dir == "/" && filesApp.files.items.size() == 7); press(KEY_ENTER); done("no answer"); press(KEY_ENTER); CHECK(filesApp.page == FilesApp::FOLDER && filesApp.dir == "/");
  press(KEY_ENTER); done(); CHECK(filesApp.dir == "/docs/" && filesApp.list.sel == 0); shot("e08-docs"); CHECK(find("inner")); press(KEY_RIGHT); done(); CHECK(filesApp.dir == "/docs/inner/"); press(KEY_ESC); done(); CHECK(filesApp.dir == "/docs/" && filesApp.list.sel == 1);
  // read
  CHECK(find("long.txt")); press(KEY_ENTER); done(); CHECK(filesApp.page == FilesApp::VIEW); shot("e09-view", false); press(KEY_DOWN); CHECK(filesApp.top == 1); press(KEY_SPACE); CHECK(filesApp.top == 5); press(KEY_END); int last = filesApp.top; press(KEY_DOWN); CHECK(filesApp.top == last && last > 190); shot("e10-view-end", false); d->button(Button::CLICK, now); CHECK(filesApp.top == 0); d->button(Button::CLICK, now); CHECK(filesApp.top == 4);
  press(KEY_ENTER); CHECK(filesApp.page == FilesApp::KEEP); press(KEY_ENTER); CHECK(filesApp.page == FilesApp::MESSAGE && b.notes().size() == 1); shot("e11-too-long"); press(KEY_ENTER); press(KEY_ESC); CHECK(filesApp.page == FilesApp::FOLDER && filesApp.text.empty()); press(KEY_ESC); done(); CHECK(filesApp.dir == "/" && filesApp.list.sel == 2);
  CHECK(find("\xC3\xA1rak.txt")); press(KEY_ENTER); done(); CHECK(filesApp.text == "Tortenelem\n  ket sor\nvege"); shot("e12-accents"); press(KEY_ENTER); shot("e13-keep"); press(KEY_ENTER); CHECK(b.notes().size() == 2); shot("e14-kept"); { std::string t; b.loadNote(b.notes()[0].id, t); std::string u; b.loadNote(b.notes()[1].id, u); CHECK(t == filesApp.text || u == filesApp.text); } press(KEY_ENTER); press(KEY_ESC); CHECK(b.disk["/\xC3\xA1rak.txt"].size() > 30);
  int jobs = b.fileJobs; CHECK(find("big.bin")); press(KEY_ENTER); CHECK(filesApp.page == FilesApp::MESSAGE && b.fileJobs == jobs); shot("e15-too-big"); press(KEY_ENTER); CHECK(find("pic.png")); press(KEY_ENTER); done(); CHECK(filesApp.page == FilesApp::MESSAGE); shot("e16-not-text"); press(KEY_ENTER); CHECK(find("empty.txt")); press(KEY_ENTER); done(); CHECK(filesApp.page == FilesApp::VIEW); shot("e17-empty"); press(KEY_ESC);
  // send
  press(KEY_HOME); press(KEY_ENTER); CHECK(filesApp.page == FilesApp::PICK); shot("e18-pick"); { int at = -1; for (size_t i = 0; i < filesApp.notes.size(); i++) if (filesApp.notes[i].id == id) at = i; for (int i = 0; i < at; i++) press(KEY_DOWN); } press(KEY_ENTER); CHECK(filesApp.page == FilesApp::NAME && filesApp.file == "Shopping_ milk_.txt"); shot("e19-name");
  for (int i = 0; i < 40; i++) press(KEY_BACK); press(KEY_ENTER); CHECK(filesApp.page == FilesApp::NAME); type("../Zebra.txt"); CHECK(filesApp.file == "..Zebra.txt"); press(KEY_ENTER); CHECK(filesApp.page == FilesApp::NAME); for (int i = 0; i < 40; i++) press(KEY_BACK); type("Zebra.txt"); press(KEY_ENTER); CHECK(filesApp.page == FilesApp::WAIT && !b.fj.force); shot("e20-sending"); done(); CHECK(filesApp.page == FilesApp::REPLACE && b.disk["/Zebra.txt"] == "z"); shot("e21-replace");
  press(KEY_ESC); CHECK(filesApp.page == FilesApp::NAME); press(KEY_BACK); type("t2"); press(KEY_ENTER); done(); CHECK(b.disk["/Zebra.txt"] == "z" && b.disk["/Zebra.txt2"].empty() == false); done(); CHECK(filesApp.page == FilesApp::MESSAGE); shot("e22-sent"); press(KEY_ENTER); CHECK(filesApp.files.items[filesApp.list.sel - 1].name == "Zebra.txt2");
  press(KEY_HOME); press(KEY_ENTER); press(KEY_ENTER); for (int i = 0; i < 40; i++) press(KEY_BACK); type("Zebra.txt\n"); done(); press(KEY_ENTER); CHECK(b.fj.force); done(); done(); CHECK(b.disk["/Zebra.txt"] != "z"); press(KEY_ENTER);
  press(KEY_ESC); CHECK(filesApp.page == FilesApp::HOME && !b.online); press(KEY_ENTER); done(); d->toMenu(); CHECK(!b.online && filesApp.files.items.empty());
  // only the PRG button
  b.kb.link = LINK_SEARCH; menuOpen('f'); d->button(Button::DOUBLE, now); done(); CHECK(filesApp.page == FilesApp::FOLDER); d->button(Button::CLICK, now); d->button(Button::CLICK, now); d->button(Button::DOUBLE, now); done(); CHECK(filesApp.dir == "/docs/"); d->button(Button::LONG, now); done(); CHECK(filesApp.dir == "/"); d->button(Button::LONG, now); CHECK(filesApp.page == FilesApp::HOME); d->toMenu(); b.kb.link = LINK_READY;
  for (auto& x : b.notes()) b.deleteNote(x.id);
}

int main() {
  u8g2_Setup_ssd1306_i2c_128x64_noname_f(&g, U8G2_R0, u8x8_byte_empty, u8x8_dummy_cb);
  OledScreen os(&g); s = &os; Deck deck(b); d = &deck;
  storageTest(); wrapTest(); updateTest(); buttonTest(); loraCoreTest();
  for (App* a : {(App*)&notes, (App*)&wifi, (App*)&bt, (App*)&lora, (App*)&snake, (App*)&vpn, (App*)&sdrApp, (App*)&filesApp}) d->add(a); for (App* a : {(App*)&upd, (App*)&kbApp, (App*)&avrApp, (App*)&lockApp}) d->add(a, true); d->guard(&lockApp);
  // first start, pairing
  d->start(now, &kbApp); shot("01-first-start");
  b.kb.link = LINK_PASSKEY; b.kb.passkey = 4711; d->tick(now); shot("02-passkey");
  b.kb.link = LINK_READY; b.kb.name = "Mini Keyboard"; b.kb.battery = 85; d->tick(now); CHECK(!d->current()); shot("03-menu");
  // menu keys
  press(KEY_UP); CHECK(d->menu.sel == 8); shot("03b-menu-end"); press(KEY_ENTER); CHECK(d->inSettings && !d->current()); shot("03c-settings"); press(KEY_ESC); CHECK(!d->inSettings && d->menu.sel == 8); d->button(Button::DOUBLE, now); d->button(Button::CLICK, now); d->button(Button::DOUBLE, now); CHECK(d->current() == &kbApp); d->button(Button::LONG, now); CHECK(!d->current() && d->inSettings); d->button(Button::LONG, now); CHECK(!d->inSettings); press(KEY_DOWN); CHECK(d->menu.sel == 0);
  press(KEY_ENTER); CHECK(d->current() == &notes); shot("04-no-notes"); press(KEY_ESC); CHECK(!d->current());
  d->button(Button::CLICK, now); CHECK(d->menu.sel == 1); d->button(Button::DOUBLE, now); CHECK(d->current() == &wifi && b.wifiOn); d->button(Button::LONG, now); CHECK(!d->current() && !b.wifiOn); d->button(Button::LONG, now); CHECK(!d->current() && d->menu.sel == 1);
  d->pointer(0, 50, 0, 0, now); CHECK(d->menu.sel == 2); d->pointer(0, 0, 0, 1, now); CHECK(d->current() == &bt && b.btOn);
  d->pointer(0, 0, 0, 1, now); d->pointer(0, 0, 0, 0, now); d->pointer(0, 0, 0, 2, now); CHECK(!d->current() && !b.btOn); d->released();
  // notes
  menuOpen('1'); press(0x11, 'n'); press(0x11, 'n', true); CHECK(notes.editing && notes.text.empty());
  type("Shopping list for the weekend:\nmilk, eggs"); CHECK(notes.dirty); shot("05-editor");
  now += 3100; d->tick(now); CHECK(!notes.dirty && notes.id == 1 && LittleFS.files["/n/00001.txt"] == notes.text);
  press(KEY_UP); type("X"); press(KEY_BACK); press(KEY_HOME); press(KEY_DEL); press(KEY_ESC);
  CHECK(!notes.editing && notes.notes.size() == 1 && notes.list.sel == 1);
  CHECK(LittleFS.files["/n/00001.txt"].size() == 40);
  std::string before = LittleFS.files["/n/00001.txt"];
  press(KEY_ENTER); press(KEY_ENTER, 0, true); press(KEY_ENTER, 0, true); press(KEY_ESC); CHECK(LittleFS.files["/n/00001.txt"] == before);
  press(KEY_ENTER); type("!"); d->toMenu(); CHECK(LittleFS.files["/n/00001.txt"] == before + "!");         // PRG saves too
  press(KEY_ENTER); press(0x11, 'N'); type("Ideas"); press(0x16, 's', false, true); CHECK(!notes.dirty); press(KEY_ESC); shot("06-notes");
  press(0x11, 'n'); type("lost?"); LittleFS.space = 2; press(KEY_ESC); CHECK(notes.message == "NOT SAVED"); LittleFS.space = 1 << 20; shot("07-not-saved");
  press(KEY_HOME); press(KEY_DOWN); press(7, 'd'); shot("08-delete"); press(7, 'd', true); CHECK(notes.confirm); press(KEY_ESC); CHECK(notes.notes.size() == 2);
  press(KEY_HOME); press(KEY_DOWN); press(KEY_DEL); press(KEY_ENTER); CHECK(notes.notes.size() == 1);
  press(0x11, 'n'); for (int i = 0; i < 4100; i++) press(4, 'a'); CHECK(notes.text.size() == 4000); shot("09-full"); press(KEY_ESC); CHECK(notes.notes.size() == 2);
  press(KEY_ENTER); for (int i = 0; i < 4000; i++) press(KEY_BACK, 0, i > 0); press(KEY_ESC); CHECK(notes.notes.size() == 1);
  for (int i = 0; i < 60; i++) { press(0x11, 'n'); if (notes.editing) { type("note"); press(KEY_ESC); } } CHECK(notes.notes.size() == 50); shot("10-many");
  serialOut.clear(); press(0x13, 'p'); CHECK(serialOut.find("50 notes") != std::string::npos);
  // Wi-Fi
  menuOpen('2'); shot("11-wifi-search");
  b.nets = {net("Cafe Guest", -71, 11, "open", 3), net("Otthon-2.4G", -48, 6, "WPA2", 1), net("", -80, 1, "WPA2", 4), net("\xC3\x81rv\xC3\xADzt\xC5\xB1r\xC5\x91_h\xC3\xA1l\xC3\xB3zat", -60, 13, "WPA3", 2),
            net("a very very long network name 32", -85, 1, "Ent.", 5), net("Printer", -88, 6, "WPA", 6), net("Upstairs", -90, 9, "WEP", 7)};
  b.fresh = true; d->tick(now); CHECK(wifi.nets.size() == 7 && wifi.nets[0].name == "Otthon-2.4G"); shot("12-wifi");
  press(KEY_DOWN); b.nets[3].rssi = -30; b.fresh = true; d->tick(now); CHECK(wifi.list.sel == 0 && wifi.nets[0].id[5] == 2);   // selection follows
  press(KEY_ENTER); shot("13-wifi-detail"); b.nets.clear(); b.fresh = true; d->tick(now); CHECK(wifi.gone); shot("14-wifi-gone");
  press(KEY_ESC); CHECK(d->current() == &wifi); shot("15-wifi-none"); press(KEY_ENTER); CHECK(!wifi.detail); press(KEY_ESC); CHECK(!d->current() && !b.wifiOn);
  // Bluetooth
  BtDevice x; x.address = "aa:bb:cc:dd:ee:01"; x.rssi = -70; x.seen = now; b.devs = {x}; x.address = "aa:bb:cc:dd:ee:02"; x.name = "Watch 5"; x.kind = "watch"; x.rssi = -50; x.seen = now + 9000; b.devs.push_back(x);
  x.address = "aa:bb:cc:dd:ee:03"; x.name = ""; x.kind = "Apple"; x.rssi = -62; b.devs.push_back(x);
  menuOpen('3'); d->tick(now); CHECK(bt.devices.size() == 3 && bt.devices[0].name == "Watch 5"); shot("16-bt"); press(KEY_ENTER); shot("17-bt-detail");
  b.devs.clear(); now += 1100; d->tick(now); press(KEY_ESC); shot("18-bt-empty"); press(KEY_ESC); CHECK(!b.btOn);
  // Snake: play many games with random keys, on both screen sizes
  menuOpen('5'); shot("19-snake"); press(KEY_ENTER); CHECK(snake.state == SnakeApp::RUN); d->draw(*s, now);
  int most = 0, games = 0;
  for (int i = 0; i < 300000; i++) {
    if (snake.state == SnakeApp::OVER) { games++; most = std::max(most, snake.score); if (games == 3) shot("21-snake-over"); d->draw(games & 1 ? (Screen&)big : (Screen&)*s, now); press(KEY_ENTER); }
    auto h = snake.body[0]; auto f = snake.food; SnakeApp::Cell dirs[] = {{0,-1},{0,1},{-1,0},{1,0}}; uint8_t codes[] = {KEY_UP, KEY_DOWN, KEY_LEFT, KEY_RIGHT}; int bestDir = -1, bestDist = 9999;
    for (int j = 0; j < 4; j++) { SnakeApp::Cell c{h.x + dirs[j].x, h.y + dirs[j].y}; bool hit = c.x < 0 || c.y < 0 || c.x >= snake.gw || c.y >= snake.gh; for (auto& q : snake.body) hit |= q == c; int dist = abs(c.x - f.x) + abs(c.y - f.y); if (!hit && dist < bestDist) { bestDist = dist; bestDir = j; } }
    if (bestDir >= 0) press(codes[bestDir]);
    now += 201; d->tick(now);
    if (i == 60) shot("20-snake-run");
    if ((int)snake.body.size() > snake.gw * snake.gh) { printf("snake too long\n"); exit(1); }
  }
  CHECK(games > 10 && most > 10 && snake.best == most && storageNumber("snake") == most);
  if (snake.state != SnakeApp::RUN) press(KEY_ENTER);
  b.kb.link = LINK_SEARCH; d->tick(now); CHECK(snake.state == SnakeApp::PAUSE); shot("22-lost-keyboard");
  d->toMenu(); CHECK(!d->current()); shot("23-menu-no-keyboard"); b.kb.link = LINK_READY;
  // keyboard page
  menuOpen('6'); shot("24-keyboard"); press(9, 'F'); shot("25-forget"); press(9, 'f', true); press(KEY_ESC); CHECK(b.forgot == 0); press(9, 'f'); press(KEY_ENTER); CHECK(b.forgot == 1); press(KEY_ENTER); CHECK(b.forgot == 1 && !kbApp.confirm); d->button(Button::DOUBLE, now); CHECK(b.forgot == 1); d->button(Button::CLICK, now); CHECK(b.forgot == 1); d->button(Button::DOUBLE, now); d->button(Button::DOUBLE, now); CHECK(b.forgot == 2);
  b.kb.link = LINK_FAILED; b.kb.problem = "pairing failed"; shot("26-failed"); b.kb.link = LINK_READY;
  updateAppTest(); loraAppTest(); oneButtonTest();
  // storage error page
  LittleFS.mountable = false; memcpy(flashStart + 8, "littlefs", 8); storageBegin(); menuOpen('1'); shot("27-storage-error"); press(KEY_ENTER); press(0x11, 'n'); type("abc"); CHECK(!notes.editing);
  filesTest(); lockTest();
  // random keys everywhere
  LittleFS.mountable = true; storageBegin(); srand(9); b.nets = {net("A", -50, 1, "open", 1), net("B", -60, 2, "WPA2", 2)}; b.devs = {x};
  uint8_t some[] = {KEY_ENTER, KEY_ESC, KEY_BACK, KEY_TAB, KEY_SPACE, KEY_HOME, KEY_PGUP, KEY_DEL, KEY_END, KEY_PGDN, KEY_RIGHT, KEY_LEFT, KEY_DOWN, KEY_UP};
  for (int i = 0; i < 60000; i++) {
    int r = rand() % 20;
    if (r < 13) press(some[rand() % 14], 0, rand() % 4 == 0); else if (r < 17) press(4, 32 + rand() % 95); else if (r == 17) d->pointer(rand() % 200 - 100, rand() % 200 - 100, rand() % 3 - 1, rand() % 4, now); else if (r == 18) d->button((Button::Event)(rand() % 4), now); else { b.kb.link = (Link)(rand() % 5); b.ni.state = (NetState)(rand() % 8); b.ni.percent = rand() % 101; b.ni.ssid = rand() % 2 ? "Home" : ""; }
    if (rand() % 8 == 0) b.fresh = true;
    if (rand() % 9 == 0) { std::string x(rand() % 80, 0); for (auto& ch : x) ch = rand(); b.air.push_back({x, -rand() % 130, 1, rand() % 5 > 0}); } b.sentData.clear(); b.falseHits = 1; if (rand() % 3 == 0) b.filesWork(rand() % 9 ? nullptr : "no answer"); if (rand() % 6 == 0) b.busyTimes = rand() % 3;
    now += rand() % 300; d->tick(now); if (i % 2) d->draw(big, now); else d->draw(*s, now);
  }
  CHECK(big.bad == 0);
  vpnTest(); chatTest(); sdrTest(); avrTest(); voltTest(); tinyButtonTest();
  Repeater rp; Key k; rp.press(k, 100); CHECK(!rp.due(500) && rp.due(560) && !rp.due(600) && rp.due(640)); rp.check(false); CHECK(!rp.due(9999));
  printf("OK: %d checks, %d snake games, best %d\n", n, games, most);
}
