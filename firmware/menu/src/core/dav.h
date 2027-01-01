// WebDAV: addresses, names and the XML of a folder list. The part with the sockets is in webdav.h.
#pragma once
#include <algorithm>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <strings.h>
#include <vector>

struct DavServer { std::string host, port, base, auth; bool tls = false; };      // base: "" or "/folder"
struct DavEntry { std::string name; bool dir = false; uint32_t size = 0; };
struct DavList { std::vector<DavEntry> items; bool more = false; };   // more: the folder has more than DAV_MAX
constexpr size_t DAV_MAX = 150, DAV_NAME = 120;

inline std::string davBase64(const std::string& s) {
  static const char* A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"; std::string o;
  for (size_t i = 0; i < s.size(); i += 3) {
    uint32_t v = (uint8_t)s[i] << 16 | (i + 1 < s.size() ? (uint8_t)s[i + 1] << 8 : 0) | (i + 2 < s.size() ? (uint8_t)s[i + 2] : 0);
    o += A[v >> 18]; o += A[v >> 12 & 63]; o += i + 1 < s.size() ? A[v >> 6 & 63] : '='; o += i + 2 < s.size() ? A[v & 63] : '=';
  }
  return o;
}
inline std::string davEncode(const std::string& s) {           // "/" stays
  static const char* H = "0123456789ABCDEF"; std::string o;
  for (uint8_t c : s) if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || strchr("-._~/", c)) { if (c) o += c; } else { o += '%'; o += H[c >> 4]; o += H[c & 15]; }
  return o;
}
inline std::string davDecode(const std::string& s) {
  auto hex = [](char c) { return c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : -1; }; std::string o;
  for (size_t i = 0; i < s.size(); i++) { int a, b; if (s[i] == '%' && i + 2 < s.size() && (a = hex(s[i + 1])) >= 0 && (b = hex(s[i + 2])) >= 0) { o += (char)(a << 4 | b); i += 2; } else o += s[i]; }
  return o;
}
// "http://10.0.0.5:8080/files" -> the parts. nullptr, or what is wrong.
inline const char* davParse(std::string url, const std::string& user, const std::string& pass, DavServer& s) {
  s.tls = true; if (!strncasecmp(url.c_str(), "https://", 8)) url.erase(0, 8); else if (!strncasecmp(url.c_str(), "http://", 7)) { url.erase(0, 7); s.tls = false; }      // no "http://": the safe way
  size_t p = url.find('/'); std::string host = url.substr(0, p); s.base = p == std::string::npos ? "" : davDecode(url.substr(p));
  while (!s.base.empty() && s.base.back() == '/') s.base.pop_back();
  p = host.find(':'); s.port = p == std::string::npos ? (s.tls ? "443" : "80") : host.substr(p + 1); s.host = host.substr(0, p);
  if (s.host.empty() || s.host.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789.-") != std::string::npos) return "wrong address";
  int n = atoi(s.port.c_str()); if (s.port.empty() || s.port.size() > 5 || s.port.find_first_not_of("0123456789") != std::string::npos || n < 1 || n > 65535) return "wrong port";
  for (uint8_t c : s.base) if (c < 32) return "wrong address";
  s.auth = user.empty() && pass.empty() ? "" : davBase64(user + ":" + pass); return nullptr;
}

// Reads the answer to PROPFIND piece by piece and keeps only names, sizes and "is a folder".
class DavXml {
 public:
  DavXml(DavList& l, const std::string& self) : out(l), me(trim(self)) {}
  void feed(const char* d, size_t n) {
    for (size_t i = 0; i < n; i++) {
      char c = d[i];
      if (c == '<') { inTag = true; tag.clear(); }
      else if (c == '>' && inTag) { inTag = false; element(); text.clear(); }
      else if (inTag) { if (tag.size() < 200) tag += c; }
      else if (text.size() < 1000) text += c;
    }
  }
  bool complete = false, any = false;

 private:
  DavList& out; std::string me, tag, text, href, length; bool inTag = false, folder = false;
  static std::string trim(std::string s) { while (!s.empty() && s.back() == '/') s.pop_back(); return s; }
  static std::string plain(const std::string& s) {             // &amp; and friends
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
      size_t e; if (s[i] != '&' || (e = s.find(';', i)) == std::string::npos || e - i > 9) { o += s[i]; continue; }
      std::string n = s.substr(i + 1, e - i - 1); i = e;
      if (n == "amp") o += '&'; else if (n == "lt") o += '<'; else if (n == "gt") o += '>'; else if (n == "quot") o += '"'; else if (n == "apos") o += '\'';
      else if (n[0] == '#') {
        uint32_t u = n[1] == 'x' ? strtoul(n.c_str() + 2, nullptr, 16) : strtoul(n.c_str() + 1, nullptr, 10);
        if (u < 0x80) o += (char)u; else if (u < 0x800) { o += (char)(0xC0 | u >> 6); o += (char)(0x80 | (u & 63)); } else if (u < 0x10000) { o += (char)(0xE0 | u >> 12); o += (char)(0x80 | (u >> 6 & 63)); o += (char)(0x80 | (u & 63)); } else { o += (char)(0xF0 | u >> 18); o += (char)(0x80 | (u >> 12 & 63)); o += (char)(0x80 | (u >> 6 & 63)); o += (char)(0x80 | (u & 63)); }
      }
    }
    size_t a = o.find_first_not_of(" \r\n\t"), b = o.find_last_not_of(" \r\n\t"); return a == std::string::npos ? "" : o.substr(a, b - a + 1);
  }
  void element() {
    bool end = tag[0] == '/'; std::string n = tag.substr(end, tag.find_first_of(" \t\r\n/", end) - end); size_t c = n.find(':'); if (c != std::string::npos) n.erase(0, c + 1);
    auto is = [&](const char* s) { return !strcasecmp(n.c_str(), s); };
    if (is("response") && !end) { href.clear(); length.clear(); folder = false; any = true; }
    else if (is("href") && end && href.empty()) href = plain(text);
    else if (is("collection")) folder = true;
    else if (is("getcontentlength") && end && length.empty()) length = plain(text);
    else if (is("response")) entry();
    else if (is("multistatus") && (end || tag.back() == '/')) complete = true;
  }
  void entry() {
    size_t p = href.find("://"); if (p != std::string::npos) { p = href.find('/', p + 3); href = p == std::string::npos ? "/" : href.substr(p); }     // some servers send the whole address
    std::string raw = trim(href); if (trim(davDecode(href)) == me) return;                     // the folder itself
    DavEntry e; p = raw.rfind('/'); e.name = davDecode(p == std::string::npos ? raw : raw.substr(p + 1)); e.dir = folder; e.size = strtoull(length.c_str(), nullptr, 10) > UINT32_MAX ? UINT32_MAX : strtoul(length.c_str(), nullptr, 10);
    if (e.name.empty() || e.name == "." || e.name == ".." || e.name.size() > DAV_NAME || e.name.find('/') != std::string::npos) return;
    for (uint8_t c : e.name) if (c < 32) return;
    if (out.items.size() >= DAV_MAX) { out.more = true; return; }
    out.items.push_back(e);
  }
};
