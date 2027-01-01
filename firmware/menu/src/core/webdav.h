// A small WebDAV client: list a folder, read a file, write a file. HTTPS (TLS 1.2, the certificate is checked) or plain HTTP.
// Ordinary sockets and mbedTLS, so the PC test runs the same code.
// It asks with HTTP/1.0, so the server closes the connection at the end and never sends the data in chunks.
#pragma once
#include "dav.h"
#include <errno.h>
#include <fcntl.h>
#include <mbedtls/ctr_drbg.h>
#include <mbedtls/entropy.h>
#include <mbedtls/ssl.h>
#include <memory>
#include <netdb.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>

inline int (*davTrust)(void* config) = nullptr;            // tells mbedTLS which certificates are good; without it there is no HTTPS

struct DavTls {
  mbedtls_ssl_context ssl; mbedtls_ssl_config conf; mbedtls_entropy_context entropy; mbedtls_ctr_drbg_context random; int fd;
  explicit DavTls(int socket) : fd(socket) { mbedtls_ssl_init(&ssl); mbedtls_ssl_config_init(&conf); mbedtls_entropy_init(&entropy); mbedtls_ctr_drbg_init(&random); }
  ~DavTls() { mbedtls_ssl_free(&ssl); mbedtls_ssl_config_free(&conf); mbedtls_ctr_drbg_free(&random); mbedtls_entropy_free(&entropy); }
  DavTls(const DavTls&) = delete;
  bool begin(const char* host) {
    if (!davTrust || mbedtls_ctr_drbg_seed(&random, mbedtls_entropy_func, &entropy, nullptr, 0) || mbedtls_ssl_config_defaults(&conf, MBEDTLS_SSL_IS_CLIENT, MBEDTLS_SSL_TRANSPORT_STREAM, MBEDTLS_SSL_PRESET_DEFAULT)) return false;
    mbedtls_ssl_conf_authmode(&conf, MBEDTLS_SSL_VERIFY_REQUIRED); mbedtls_ssl_conf_max_tls_version(&conf, MBEDTLS_SSL_VERSION_TLS1_2); mbedtls_ssl_conf_rng(&conf, mbedtls_ctr_drbg_random, &random);
    if (davTrust(&conf) || mbedtls_ssl_setup(&ssl, &conf) || mbedtls_ssl_set_hostname(&ssl, host)) return false;
    mbedtls_ssl_set_bio(&ssl, this, [](void* me, const unsigned char* d, size_t n) { int k = ::send(((DavTls*)me)->fd, d, n, MSG_NOSIGNAL); return k >= 0 ? k : again() ? MBEDTLS_ERR_SSL_WANT_WRITE : MBEDTLS_ERR_SSL_INTERNAL_ERROR; },
      [](void* me, unsigned char* d, size_t n) { int k = ::recv(((DavTls*)me)->fd, d, n, 0); return k >= 0 ? k : again() ? MBEDTLS_ERR_SSL_WANT_READ : MBEDTLS_ERR_SSL_INTERNAL_ERROR; }, nullptr);
    return true;
  }
  static bool again() { return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR; }
};

