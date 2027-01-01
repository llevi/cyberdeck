#include "core/webdav.h"
#undef INADDR_NONE                   // Arduino has a constant with this name
#include "net.h"
#include <Arduino.h>
#include <Preferences.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_http_client.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>
#include "core/update.h"
#include "lock.h"
#include "core/version.h"

// From ESP-IDF; an Arduino library has another file with the name of its header.
extern "C" esp_err_t esp_crt_bundle_attach(void* conf);
// The deck never opens its own Wi-Fi network, so that part is not in the build. Arduino asks for it anyway and accepts "none".
extern "C" esp_netif_t* esp_netif_create_default_wifi_ap(void) { return nullptr; }

// The certificate of the server is checked. Who can write to this repo decides what the decks install.
// "main" must only get tested versions: every deck sees them.
static const char* BASE = "https://raw.githubusercontent.com/llevi/cyberdeck/main/ota/";
static const char* BOARD = "heltec-v3";

static SemaphoreHandle_t mutex, wake;
struct Lock { Lock() { xSemaphoreTake(mutex, portMAX_DELAY); } ~Lock() { xSemaphoreGive(mutex); } };
static NetInfo info;                       // these four: only with Lock
static std::string password, newSsid, newPassword;
static UpdateInfo found;
static volatile bool stop = false, wanted = false, install = false, forSdr = false, busy = false;

// Three programs fit in the flash: menu A, menu B and the SDR (only in the layout since 1.8). The menu must never update itself into the SDR place.
static const esp_partition_t* app(esp_partition_subtype_t t) { return esp_partition_find_first(ESP_PARTITION_TYPE_APP, t, nullptr); }
static const esp_partition_t* sdrPlace() { return app(ESP_PARTITION_SUBTYPE_APP_OTA_2); }
static const esp_partition_t* menuPlace() { return app(esp_ota_get_running_partition()->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0 ? ESP_PARTITION_SUBTYPE_APP_OTA_1 : ESP_PARTITION_SUBTYPE_APP_OTA_0); }
SdrInfo sdrInfo() {
  SdrInfo i; esp_app_desc_t d; const esp_partition_t* p = sdrPlace(); i.place = p;
  if (p && esp_ota_get_partition_description(p, &d) == ESP_OK) { d.version[sizeof d.version - 1] = 0; i.version = d.version; if (i.version.empty()) i.version = "?"; }
  return i;
}

// Do not let Arduino accept a new version before we know that it works (see netConfirm).
extern "C" bool verifyRollbackLater() { return true; }
void netConfirm() {
  esp_ota_img_states_t s;
  if (esp_ota_get_state_partition(esp_ota_get_running_partition(), &s) == ESP_OK && s == ESP_OTA_IMG_PENDING_VERIFY) {
    esp_ota_mark_app_valid_cancel_rollback();
    Serial.println("New version works: keeping it.");
  }
}

// The SDR never confirms itself, so the bootloader takes it for a bad update: the next restart, for any reason, is the menu again.
std::string sdrStart() {
  const esp_partition_t* p = sdrPlace(); if (!p) return "No place for it";
  netConfirm();
  if (esp_ota_set_boot_partition(p) != ESP_OK) return "The SDR is damaged";      // checks the whole program first
  Serial.println("Starting the SDR."); Serial.flush(); esp_restart();
}

