// Reads "version.json" and decides if there is an update. No board code, so the PC test can check it.
#pragma once
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string>

struct UpdateInfo { std::string version, file, sha256, sig; uint32_t size = 0; };
// The signed text. The fields cannot hold a line break (readUpdate checks them). Same order in make_ota.sh.
inline std::string updateMessage(const UpdateInfo& u, const char* board) {
  return "cyberdeck-update-1\n" + std::string(board) + "\n" + u.version + "\n" + u.file + "\n" + std::to_string(u.size) + "\n" + u.sha256 + "\n";
}

// Value of "name" in a flat JSON object: text without the quotes, or a number. Empty if missing or strange.
inline std::string jsonValue(const std::string& t, const char* name) {
  size_t p = t.find("\"" + std::string(name) + "\"");
  if (p == std::string::npos) return "";
  p = t.find_first_not_of(" \t\r\n", p + strlen(name) + 2);
  if (p == std::string::npos || t[p] != ':') return "";
  p = t.find_first_not_of(" \t\r\n", p + 1);
  if (p == std::string::npos) return "";
  if (t[p] == '"') {
    size_t e = t.find('"', p + 1);
    std::string v = e == std::string::npos ? "" : t.substr(p + 1, e - p - 1);
    return v.find('\\') == std::string::npos ? v : "";
  }
  size_t e = p;
  while (e < t.size() && t[e] >= '0' && t[e] <= '9') e++;
  return e < t.size() && strchr(",} \t\r\n", t[e]) && t[e] ? t.substr(p, e - p) : "";
}
// "1.10.2" -> three numbers. False if it is not a version.
inline bool versionNumbers(const std::string& s, int v[3]) {
  v[0] = v[1] = v[2] = 0;
  int part = 0, digits = 0;
  for (char c : s) {
    if (c == '.') { if (!digits || ++part > 2) return false; digits = 0; }
    else if (c >= '0' && c <= '9' && digits < 4) { v[part] = v[part] * 10 + c - '0'; digits++; }
    else return false;
  }
  return digits > 0;
}
inline bool isNewer(const std::string& a, const std::string& b) {       // a newer than b
  int x[3], y[3];
  if (!versionNumbers(a, x) || !versionNumbers(b, y)) return false;
  for (int i = 0; i < 3; i++) if (x[i] != y[i]) return x[i] > y[i];
  return false;
}
// Fills u and returns nullptr, or says what is wrong.
inline const char* readUpdate(const std::string& t, const char* board, uint32_t space, UpdateInfo& u) {
  u.version = jsonValue(t, "version"); u.file = jsonValue(t, "file"); u.sha256 = jsonValue(t, "sha256"); u.sig = jsonValue(t, "sig");
  std::string size = jsonValue(t, "size");
  int v[3];
  if (!versionNumbers(u.version, v)) return "bad version file";
  if (jsonValue(t, "board") != board) return "not for this board";
  if (u.sha256.size() != 64 || u.sha256.find_first_not_of("0123456789abcdef") != std::string::npos) return "bad version file";
  // Only a plain file name: it must stay in the same folder on the server.
  if (u.file.empty() || u.file.size() > 60 || u.file[0] == '.' ||
      u.file.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") != std::string::npos) return "bad version file";
  if (size.empty() || size.size() > 8) return "bad version file";
  u.size = strtoul(size.c_str(), nullptr, 10);
  if (u.size < 1024) return "bad version file";
  if (u.size > space) return "update too big";
  return nullptr;
}
