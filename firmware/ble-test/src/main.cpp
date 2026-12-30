// Heltec WiFi LoRa 32 V3: test for a Bluetooth LE mini keyboard with touchpad.
// The OLED shows typed text, touchpad movement and clicks. The serial log
// (115200 baud) shows the report map and every raw report.
// This program contains no LoRa code; the LoRa chip is held in reset, so it cannot transmit.
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <U8g2lib.h>
#include "hid_parser.h"
#include "ui.h"

// Pins checked in Heltec's V3.2 schematic (HTIT-WB32LAF_V3.2)
constexpr int PIN_SDA = 17, PIN_SCL = 18, PIN_OLED_RST = 21, PIN_VEXT = 36;  // Vext: LOW = OLED power on
constexpr int PIN_BUTTON = 0;                                               // PRG button
constexpr int PIN_LORA_NSS = 8, PIN_LORA_RST = 12;
constexpr int MIN_RSSI = -80;           // do not pair with unknown keyboards that are far away

static U8G2_SSD1306_128X64_NONAME_F_HW_I2C oled(U8G2_R0, PIN_OLED_RST, PIN_SCL, PIN_SDA);
static UiState ui;
static SemaphoreHandle_t uiLock;
struct Lock { Lock() { xSemaphoreTake(uiLock, portMAX_DELAY); } ~Lock() { xSemaphoreGive(uiLock); } };

// ---------- incoming notifications ----------
struct Packet { uint32_t ms; uint16_t handle; uint8_t len; uint8_t data[64]; };
static QueueHandle_t packets;
static volatile uint32_t lostPackets = 0;

enum Kind { HID_INPUT, BATTERY, VENDOR };
struct Source { uint16_t handle; Kind kind; uint8_t map, id; char uuid[12]; HidState state; };
static std::vector<Source> sources;     // changed only while uiLock is held
static std::vector<HidMap> maps;

static void onNotify(NimBLERemoteCharacteristic* c, uint8_t* data, size_t len, bool) {
  Packet p;
  p.ms = millis(); p.handle = c->getHandle(); p.len = len > sizeof p.data ? sizeof p.data : len;
  memcpy(p.data, data, p.len);
  if (xQueueSend(packets, &p, 0) != pdTRUE) lostPackets = lostPackets + 1;
}

static void printHex(const uint8_t* d, size_t n) { for (size_t i = 0; i < n; i++) Serial.printf("%02X ", d[i]); }

static void setPhase(Phase p, const char* note = nullptr) {
  Lock l;
  ui.phase = p;
  if (note) snprintf(ui.note, sizeof ui.note, "%s", note);
}

// ---------- finding the keyboard ----------
static volatile bool forgetRequested = false;

struct Target { bool found = false, bonded = false; NimBLEAddress addr; int rssi = -999; char name[32] = ""; };
static Target target;
static NimBLEAddress skipAddr; static uint32_t skipUntil = 0;

static bool haveBond(const NimBLEAddress& a) {   // compares without the address type on purpose
  for (int i = 0; i < NimBLEDevice::getNumBonds(); i++)
    if (!memcmp(NimBLEDevice::getBondedAddress(i).getVal(), a.getVal(), 6)) return true;
  return false;
}

class ScanCb : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice* d) override {
    bool bonded = haveBond(d->getAddress());
    uint16_t look = d->haveAppearance() ? d->getAppearance() : 0;
    bool hid = d->isAdvertisingService(NimBLEUUID((uint16_t)0x1812)) || (look >> 6) == 0x0F;  // 0x03C0..0x03FF
    if (!bonded && !hid) return;
    if (!d->isConnectable()) return;
    if ((int32_t)(skipUntil - millis()) > 0 && d->getAddress() == skipAddr) return;
    Serial.printf("[scan] %s  rssi %d  look 0x%04X  \"%s\"%s\n", d->getAddress().toString().c_str(), d->getRSSI(), look,
                  d->getName().c_str(), bonded ? "  (already paired)" : "");
    if (!bonded && d->getRSSI() < MIN_RSSI) { Serial.println("[scan] too far away, ignored"); return; }
    if (target.found && (target.bonded || (!bonded && d->getRSSI() <= target.rssi))) return;
    target.found = true; target.bonded = bonded; target.addr = d->getAddress(); target.rssi = d->getRSSI();
    snprintf(target.name, sizeof target.name, "%s", d->getName().c_str());
    if (bonded) NimBLEDevice::getScan()->stop();   // our own keyboard: connect at once
  }
} scanCb;

