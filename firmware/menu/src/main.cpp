// Deck: start menu with notes, scanners and Snake for the Heltec WiFi LoRa 32 V3,
// controlled with a Bluetooth LE keyboard. The LoRa chip is off (in reset) while no LoRa page is open.
#include <Arduino.h>
#include <WiFi.h>
#include <esp_log.h>
#include <esp_wifi.h>
#include "ble.h"
#include "isp.h"
#include "lora.h"
#include "net.h"
#include "oled.h"
#include "vpn.h"
#include "lock.h"
#include "storage.h"
#include "core/deck.h"
#include "oled_screen.h"

constexpr int PIN_BUTTON = 0;

static const char* lockName(wifi_auth_mode_t m) {
  switch (m) {
    case WIFI_AUTH_OPEN: return "open"; case WIFI_AUTH_WEP: return "WEP"; case WIFI_AUTH_WPA_PSK: return "WPA";
    case WIFI_AUTH_WPA2_PSK: case WIFI_AUTH_WPA_WPA2_PSK: return "WPA2";
    case WIFI_AUTH_WPA3_PSK: case WIFI_AUTH_WPA2_WPA3_PSK: return "WPA3";
    case WIFI_AUTH_WPA2_ENTERPRISE: case WIFI_AUTH_WPA3_ENT_192: return "Ent.";
    default: return "?";
  }
}

class HeltecBoard : public Board {
 public:
  KeyboardInfo keyboard() override { return bleKeyboard(); }
  void forgetKeyboard() override { bleForget(); }
  void btScan(bool on) override { bleScan(on); }
  void btList(std::vector<BtDevice>& l) override { bleList(l); }
  NetInfo net() override { return netInfo(); }
  void netUse(const std::string& s, const std::string& p) override { ::netUse(s, p); }
  void netForget() override { ::netForget(); }
  void netCheck() override { netStart(false); }
  void netInstall() override { netStart(true); }
  void netStop() override { ::netStop(); }
  void restart() override { ESP.restart(); }
  void startVpn() override { netConfirm(); vpnStart(); }      // the menu works, so a fresh update may stay
  SdrInfo sdr() override { static SdrInfo i; static uint32_t t = 0; if (!t || millis() - t > 1000) { t = millis() | 1; i = sdrInfo(); } return i; }     // reads the flash
  void sdrCheck() override { netStart(false, true); }
  void sdrInstall() override { netStart(true, true); }
  std::string startSdr() override { return sdrStart(); }
  LockInfo lock() override { return lockInfo(); }
  bool lockTry(const std::string& p) override { return ::lockTry(p); }
  bool lockMake(const std::string& p) override { return ::lockMake(p); }
  void lockWork() override { ::lockWork(); filesUnlock(); }
  void lockClose() override { ::lockClose(); filesUnlock(); }
  void lockForget() override { ::lockForget(); filesUnlock(); }
  FilesInfo files() override { return ::filesInfo(); }
  void filesServer(const std::string& u, const std::string& n, const std::string& p) override { ::filesServer(u, n, p); }
  void filesStart(const FileJob& j) override { ::filesStart(j); }
  void filesTake(DavList& l, std::string& t) override { ::filesTake(l, t); }
  void filesAck() override { ::filesAck(); }
  void filesStop() override { ::filesStop(); }
  std::string vpnProblem() override { return ::vpnProblem(); }
  bool storageOk() override { return storageReady(); }
  std::vector<NoteInfo> notes() override { return storageNotes(); }
  bool loadNote(int id, std::string& t) override { return storageLoad(id, t); }
  bool saveNote(int& id, const std::string& t) override { return storageSave(id, t); }
  bool deleteNote(int id) override { return storageDelete(id); }
  void printNotes() override { storagePrint(); }
  int loadNumber(const char* n) override { return storageNumber(n); }
  void saveNumber(const char* n, int v) override { storageSetNumber(n, v); }
  std::string loadText(const char* n) override { return storageText(n); }
  void saveText(const char* n, const std::string& t) override { storageSetText(n, t); }
  bool loraStart(const LoraConfig& c) override { return ::loraStart(c); }
  void loraStop() override { ::loraStop(); }
  bool loraReceive(LoraPacket& p) override { return ::loraReceive(p); }
  int loraSend(const std::string& d) override { return ::loraSend(d); }
  bool loraSending() override { return ::loraSending(); }
  void loraProbe(const LoraConfig& c) override { ::loraProbe(c); }
  int loraProbed() override { return ::loraProbed(); }
  int loraLevel(uint32_t hz) override { return ::loraLevel(hz); }
  IspWire& isp() override { return ispWire(); }
  uint32_t random() override { return esp_random(); }

