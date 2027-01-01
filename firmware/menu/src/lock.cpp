#include "lock.h"
#include <Arduino.h>
#include <esp_random.h>
#include <microlink.h>
#include <nvs.h>
#include <nvs_flash.h>
#include <vector>
#include "core/vault.h"

static std::string get(const char* space, const char* key, nvs_type_t type) {
  nvs_handle_t h; if (nvs_open(space, NVS_READONLY, &h) != ESP_OK) return "";
  size_t n = 0; std::string v; bool str = type == NVS_TYPE_STR;
  if ((str ? nvs_get_str(h, key, nullptr, &n) : nvs_get_blob(h, key, nullptr, &n)) == ESP_OK && n) { v.resize(n); if ((str ? nvs_get_str(h, key, &v[0], &n) : nvs_get_blob(h, key, &v[0], &n)) != ESP_OK) v.clear(); else if (str) v.pop_back(); }
  nvs_close(h); return v;
}
static bool set(const char* space, const char* key, const std::string& v, nvs_type_t type) {      // empty = delete
  nvs_handle_t h; if (nvs_open(space, NVS_READWRITE, &h) != ESP_OK) return false;
  esp_err_t e = v.empty() ? nvs_erase_key(h, key) : type == NVS_TYPE_STR ? nvs_set_str(h, key, v.c_str()) : nvs_set_blob(h, key, v.data(), v.size());
  bool ok = (e == ESP_OK || (v.empty() && e == ESP_ERR_NVS_NOT_FOUND)) && nvs_commit(h) == ESP_OK; nvs_close(h); return ok;
}
struct NvsStore : VaultStore {
  std::string load(const char* n) override { return get("lock", n, NVS_TYPE_BLOB); }
  bool save(const char* n, const std::string& d) override { return set("lock", n, d, NVS_TYPE_BLOB); }
  void random(uint8_t* to, size_t n) override { esp_fill_random(to, n); }
  uint32_t ms() override { return millis(); }
};
static NvsStore store; static Vault vault(store);
static const char* const TEXTS[][2] = {{"files", "pass"}, {"vpn", "token"}}; static const char* const KEYS[] = {"machine_pri", "wg_private", "disco_pri"};      // the second: Tailscale, see idf/patches/key_guard.py
static std::string full(const char* space, const char* key) { return std::string(space) + "/" + key; }
static std::string locked(const char* key) { return std::string(key) + "#"; }

// Tailscale's private keys: 32 bytes, sealed 60.
static bool sealKey(const char* name, const uint8_t* key, uint8_t* box) { std::string b; if (!vault.seal(full("microlink", name), std::string((const char*)key, 32), b) || b.size() != 60) return false; memcpy(box, b.data(), 60); return true; }
static bool openKey(const char* name, const uint8_t* box, uint8_t* key) { std::string p; bool ok = vault.unseal(full("microlink", name), std::string((const char*)box, 60), p) && p.size() == 32; if (ok) memcpy(key, p.data(), 32); Vault::clear(p); return ok; }
static const microlink_key_guard_t GUARD = {sealKey, openKey};

