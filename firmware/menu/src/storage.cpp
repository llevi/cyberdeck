#include "storage.h"
#include <Arduino.h>
#include <LittleFS.h>
#include <algorithm>
#include <esp_partition.h>

static bool ready = false;

static std::string path(int id) { char p[24]; snprintf(p, sizeof p, "/n/%05d.txt", id); return p; }

void storageBegin() {
  ready = LittleFS.begin(false);
  if (!ready) {
    // Format only if there was never a file system here. A damaged one may still hold notes.
    const esp_partition_t* p = esp_partition_find_first(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_SPIFFS, "spiffs");
    bool used = !p;
    char mark[8];
    for (uint32_t block = 0; p && block < 2; block++)
      used |= esp_partition_read(p, block * 4096 + 8, mark, 8) != ESP_OK || !memcmp(mark, "littlefs", 8);
    if (!used) {
      Serial.println("First start: preparing the notes storage.");
      ready = LittleFS.begin(true);
    }
  }
  if (ready && !LittleFS.exists("/n")) ready = LittleFS.mkdir("/n");
  Serial.println(ready ? "Notes storage: ok" : "Notes storage: ERROR, nothing will be saved or changed");
}
bool storageReady() { return ready; }

static bool readFile(const char* name, std::string& text) {
  File f = LittleFS.open(name, "r");
  if (!f || f.isDirectory()) return false;
  text.resize(f.size());
  return text.empty() || f.read((uint8_t*)&text[0], text.size()) == text.size();
}
// Write a second file first, then swap: losing power never destroys the old text.
static bool writeFile(const char* name, const std::string& text) {
  File f = LittleFS.open("/new.tmp", "w");
  if (!f) return false;
  bool ok = f.write((const uint8_t*)text.data(), text.size()) == text.size();
  f.close();
  std::string check;
  return ok && readFile("/new.tmp", check) && check == text && LittleFS.rename("/new.tmp", name);
}

static std::vector<int> ids() {
  std::vector<int> v;
  File dir = LittleFS.open("/n");
  if (!dir) return v;
  for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
    const char* n = strrchr(f.name(), '/');
    int id = atoi(n ? n + 1 : f.name());
    if (id > 0) v.push_back(id);
  }
  std::sort(v.rbegin(), v.rend());                 // newest first
  return v;
}
std::vector<NoteInfo> storageNotes() {
  std::vector<NoteInfo> out;
  if (!ready) return out;
  for (int id : ids()) {
    std::string t;
    if (!readFile(path(id).c_str(), t)) t = "(can't read)";
    size_t a = t.find_first_not_of(" \n");
    t = a == std::string::npos ? "" : t.substr(a, 40);
    out.push_back({id, t.substr(0, t.find('\n'))});
  }
  return out;
}
bool storageLoad(int id, std::string& text) { return ready && readFile(path(id).c_str(), text); }
bool storageSave(int& id, const std::string& text) {
  if (!ready) return false;
  int n = id;
  if (!n) { auto v = ids(); n = v.empty() ? 1 : v[0] + 1; }
  if (!writeFile(path(n).c_str(), text)) return false;
  id = n;
  return true;
}
bool storageDelete(int id) { return ready && LittleFS.remove(path(id).c_str()); }
void storagePrint() {
  auto v = ids();
  Serial.printf("\n===== %u notes =====\n", (unsigned)v.size());
  for (int id : v) {
    std::string t;
    bool ok = storageLoad(id, t);
    Serial.printf("\n--- note %d ---\n", id);
    Serial.println(ok ? t.c_str() : "(can't read)");
  }
  Serial.println("\n===== end =====");
}
std::string storageText(const char* name) { std::string t; return ready && readFile((std::string("/") + name).c_str(), t) ? t : ""; }
void storageSetText(const char* name, const std::string& text) { if (ready) writeFile((std::string("/") + name).c_str(), text); }
int storageNumber(const char* name) { std::string t; return ready && readFile((std::string("/") + name).c_str(), t) ? atoi(t.c_str()) : 0; }
void storageSetNumber(const char* name, int value) { if (ready) writeFile((std::string("/") + name).c_str(), std::to_string(value)); }
