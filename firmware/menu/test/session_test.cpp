// Time runs 20 times faster here. See session.sh.
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include "../src/core/webdav.h"
#include "../src/core/app.h"
using namespace std::chrono;
static uint32_t millis() { static auto t0 = steady_clock::now(); return duration_cast<microseconds>(steady_clock::now() - t0).count() / 50; }
static void delay(int ms) { std::this_thread::sleep_for(microseconds(ms * 50)); }
struct Sem { std::mutex m; std::condition_variable c; bool on = false; } sem; static Sem* wake = &sem;
#define portMAX_DELAY 0xffffffffu
#define pdMS_TO_TICKS(x) (x)
static bool xSemaphoreTake(Sem* s, uint32_t ms) { std::unique_lock<std::mutex> l(s->m); auto ok = [&] { return s->on; }; if (ms == portMAX_DELAY) s->c.wait(l, ok); else if (!s->c.wait_for(l, microseconds((uint64_t)ms * 50), ok)) return false; s->on = false; return true; }
static void xSemaphoreGive(Sem* s) { { std::lock_guard<std::mutex> l(s->m); s->on = true; } s->c.notify_one(); }
static std::recursive_mutex mutex_; static void* mutex = &mutex_; struct Lock { Lock() { mutex_.lock(); } ~Lock() { mutex_.unlock(); } };
static NetInfo info; static std::string newSsid, newPassword; static bool install = false, forSdr = false; static volatile bool busy = false, wanted = false, stop = false;
static std::atomic<bool> online{false}, joinFails{false}; static std::atomic<int> checksDone{0};
enum { WL_CONNECTED, WL_LOST, WIFI_OFF };
struct { int status() { return online ? WL_CONNECTED : WL_LOST; } void disconnect(bool) { online = false; } void mode(int) {} } WiFi;
struct { template <class... A> void printf(const char*, A...) {} } Serial;
struct Preferences { bool begin(const char*, bool = false) { return true; } void clear() {} void putString(const char*, const char*) {} void end() {} };
static void memory(const char*) {}
static const char* join() { for (int i = 0; i < 20; i++) { if (stop) return "stopped"; delay(20); } if (joinFails) return "no such network"; online = true; return nullptr; }
static const char* installNow(bool) { return nullptr; }
static const char* check(bool) { for (int i = 0; i < 10; i++) { if (stop) return "stopped"; delay(20); } checksDone++; Lock l; info.state = NET_FOUND; return nullptr; }
#define MALLOC_CAP_INTERNAL 1
#define MALLOC_CAP_8BIT 2
static uint32_t heap_caps_get_free_size(uint32_t) { return 90000; } static uint32_t heap_caps_get_minimum_free_size(uint32_t) { return 60000; } static void heap_caps_monitor_local_minimum_free_size_start() {} static void heap_caps_monitor_local_minimum_free_size_stop() {}
static int esp_crt_bundle_attach(void*) { return 0; }
static LockInfo lockInfo() { return LockInfo(); } static std::string secretLoad(const char*, const char*) { return ""; } static bool secretSave(const char*, const char*, const std::string&) { return true; }
#include "session_part.h"
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); fflush(stdout); _exit(1); } n++; } while (0)
static int n = 0;
template <class F> static bool soon(F f, int ms = 60000) { uint32_t t = millis(); while (!f()) { if (millis() - t > (uint32_t)ms) return false; delay(5); } return true; }
int main() {
  std::thread(netTask, nullptr).detach(); auto state = [] { return filesInfo().state; }; auto over = [&] { return state() == FILE_ERROR || state() == FILE_DONE; };
  filesServer("http://127.0.0.1:9/", "", ""); FileJob j; j.path = "/";                      // nobody listens there: a quick error
  auto job = [&] { filesStart(j); CHECK(soon(over)); CHECK(state() == FILE_ERROR); filesAck(); };
  job(); CHECK(online); CHECK(busy); job(); CHECK(online);                                 // the second one needs no new join
  filesStop(); CHECK(soon([] { return !busy; })); CHECK(!online);
  job(); CHECK(soon([] { return !busy; }, 400000)); CHECK(!online); job();                  // 5 minutes later Wi-Fi is off, and the next job joins again
  online = false; filesStart(j); delay(1000); online = true; CHECK(soon(over)); CHECK(filesInfo().problem != "Wi-Fi is gone"); filesAck();
  online = false; filesStart(j); CHECK(soon(over)); CHECK(filesInfo().problem == "Wi-Fi is gone"); filesAck(); filesStop();
  joinFails = true; filesStart(j); CHECK(soon(over)); CHECK(filesInfo().problem == "no such network"); filesAck(); CHECK(soon([] { return !busy; })); joinFails = false; job(); filesStop();
  srand(5);
  for (int i = 0; i < 600; i++) {
    int r = rand() % 5; filesStart(j); delay(rand() % 700);
    if (r == 0) { filesStop(); CHECK(state() == FILE_IDLE); }
    else if (r == 1) { filesStop(); filesStart(j); CHECK(soon(over)); filesAck(); }
    else if (r == 2) { filesStop(); int c = checksDone; netStart(false, false); CHECK(soon([&] { return checksDone > c; })); CHECK(state() == FILE_IDLE); netStop(); }
    else if (r == 3) { filesStop(); netStart(false, false); delay(rand() % 300); netStop(); filesStart(j); CHECK(soon(over)); filesAck(); }
    else { CHECK(soon(over)); filesAck(); }
  }
  filesStop(); CHECK(soon([] { return !busy; })); CHECK(!online && state() == FILE_IDLE);
  printf("OK: session, %d checks\n", n); fflush(stdout); _exit(0);
}