// Memory is tight with Bluetooth, Wi-Fi and TLS together: show it on the serial port.
static void memory(const char* when) {
  Serial.printf("[update] %s: %u bytes free, lowest so far %u, biggest piece %u, stack left %u\n", when, (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap(), (unsigned)uxTaskGetStackHighWaterMark(nullptr));
}
static void setState(NetState s) { Lock l; info.state = s; }

static const char* join() {
  std::string ssid, pass; bool fresh;
  { Lock l; fresh = !newSsid.empty(); ssid = fresh ? newSsid : info.ssid; pass = fresh ? newPassword : password; }
  if (ssid.empty()) return "no Wi-Fi saved";
  WiFi.persistent(false);                  // the Wi-Fi library must not keep its own copy
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid.c_str(), pass.empty() ? nullptr : pass.c_str());
  uint32_t t = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (stop) return "stopped";
    if (millis() - t > 20000) return WiFi.status() == WL_NO_SSID_AVAIL ? "network not found" : "check the password";
    delay(50);
  }
  if (fresh) {
    Preferences p;
    bool ok = p.begin("net") && p.putString("ssid", ssid.c_str()) && (pass.empty() ? (p.remove("pass"), true) : p.putString("pass", pass.c_str()) > 0);
    p.end();
    Lock l;
    info.ssid = ssid; password = pass; newSsid.clear(); newPassword.clear();
    if (!ok) return "can't save Wi-Fi";
  }
  return nullptr;
}

// Reads a file from GitHub piece by piece. take() returns nullptr or a problem.
template <class Take> static const char* get(const std::string& file, int64_t limit, Take take) {
  std::string url = BASE + file;
  esp_http_client_config_t c = {};
  c.url = url.c_str();
  c.crt_bundle_attach = esp_crt_bundle_attach;
  c.timeout_ms = 10000;
  c.buffer_size = 4096;
  c.disable_auto_redirect = true;
  esp_http_client_handle_t h = esp_http_client_init(&c);
  if (!h) return "out of memory";
  const char* problem = nullptr;
  if (esp_http_client_open(h, 0) != ESP_OK) problem = "can't reach GitHub";
  else {
    int64_t length = esp_http_client_fetch_headers(h);
    int status = esp_http_client_get_status_code(h);
    if (status != 200) problem = status == 404 ? "no update file" : "GitHub error";
    else if (length > limit) problem = "file too big";
    uint8_t* part = problem ? nullptr : (uint8_t*)malloc(4096);
    if (!problem && !part) problem = "out of memory";
    int64_t total = 0;
    while (!problem) {
      if (stop) { problem = "stopped"; break; }
      int n = esp_http_client_read(h, (char*)part, 4096);
      if (n < 0) problem = "connection lost";
      else if (n == 0) { if (!esp_http_client_is_complete_data_received(h)) problem = "connection lost"; break; }
      else if ((total += n) > limit) problem = "file too big";
      else problem = take(part, n);
    }
    free(part);
  }
  memory("transfer");
  esp_http_client_cleanup(h);
  return problem;
}

static std::string installed(bool sdr) { return sdr ? sdrInfo().version : DECK_VERSION; }
static bool better(const std::string& v, bool sdr) { int n[3]; std::string old = installed(sdr); return isNewer(v, sdr && !versionNumbers(old, n) ? "0" : old); }

static const char* check(bool sdr) {
  const esp_partition_t* place = sdr ? sdrPlace() : menuPlace();
  if (!place) return "no space";
  setState(NET_CHECK);
  std::string text;
  if (const char* p = get(sdr ? "sdr.json" : "version.json", 1000, [&](uint8_t* d, int n) -> const char* { text.append((char*)d, n); return nullptr; })) return p;
  UpdateInfo u;
  if (const char* p = readUpdate(text, BOARD, place->size, u)) return p;
  Lock l;
  found = u;
  info.version = u.version;
  info.state = better(u.version, sdr) ? NET_FOUND : NET_SAME;
  return nullptr;
}