class DavClient {
 public:
  DavClient(const DavServer& server, const volatile bool& stopFlag) : s(server), stop(stopFlag) {}
  ~DavClient() { shut(); }
  // All paths begin with "/" and are not encoded. Every function returns nullptr, or what went wrong.
  const char* list(const std::string& dir, DavList& out) {
    out = DavList(); std::string d = dir; if (d.empty() || d.back() != '/') d += '/'; DavXml x(out, s.base + d);
    if (const char* p = ask("PROPFIND", d, "Depth: 1\r\nContent-Type: application/xml\r\n", WANT)) return p;
    if (status != 207) return said();
    const char* p = body([&](const char* b, size_t n) -> const char* { x.feed(b, n); return nullptr; }); if (p && !(x.complete && !strcmp(p, LOST))) return p;
    if (!x.complete) return LOST;
    std::sort(out.items.begin(), out.items.end(), [](const DavEntry& a, const DavEntry& b) { if (a.dir != b.dir) return a.dir; int c = strcasecmp(a.name.c_str(), b.name.c_str()); return c ? c < 0 : a.name < b.name; });
    return nullptr;
  }
  template <class Take> const char* get(const std::string& file, Take take) {                  // take(data, size): nullptr to go on
    if (const char* p = ask("GET", file, "", "")) return p;
    return status == 200 ? body(take) : said();
  }
  const char* get(const std::string& file, std::string& text, size_t limit) {
    text.clear(); return get(file, [&](const char* d, size_t n) -> const char* { if (length > (int64_t)limit) return "file too big"; if (text.empty() && length > 0) text.reserve(length); if (text.size() + n > limit) return "file too big"; text.append(d, n); return nullptr; });
  }
  const char* exists(const std::string& file, bool& yes) {
    if (const char* p = ask("PROPFIND", file, "Depth: 0\r\nContent-Type: application/xml\r\n", WANT)) return p;
    yes = status == 207; return yes || status == 404 ? nullptr : said();
  }
  // Sends to a second name first and then swaps, so a lost connection never leaves half a file under the real name.
  const char* put(const std::string& file, const std::string& text) {
    size_t at = file.rfind('/'); std::string part = file.substr(0, at + 1) + "." + file.substr(at + 1) + ".part";
    const char* p = ask("PUT", part, "Content-Type: application/octet-stream\r\n", text); if (!p && status / 100 != 2) p = said();
    if (!p) { p = ask("MOVE", part, std::string("Overwrite: T\r\nDestination: ") + (s.tls ? "https://" : "http://") + where() + davEncode(s.base + file) + "\r\n", ""); if (!p && status / 100 != 2) p = said(); }
    if (p && !stop) ask("DELETE", part, "", "");               // do not leave the half file there
    return p;
  }
  int status = 0, tlsError = 0;

