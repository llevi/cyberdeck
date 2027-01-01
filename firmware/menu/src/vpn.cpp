#include "vpn.h"
#include <Arduino.h>
#include <algorithm>
#include <atomic>
#include <esp_event.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_netif.h>
#include <esp_system.h>
#include <esp_wifi.h>
#include <microlink.h>
#include <nvs.h>
#include <qrcode.h>
#include "ble.h"
#include "lock.h"
#include "oled_screen.h"
#include "core/button.h"
#include "core/chat.h"
#include "core/deck.h"
#include "core/app_vpn.h"
#include "core/vpn_view.h"

// The Bluetooth memory must stay reserved (Arduino asks this before setup).
extern "C" bool btInUse(void) { return true; }

// ---------- start flag and crash note ----------
RTC_NOINIT_ATTR static uint32_t running; RTC_NOINIT_ATTR static char stage[20];       // these survive a crash, not a power loss
constexpr uint32_t RUNNING = 0xDEC5A11E;
static std::string problem;
std::string vpnProblem() { return problem; }

static uint8_t flag(int set) {                                             // set < 0: read
  nvs_handle_t h; uint8_t v = 0;
  if (nvs_open("vpn", NVS_READWRITE, &h) != ESP_OK) return 0;
  if (set < 0) nvs_get_u8(h, "start", &v);
  else if (nvs_set_u8(h, "start", set) == ESP_OK && nvs_commit(h) == ESP_OK) v = 1;
  nvs_close(h); return v;
}
void vpnStart() { flag(1); esp_restart(); }
bool vpnWanted() {
  esp_reset_reason_t why = esp_reset_reason();
  if (running == RUNNING && why != ESP_RST_POWERON && why != ESP_RST_SW && why != ESP_RST_EXT) { stage[sizeof stage - 1] = 0; problem = std::string(why == ESP_RST_BROWNOUT ? "power: " : "crash: ") + stage; Serial.printf("VPN mode ended: %s (reason %d)\n", problem.c_str(), why); }
  running = 0;
  return flag(-1) == 1 && flag(0);                                         // if it can't be cleared: stay in the menu
}

// ---------- memory notes ----------
struct Mem { unsigned free, big, low; };
static Mem memory() {
  constexpr uint32_t C = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT;
  return {(unsigned)heap_caps_get_free_size(C), (unsigned)heap_caps_get_largest_free_block(C), (unsigned)heap_caps_get_minimum_free_size(C)};
}
static void mark(const char* name) {
  strlcpy(stage, name, sizeof stage); Mem m = memory();
  Serial.printf("[vpn] %-14s free %6u  biggest %6u  lowest %6u\n", name, m.free, m.big, m.low);
}

// ---------- Wi-Fi: the network that was saved in Update ----------
static volatile bool wifiUp = false; static volatile int wifiReason = 0;
static void onNet(void*, esp_event_base_t base, int32_t id, void* data) {
  if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) wifiUp = true;
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) { wifiUp = false; wifiReason = ((wifi_event_sta_disconnected_t*)data)->reason; }
}
static bool load(const char* key, char* to, size_t size) {
  nvs_handle_t h; if (nvs_open("net", NVS_READONLY, &h) != ESP_OK) return false;
  char b[100]; size_t n = sizeof b; bool ok = nvs_get_str(h, key, b, &n) == ESP_OK;
  if (ok) { size_t len = strlen(b); memcpy(to, b, std::min(len, size)); }   // 32 / 64 characters may have no 0 at the end
  memset(b, 0, sizeof b); nvs_close(h); return ok;
}
static bool wifiBegin() {
  ESP_ERROR_CHECK(esp_netif_init());
  esp_err_t e = esp_event_loop_create_default(); if (e != ESP_ERR_INVALID_STATE) ESP_ERROR_CHECK(e);
  esp_netif_create_default_wifi_sta();
  wifi_init_config_t c = WIFI_INIT_CONFIG_DEFAULT(); c.nvs_enable = 0;      // the Wi-Fi library must not keep its own copy
  ESP_ERROR_CHECK(esp_wifi_init(&c));
  esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onNet, nullptr); esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onNet, nullptr);
  esp_wifi_set_storage(WIFI_STORAGE_RAM); esp_wifi_set_mode(WIFI_MODE_STA); ESP_ERROR_CHECK(esp_wifi_start());
  wifi_config_t w = {};
  if (!load("ssid", (char*)w.sta.ssid, sizeof w.sta.ssid)) return false;
  load("pass", (char*)w.sta.password, sizeof w.sta.password);
  esp_wifi_set_config(WIFI_IF_STA, &w); memset(&w, 0, sizeof w); esp_wifi_connect();
  return true;
}