class ClientCb : public NimBLEClientCallbacks {
  void onDisconnect(NimBLEClient*, int reason) override {
    Serial.printf("[link] disconnected, reason 0x%X (%s)\n", reason, NimBLEUtils::returnCodeToString(reason));
  }
  uint32_t onPassKeyDisplay(NimBLEConnInfo&) override {
    uint32_t k = esp_random() % 1000000;
    { Lock l; ui.passkey = k; ui.phase = PASSKEY; }
    Serial.printf("[pair] type %06lu on the keyboard, then press Enter\n", (unsigned long)k);
    return k;
  }
  void onConfirmPasskey(NimBLEConnInfo& c, uint32_t) override { NimBLEDevice::injectConfirmPasskey(c, true); }
  void onAuthenticationComplete(NimBLEConnInfo& c) override {
    Serial.printf("[pair] encrypted=%d bonded=%d\n", c.isEncrypted(), c.isBonded());
  }
} clientCb;

// ---------- reading the keyboard ----------
static void readText(NimBLERemoteService* s, uint16_t uuid, const char* label) {
  auto* c = s->getCharacteristic(NimBLEUUID(uuid));
  if (c && c->canRead()) Serial.printf("[info] %s: %s\n", label, c->readValue().c_str());
}

static void setUpHid(NimBLERemoteService* svc, std::vector<NimBLERemoteCharacteristic*>& listen) {
  HidMap map; uint8_t mapNo = maps.size();
  if (auto* c = svc->getCharacteristic(NimBLEUUID((uint16_t)0x2A4B))) {
    NimBLEAttValue v = c->readValue();
    Serial.printf("[map] report map, %u bytes:\n", (unsigned)v.size());
    for (size_t i = 0; i < v.size(); i += 16) {
      Serial.print("[map]   "); printHex(v.data() + i, min<size_t>(16, v.size() - i)); Serial.println();
    }
    bool ok = map.parse(v.data(), v.size());
    if (!ok || !v.size()) Serial.println("[map] WARNING: the map is empty or damaged");
  } else Serial.println("[map] WARNING: no report map found");

  for (auto* c : svc->getCharacteristics(true)) {
    if (c->getUUID() != NimBLEUUID((uint16_t)0x2A4D)) continue;
    uint8_t id = 0, type = c->canNotify() ? 1 : 0;
    if (auto* d = c->getDescriptor(NimBLEUUID((uint16_t)0x2908))) {
      NimBLEAttValue v = d->readValue();
      if (v.size() >= 2) { id = v.data()[0]; type = v.data()[1]; }
    }
    static const char* const types[] = {"?", "input", "output", "feature"};
    Serial.printf("[map] handle %u: report id %u, %s%s%s%s%s\n", c->getHandle(), id, types[type < 4 ? type : 0],
                  type == 1 && map.isKeyboard(id) ? ", KEYBOARD" : "", type == 1 && map.isPointer(id) ? ", MOUSE/TOUCHPAD" : "",
                  type == 1 && map.isMedia(id) ? ", media keys" : "", type == 1 && !map.known(id) ? ", not described in the map" : "");
    if (type != 1 || !c->canNotify()) continue;
    Source s{}; s.handle = c->getHandle(); s.kind = HID_INPUT; s.map = mapNo; s.id = id;
    { Lock l; sources.push_back(s); }
    listen.push_back(c);
  }
  Lock l;
  ui.padInMap |= map.anyPointer();
  maps.push_back(map);
}

