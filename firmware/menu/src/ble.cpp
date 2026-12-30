#include "ble.h"
#include <Arduino.h>
#include <NimBLEDevice.h>

constexpr int MIN_RSSI = -80;           // do not pair with unknown keyboards that are far away
constexpr size_t MAX_DEVICES = 60;

static SemaphoreHandle_t mutex;
struct Lock { Lock() { xSemaphoreTake(mutex, portMAX_DELAY); } ~Lock() { xSemaphoreGive(mutex); } };

static KeyboardInfo info;               // these four: only with Lock
struct Source { uint16_t handle; bool battery; uint8_t map, id; HidState state; };
static std::vector<Source> sources;
static std::vector<HidMap> maps;
static std::vector<BtDevice> devices;

struct Packet { uint16_t handle; uint8_t len; uint8_t data[64]; };
static QueueHandle_t packets;
static volatile bool forgetRequested = false, listWanted = false, searching = false;

static void onNotify(NimBLERemoteCharacteristic* c, uint8_t* data, size_t len, bool) {
  Packet p;
  p.handle = c->getHandle(); p.len = len > sizeof p.data ? sizeof p.data : len;
  memcpy(p.data, data, p.len);
  xQueueSend(packets, &p, 0);
}
static void setLink(Link l, const char* problem = nullptr) {
  Lock k;
  info.link = l;
  if (problem) info.problem = problem;
}

// ---------- scanning ----------
struct Target { bool found = false, bonded = false; NimBLEAddress addr; int rssi = -999; std::string name; };
static Target target;
static NimBLEAddress skipAddr; static uint32_t skipUntil = 0;

static bool haveBond(const NimBLEAddress& a) {   // compares without the address type on purpose
  for (int i = 0; i < NimBLEDevice::getNumBonds(); i++)
    if (!memcmp(NimBLEDevice::getBondedAddress(i).getVal(), a.getVal(), 6)) return true;
  return false;
}

static const char* kindOf(const NimBLEAdvertisedDevice* d) {
  if (d->haveAppearance()) {
    uint16_t a = d->getAppearance();
    if (a == 0x03C1) return "keyboard";
    if (a == 0x03C2) return "mouse";
    if (a == 0x03C3 || a == 0x03C4) return "game controller";
    switch (a >> 6) {
      case 1: return "phone"; case 2: return "computer"; case 3: return "watch"; case 5: return "display";
      case 6: return "remote control"; case 8: return "tag"; case 10: return "media player";
      case 12: return "thermometer"; case 13: return "heart rate"; case 15: return "input device"; case 0x25: return "headphones";
    }
  }
  if (d->isAdvertisingService(NimBLEUUID((uint16_t)0x1812))) return "input device";
  if (d->haveManufacturerData()) {
    std::string m = d->getManufacturerData();
    if (m.size() >= 2) switch ((uint8_t)m[0] | (uint8_t)m[1] << 8) {
      case 0x004C: return "Apple"; case 0x0006: return "Microsoft"; case 0x0075: return "Samsung";
      case 0x00E0: return "Google"; case 0x0087: return "Garmin"; case 0x038F: return "Xiaomi";
    }
  }
  return "";
}
static void remember(const NimBLEAdvertisedDevice* d) {
  std::string address = d->getAddress().toString(), name = d->getName();
  const char* kind = kindOf(d);
  Lock l;
  BtDevice* x = nullptr;
  for (auto& e : devices) if (e.address == address) x = &e;
  if (!x) {
    if (devices.size() >= MAX_DEVICES) {           // replace the one not seen for the longest time
      x = &devices[0];
      for (auto& e : devices) if ((int32_t)(e.seen - x->seen) < 0) x = &e;
      *x = BtDevice();
    } else { devices.push_back(BtDevice()); x = &devices.back(); }
    x->address = address; x->rssi = d->getRSSI();
  }
  if (!name.empty()) x->name = name;
  if (*kind) x->kind = kind;
  x->rssi = (x->rssi * 3 + d->getRSSI()) / 4;      // steadier numbers
  x->seen = millis();
}