// ---------- Tailscale ----------
static microlink_t* ml = nullptr;
static const char* stateName() {
  if (!ml) return "waiting";
  switch (microlink_get_state(ml)) {
    case ML_STATE_CONNECTED: return "online"; case ML_STATE_NEEDS_LOGIN: return "log in"; case ML_STATE_AUTH_FAILED: return "refused";
    case ML_STATE_RECONNECTING: return "again..."; case ML_STATE_ERROR: return "error"; default: return "connecting";
  }
}
static bool tailscaleBegin() {
  microlink_config_t c = {}; c.device_name = "cyberdeck"; c.max_peers = CONFIG_ML_MAX_PEERS;      // no key: the login link makes one, kept in the flash
  ml = microlink_init(&c);
  return ml && microlink_start(ml) == ESP_OK;
}

struct Ask { std::string relay, token, text, answer; bool ok = false; std::atomic<bool> done{false}; };     // the task owns it until done
static Ask* asked = nullptr; static std::string relay, token;
// ---------- web requests over the tailnet, in their own task so the keyboard stays alive ----------
static SemaphoreHandle_t lock; static std::string answer, target; static int answers = 0; static volatile bool getting = false;
static void say(const std::string& s) { xSemaphoreTake(lock, portMAX_DELAY); answer = s; answers++; xSemaphoreGive(lock); Serial.printf("%s\n", s.c_str()); }
// Empty = fine, status 0 = no answer. host[:port]
static std::string request(const std::string& address, const std::string& head, const std::string& data, HttpAnswer& r) {
  std::string t = address; int port = 80; size_t a = t.find(':'); if (a != std::string::npos) { port = atoi(t.c_str() + a + 1); t.resize(a); }
  if (!ml || !microlink_is_connected(ml)) return "not online yet";
  uint32_t ip = microlink_parse_ip(t.c_str()); if (!ip) ip = microlink_resolve(ml, t.c_str());
  if (!ip) return "unknown host";
  if (!microlink_route_via(ml, ip)) return "no route";
  microlink_tcp_socket_t* s = microlink_tcp_connect(ml, ip, port, 15000);
  if (!s) return "no connection";
  std::string q = head + "Host: " + address + "\r\nConnection: close\r\n" + (data.empty() ? "" : "Content-Type: application/json\r\nContent-Length: " + std::to_string(data.size()) + "\r\n") + "\r\n" + data;
  char b[256]; int n;
  if (microlink_tcp_send(s, q.data(), q.size()) == ESP_OK) while ((n = microlink_tcp_recv(s, b, sizeof b, 8000)) > 0) if (r.feed(b, n)) break;
  microlink_tcp_close(s); return "";
}
static void getNow() {
  std::string t = target, path = "/"; size_t a = t.find('/');                                      // host[:port][/path]
  if (a != std::string::npos) { path = t.substr(a); t.resize(a); }
  uint32_t t0 = millis(); HttpAnswer h; std::string bad = request(t, "GET " + path + " HTTP/1.0\r\n", "", h);
  if (!bad.empty()) { say("GET: " + bad); return; }
  char r[64]; snprintf(r, sizeof r, "%s %uB %ums", h.status ? std::to_string(h.status).c_str() : "no answer", (unsigned)h.raw.size(), (unsigned)(millis() - t0)); say(r);
}
static void getTask(void*) { getNow(); getting = false; vTaskDelete(nullptr); }