static bool readKeyboard(NimBLEClient* client) {
  std::vector<NimBLERemoteCharacteristic*> listen;
  bool hid = false;
  { Lock l; sources.clear(); maps.clear(); }
  for (auto* svc : client->getServices(true)) {
    NimBLEUUID u = svc->getUUID();
    Serial.printf("[info] service %s\n", u.toString().c_str());
    if (u == NimBLEUUID((uint16_t)0x1812)) { hid = true; setUpHid(svc, listen); }
    else if (u == NimBLEUUID((uint16_t)0x180A)) {
      readText(svc, 0x2A29, "maker"); readText(svc, 0x2A24, "model"); readText(svc, 0x2A26, "firmware");
    } else if (u == NimBLEUUID((uint16_t)0x180F)) {
      auto* c = svc->getCharacteristic(NimBLEUUID((uint16_t)0x2A19));
      if (!c) continue;
      NimBLEAttValue v = c->readValue();
      if (v.size()) { Lock l; ui.battery = v.data()[0]; }
      if (v.size()) Serial.printf("[info] battery %u%%\n", v.data()[0]);
      if (c->canNotify()) { Source s{}; s.handle = c->getHandle(); s.kind = BATTERY; { Lock l; sources.push_back(s); } listen.push_back(c); }
    } else if (u != NimBLEUUID((uint16_t)0x1800) && u != NimBLEUUID((uint16_t)0x1801)) {
      // unknown service (0xAE40 on this keyboard): only listen, never write commands
      for (auto* c : svc->getCharacteristics(true)) {
        Serial.printf("[info]   characteristic %s%s%s%s\n", c->getUUID().toString().c_str(), c->canRead() ? " read" : "",
                      c->canWrite() || c->canWriteNoResponse() ? " write" : "", c->canNotify() ? " notify" : "");
        if (!c->canNotify()) continue;
        Source s{}; s.handle = c->getHandle(); s.kind = VENDOR;
        snprintf(s.uuid, sizeof s.uuid, "%s", c->getUUID().toString().c_str());
        { Lock l; sources.push_back(s); }
        listen.push_back(c);
      }
    }
    if (!client->isConnected()) return false;
  }
  if (!hid) { Serial.println("[info] no HID service"); return false; }
  int hidOk = 0;
  for (auto* c : listen) {
    bool ok = c->subscribe(true, onNotify);
    Serial.printf("[info] listen to handle %u: %s\n", c->getHandle(), ok ? "ok" : "FAILED");
    if (ok && c->getUUID() == NimBLEUUID((uint16_t)0x2A4D)) hidOk++;
  }
  Serial.printf("[info] pointer in the report map: %s\n", ui.padInMap ? "YES" : "NO");
  return hidOk > 0 && client->isConnected();
}

static void bleTask(void*) {
  NimBLEClient* client = NimBLEDevice::createClient();
  client->setClientCallbacks(&clientCb, false);
  client->setConnectTimeout(8000);
  client->setConnectionParams(12, 24, 0, 400);     // 15-30 ms, 4 s timeout
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->setScanCallbacks(&scanCb, true);
  scan->setActiveScan(true);
  scan->setInterval(60); scan->setWindow(60);
  scan->setMaxResults(0);

  for (;;) {
    if (forgetRequested) {
      forgetRequested = false;
      NimBLEDevice::deleteAllBonds();
      skipUntil = millis();
      Serial.println("[pair] all pairings deleted");
      setPhase(SEARCHING, "pairings deleted");
    } else setPhase(SEARCHING);

    target = Target();
    scan->start(4000, false);
    while (scan->isScanning() && !forgetRequested) delay(20);
    if (forgetRequested) { scan->stop(); continue; }
    if (!target.found) continue;
    Target t = target;

    { Lock l; ui.newLink(); snprintf(ui.name, sizeof ui.name, "%s", t.name); ui.phase = CONNECTING; }
    Serial.printf("[link] connecting to %s \"%s\"\n", t.addr.toString().c_str(), t.name);
    const char* problem = nullptr;
    if (!client->connect(t.addr)) problem = "could not connect";
    else {
      setPhase(PAIRING);
      bool paired = client->secureConnection();
      if (!paired) {
        Serial.printf("[pair] failed: 0x%X (%s)\n", client->getLastError(), NimBLEUtils::returnCodeToString(client->getLastError()));
        problem = "pairing failed";
      }
      if (client->isConnected()) {       // some keyboards work without pairing, so try in any case
        setPhase(READING);
        if (readKeyboard(client)) problem = nullptr;
        else if (paired) problem = "could not read it";
      } else if (paired) problem = "connection lost";
    }
    if (!problem) {
      setPhase(READY);
      Serial.println("[link] READY: type something and move your finger on the touchpad");
      while (client->isConnected() && !forgetRequested) delay(50);
    } else {
      Serial.printf("[link] problem: %s\n", problem);
      setPhase(FAILED, problem);
      delay(2500);
      if (!t.bonded) { skipAddr = t.addr; skipUntil = millis() + 8000; }   // give another device a chance
    }
    if (client->isConnected()) client->disconnect();
    for (int i = 0; i < 100 && client->isConnected(); i++) delay(20);
    setPhase(SEARCHING, problem ? problem : "keyboard sleeps or is off");
  }
}

// ---------- decoding and showing ----------
static bool caps = false;