class ScanCb : public NimBLEScanCallbacks {
  void onResult(const NimBLEAdvertisedDevice* d) override {
    if (listWanted) remember(d);
    if (!searching) return;
    bool bonded = haveBond(d->getAddress());
    uint16_t look = d->haveAppearance() ? d->getAppearance() : 0;
    bool hid = d->isAdvertisingService(NimBLEUUID((uint16_t)0x1812)) || look >> 6 == 0x0F;
    if ((!bonded && !hid) || !d->isConnectable()) return;
    if ((int32_t)(skipUntil - millis()) > 0 && d->getAddress() == skipAddr) return;
    if (!bonded && d->getRSSI() < MIN_RSSI) return;
    if (target.found && (target.bonded || (!bonded && d->getRSSI() <= target.rssi))) return;
    target.found = true; target.bonded = bonded; target.addr = d->getAddress(); target.rssi = d->getRSSI(); target.name = d->getName();
    if (bonded) NimBLEDevice::getScan()->stop();   // our own keyboard: connect at once
  }
} scanCb;

class ClientCb : public NimBLEClientCallbacks {
  uint32_t onPassKeyDisplay(NimBLEConnInfo&) override {
    uint32_t k = esp_random() % 1000000;
    Lock l; info.passkey = k; info.link = LINK_PASSKEY;
    return k;
  }
  void onConfirmPasskey(NimBLEConnInfo& c, uint32_t) override { NimBLEDevice::injectConfirmPasskey(c, true); }
} clientCb;

// ---------- the keyboard ----------
static void setUpHid(NimBLERemoteService* svc, std::vector<NimBLERemoteCharacteristic*>& listen) {
  HidMap map; uint8_t mapNo = maps.size();
  if (auto* c = svc->getCharacteristic(NimBLEUUID((uint16_t)0x2A4B))) {
    NimBLEAttValue v = c->readValue();
    map.parse(v.data(), v.size());
  }
  for (auto* c : svc->getCharacteristics(true)) {
    if (c->getUUID() != NimBLEUUID((uint16_t)0x2A4D)) continue;
    uint8_t id = 0, type = c->canNotify() ? 1 : 0;
    if (auto* d = c->getDescriptor(NimBLEUUID((uint16_t)0x2908))) {
      NimBLEAttValue v = d->readValue();
      if (v.size() >= 2) { id = v.data()[0]; type = v.data()[1]; }
    }
    if (type != 1 || !c->canNotify()) continue;
    Source s{}; s.handle = c->getHandle(); s.map = mapNo; s.id = id;
    { Lock l; sources.push_back(s); }
    listen.push_back(c);
  }
  Lock l;
  maps.push_back(map);
}
static bool readKeyboard(NimBLEClient* client) {
  std::vector<NimBLERemoteCharacteristic*> listen;
  { Lock l; sources.clear(); maps.clear(); }
  for (auto* svc : client->getServices(true)) {
    NimBLEUUID u = svc->getUUID();
    if (u == NimBLEUUID((uint16_t)0x1812)) setUpHid(svc, listen);
    else if (u == NimBLEUUID((uint16_t)0x180F)) {
      auto* c = svc->getCharacteristic(NimBLEUUID((uint16_t)0x2A19));
      if (!c) continue;
      NimBLEAttValue v = c->readValue();
      if (v.size()) { Lock l; info.battery = v.data()[0]; }
      if (c->canNotify()) { Source s{}; s.handle = c->getHandle(); s.battery = true; { Lock l; sources.push_back(s); } listen.push_back(c); }
    }
    if (!client->isConnected()) return false;
  }
  int ok = 0;
  for (auto* c : listen) if (c->subscribe(true, onNotify) && c->getUUID() == NimBLEUUID((uint16_t)0x2A4D)) ok++;
  return ok > 0 && client->isConnected();
}

static void startScan(uint16_t window) {
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->setInterval(100); scan->setWindow(window);
  scan->start(4000, false);
}