  // Scan again and again while the list is open. Never joins a network.
  void wifiScan(bool on) override {
    active = on; running = false; failures = 0; next = millis();
    if (!on && radio) { esp_wifi_scan_stop(); WiFi.scanDelete(); WiFi.mode(WIFI_OFF); radio = false; }
  }
  bool wifiResult(std::vector<WifiNet>& list) override {
    if (!active || (!radio && netBusy())) return false;                 // an update job may still be ending
    if (!radio) { WiFi.persistent(false); WiFi.mode(WIFI_STA); radio = true; }
    if (!running) {
      if ((int32_t)(millis() - next) >= 0) {
        running = WiFi.scanNetworks(true, true, false, 300) == WIFI_SCAN_RUNNING;
        if (!running) { failures++; next = millis() + 1000; }
      }
      return false;
    }
    int n = WiFi.scanComplete();
    if (n == WIFI_SCAN_RUNNING) return false;
    running = false;
    next = millis() + 1500;
    if (n < 0) { failures++; esp_wifi_scan_stop(); return false; }
    failures = 0;
    for (int i = 0; i < n; i++) {
      WifiNet w;
      w.name = WiFi.SSID(i).c_str(); w.rssi = WiFi.RSSI(i); w.channel = WiFi.channel(i); w.lock = lockName(WiFi.encryptionType(i));
      if (uint8_t* id = WiFi.BSSID(i)) memcpy(w.id, id, 6);
      list.push_back(w);
    }
    WiFi.scanDelete();
    return true;
  }
  bool wifiFailed() override { return failures >= 3; }

 private:
  bool active = false, running = false, radio = false;
  int failures = 0;
  uint32_t next = 0;
};

static HeltecBoard board;
static OledScreen screen(&oled);
static Deck deck(board);
static NotesApp notesApp; static WifiApp wifiApp; static BluetoothApp btApp; static LoraApp loraApp; static SnakeApp snakeApp; static KeyboardApp keyboardApp; static UpdateApp updateApp; static VpnApp vpnApp; static SdrApp sdrApp; static AvrApp avrApp; static FilesApp filesApp; static LockApp lockApp;
static Repeater repeater;
static bool caps = false;

static void readKeyboard(uint32_t now) {
  HidEvents ev;
  for (int n = 0; n < 40 && bleNext(ev); n++, ev = HidEvents()) {
    for (int i = 0; i < ev.nKeys; i++) {
      Key k;
      k.code = ev.keys[i];
      if (k.code == 0x39) { caps = !caps; continue; }
      k.ctrl = ev.mods & 0x9D;                      // Ctrl, left Alt, Win; right Alt may be used for typing
      char c = hidChar(k.code, ev.mods & 0x22, caps);
      if (c >= 32) k.ch = c;
      deck.key(k, now);
      repeater.press(k, now);
    }
    for (int i = 0; i < ev.nMedia; i++) {
      if (ev.media[i] == 0xC0224) { Key k; k.code = KEY_ESC; deck.key(k, now); }   // "Back" key
      if (ev.media[i] == 0xC0223) deck.toMenu();                                   // "Home" key
    }
    if (ev.pointer) deck.pointer(ev.dx, ev.dy, ev.wheel, ev.buttons, now);
  }
  if (repeater.on) repeater.check(bleHeld(repeater.key.code));
  if (repeater.due(now)) deck.key(repeater.key, now);
  static bool was = false;
  bool ready = bleKeyboard().link == LINK_READY;
  if (was && !ready) deck.released();
  was = ready;
}

static void readButton(uint32_t now) {
  static Button button;
  deck.button(button.update(digitalRead(PIN_BUTTON) == LOW, now), now);
}

static void readSerial() {      // type "notes" in a serial monitor to get all notes
  static char line[16]; static uint8_t n = 0;
  while (Serial.available()) {
    char c = Serial.read();
    if (c != '\n' && c != '\r') { if (n < sizeof line - 1) line[n++] = c; continue; }
    line[n] = 0;
    if (!strcmp(line, "notes")) storagePrint();
    else if (n) Serial.println("Command: notes");
    n = 0;
  }
}

void setup() {
  loraHold();
  ispRelease();
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  esp_log_level_set("*", ESP_LOG_WARN);                      // the menu itself says what matters
  Serial.begin(115200);
  Serial.println("\n=== Deck " DECK_VERSION " ===\nCommand: notes (prints all notes)");
  oledBegin();
  screen.clear(); screen.center(28, "Starting..."); screen.show();
  lockScrub(); lockBegin();
  if (vpnWanted()) vpnRun(screen, board);                          // never comes back: leaving it is a restart
  storageBegin();
  netBegin();
  bleBegin();
  deck.add(&notesApp); deck.add(&wifiApp); deck.add(&btApp); deck.add(&loraApp); deck.add(&snakeApp); deck.add(&vpnApp); deck.add(&sdrApp); deck.add(&filesApp);
  deck.add(&updateApp, true); deck.add(&keyboardApp, true); deck.add(&avrApp, true); deck.add(&lockApp, true); deck.guard(&lockApp);
  deck.start(millis(), board.keyboard().known ? nullptr : &keyboardApp);
  Serial.printf("Free memory: %u bytes\n", (unsigned)ESP.getFreeHeap());
}

void loop() {
  static uint32_t lastDraw = 0;
  uint32_t now = millis();
  readKeyboard(now);
  readButton(now);
  readSerial();
  deck.tick(now);
  static bool confirmed = false;
  if (!confirmed && now > 15000) { confirmed = true; netConfirm(); }   // before that, a restart brings the old version back
  if (now - lastDraw >= 40) {
    lastDraw = now;
    deck.draw(screen, now);
    screen.show();
  }
  delay(2);
}
