// Runs on a PC: checks menu, apps and storage, and writes pictures of the screens to out/.
#include <Arduino.h>
#include <LittleFS.h>
#include <esp_partition.h>
#include "u8g2.h"
#include "../src/core/deck.h"
#include "../src/oled_screen.h"
#include "../src/storage.h"
std::string serialOut; FakeSerial Serial; FakeFs LittleFS; uint8_t flashStart[8192];
static int n = 0;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } n++; } while (0)

struct FakeBoard : Board {
  KeyboardInfo kb; bool wifiOn = false, btOn = false, fresh = false, fail = false; int forgot = 0; uint32_t seed = 1;
  std::vector<WifiNet> nets; std::vector<BtDevice> devs;
  KeyboardInfo keyboard() override { return kb; }
  void forgetKeyboard() override { forgot++; }
  void wifiScan(bool on) override { wifiOn = on; }
  bool wifiResult(std::vector<WifiNet>& l) override { if (!wifiOn || !fresh) return false; fresh = false; l = nets; return true; }
  bool wifiFailed() override { return fail; }
  void btScan(bool on) override { btOn = on; }
  void btList(std::vector<BtDevice>& l) override { l = devs; }
  bool storageOk() override { return storageReady(); }
  std::vector<NoteInfo> notes() override { return storageNotes(); }
  bool loadNote(int id, std::string& t) override { return storageLoad(id, t); }
  bool saveNote(int& id, const std::string& t) override { return storageSave(id, t); }
  bool deleteNote(int id) override { return storageDelete(id); }
  void printNotes() override { storagePrint(); }
  int loadNumber(const char* s) override { return storageNumber(s); }
  void saveNumber(const char* s, int v) override { storageSetNumber(s, v); }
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
static FakeBoard b; static NotesApp notes; static WifiApp wifi; static BluetoothApp bt; static SnakeApp snake; static KeyboardApp kbApp;
static Deck* d; static OledScreen* s; static BigScreen big(320, 240);
static void shot(const char* name) {
  d->draw(big, now); CHECK(big.bad == 0);
  d->draw(*s, now);
  char f[64]; snprintf(f, sizeof f, "out/%s.pgm", name);
  FILE* o = fopen(f, "wb"); fprintf(o, "P5 128 64 255\n"); uint8_t* p = u8g2_GetBufferPtr(&g);
  for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) fputc(p[y / 8 * 128 + x] >> (y & 7) & 1 ? 255 : 0, o);
  fclose(o);
}
static void press(uint8_t code, char ch = 0, bool rep = false, bool ctrl = false) { Key k; k.code = code; k.ch = ch; k.repeat = rep; k.ctrl = ctrl; d->key(k, now); now += 20; d->tick(now); }
static void type(const char* t) { for (; *t; t++) *t == '\n' ? press(KEY_ENTER) : press(4, *t); }
static void menuOpen(char c) { d->toMenu(); press(0x1E, c); }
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
int main() {
  u8g2_Setup_ssd1306_i2c_128x64_noname_f(&g, U8G2_R0, u8x8_byte_empty, u8x8_dummy_cb);
  OledScreen os(&g); s = &os; Deck deck(b); d = &deck;
  storageTest(); wrapTest();
  for (App* a : {(App*)&notes, (App*)&wifi, (App*)&bt, (App*)&snake, (App*)&kbApp}) d->add(a);
  // first start, pairing
  d->start(now, &kbApp); shot("01-first-start");
  b.kb.link = LINK_PASSKEY; b.kb.passkey = 4711; d->tick(now); shot("02-passkey");
  b.kb.link = LINK_READY; b.kb.name = "Mini Keyboard"; b.kb.battery = 85; d->tick(now); CHECK(!d->current()); shot("03-menu");
  // menu keys
  press(KEY_UP); CHECK(d->menu.sel == 4); press(KEY_DOWN); CHECK(d->menu.sel == 0);
  press(KEY_ENTER); CHECK(d->current() == &notes); shot("04-no-notes"); press(KEY_ESC); CHECK(!d->current());
  d->button(now); CHECK(d->menu.sel == 1); d->buttonOpen(now); CHECK(d->current() == &wifi && b.wifiOn); d->button(now); CHECK(!d->current() && !b.wifiOn);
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
  press(KEY_ENTER); type("!"); d->button(now); CHECK(LittleFS.files["/n/00001.txt"] == before + "!");         // PRG saves too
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
  menuOpen('4'); shot("19-snake"); press(KEY_ENTER); CHECK(snake.state == SnakeApp::RUN); d->draw(*s, now);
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
  d->button(now); CHECK(!d->current()); shot("23-menu-no-keyboard"); b.kb.link = LINK_READY;
  // keyboard page
  menuOpen('5'); shot("24-keyboard"); press(9, 'F'); shot("25-forget"); press(9, 'f', true); press(KEY_ESC); CHECK(b.forgot == 0); press(9, 'f'); press(KEY_ENTER); CHECK(b.forgot == 1); d->buttonHold(); CHECK(b.forgot == 2);
  b.kb.link = LINK_FAILED; b.kb.problem = "pairing failed"; shot("26-failed"); b.kb.link = LINK_READY;
  // storage error page
  LittleFS.mountable = false; memcpy(flashStart + 8, "littlefs", 8); storageBegin(); menuOpen('1'); shot("27-storage-error"); press(KEY_ENTER); press(0x11, 'n'); type("abc"); CHECK(!notes.editing);
  // random keys everywhere
  LittleFS.mountable = true; storageBegin(); srand(9); b.nets = {net("A", -50, 1, "open", 1), net("B", -60, 2, "WPA2", 2)}; b.devs = {x};
  uint8_t some[] = {KEY_ENTER, KEY_ESC, KEY_BACK, KEY_TAB, KEY_SPACE, KEY_HOME, KEY_PGUP, KEY_DEL, KEY_END, KEY_PGDN, KEY_RIGHT, KEY_LEFT, KEY_DOWN, KEY_UP};
  for (int i = 0; i < 60000; i++) {
    int r = rand() % 20;
    if (r < 13) press(some[rand() % 14], 0, rand() % 4 == 0); else if (r < 17) press(4, 32 + rand() % 95); else if (r == 17) d->pointer(rand() % 200 - 100, rand() % 200 - 100, rand() % 3 - 1, rand() % 4, now); else if (r == 18) d->button(now); else b.kb.link = (Link)(rand() % 5);
    if (rand() % 8 == 0) b.fresh = true;
    now += rand() % 300; d->tick(now); if (i % 2) d->draw(big, now); else d->draw(*s, now);
  }
  CHECK(big.bad == 0);
  Repeater rp; Key k; rp.press(k, 100); CHECK(!rp.due(500) && rp.due(560) && !rp.due(600) && rp.due(640)); rp.check(false); CHECK(!rp.due(9999));
  printf("OK: %d checks, %d snake games, best %d\n", n, games, most);
}