 private:
  static constexpr const char* WANT = "<?xml version=\"1.0\"?><propfind xmlns=\"DAV:\"><prop><resourcetype/><getcontentlength/></prop></propfind>";
  const DavServer& s; const volatile bool& stop; int fd = -1; int64_t length = -1; std::string rest; std::unique_ptr<DavTls> tls;
  static constexpr const char* LOST = "connection lost";
  void shut() { if (tls) { mbedtls_ssl_close_notify(&tls->ssl); tls.reset(); } if (fd >= 0) close(fd); fd = -1; }
  std::string where() const { return s.port == (s.tls ? "443" : "80") ? s.host : s.host + ":" + s.port; }
  const char* said() const {
    switch (status) { case 401: return "wrong user/password"; case 403: case 405: case 423: return "not allowed"; case 404: case 409: return "not found"; case 507: return "server is full"; }
    return status / 100 == 3 ? "wrong address" : status / 100 == 5 ? "server error" : "no WebDAV there";
  }
  const char* wait(bool write, int ms = 10000) {
    for (; ms > 0; ms -= 200) { if (stop) return "stopped"; fd_set f; FD_ZERO(&f); FD_SET(fd, &f); timeval t = {0, 200000}; int n = select(fd + 1, write ? nullptr : &f, write ? &f : nullptr, nullptr, &t); if (n > 0) return nullptr; if (n < 0 && errno != EINTR) return LOST; }
    return "no answer";
  }
  const char* more(int r) { return r == MBEDTLS_ERR_SSL_WANT_READ ? wait(false) : r == MBEDTLS_ERR_SSL_WANT_WRITE ? wait(true) : LOST; }      // nullptr: try again
  const char* secure() {
    tls.reset(new DavTls(fd)); if (!tls->begin(s.host.c_str())) return "no secure connection";
    for (int r; (r = mbedtls_ssl_handshake(&tls->ssl));) {
      if (r == MBEDTLS_ERR_SSL_WANT_READ || r == MBEDTLS_ERR_SSL_WANT_WRITE) { if (const char* p = more(r)) return p; continue; }
      tlsError = r; uint32_t bad = mbedtls_ssl_get_verify_result(&tls->ssl);
      return r == MBEDTLS_ERR_SSL_ALLOC_FAILED || r == MBEDTLS_ERR_X509_ALLOC_FAILED || r == MBEDTLS_ERR_MPI_ALLOC_FAILED ? "not enough memory" : bad && bad != 0xffffffff ? "wrong certificate" : "no secure connection";
    }
    return nullptr;
  }
  const char* send(const char* d, size_t n) {
    while (n) {
      int k; if (stop) return "stopped";
      if (tls) { k = mbedtls_ssl_write(&tls->ssl, (const unsigned char*)d, n); if (k <= 0) { if (const char* p = more(k)) return p; continue; } }
      else { if (const char* p = wait(true)) return p; k = ::send(fd, d, n, MSG_NOSIGNAL); if (k < 0 && DavTls::again()) continue; if (k <= 0) return LOST; }
      d += k; n -= k;
    }
    return nullptr;
  }
  int read(char* b, size_t n, const char*& problem) {          // 0 at the end
    for (problem = nullptr;;) {
      if (stop) { problem = "stopped"; return 0; }
      if (tls) { int k = mbedtls_ssl_read(&tls->ssl, (unsigned char*)b, n); if (k > 0) return k; if (k == MBEDTLS_ERR_SSL_PEER_CLOSE_NOTIFY || (problem = more(k))) return 0; continue; }      // an end without goodbye = lost
      if ((problem = wait(false))) return 0;
      int k = recv(fd, b, n, 0); if (k >= 0) return k; if (!DavTls::again()) { problem = LOST; return 0; }
    }
  }
  const char* ask(const char* method, const std::string& path, const std::string& more, const std::string& data) {
    shut(); status = 0; length = -1; rest.clear(); if (stop) return "stopped";
    addrinfo want = {}, *a = nullptr; want.ai_family = AF_INET; want.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(s.host.c_str(), s.port.c_str(), &want, &a) || !a) return "address not found";
    fd = socket(a->ai_family, a->ai_socktype, 0); bool ok = fd >= 0;
    if (ok) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK); ok = !connect(fd, a->ai_addr, a->ai_addrlen) || errno == EINPROGRESS; }
    freeaddrinfo(a); if (!ok) return "can't reach server";
    if (const char* p = wait(true)) return stop ? p : "can't reach server";
    int bad = 0; socklen_t z = sizeof bad; if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &bad, &z) || bad) return "can't reach server";
    if (s.tls) if (const char* p = secure()) return p;
    std::string h = std::string(method) + " " + davEncode(s.base + path) + " HTTP/1.0\r\nHost: " + where() + "\r\nConnection: close\r\n" + more;
    if (!s.auth.empty()) h += "Authorization: Basic " + s.auth + "\r\n";
    if (!data.empty() || !strcmp(method, "PUT")) h += "Content-Length: " + std::to_string(data.size()) + "\r\n";
    h += "\r\n"; if (const char* p = send(h.data(), h.size())) return p;
    const char* sent = send(data.data(), data.size()); if (sent && stop) return sent;          // a server that says no may stop reading early: look at its answer first
    char b[512]; const char* p = nullptr; size_t e;
    while ((e = rest.find("\r\n\r\n")) == std::string::npos) { int n = read(b, sizeof b, p); if (p) return p; if (!n || rest.size() > 6000) return sent ? sent : "no WebDAV there"; rest.append(b, n); }
    std::string head = rest.substr(0, e + 2); rest.erase(0, e + 4);
    if (head.compare(0, 5, "HTTP/") || head.size() < 12) return "no WebDAV there";
    status = atoi(head.c_str() + 9);
    for (size_t i = head.find("\r\n") + 2; i < head.size(); i = head.find("\r\n", i) + 2) {
      if (!strncasecmp(&head[i], "Content-Length:", 15)) length = strtoll(&head[i + 15], nullptr, 10);
      if (!strncasecmp(&head[i], "Transfer-Encoding:", 18)) return "server not supported";
    }
    return sent && status / 100 == 2 ? sent : nullptr;
  }
  template <class Take> const char* body(Take take) {
    int64_t total = rest.size(); const char* p = rest.empty() ? nullptr : take(rest.data(), rest.size()); rest.clear(); char b[1024];
    while (!p && (length < 0 || total < length)) { int n = read(b, sizeof b, p); if (p) break; if (!n) return length < 0 ? nullptr : LOST; total += n; p = take(b, n); }
    return p;
  }
};
