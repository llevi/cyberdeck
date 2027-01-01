// The passphrase lock. A random master key encrypts the secrets (AES-256-GCM); the passphrase only encrypts the master key.
// PBKDF2-HMAC-SHA256 makes every guess slow. It runs in small pieces, so the screen stays alive. The PC test runs the same code.
#pragma once
#include <mbedtls/gcm.h>
#include <stdint.h>
#include <string.h>
#include <string>

#ifndef VAULT_MS
#define VAULT_MS 1500                                            // one try takes about this long on the board that made the passphrase
#endif

struct Sha {                                                     // only the inner step of SHA-256; the chip's own unit is slower for such short pieces
  uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  static uint32_t rot(uint32_t x, int n) { return x >> n | x << (32 - n); }
  void block(const uint32_t* in) {
    static const uint32_t K[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
      0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
      0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
      0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
    uint32_t w[16], a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], k = h[7]; memcpy(w, in, 64);
    for (int i = 0; i < 64; i++) {
      if (i > 15) { uint32_t x = w[(i + 1) & 15], y = w[(i + 14) & 15]; w[i & 15] += w[(i + 9) & 15] + (rot(x, 7) ^ rot(x, 18) ^ x >> 3) + (rot(y, 17) ^ rot(y, 19) ^ y >> 10); }
      uint32_t t = k + (rot(e, 6) ^ rot(e, 11) ^ rot(e, 25)) + ((e & f) ^ (~e & g)) + K[i] + w[i & 15], u = (rot(a, 2) ^ rot(a, 13) ^ rot(a, 22)) + ((a & b) ^ (a & c) ^ (b & c));
      k = g; g = f; f = e; e = d + t; d = c; c = b; b = a; a = t + u;
    }
    h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += k;
  }
};

class Pbkdf2 {                                                   // password up to 64 bytes, salt 16 bytes, result 32 bytes
 public:
  void start(const std::string& pass, const uint8_t* salt, uint32_t rounds) {
    uint32_t p[16] = {};
    for (size_t i = 0; i < pass.size() && i < 64; i++) p[i / 4] |= (uint32_t)(uint8_t)pass[i] << (24 - i % 4 * 8);
    for (auto& x : p) x ^= 0x36363636;
    in = Sha(); in.block(p);
    for (auto& x : p) x ^= 0x36363636 ^ 0x5c5c5c5c;
    out = Sha(); out.block(p); memset(p, 0, sizeof p);
    uint32_t m[16] = {}; for (int i = 0; i < 16; i++) m[i / 4] |= (uint32_t)salt[i] << (24 - i % 4 * 8);
    m[4] = 1; m[5] = 0x80000000; m[15] = (64 + 20) * 8; round(m); memcpy(sum, u, 32); left = rounds - 1; all = rounds;
  }
  void run(uint32_t n) { for (; n && left; n--, left--) { uint32_t m[16] = {}; memcpy(m, u, 32); m[8] = 0x80000000; m[15] = (64 + 32) * 8; round(m); for (int i = 0; i < 8; i++) sum[i] ^= u[i]; } }
  bool done() const { return !left; }
  int percent() const { return all ? (uint64_t)(all - left) * 100 / all : 0; }
  void result(uint8_t* key) const { for (int i = 0; i < 32; i++) key[i] = sum[i / 4] >> (24 - i % 4 * 8); }
  void wipe() { in = out = Sha(); memset(u, 0, 32); memset(sum, 0, 32); left = 0; }
 private:
  Sha in, out; uint32_t u[8], sum[8], left = 0, all = 0;
  void round(const uint32_t* m) { Sha a = in; a.block(m); uint32_t o[16] = {}; memcpy(o, a.h, 32); o[8] = 0x80000000; o[15] = (64 + 32) * 8; Sha b = out; b.block(o); memcpy(u, b.h, 32); }
};

struct VaultStore {                                              // where the locked master key and the counter of wrong tries stay
  virtual ~VaultStore() {}
  virtual std::string load(const char* name) = 0; virtual bool save(const char* name, const std::string& data) = 0;      // empty data = delete
  virtual void random(uint8_t* to, size_t n) = 0; virtual uint32_t ms() = 0;
};