static void routes(int n) {                                                // "routes" shows the first one, "routes 2" the next
  uint32_t net, via; uint8_t len; int all = 0; while (ml && microlink_get_route(ml, all, &net, &len, &via) == ESP_OK) all++;
  if (n < 1 || n > all || microlink_get_route(ml, n - 1, &net, &len, &via) != ESP_OK) { say(all ? std::to_string(all) + " routes" : "no routes"); return; }
  char ip[16], t[40]; microlink_ip_to_str(net, ip); snprintf(t, sizeof t, all > 1 ? "%s/%u %d:%d" : "%s/%u", ip, len, n, all); say(t);
}
// ---------- AI chat: one question at a time. The text never goes to the serial port. ----------
static std::string setting(const char* key) {
  nvs_handle_t h; char b[132] = ""; size_t n = sizeof b;
  if (nvs_open("vpn", NVS_READONLY, &h) == ESP_OK) { if (nvs_get_str(h, key, b, &n) != ESP_OK) b[0] = 0; nvs_close(h); }
  return b;
}
static bool saveSetting(const char* key, const std::string& v) {
  nvs_handle_t h; if (nvs_open("vpn", NVS_READWRITE, &h) != ESP_OK) return false;
  esp_err_t e = v.empty() ? nvs_erase_key(h, key) : nvs_set_str(h, key, v.c_str());
  bool ok = (e == ESP_OK || (v.empty() && e == ESP_ERR_NVS_NOT_FOUND)) && nvs_commit(h) == ESP_OK; nvs_close(h); return ok;
}
static void askNow(Ask& a) {
  if (a.relay == "fake") {
    delay(4000); a.ok = true;
    a.answer = "This is a test answer, there is no AI here. You wrote: \"" + a.text + "\"\n\nA long answer looks like this: scroll with Up and Down, or with PgUp and PgDn. Hungarian letters lose their accents: \xC3\xA1rv\xC3\xADzt\xC5\xB1r\xC5\x91.\nThe last line.";
    return;
  }
  a.ok = askRelay(a.text, a.token, a.answer,
    [&](const std::string& head, const std::string& data, HttpAnswer& h) { return request(a.relay, head, data, h); }, [] { return (uint32_t)millis(); }, [](uint32_t ms) { delay(ms); });
}
static void askTask(void*) { askNow(*asked); asked->done = true; vTaskDelete(nullptr); }
static Chat chat;
static bool ask(const std::string& text) {
  if (asked) return false;
  if (relay.empty()) { chat.add(Chat::NOTE, "Type /relay ADDRESS:PORT first, or /relay fake to try it."); return false; }
  asked = new Ask; asked->relay = relay; asked->token = token; asked->text = text;
  if (xTaskCreate(askTask, "ask", 6144, nullptr, 3, nullptr) != pdPASS) { delete asked; asked = nullptr; chat.add(Chat::NOTE, "No memory for that."); return false; }
  chat.thinking = true; chat.since = millis(); chat.add(Chat::ME, text); return true;
}

[[noreturn]] static void toMenu() { running = 0; esp_restart(); }
static void command(const std::string& s) {
  if (s.rfind("get ", 0) == 0) {
    if (!ml || !microlink_is_connected(ml)) say("not online yet"); else if (getting) say("busy");
    else { target = s.substr(4); getting = true; say("GET..."); if (xTaskCreate(getTask, "get", 5120, nullptr, 3, nullptr) != pdPASS) { getting = false; say("no memory"); } }
  }
  else if (s == "logout" && (asked || getting)) say("wait, still busy");               // that task uses the connection
  else if (s == "logout") { if (ml) microlink_destroy(ml); ml = nullptr; microlink_factory_reset(); say("logged out"); delay(1500); toMenu(); }
  else if (s.rfind("route", 0) == 0) routes(s.size() > 7 ? atoi(s.c_str() + 7) : 1);
  else if (s == "relay") say(relay.empty() ? "no relay" : relay);
  else if (s.rfind("relay ", 0) == 0) { std::string r = s == "relay off" ? "" : relayAddress(s.substr(6)); if (r.empty() && s != "relay off") say("bad address"); else if (!saveSetting("relay", r)) say("not saved"); else { relay = r; say(r.empty() ? "relay off" : "relay saved"); } }
  else if (s == "token") say(token.empty() ? "no token" : "token is set");
  else if (s.rfind("token ", 0) == 0) { std::string k = s == "token off" ? "" : s.substr(6); if (k.size() > 128 || k.find(' ') != std::string::npos) say("bad token"); else if (!secretSave("vpn", "token", k)) say("not saved"); else { token = k; say(k.empty() ? "token deleted" : "token saved"); } }
  else if (s == "menu") toMenu();
  else if (!s.empty()) say("get routes relay token");
}
static void typed(char c, std::string& line, bool talk = false) {
  if (c == '\r' || c == '\n') {
    std::string s = line;
    if (!talk || s[0] == '/') { line.clear(); command(talk ? s.substr(1) : s); }
    else if (s.find_first_not_of(' ') != std::string::npos && ask(s)) line.clear();                    // not sent: the text stays
  }
  else if (c == 8 || c == 127) { if (!line.empty()) line.pop_back(); }
  else if (c >= 32 && c < 127 && line.size() < (talk ? 500 : 160)) line += c;
}

