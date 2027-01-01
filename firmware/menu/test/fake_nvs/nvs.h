// A small NVS for the PC test. "old" remembers every value that was ever written since the last erase, like the real flash.
#pragma once
#include <map>
#include <set>
#include <stdint.h>
#include <string.h>
#include <string>
#include <vector>
typedef int esp_err_t; enum { ESP_OK = 0, ESP_FAIL = -1, ESP_ERR_NVS_NOT_FOUND = 0x1102 };
typedef enum { NVS_TYPE_U8 = 1, NVS_TYPE_I8 = 0x11, NVS_TYPE_U16 = 2, NVS_TYPE_I16 = 0x12, NVS_TYPE_U32 = 4, NVS_TYPE_I32 = 0x14, NVS_TYPE_U64 = 8, NVS_TYPE_I64 = 0x18, NVS_TYPE_STR = 0x21, NVS_TYPE_BLOB = 0x42, NVS_TYPE_ANY = 0xff } nvs_type_t;
typedef enum { NVS_READONLY, NVS_READWRITE } nvs_open_mode_t; typedef int nvs_handle_t;
struct Val { nvs_type_t type; std::string v; bool operator==(const Val& o) const { return type == o.type && v == o.v; } };
struct Flash { std::map<std::string, std::map<std::string, Val>> m; std::vector<std::string> old; std::vector<std::string> handles; bool up = true; int writesLeft = -1, erases = 0; }; extern Flash flash;
inline esp_err_t nvs_open(const char* s, nvs_open_mode_t mode, nvs_handle_t* h) { if (!flash.up || strlen(s) > 15 || (mode == NVS_READONLY && !flash.m.count(s))) return ESP_ERR_NVS_NOT_FOUND; if (mode == NVS_READWRITE) flash.m[s]; flash.handles.push_back(s); *h = flash.handles.size() - 1; return ESP_OK; }
inline void nvs_close(nvs_handle_t) {}
inline esp_err_t nvs_commit(nvs_handle_t) { return ESP_OK; }
inline esp_err_t put(nvs_handle_t h, const char* k, nvs_type_t t, const void* d, size_t n) { if (strlen(k) > 15 || !flash.writesLeft) return ESP_FAIL; if (flash.writesLeft > 0) flash.writesLeft--; std::string v((const char*)d, n); flash.m[flash.handles[h]][k] = {t, v}; flash.old.push_back(v); return ESP_OK; }
inline Val* look(nvs_handle_t h, const char* k, nvs_type_t t) { auto& s = flash.m[flash.handles[h]]; auto i = s.find(k); return i == s.end() || i->second.type != t ? nullptr : &i->second; }
inline esp_err_t take(nvs_handle_t h, const char* k, nvs_type_t t, void* d, size_t* n) { Val* v = look(h, k, t); if (!v) return ESP_ERR_NVS_NOT_FOUND; if (d) { if (*n < v->v.size()) return ESP_FAIL; memcpy(d, v->v.data(), v->v.size()); } *n = v->v.size(); return ESP_OK; }
inline esp_err_t nvs_get_str(nvs_handle_t h, const char* k, char* d, size_t* n) { return take(h, k, NVS_TYPE_STR, d, n); }
inline esp_err_t nvs_get_blob(nvs_handle_t h, const char* k, void* d, size_t* n) { return take(h, k, NVS_TYPE_BLOB, d, n); }
inline esp_err_t nvs_set_str(nvs_handle_t h, const char* k, const char* v) { return put(h, k, NVS_TYPE_STR, v, strlen(v) + 1); }
inline esp_err_t nvs_set_blob(nvs_handle_t h, const char* k, const void* v, size_t n) { return put(h, k, NVS_TYPE_BLOB, v, n); }
inline esp_err_t nvs_erase_key(nvs_handle_t h, const char* k) { if (!flash.writesLeft) return ESP_FAIL; if (flash.writesLeft > 0) flash.writesLeft--; return flash.m[flash.handles[h]].erase(k) ? ESP_OK : ESP_ERR_NVS_NOT_FOUND; }
#define NUM(name, type, T) \
  inline esp_err_t nvs_get_##name(nvs_handle_t h, const char* k, type* v) { size_t n = sizeof *v; return take(h, k, T, v, &n); } \
  inline esp_err_t nvs_set_##name(nvs_handle_t h, const char* k, type v) { return put(h, k, T, &v, sizeof v); }
NUM(u8, uint8_t, NVS_TYPE_U8) NUM(i8, int8_t, NVS_TYPE_I8) NUM(u16, uint16_t, NVS_TYPE_U16) NUM(i16, int16_t, NVS_TYPE_I16) NUM(u32, uint32_t, NVS_TYPE_U32) NUM(i32, int32_t, NVS_TYPE_I32) NUM(u64, uint64_t, NVS_TYPE_U64) NUM(i64, int64_t, NVS_TYPE_I64)
typedef struct { char namespace_name[16], key[16]; nvs_type_t type; } nvs_entry_info_t; struct Iter { std::vector<nvs_entry_info_t> all; size_t at = 0; }; typedef Iter* nvs_iterator_t;
inline esp_err_t nvs_entry_find(const char*, const char*, nvs_type_t, nvs_iterator_t* it) { Iter* i = new Iter; for (auto& s : flash.m) for (auto& k : s.second) { nvs_entry_info_t e = {}; strcpy(e.namespace_name, s.first.c_str()); strcpy(e.key, k.first.c_str()); e.type = k.second.type; i->all.push_back(e); } if (i->all.empty()) { delete i; *it = nullptr; return ESP_ERR_NVS_NOT_FOUND; } *it = i; return ESP_OK; }
inline esp_err_t nvs_entry_next(nvs_iterator_t* it) { if (++(*it)->at < (*it)->all.size()) return ESP_OK; delete *it; *it = nullptr; return ESP_ERR_NVS_NOT_FOUND; }
inline esp_err_t nvs_entry_info(nvs_iterator_t it, nvs_entry_info_t* e) { *e = it->all[it->at]; return ESP_OK; }
inline void nvs_release_iterator(nvs_iterator_t it) { delete it; }
