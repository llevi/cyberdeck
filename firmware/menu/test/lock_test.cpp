// src/lock.cpp with a fake NVS: nothing else in there may get lost, and no old secret may stay. See vault.sh.
#include "../src/lock.cpp"
Flash flash; const microlink_key_guard_t* microlink_key_guard = nullptr; static int n = 0;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } n++; } while (0)
static bool seen(const std::string& s) { for (auto& o : flash.old) if (o.find(s) != std::string::npos) return true; return false; }
static void start() { lockScrub(); lockBegin(); }
static bool run() { while (lockInfo().percent >= 0) lockWork(); return lockInfo().good; }
static bool open(const char* p) { return lockTry(p) && run(); }
int main() {
  std::string k1(32, 'A'), k2(32, 'B'), k3(32, 'C'), key(32, 0); nvs_handle_t h;
  auto fill = [&] { flash = Flash(); nvs_open("nimble_bond", NVS_READWRITE, &h); nvs_set_blob(h, "our_sec_1", "pair\0ing", 8); nvs_open("net", NVS_READWRITE, &h); nvs_set_str(h, "ssid", "Home"); nvs_set_str(h, "pass", "wifi pass"); nvs_set_str(h, "empty", ""); nvs_open("mix", NVS_READWRITE, &h); nvs_set_u8(h, "a", 200); nvs_set_i8(h, "b", -5); nvs_set_u16(h, "c", 60000); nvs_set_i16(h, "d", -30000); nvs_set_u32(h, "e", 4000000000u); nvs_set_i32(h, "f", -2000000000); nvs_set_u64(h, "g", 1ull << 63); nvs_set_i64(h, "h", -5000000000ll); nvs_set_blob(h, "none", "", 0);
    nvs_open("files", NVS_READWRITE, &h); nvs_set_str(h, "url", "https://box"); nvs_set_str(h, "user", "deck"); nvs_set_str(h, "pass", "box-secret"); nvs_open("vpn", NVS_READWRITE, &h); nvs_set_str(h, "relay", "1.2.3.4:5"); nvs_set_str(h, "token", "chat-secret"); nvs_open("microlink", NVS_READWRITE, &h); nvs_set_blob(h, "machine_pri", k1.data(), 32); nvs_set_blob(h, "wg_private", k2.data(), 32); nvs_set_blob(h, "disco_pri", k3.data(), 32); nvs_set_blob(h, "wg_public", "public", 6); microlink_key_guard = nullptr; };
  auto secrets = [&] { return seen("box-secret") || seen("chat-secret") || seen(k1) || seen(k2) || seen(k3); };
  auto good = [&] { CHECK(secretLoad("files", "pass") == "box-secret" && secretLoad("vpn", "token") == "chat-secret"); const char* names[] = {"machine_pri", "wg_private", "disco_pri"}; std::string* ks[] = {&k1, &k2, &k3}; for (int i = 0; i < 3; i++) { std::string b = flash.m["microlink"][names[i]].v; CHECK(b.size() == 60 && microlink_key_guard && microlink_key_guard->open(names[i], (const uint8_t*)b.data(), (uint8_t*)&key[0]) && key == *ks[i]); } };
  fill(); start(); CHECK(!lockInfo().on && !microlink_key_guard && !flash.erases && secretLoad("files", "pass") == "box-secret"); CHECK(secretSave("files", "pass", "x") && secretLoad("files", "pass") == "x" && secretSave("files", "pass", "box-secret"));
  auto before = flash.m; CHECK(lockMake("milk") && run() && lockInfo().on && lockInfo().open); good(); CHECK(secrets());        // still in the old cells: that is why it restarts
  start(); CHECK(flash.erases == 1 && !secrets() && !lockInfo().open && lockInfo().on); start(); CHECK(flash.erases == 1);
  for (auto& s : before) for (auto& v : s.second) { bool secret = (s.first == "files" && v.first == "pass") || (s.first == "vpn" && v.first == "token") || (s.first == "microlink" && v.second.v.size() == 32); CHECK(secret || (flash.m[s.first].count(v.first) && flash.m[s.first][v.first] == v.second)); }      // everything else is the same
  CHECK(secretLoad("files", "pass").empty() && secretLoad("vpn", "token").empty() && !secretSave("files", "pass", "new")); uint8_t box[60]; CHECK(microlink_key_guard && !microlink_key_guard->seal("wg_private", (const uint8_t*)k1.data(), box)); CHECK(!open("no") && open("milk")); good();
  CHECK(secretSave("files", "pass", "other") && secretLoad("files", "pass") == "other" && !seen("other") && secretSave("files", "pass", "") && secretLoad("files", "pass").empty() && secretSave("files", "pass", "box-secret"));
  std::string was = flash.m["lock"]["key"].v; CHECK(lockMake("tea") && run()); CHECK(seen(was)); start(); CHECK(!seen(was) && flash.erases == 2 && !open("milk") && open("tea")); good(); lockClose(); CHECK(secretLoad("files", "pass").empty());
  lockForget(); CHECK(!lockInfo().on && flash.m["microlink"].empty()); start(); CHECK(flash.erases == 3 && !lockInfo().on && !microlink_key_guard && secretLoad("files", "pass").empty() && flash.m["net"]["ssid"].v == std::string("Home", 5) && !flash.m["files"].count("pass#") && !flash.m.count("lock"));
  // the power goes away after every possible write: nothing is lost, and the next unlock finishes the work
  for (int w = 0; w < 30; w++) {
    fill(); start(); flash.writesLeft = w; bool made = lockMake("milk") && run(); flash.writesLeft = -1; (void)made; start();
    if (!lockInfo().on) { CHECK(secretLoad("files", "pass") == "box-secret" && secretLoad("vpn", "token") == "chat-secret"); continue; }
    CHECK(open("milk")); good(); start(); CHECK(!secrets() && open("milk")); good(); CHECK(flash.m["nimble_bond"].size() == 1);
  }
  printf("OK: lock and memory, %d checks\n", n);
}