// Writes to the other menu area, or to the SDR area. The running program is not touched, so stopping is always safe.
static const char* installNow(bool sdr) {
  UpdateInfo u;
  { Lock l; u = found; info.percent = 0; info.state = NET_INSTALL; }
  if (!better(u.version, sdr) || u.file.rfind(sdr ? "esp-sdr-" : "deck-menu-", 0) != 0) return "nothing to install";
  const esp_partition_t* place = sdr ? sdrPlace() : menuPlace();
  esp_ota_handle_t ota = 0;
  if (!place || esp_ota_begin(place, OTA_WITH_SEQUENTIAL_WRITES, &ota) != ESP_OK) return "can't write";
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);
  uint32_t total = 0;
  const char* problem = get(u.file, u.size, [&](uint8_t* d, int n) -> const char* {
    mbedtls_sha256_update(&sha, d, n);
    if (esp_ota_write(ota, d, n) != ESP_OK) return "can't write";
    total += n;
    { Lock l; info.percent = (uint64_t)total * 100 / u.size; }
    delay(1);
    return nullptr;
  });
  uint8_t sum[32]; char hex[65];
  mbedtls_sha256_finish(&sha, sum);
  mbedtls_sha256_free(&sha);
  for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", sum[i]);
  if (!problem && (total != u.size || u.sha256 != hex)) problem = "file is damaged";
  if (!problem && stop) problem = "stopped";
  if (problem) { esp_ota_abort(ota); return problem; }
  if (esp_ota_end(ota) != ESP_OK) return "file is damaged";              // also checks the image itself
  if (!sdr && esp_ota_set_boot_partition(place) != ESP_OK) return "can't switch";
  setState(NET_DONE);
  return nullptr;
}

// ---------- Files: one job after the other, Wi-Fi stays on in between ----------
static FilesInfo filesNow; static std::string filesPass, filesText; static FileJob filesJob; static DavList filesList;     // only with Lock
static bool filesWanted = false, filesMode = false, session = false;
static const char* fileWork(const FileJob& j, DavList& list, std::string& text, bool& exists) {
  DavServer s; { Lock l; if (const char* p = davParse(filesNow.url, filesNow.user, filesPass, s)) return p; }
  davTrust = esp_crt_bundle_attach;
  struct Watch {                                                           // the memory while the connection is open
    DavClient& c; enum : uint32_t { C = MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT }; Watch(DavClient& x) : c(x) { heap_caps_monitor_local_minimum_free_size_start(); }
    ~Watch() { unsigned now = heap_caps_get_free_size(C), low = heap_caps_get_minimum_free_size(C); heap_caps_monitor_local_minimum_free_size_stop(); Serial.printf("[files] free %u, lowest %u, tls %d\n", now, low, c.tlsError); Lock l; filesNow.freeK = now / 1024; filesNow.lowK = low / 1024; }
  };
  DavClient c(s, stop); Watch watch(c);
  if (j.op == FileJob::LIST) return c.list(j.path, list);
  if (j.op == FileJob::GET) return c.get(j.path, text, 16000);
  if (!j.force) if (const char* p = c.exists(j.path, exists)) return p;
  return exists ? nullptr : c.put(j.path, j.text);
}
static const char* filesSession() {
  for (uint32_t last = millis();;) {
    FileJob j; bool have = false;
    { Lock l;
      if (stop) { session = false; return nullptr; }
      if (filesWanted) { j = std::move(filesJob); filesJob = FileJob(); filesWanted = false; filesNow.state = FILE_WORK; have = true; }
      else if (millis() - last > 300000) { session = false; return nullptr; } }
    if (!have) { xSemaphoreTake(wake, pdMS_TO_TICKS(1000)); continue; }
    for (uint32_t t = millis(); WiFi.status() != WL_CONNECTED && millis() - t < 8000 && !stop;) delay(50);      // it joins again by itself
    DavList list; std::string text; bool exists = false; const char* p = WiFi.status() == WL_CONNECTED ? fileWork(j, list, text, exists) : "Wi-Fi is gone";
    memory("files");
    Lock l; last = millis();
    if (stop) continue;                                                    // nobody waits for this any more
    filesList = std::move(list); filesText = std::move(text); filesNow.problem = p ? p : ""; filesNow.state = p ? FILE_ERROR : exists ? FILE_EXISTS : FILE_DONE;
  }
}
void filesUnlock() { if (!mutex || lockInfo().percent >= 0) return; std::string p = secretLoad("files", "pass"); Lock l; filesPass = p; }
FilesInfo filesInfo() { Lock l; return filesNow; }
void filesServer(const std::string& u, const std::string& n, const std::string& w) {
  Preferences p; if (p.begin("files")) { p.clear(); p.putString("url", u.c_str()); p.putString("user", n.c_str()); p.end(); }
  secretSave("files", "pass", w);
  Lock l; filesNow.url = u; filesNow.user = n; filesPass = w;
}
void filesStart(const FileJob& j) {
  { Lock l; filesJob = j; filesWanted = true; filesNow.state = FILE_JOIN; filesNow.problem.clear(); if (!session || stop) { filesMode = true; busy = true; wanted = true; session = true; } }
  xSemaphoreGive(wake);
}
void filesTake(DavList& list, std::string& text) { Lock l; list = std::move(filesList); text = std::move(filesText); filesList = DavList(); filesText.clear(); filesNow.state = FILE_IDLE; }
void filesAck() { Lock l; filesList = DavList(); filesText.clear(); filesNow.state = FILE_IDLE; }
void filesStop() {
  { Lock l; filesWanted = false; filesJob = FileJob(); filesList = DavList(); filesText.clear(); filesNow.state = FILE_IDLE; if (!filesMode || !busy) return; wanted = false; stop = true; }
  xSemaphoreGive(wake);
}