std::string secretLoad(const char* space, const char* key) {
  std::string plain = get(space, key, NVS_TYPE_STR); if (!plain.empty() || !vault.open()) return vault.on() && !vault.open() ? "" : plain;
  std::string box = get(space, locked(key).c_str(), NVS_TYPE_BLOB); if (box.empty() || !vault.unseal(full(space, key), box, plain)) return ""; return plain;
}
bool secretSave(const char* space, const char* key, const std::string& v) {
  if (!vault.on()) return set(space, key, v, NVS_TYPE_STR);
  if (!vault.open()) return false;
  std::string box; if (!v.empty() && !vault.seal(full(space, key), v, box)) return false;
  return set(space, locked(key).c_str(), box, NVS_TYPE_BLOB) && set(space, key, "", NVS_TYPE_STR);
}
// Locks everything that is still readable. Also after a power cut in the middle of it.
static bool scrubLater() { return !get("lock", "scrub", NVS_TYPE_BLOB).empty() || set("lock", "scrub", "1", NVS_TYPE_BLOB); }      // always before the change, so a power cut can't hide it
static bool lockAll() {
  bool ok = true, some = false;
  for (auto& t : TEXTS) some |= !get(t[0], t[1], NVS_TYPE_STR).empty();
  for (auto k : KEYS) some |= get("microlink", k, NVS_TYPE_BLOB).size() == 32;
  if (!some) return true;
  if (!scrubLater()) return false;
  for (auto& t : TEXTS) { std::string v = get(t[0], t[1], NVS_TYPE_STR); if (!v.empty()) ok &= secretSave(t[0], t[1], v); Vault::clear(v); }
  for (auto k : KEYS) { std::string v = get("microlink", k, NVS_TYPE_BLOB); if (v.size() == 32) { uint8_t box[60]; ok &= sealKey(k, (const uint8_t*)v.data(), box) && set("microlink", k, std::string((char*)box, 60), NVS_TYPE_BLOB); } Vault::clear(v); }
  return ok;
}
void lockBegin() { vault.begin(); if (vault.on()) microlink_key_guard = &GUARD; }
LockInfo lockInfo() { LockInfo i; i.on = vault.on(); i.open = vault.open(); i.percent = vault.percent(); i.wait = vault.wait(); i.good = vault.result == Vault::OK; return i; }
bool lockTry(const std::string& p) { return vault.tryOpen(p); }
static bool making = false;
bool lockMake(const std::string& p) { return making = (!vault.on() || vault.open()) && scrubLater() && vault.make(p); }      // also the old record: the old passphrase must not open anything any more
void lockWork() {
  vault.work(150); if (vault.percent() >= 0 || vault.result != Vault::OK) return;
  microlink_key_guard = &GUARD; bool ok = lockAll();
  if (making) { making = false; if (!ok) vault.result = Vault::FAILED; }
}
void lockClose() { vault.close(); }
void lockForget() {
  scrubLater();
  for (auto& t : TEXTS) { set(t[0], t[1], "", NVS_TYPE_STR); set(t[0], locked(t[1]).c_str(), "", NVS_TYPE_BLOB); }
  microlink_factory_reset(); vault.forget(); microlink_key_guard = nullptr;
}