static void handlePacket(const Packet& p) {
  Lock l;
  Source* s = nullptr;
  for (auto& x : sources) if (x.handle == p.handle) s = &x;
  if (!s) return;
  if (s->kind == BATTERY) {
    if (p.len) { ui.battery = p.data[0]; Serial.printf("[info] battery %u%%\n", p.data[0]); }
    return;
  }
  Serial.printf("[%8.3f] ", p.ms / 1000.0);
  if (s->kind == VENDOR) {
    ui.otherCount++;
    Serial.printf("OTHER %s len=%u : ", s->uuid, p.len); printHex(p.data, p.len); Serial.println();
    return;
  }
  Serial.printf("REPORT id=%u len=%u : ", s->id, p.len); printHex(p.data, p.len);
  if (s->map >= maps.size() || !maps[s->map].known(s->id)) { ui.otherCount++; Serial.println(" (not in the map)"); return; }

  HidEvents ev;
  maps[s->map].decode(s->id, p.data, p.len, s->state, ev);
  if (ev.pointer) {
    if (!ui.padSeen) { ui.padSeen = true; Serial.print(" *** THE TOUCHPAD SENDS DATA OVER BLE ***"); }
    ui.pointer(ev.dx, ev.dy, ev.wheel, ev.buttons, p.ms);
    Serial.printf(" dx=%ld dy=%ld btn=%lX", (long)ev.dx, (long)ev.dy, (unsigned long)ev.buttons);
    if (ev.wheel || ev.pan) Serial.printf(" wheel=%ld pan=%ld", (long)ev.wheel, (long)ev.pan);
  }
  bool shift = ev.mods & 0x22, command = ev.mods & 0xDD & ~0x40;   // right Alt alone does not block typing
  for (int i = 0; i < ev.nKeys; i++) {
    uint8_t k = ev.keys[i];
    if (k == 0x39) caps = !caps;
    char c = hidChar(k, shift, caps);
    const char* n = hidName(k);
    if (n) snprintf(ui.lastKey, sizeof ui.lastKey, "%s", n);
    else if (c) snprintf(ui.lastKey, sizeof ui.lastKey, "%c", c);
    else snprintf(ui.lastKey, sizeof ui.lastKey, "0x%02X", k);
    if (c && !command) ui.typeChar(c);
    Serial.printf(" key=%s mods=%02X", ui.lastKey, ev.mods);
  }
  for (int i = 0; i < ev.nMedia; i++) {
    snprintf(ui.lastKey, sizeof ui.lastKey, "m%lX", (unsigned long)(ev.media[i] & 0xFFFF));
    Serial.printf(" media=%06lX", (unsigned long)ev.media[i]);
  }
  Serial.println();
}

static void button() {     // short press: clear the text; 3 seconds: forget all pairings
  static uint32_t since = 0; static bool done = false;
  uint32_t now = millis();
  if (digitalRead(PIN_BUTTON) == LOW) {
    if (!since) { since = now; done = false; }
    if (!done && now - since > 3000) { done = true; forgetRequested = true; }
  } else {
    if (since && !done && now - since > 30) { Lock l; ui.clearText(); }
    since = 0;
  }
}

void setup() {
  pinMode(PIN_LORA_NSS, OUTPUT); digitalWrite(PIN_LORA_NSS, HIGH);
  pinMode(PIN_LORA_RST, OUTPUT); digitalWrite(PIN_LORA_RST, LOW);    // LoRa chip stays in reset
  pinMode(PIN_BUTTON, INPUT_PULLUP);
  Serial.setTxBufferSize(4096);
  Serial.begin(115200);
  pinMode(PIN_VEXT, OUTPUT); digitalWrite(PIN_VEXT, LOW);            // OLED power on
  delay(100);
  Serial.println("\n=== BLE keyboard + touchpad test 1.0 ===");
  uiLock = xSemaphoreCreateMutex();
  packets = xQueueCreate(128, sizeof(Packet));
  oled.setBusClock(400000);
  oled.begin();

  NimBLEDevice::init("ESP32 deck test");
  NimBLEDevice::setSecurityAuth(true, false, true);                  // remember the keyboard; no PIN unless it asks
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  NimBLEDevice::setSecurityInitKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
  NimBLEDevice::setSecurityRespKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
  Serial.printf("[pair] keyboards remembered: %d\n", NimBLEDevice::getNumBonds());
  xTaskCreate(bleTask, "ble", 8192, nullptr, 1, nullptr);
}

void loop() {
  static uint32_t lastDraw = 0, lastLost = 0;
  Packet p;
  if (xQueueReceive(packets, &p, pdMS_TO_TICKS(10)) == pdTRUE) handlePacket(p);
  button();
  if (lostPackets != lastLost) { lastLost = lostPackets; Serial.printf("[warn] %lu reports lost\n", (unsigned long)lastLost); }
  if (millis() - lastDraw >= 60) {
    lastDraw = millis();
    { Lock l; uiDraw(oled.getU8g2(), ui, lastDraw); }
    oled.sendBuffer();
  }
}