static void netTask(void*) {
  for (;;) {
    xSemaphoreTake(wake, portMAX_DELAY);
    bool inst, sdr, files;
    { Lock l; if (!wanted) { busy = false; session = false; info.state = NET_IDLE; continue; } wanted = false; stop = false; inst = install; sdr = forSdr; files = session = filesMode; busy = true; info.problem.clear(); info.state = files ? NET_IDLE : NET_JOIN; }
    const char* problem = join();
    memory(problem ? "no Wi-Fi" : "Wi-Fi connected");
    if (files) {
      if (!problem) filesSession();
      else { Lock l; if (!stop) { filesWanted = false; filesNow.problem = problem; filesNow.state = FILE_ERROR; } if (!wanted) session = false; problem = nullptr; }
    } else if (!problem) problem = inst ? installNow(sdr) : check(sdr);
    if (problem) Serial.printf("[update] problem: %s\n", problem);
    WiFi.disconnect(true);
    WiFi.mode(WIFI_OFF);
    Lock l;
    if (!wanted) { newSsid.clear(); newPassword.clear(); }                // a wrong password is not kept
    if (problem) { info.problem = problem; info.state = stop ? NET_IDLE : NET_ERROR; }
    if (wanted) { if (!filesMode) info.state = NET_JOIN; session = filesMode; xSemaphoreGive(wake); }      // the session may have eaten the signal
    else session = false;
    busy = wanted;
  }
}

void netBegin() {
  mutex = xSemaphoreCreateMutex();
  wake = xSemaphoreCreateBinary();
  Preferences p;
  if (p.begin("net", true)) { info.ssid = p.getString("ssid", "").c_str(); password = p.getString("pass", "").c_str(); p.end(); }
  if (p.begin("files", true)) { filesNow.url = p.getString("url", "").c_str(); filesNow.user = p.getString("user", "").c_str(); p.end(); }
  filesPass = secretLoad("files", "pass");
  xTaskCreatePinnedToCore(netTask, "net", 12288, nullptr, 1, nullptr, 1);
}
NetInfo netInfo() { Lock l; return info; }
void netUse(const std::string& s, const std::string& p) { Lock l; newSsid = s; newPassword = p; }
void netForget() {
  Preferences p;
  if (p.begin("net")) { p.clear(); p.end(); }
  Lock l;
  password.clear(); info.ssid.clear();
}
void netStart(bool i, bool sdr) { { Lock l; install = i; forSdr = sdr; filesMode = false; busy = true; wanted = true; info.state = NET_JOIN; } xSemaphoreGive(wake); }
void netStop() { Lock l; wanted = false; stop = true; if (!busy) info.state = NET_IDLE; }
bool netBusy() { return busy; }