class Vault {
 public:
  enum Result { NONE, OK, WRONG, FAILED };
  explicit Vault(VaultStore& s) : store(s) {}
  void begin() { record = store.load("key"); std::string w = store.load("wrong"); wrong = w.size() == 1 ? (uint8_t)w[0] : 0; waitFrom = store.ms(); open_ = false; }      // after a restart the whole wait starts again
  bool on() const { return record.size() == RECORD; }
  bool open() const { return open_; }
  int tries() const { return wrong; }
  uint32_t wait() const {                                         // seconds until the next try
    static const uint16_t W[] = {30, 60, 300, 900, 1800, 3600}; if (wrong < 3) return 0;
    uint32_t all = W[wrong - 3 < 5 ? wrong - 3 : 5] * 1000u, gone = store.ms() - waitFrom; if (gone >= all) { waitOver = wrong; }
    return waitOver == wrong ? 0 : (all - gone + 999) / 1000;
  }
  int percent() const { return job ? kdf.percent() : -1; }
  bool tryOpen(const std::string& pass) {
    if (job || !on() || wait()) return false;
    if (wrong < 255) wrong++;
    waitOver = -1; if (!store.save("wrong", std::string(1, wrong))) { result = FAILED; wrong--; return false; }      // counted before the answer: pulling the plug does not help
    uint32_t rounds; memcpy(&rounds, &record[16], 4); kdf.start(pass, (const uint8_t*)&record[0], rounds); job = OPEN; result = NONE; return true;
  }
  // The first passphrase, or another one (only while open: the master key stays the same).
  bool make(const std::string& pass) {
    if (job || (on() && !open_) || pass.empty()) return false;
    store.random(salt, 16); Pbkdf2 test; test.start("speed", salt, 4001); uint32_t t = store.ms(); while (store.ms() == t) {} t = store.ms(); int n = 0; do { test.run(200); n += 200; } while (n < 4000 && store.ms() - t < 400);
    t = store.ms() - t; rounds = (uint64_t)n * VAULT_MS / (t ? t : 1); if (rounds < 20000) rounds = 20000; if (rounds > 2000000) rounds = 2000000;
    kdf.start(pass, salt, rounds); job = MAKE; result = NONE; return true;
  }
  void work(uint32_t ms) {                                        // call it again and again
    if (!job) return;
    uint32_t t = store.ms(); do kdf.run(200); while (!kdf.done() && store.ms() - t < ms);
    if (!kdf.done()) return;
    uint8_t k[32]; kdf.result(k); kdf.wipe(); Job was = job; job = IDLE;
    if (was == OPEN) {
      std::string m; bool ok = crypt(false, k, head(record), record.substr(20), m) && m.size() == 32;
      if (ok) { memcpy(master, m.data(), 32); open_ = true; forgive(); result = OK; } else { result = WRONG; waitFrom = store.ms(); }
      clear(m);
    } else {
      if (!open_) store.random(master, 32);
      std::string r((char*)salt, 16), box; r.append((char*)&rounds, 4); std::string m((char*)master, 32); bool ok = crypt(true, k, head(r), m, box) && store.save("key", r + box); clear(m);
      if (ok) { record = r + box; open_ = true; forgive(); result = OK; } else { result = FAILED; if (!on()) close(); }
    }
    memset(k, 0, 32);
  }
  void close() { memset(master, 0, 32); open_ = false; }
  void forget() { close(); job = IDLE; kdf.wipe(); store.save("key", ""); record.clear(); forgive(); }
  // The name belongs to the secret: one secret can't be put in the place of another.
  bool seal(const std::string& name, const std::string& plain, std::string& box) { return open_ && crypt(true, master, name, plain, box); }
  bool unseal(const std::string& name, const std::string& box, std::string& plain) { return open_ && crypt(false, master, name, box, plain); }
  static void clear(std::string& s) { volatile char* p = s.empty() ? nullptr : &s[0]; for (size_t i = 0; i < s.size(); i++) p[i] = 0; s.clear(); }
  static constexpr size_t EXTRA = 28, RECORD = 16 + 4 + 32 + EXTRA;
  Result result = NONE;

 private:
  enum Job { IDLE, OPEN, MAKE } job = IDLE;
  VaultStore& store; std::string record; uint8_t master[32] = {}, salt[16]; uint32_t rounds = 0, waitFrom = 0; int wrong = 0; mutable int waitOver = -1; bool open_ = false; Pbkdf2 kdf;
  static std::string head(const std::string& r) { return "deck lock 1" + r.substr(0, 20); }
  void forgive() { if (wrong) store.save("wrong", ""); wrong = 0; waitOver = -1; }
  bool crypt(bool lock, const uint8_t* key, const std::string& name, const std::string& in, std::string& to) {      // nonce 12 | data | tag 16
    if (!lock && in.size() < EXTRA) return false;
    mbedtls_gcm_context g; mbedtls_gcm_init(&g); size_t n = lock ? in.size() : in.size() - EXTRA; std::string o(lock ? n + EXTRA : n, 0); unsigned char none[1];
    const unsigned char *d = (const unsigned char*)in.data(), *a = (const unsigned char*)name.data(); unsigned char* p = (unsigned char*)&o[0];
    bool ok = !mbedtls_gcm_setkey(&g, MBEDTLS_CIPHER_ID_AES, key, 256);
    if (ok && lock) { store.random(p, 12); ok = !mbedtls_gcm_crypt_and_tag(&g, MBEDTLS_GCM_ENCRYPT, n, p, 12, a, name.size(), d, p + 12, 16, p + 12 + n); }
    else if (ok) ok = !mbedtls_gcm_auth_decrypt(&g, n, d, 12, a, name.size(), d + 12 + n, 16, d + 12, n ? p : none);
    mbedtls_gcm_free(&g); if (ok) to = o; clear(o); return ok;
  }
};