// The NVS only marks old values as deleted. This writes the whole memory new, so they are really gone.
struct Item { nvs_entry_info_t i; std::string v; uint64_t n = 0; };
template <class F> static bool number(nvs_type_t t, F f) {
  switch (t) { case NVS_TYPE_U8: return f((uint8_t)0); case NVS_TYPE_I8: return f((int8_t)0); case NVS_TYPE_U16: return f((uint16_t)0); case NVS_TYPE_I16: return f((int16_t)0); case NVS_TYPE_U32: return f((uint32_t)0); case NVS_TYPE_I32: return f((int32_t)0); case NVS_TYPE_U64: return f((uint64_t)0); case NVS_TYPE_I64: return f((int64_t)0); default: return false; }
}
static esp_err_t rd(nvs_handle_t h, const char* k, uint8_t* v) { return nvs_get_u8(h, k, v); } static esp_err_t rd(nvs_handle_t h, const char* k, int8_t* v) { return nvs_get_i8(h, k, v); }
static esp_err_t rd(nvs_handle_t h, const char* k, uint16_t* v) { return nvs_get_u16(h, k, v); } static esp_err_t rd(nvs_handle_t h, const char* k, int16_t* v) { return nvs_get_i16(h, k, v); }
static esp_err_t rd(nvs_handle_t h, const char* k, uint32_t* v) { return nvs_get_u32(h, k, v); } static esp_err_t rd(nvs_handle_t h, const char* k, int32_t* v) { return nvs_get_i32(h, k, v); }
static esp_err_t rd(nvs_handle_t h, const char* k, uint64_t* v) { return nvs_get_u64(h, k, v); } static esp_err_t rd(nvs_handle_t h, const char* k, int64_t* v) { return nvs_get_i64(h, k, v); }
static esp_err_t wr(nvs_handle_t h, const char* k, uint8_t v) { return nvs_set_u8(h, k, v); } static esp_err_t wr(nvs_handle_t h, const char* k, int8_t v) { return nvs_set_i8(h, k, v); }
static esp_err_t wr(nvs_handle_t h, const char* k, uint16_t v) { return nvs_set_u16(h, k, v); } static esp_err_t wr(nvs_handle_t h, const char* k, int16_t v) { return nvs_set_i16(h, k, v); }
static esp_err_t wr(nvs_handle_t h, const char* k, uint32_t v) { return nvs_set_u32(h, k, v); } static esp_err_t wr(nvs_handle_t h, const char* k, int32_t v) { return nvs_set_i32(h, k, v); }
static esp_err_t wr(nvs_handle_t h, const char* k, uint64_t v) { return nvs_set_u64(h, k, v); } static esp_err_t wr(nvs_handle_t h, const char* k, int64_t v) { return nvs_set_i64(h, k, v); }
static bool keep(Item& x) {
  nvs_handle_t h; if (nvs_open(x.i.namespace_name, NVS_READONLY, &h) != ESP_OK) return false; bool ok;
  if (x.i.type == NVS_TYPE_STR || x.i.type == NVS_TYPE_BLOB) { nvs_close(h); size_t n = 0; x.v = get(x.i.namespace_name, x.i.key, x.i.type); if (!x.v.empty()) return true; if (nvs_open(x.i.namespace_name, NVS_READONLY, &h) != ESP_OK) return false; ok = (x.i.type == NVS_TYPE_STR ? nvs_get_str(h, x.i.key, nullptr, &n) == ESP_OK && n == 1 : nvs_get_blob(h, x.i.key, nullptr, &n) == ESP_OK && n == 0); }      // really empty
  else ok = number(x.i.type, [&](auto v) { if (rd(h, x.i.key, &v) != ESP_OK) return false; x.n = (uint64_t)v; return true; });
  nvs_close(h); return ok;
}
static bool back(const Item& x) {
  nvs_handle_t h; if (nvs_open(x.i.namespace_name, NVS_READWRITE, &h) != ESP_OK) return false;
  bool ok = x.i.type == NVS_TYPE_STR ? nvs_set_str(h, x.i.key, x.v.c_str()) == ESP_OK : x.i.type == NVS_TYPE_BLOB ? nvs_set_blob(h, x.i.key, x.v.data(), x.v.size()) == ESP_OK : number(x.i.type, [&](auto v) { return wr(h, x.i.key, (decltype(v))x.n) == ESP_OK; });
  ok &= nvs_commit(h) == ESP_OK; nvs_close(h); return ok;
}
void lockScrub() {
  if (get("lock", "scrub", NVS_TYPE_BLOB).empty()) return;
  std::vector<Item> all; nvs_iterator_t it = nullptr; bool ok = true;
  for (esp_err_t e = nvs_entry_find("nvs", nullptr, NVS_TYPE_ANY, &it); e == ESP_OK; e = nvs_entry_next(&it)) { Item x; nvs_entry_info(it, &x.i); if (!strcmp(x.i.namespace_name, "lock") && !strcmp(x.i.key, "scrub")) continue; ok &= keep(x); all.push_back(x); }
  nvs_release_iterator(it);
  if (!ok || all.empty()) { Serial.println("[lock] old values stay in the flash: reading failed"); return; }      // tries again at the next start
  nvs_flash_deinit();
  if (nvs_flash_erase() != ESP_OK || nvs_flash_init() != ESP_OK) Serial.println("[lock] flash error");
  int lost = 0; for (auto& x : all) { if (!back(x) && !back(x)) lost++; Vault::clear(x.v); }
  Serial.printf("[lock] memory written new: %u values, %d lost\n", (unsigned)all.size(), lost);
}
