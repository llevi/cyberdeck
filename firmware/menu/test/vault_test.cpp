// The passphrase lock without a board. See vault.sh.
#include "../src/core/vault.h"
#include <chrono>
#include <map>
#include <stdio.h>
#include <stdlib.h>
static int n = 0;
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } n++; } while (0)
struct Mem : VaultStore {
  std::map<std::string, std::string> m; uint32_t skip = 0; bool broken = false;
  std::string load(const char* k) override { return m.count(k) ? m[k] : ""; }
  bool save(const char* k, const std::string& d) override { if (broken) return false; if (d.empty()) m.erase(k); else m[k] = d; return true; }
  void random(uint8_t* to, size_t c) override { while (c--) *to++ = rand(); }
  uint32_t ms() override { static auto t0 = std::chrono::steady_clock::now(); return skip + std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count(); }
};
static void finish(Vault& v) { int last = -1; while (v.percent() >= 0) { CHECK(v.percent() >= last && v.percent() <= 100); last = v.percent(); v.work(20); } }
int main(int argc, char** a) {
  if (argc == 4) { std::string salt = "0123456789abcdef"; Pbkdf2 k; k.start(a[1], (const uint8_t*)salt.data(), atoi(a[2])); while (!k.done()) k.run(atoi(a[3])); uint8_t r[32]; k.result(r); for (uint8_t x : r) printf("%02x", x); printf("\n"); return 0; }
  Mem s; std::string box, box2, t; Vault v(s); v.begin(); CHECK(!v.on() && !v.open() && !v.seal("a", "b", box) && !v.tryOpen("x") && !v.make(""));
  CHECK(v.make("milk")); CHECK(!v.make("other") && !v.tryOpen("milk")); finish(v); CHECK(v.result == Vault::OK && v.on() && v.open() && s.m["key"].size() == Vault::RECORD && !s.m.count("wrong"));
  CHECK(v.seal("files/pass", "se cret", box) && box.size() == 7 + Vault::EXTRA && box.find("se cret") == std::string::npos); CHECK(v.seal("files/pass", "se cret", box2) && box != box2); CHECK(v.unseal("files/pass", box, t) && t == "se cret"); CHECK(!v.unseal("vpn/token", box, t)); CHECK(v.seal("e", "", box2) && v.unseal("e", box2, t) && t.empty()); CHECK(!v.unseal("e", "short", t));
  for (size_t i = 0; i < box.size(); i++) { std::string x = box; x[i] ^= 1 << rand() % 8; CHECK(!v.unseal("files/pass", x, t)); }
  v.close(); CHECK(!v.open() && v.on() && !v.unseal("files/pass", box, t) && !v.make("new"));
  auto attempt = [&](Vault& x, const char* p) { CHECK(x.tryOpen(p)); CHECK(!x.open()); finish(x); return x.result == Vault::OK && x.open(); };
  // a restart; wrong ones; the waiting time grows, and a restart or a pulled plug does not make it shorter
  Vault w(s); w.begin(); CHECK(w.on() && !w.open()); CHECK(!attempt(w, "milk ") && !attempt(w, "Milk") && w.wait() == 0 && !w.unseal("files/pass", box, t)); CHECK(attempt(w, "milk") && w.unseal("files/pass", box, t) && t == "se cret" && !s.m.count("wrong")); w.close();
  for (int i = 0; i < 3; i++) CHECK(!attempt(w, "no")); CHECK(w.wait() >= 29 && w.wait() <= 30 && !w.tryOpen("milk")); { Vault r(s); r.begin(); CHECK(r.wait() >= 29 && !r.tryOpen("milk")); }
  uint32_t want[] = {30, 60, 300, 900, 1800, 3600, 3600, 3600}; for (uint32_t x : want) { CHECK(w.wait() <= x && w.wait() + 2 > x); s.skip += (x - 2) * 1000; CHECK(w.wait() > 0); s.skip += 3000; CHECK(w.wait() == 0); s.skip += 50000000; CHECK(w.wait() == 0); CHECK(!attempt(w, "no")); }
  { Vault r(s); r.begin(); CHECK(r.tries() == 11); s.skip += 3601000; CHECK(r.tryOpen("no")); r.work(1); } { Vault r(s); r.begin(); CHECK(r.tries() == 12); }                  // power off in the middle counts
  s.skip += 3601000; CHECK(attempt(w, "milk") && w.wait() == 0);
  s.broken = true; w.close(); CHECK(!w.tryOpen("milk") && w.result == Vault::FAILED); s.broken = false; CHECK(attempt(w, "milk"));
  // another passphrase: the secrets stay readable, the old one does not work any more
  std::string old = s.m["key"]; CHECK(w.make("correct horse battery")); finish(w); CHECK(w.result == Vault::OK && w.unseal("files/pass", box, t) && s.m["key"] != old); w.close(); CHECK(!attempt(w, "milk") && attempt(w, "correct horse battery") && w.unseal("files/pass", box, t) && t == "se cret");
  s.broken = true; CHECK(w.make("lost")); finish(w); CHECK(w.result == Vault::FAILED && w.open()); s.broken = false; w.close(); CHECK(attempt(w, "correct horse battery"));
  // a damaged record, also with fewer rounds written into it
  std::string good = s.m["key"]; for (int i : {0, 15, 21, 40, 79}) { s.m["key"] = good; s.m["key"][i] ^= 1; Vault r(s); r.begin(); CHECK(!attempt(r, "correct horse battery")); s.m.erase("wrong"); }
  s.m["key"] = good; s.m["key"][16] ^= 1; { Vault r(s); r.begin(); CHECK(!attempt(r, "correct horse battery")); s.m.erase("wrong"); } s.m["key"] = good.substr(1); { Vault r(s); r.begin(); CHECK(!r.on()); } s.m["key"] = good;
  uint32_t rounds; memcpy(&rounds, &good[16], 4); CHECK(rounds >= 20000); w.forget(); CHECK(!w.on() && !w.open() && s.m.empty() && !w.unseal("files/pass", box, t)); CHECK(w.make("milk")); finish(w); CHECK(w.open() && !w.unseal("files/pass", box, t));       // a new master key
  printf("OK: lock, %d checks, %u rounds here\n", n, rounds);
}