static void bleTask(void*) {
  NimBLEClient* client = NimBLEDevice::createClient();
  client->setClientCallbacks(&clientCb, false);
  client->setConnectTimeout(8000);
  client->setConnectionParams(12, 24, 0, 400);     // 15-30 ms, 4 s timeout
  NimBLEScan* scan = NimBLEDevice::getScan();
  scan->setScanCallbacks(&scanCb, true);
  scan->setActiveScan(true);
  scan->setMaxResults(0);

  for (;;) {
    if (forgetRequested) {
      forgetRequested = false;
      NimBLEDevice::deleteAllBonds();
      skipUntil = millis();
      Lock l; info.problem = "keyboard forgotten"; info.name.clear();
    }
    { Lock l; info.link = LINK_SEARCH; info.known = NimBLEDevice::getNumBonds() > 0; }
    target = Target();
    searching = true;
    startScan(95);
    while (scan->isScanning() && !forgetRequested) delay(20);
    searching = false;
    if (forgetRequested) { scan->stop(); continue; }
    if (!target.found) continue;
    Target t = target;

    { Lock l; info.name = t.name; info.problem.clear(); info.battery = -1; info.link = LINK_CONNECT; }
    const char* problem = nullptr;
    if (!client->connect(t.addr)) problem = "could not connect";
    else {
      bool paired = client->secureConnection();
      if (!paired) problem = "pairing failed";
      if (client->isConnected()) {                 // some keyboards work without pairing
        setLink(LINK_CONNECT);
        if (readKeyboard(client)) problem = nullptr;
        else if (paired) problem = "could not read it";
      } else if (paired) problem = "connection lost";
    }
    if (!problem) {
      setLink(LINK_READY);
      Serial.println("Keyboard connected.");
      while (client->isConnected() && !forgetRequested) {
        // Device list: listen half of the time, so the keyboard stays quick.
        if (listWanted && !scan->isScanning()) startScan(50);
        if (!listWanted && scan->isScanning()) scan->stop();
        delay(20);
      }
      if (scan->isScanning()) scan->stop();
      Serial.println("Keyboard disconnected.");
    } else {
      setLink(LINK_FAILED, problem);
      delay(2500);
      if (!t.bonded) { skipAddr = t.addr; skipUntil = millis() + 8000; }
    }
    if (client->isConnected()) client->disconnect();
    for (int i = 0; i < 100 && client->isConnected(); i++) delay(20);
  }
}

// ---------- for the main program ----------
void bleBegin() {
  mutex = xSemaphoreCreateMutex();
  packets = xQueueCreate(64, sizeof(Packet));
  NimBLEDevice::init("Deck");
  NimBLEDevice::setSecurityAuth(true, false, true);
  NimBLEDevice::setSecurityIOCap(BLE_HS_IO_DISPLAY_ONLY);
  NimBLEDevice::setSecurityInitKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
  NimBLEDevice::setSecurityRespKey(BLE_SM_PAIR_KEY_DIST_ENC | BLE_SM_PAIR_KEY_DIST_ID);
  info.known = NimBLEDevice::getNumBonds() > 0;
  xTaskCreate(bleTask, "ble", 8192, nullptr, 1, nullptr);
}
KeyboardInfo bleKeyboard() { Lock l; return info; }
void bleForget() { forgetRequested = true; }
void bleScan(bool on) { if (on) { Lock l; devices.clear(); } listWanted = on; }
void bleList(std::vector<BtDevice>& list) {
  Lock l;
  for (size_t i = devices.size(); i--;) if (millis() - devices[i].seen > 30000) devices.erase(devices.begin() + i);
  list = devices;
}
bool bleNext(HidEvents& ev) {
  Packet p;
  while (xQueueReceive(packets, &p, 0) == pdTRUE) {
    Lock l;
    for (auto& s : sources) {
      if (s.handle != p.handle) continue;
      if (s.battery) { if (p.len) info.battery = p.data[0]; break; }
      if (s.map >= maps.size()) break;
      maps[s.map].decode(s.id, p.data, p.len, s.state, ev);
      return true;
    }
  }
  return false;
}
bool bleHeld(uint8_t key) {
  Lock l;
  if (info.link != LINK_READY) return false;
  for (auto& s : sources) if (memchr(s.state.held, key, s.state.nHeld)) return true;
  return false;
}