static VpnView* view;
static void keepQr(esp_qrcode_handle_t q) {
  int n = view->qrSize = esp_qrcode_get_size(q); view->qr.assign(n * n, false);
  for (int i = 0; i < n * n; i++) view->qr[i] = esp_qrcode_get_module(q, i % n, i / n);
}

void vpnRun(OledScreen& screen, Board& board) {
  running = RUNNING; lock = xSemaphoreCreateMutex(); mark("start");
  esp_log_level_set("*", ESP_LOG_INFO); esp_log_level_set("NimBLE", ESP_LOG_WARN);
  bool known = wifiBegin(); mark("wifi on");
  bleBegin(); mark("bluetooth on");
  relay = setting("relay"); token = secretLoad("vpn", "token"); chat.msgs.reserve(Chat::MAX_MSGS + 1); bool talk = false, first = true; int told = 0; Repeater repeater;
  VpnView v; view = &v; Button button; Mem last = memory();
  static char url[MICROLINK_AUTH_URL_MAX]; std::string shown, serial; bool caps = false, wasOnline = false, wasUp = false;
  uint32_t drawn = 0, noted = 0, retry = millis(), joined = 0;
  auto back = [&] { if (!v.input.empty()) v.input.clear(); else if (talk) talk = false; else toMenu(); };
  // With a passphrase: nothing of Tailscale starts before it is right.
  static LockApp gate; static VpnApp title; bool closed = lockInfo().on; if (closed) { gate.ask(&title); gate.begin(board, millis()); }
  auto press = [&](const Key& k) {
    if (closed) { if (!gate.key(board, k, millis()) && (k.code == KEY_ESC || k.code == KEY_BACK)) toMenu(); return; }
    if (k.code == KEY_ESC) back(); else if (k.code == KEY_TAB) talk = !talk; else if (talk && chat.key(k.code)) return;
    else typed(k.code == KEY_ENTER || k.code == 0x58 ? '\n' : k.code == KEY_BACK ? 8 : k.ch, v.input, talk);
  };
  for (;;) {
    uint32_t now = millis(); HidEvents ev;
    while (Serial.available()) typed(Serial.read(), serial);
    for (int n = 0; n < 40 && bleNext(ev); n++, ev = HidEvents()) {
     for (int i = 0; i < ev.nMedia; i++) if (ev.media[i] == 0xC0224 || ev.media[i] == 0xC0223) toMenu();      // "Back" and "Home" keys
     static bool rightWas = false; bool right = ev.pointer && ev.buttons & 2; if (right && !rightWas) { if (closed) toMenu(); back(); } if (ev.pointer) rightWas = right;      // right touchpad button = Esc
     if (ev.pointer && ev.wheel && talk) chat.scroll(-ev.wheel);
     for (int i = 0; i < ev.nKeys; i++) {
      Key k; k.code = ev.keys[i]; if (k.code == 0x39) { caps = !caps; continue; }
      k.ch = hidChar(k.code, ev.mods & 0x22, caps); if (closed) { k.ctrl = ev.mods & 0x9D; if (k.ch < 32) k.ch = 0; } press(k); repeater.press(k, now);
     }
    }
    if (repeater.on) repeater.check(bleHeld(repeater.key.code));
    if (repeater.due(now) && repeater.key.code != KEY_ESC && repeater.key.code != KEY_ENTER && repeater.key.code != KEY_TAB) press(repeater.key);
    Button::Event e = button.update(digitalRead(0) == LOW, now);
    if (e == Button::LONG) toMenu();
    if (closed) { gate.tick(board, now); if (gate.passed) { closed = false; gate.end(board); token = secretLoad("vpn", "token"); mark("unlocked"); } }
    if (e == Button::CLICK && !closed) { if (v.qrSize) v.showQr = !v.showQr; else talk = !talk; }
    if (asked && asked->done) { mark("chat answer"); chat.thinking = false; chat.add(asked->ok ? Chat::AI : Chat::NOTE, asked->answer); if (!asked->ok && v.input.empty()) v.input = asked->text; delete asked; asked = nullptr; }

    if (wifiUp && !wasUp) { mark("wifi joined"); joined = now; } wasUp = wifiUp;
    if (wifiUp) retry = now; else if (known && wifiReason && now - retry > 8000) { retry = now; esp_wifi_connect(); }
    v.kb = bleKeyboard();
    // The keyboard first: connecting it needs memory for a moment.
    if (wifiUp && !ml && !closed && now - joined > 2000 && (v.kb.link == LINK_READY || now - joined > 15000)) { mark("tailscale"); if (!tailscaleBegin()) { problem = "no memory"; say("no memory"); delay(3000); toMenu(); } mark("ts started"); }
    v.online = ml && microlink_is_connected(ml); if (v.online != wasOnline) mark(v.online ? "ts online" : "ts lost"); wasOnline = v.online;
    if (v.online && first) { first = false; talk = true; }                       // the chat opens by itself, once
    if (now - noted > 10000) { noted = now; Mem m = memory(); if (m.low != last.low) mark(stage); last = m; }
    if (now - drawn > (talk ? 80 : 200)) {
      drawn = now; Mem m = memory(); v.freeK = m.free / 1024; v.bigK = m.big / 1024; v.lowK = m.low / 1024; v.state = stateName();
      char t[40];
      if (!known) v.address = "No Wi-Fi saved";
      else if (!wifiUp) { snprintf(t, sizeof t, wifiReason ? "No Wi-Fi (%d)" : "Joining Wi-Fi", wifiReason); v.address = t; }
      else if (ml && microlink_get_vpn_ip(ml)) { char ip[16]; microlink_ip_to_str(microlink_get_vpn_ip(ml), ip); v.address = ip; }
      else v.address = "Wi-Fi ok";
      v.direct = v.relay = 0; microlink_peer_info_t p;
      if (v.online) for (int i = 0; i < microlink_get_peer_count(ml); i++) if (microlink_get_peer_info(ml, i, &p) == ESP_OK) { if (p.direct_path) v.direct++; else if (p.online) v.relay++; }
      if (ml && microlink_get_auth_url(ml, url, sizeof url) == ESP_OK) {
        if (shown != url) {
          shown = url; v.showQr = true; Serial.printf("\nOpen this link and log in to add the deck:\n  %s\n\n", url);
          esp_qrcode_config_t c = ESP_QRCODE_CONFIG_DEFAULT(); c.display_func = keepQr; c.max_qrcode_version = 6; c.qrcode_ecc_level = ESP_QRCODE_ECC_LOW; esp_qrcode_generate(&c, url);
        }
      } else if (v.qrSize) { v.qrSize = 0; v.qr.clear(); shown.clear(); }
      xSemaphoreTake(lock, portMAX_DELAY); v.answer = answer; int count = answers; xSemaphoreGive(lock);
      if (count != told) { told = count; if (talk) chat.add(Chat::NOTE, v.answer); }
      if (closed && v.kb.link != LINK_PASSKEY) { screen.clear(); gate.draw(board, screen, now); }
      else if (talk && !v.qrSize && v.kb.link != LINK_PASSKEY) chat.draw(screen, v.online ? "" : v.state, v.input, !relay.empty(), now); else drawVpn(screen, v, now);
      screen.show();
    }
    delay(10);
  }
}
