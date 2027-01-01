// The WebDAV client against a real server (rclone) and against a bad one.   dav_test PORT FOLDER [CA.pem OTHER-CA.pem]: with them, HTTPS
#include "../src/core/webdav.h"
#include <arpa/inet.h>
#include <fstream>
#include <sstream>
#include <signal.h>
#include <stdio.h>
#include <thread>
static int n = 0; static volatile int line = 0;
#define CHECK(x) do { line = __LINE__; if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } n++; } while (0)
static bool same(const char* a, const char* b) { if (a && b ? strcmp(a, b) : a != b) { printf("got '%s', want '%s'\n", a ? a : "ok", b ? b : "ok"); return false; } return true; }
static std::string file(const std::string& p) { std::ifstream f(p, std::ios::binary); std::stringstream s; s << f.rdbuf(); return s.str(); }
static bool there(const std::string& p) { return std::ifstream(p).good(); }
static volatile bool stop = false;

// Answers one request with exactly these bytes.
static const char* bad(const std::string& answer, DavList& l, std::string* text = nullptr, int holdMs = 0) {
  int s = socket(AF_INET, SOCK_STREAM, 0), one = 1; setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one); sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); socklen_t z = sizeof a;
  CHECK(!bind(s, (sockaddr*)&a, sizeof a) && !listen(s, 1)); getsockname(s, (sockaddr*)&a, &z);
  std::thread t([&] { int c = accept(s, nullptr, nullptr); std::string in; char b[2000]; while (in.find("\r\n\r\n") == std::string::npos) { int k = recv(c, b, sizeof b, 0); if (k <= 0) break; in.append(b, k); } usleep(20000); for (size_t i = 0; i < answer.size(); i += 7) send(c, &answer[i], std::min<size_t>(7, answer.size() - i), MSG_NOSIGNAL); usleep(holdMs * 1000); shutdown(c, SHUT_WR); while (recv(c, b, sizeof b, 0) > 0) {} close(c); });
  DavServer d; davParse("http://127.0.0.1:" + std::to_string(ntohs(a.sin_port)) + "/dav/", "", "", d); const char* p; { DavClient c(d, stop); p = text ? c.get("/x", *text, 100) : c.list("/", l); } t.join(); close(s); return p;
}
static mbedtls_x509_crt ca, other, *trusted = &ca; static int trust(void* c) { mbedtls_ssl_conf_ca_chain((mbedtls_ssl_config*)c, trusted, nullptr); return 0; }
// Passes everything on, but breaks the line after "most" bytes of the answer.
static const char* cut(int port, const DavServer& real, int most, DavList& l, std::string* text) {
  int s = socket(AF_INET, SOCK_STREAM, 0); sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); socklen_t z = sizeof a; CHECK(!bind(s, (sockaddr*)&a, sizeof a) && !listen(s, 1)); getsockname(s, (sockaddr*)&a, &z);
  std::thread t([&] { int c = accept(s, nullptr, nullptr), o = socket(AF_INET, SOCK_STREAM, 0); sockaddr_in r = a; r.sin_port = htons(port); if (connect(o, (sockaddr*)&r, sizeof r)) _exit(3); int left = most; char b[4000];
    while (left > 0) { fd_set f; FD_ZERO(&f); FD_SET(c, &f); FD_SET(o, &f); select(std::max(c, o) + 1, &f, nullptr, nullptr, nullptr); if (FD_ISSET(c, &f)) { int k = recv(c, b, sizeof b, 0); if (k <= 0) break; send(o, b, k, MSG_NOSIGNAL); } if (FD_ISSET(o, &f)) { int k = recv(o, b, std::min<int>(sizeof b, left), 0); if (k <= 0) break; left -= k; send(c, b, k, MSG_NOSIGNAL); } }
    shutdown(c, SHUT_WR); close(o); while (recv(c, b, sizeof b, 0) > 0) {} close(c); });
  DavServer d = real; d.port = std::to_string(ntohs(a.sin_port)); const char* p; { DavClient c(d, stop); p = text ? c.get("/large.bin", *text, 1 << 20) : c.list("/big/", l); } t.join(); close(s); return p;
}
int main(int argc, char** v) {
  bool tls = argc > 4; mbedtls_x509_crt_init(&ca); mbedtls_x509_crt_init(&other); if (tls) CHECK(!mbedtls_x509_crt_parse_file(&ca, v[3]) && !mbedtls_x509_crt_parse_file(&other, v[4])); davTrust = trust;
  setvbuf(stdout, nullptr, _IONBF, 0); signal(SIGALRM, [](int) { printf("STUCK after line %d\n", line); _exit(2); }); alarm(120);
  DavServer s, w; std::string at = std::string(tls ? "https://localhost:" : "http://127.0.0.1:") + v[1], dir = v[2];
  CHECK(!davParse("http://10.0.0.5/", "", "", w) && w.port == "80" && w.base.empty() && w.auth.empty()); CHECK(!davParse("nas.lan:8080/my%20files/", "a", "b", w) && w.tls && w.host == "nas.lan" && w.port == "8080" && w.base == "/my files" && w.auth == "YTpi");
  for (const char* x : {"https://", "http://", "http://a b/", "http://a:0/", "http://a:99999/", "http://a:8x/", "http://a\r\nX: y/"}) CHECK(davParse(x, "", "", w));
  CHECK(!davParse("HTTPS://u1-sub1.box.example", "", "", w) && w.tls && w.port == "443" && w.host == "u1-sub1.box.example"); CHECK(!davParse("http://a", "", "", w) && !w.tls);
  CHECK(!davParse(at, "deck", "p:a ss", s)); DavClient c(s, stop); DavList l; std::string t; bool yes;
  CHECK(same(c.list("/", l), nullptr)); CHECK(l.items.size() == 9 && !l.more && l.items[0].dir && l.items[2].name == "Árvíz & <tűrő>" && l.items[0].name == "big" && l.items[1].name == "empty"); for (size_t i = 3; i < 9; i++) CHECK(!l.items[i].dir);
  auto find = [&](const char* name) { for (auto& e : l.items) if (e.name == name) return (int)e.size; return -1; }; CHECK(find("hello.txt") == 12 && find("100% \"true\" #1?.txt") == 3 && find("a+b;c=d.txt") == 1 && find("zero") == 0 && find("%41.txt") == 2);
  for (auto& e : l.items) if (!e.dir) { if (e.size > 5000) { CHECK(same(c.get("/" + e.name, t, 5000), "file too big")); continue; } CHECK(same(c.get("/" + e.name, t, 5000), nullptr)); CHECK(t == file(dir + "/" + e.name) && t.size() == e.size); }
  CHECK(same(c.get("/large.bin", t, 1 << 20), nullptr) && t == file(dir + "/large.bin") && t.size() == 300000);
  CHECK(!c.list("/Árvíz & <tűrő>", l) && l.items.size() == 1 && l.items[0].name == "belső.txt"); CHECK(!c.get("/Árvíz & <tűrő>/belső.txt", t, 100) && t == "x"); CHECK(!c.list("/empty", l) && l.items.empty()); CHECK(!c.list("/big/", l) && l.items.size() == DAV_MAX && l.more);
  CHECK(same(c.list("/nothing", l), "not found")); CHECK(same(c.get("/nothing", t, 9), "not found"));
  // writing: new, again, empty, in a folder; nothing else may stay there
  CHECK(!c.exists("/new ő.txt", yes) && !yes); CHECK(same(c.put("/new ő.txt", "one\n"), nullptr) && file(dir + "/new ő.txt") == "one\n"); CHECK(!c.exists("/new ő.txt", yes) && yes); CHECK(!c.put("/new ő.txt", "two") && file(dir + "/new ő.txt") == "two");
  CHECK(!c.put("/empty/e", "") && there(dir + "/empty/e") && file(dir + "/empty/e").empty()); std::string big(200000, 'q'); CHECK(!c.put("/empty/big", big) && file(dir + "/empty/big") == big); CHECK(c.put("/no/such/f", "x")); CHECK(!there(dir + "/.new ő.txt.part") && !there(dir + "/empty/.big.part"));
  CHECK(!c.list("/empty", l) && l.items.size() == 2);
  DavServer no = s; no.auth = davBase64("deck:wrong"); DavClient n1(no, stop); CHECK(same(n1.list("/", l), "wrong user/password")); CHECK(same(n1.put("/new ő.txt", big), "wrong user/password") && file(dir + "/new ő.txt") == "two");
  DavServer shut; davParse("http://127.0.0.1:1", "", "", shut); DavClient n2(shut, stop); CHECK(same(n2.list("/", l), "can't reach server")); davParse("no-such-host.invalid", "", "", shut); CHECK(same(n2.list("/", l), "address not found"));
  int port = atoi(v[1]), fine = 0, cuts = 0; std::string large = file(dir + "/large.bin");
  for (int i = 0; i < 40; i++) { int most = 1 + rand() % (i % 2 ? 6000 : 320000); const char* p = cut(port, s, most, l, &t); if (p) cuts++; else { fine++; CHECK(t == large); } } CHECK(cuts > 20);
  for (int i = 0; i < 12; i++) { int most = 1 + rand() % (i % 2 ? 6000 : 120000);  const char* p = cut(port, s, most, l, nullptr); if (!p) CHECK(l.items.size() == DAV_MAX && l.more); }
  if (tls) {
    trusted = &other; CHECK(same(c.list("/", l), "wrong certificate")); CHECK(same(c.put("/evil", "secret"), "wrong certificate") && !there(dir + "/evil")); trusted = &ca; CHECK(!c.list("/", l));
    DavServer ip = s; ip.host = "127.0.0.1"; DavClient n3(ip, stop); CHECK(same(n3.list("/", l), "wrong certificate"));                     // a good certificate, but for another name
    DavServer plain = s; plain.tls = false; DavClient n4(plain, stop); CHECK(n4.list("/", l)); davTrust = nullptr; CHECK(same(c.list("/", l), "no secure connection")); davTrust = trust;
  } else { DavServer wrong = s; wrong.tls = true; DavClient n5(wrong, stop); CHECK(same(n5.list("/", l), "no secure connection")); }
  stop = true; CHECK(same(c.list("/", l), "stopped")); stop = false;
  // a bad server
  std::string ok = "HTTP/1.1 207 Multi-Status\r\nContent-Type: text/xml\r\n\r\n<?xml version=\"1.0\"?><D:multistatus xmlns:D=\"DAV:\"><D:response><D:href>http://nas/dav/</D:href><D:propstat><D:prop><D:resourcetype><D:collection/></D:resourcetype></D:prop></D:propstat></D:response>";
  auto item = [](std::string href, std::string more) { return "<D:response>\n <D:href>\n" + href + "</D:href><D:propstat><D:prop>" + more + "</D:prop></D:propstat></D:response>"; };
  std::string body = ok + item("/dav/a%20b.txt", "<D:getcontentlength xmlns:x=\"y\">77</D:getcontentlength><D:resourcetype/>") + item("http://nas/dav/sub/", "<D:resourcetype><D:collection></D:collection></D:resourcetype>") + item("/dav/x&#x151;&amp;y", "") + item("/dav/..", "") + item("/dav/a%2Fb", "") + item("/dav/a%0Ab", "") + item("/dav/" + std::string(300, 'n'), "") + item("/dav/huge", "<D:getcontentlength>99999999999</D:getcontentlength>") + "</D:multistatus>";
  CHECK(!bad(body, l) && l.items.size() == 4 && l.items[0].name == "sub" && l.items[0].dir && l.items[1].name == "a b.txt" && l.items[1].size == 77 && l.items[2].size == UINT32_MAX && l.items[3].name == "xő&y");
  CHECK(same(bad(body.substr(0, body.size() - 30), l), "connection lost")); CHECK(same(bad("HTTP/1.1 200 OK\r\n\r\n<html>hi</html>", l), "no WebDAV there")); CHECK(same(bad("SSH-2.0-OpenSSH\r\n\r\n", l), "no WebDAV there")); CHECK(same(bad("", l), "no WebDAV there")); CHECK(same(bad("HTTP/1.1 301 Moved\r\nLocation: https://x/\r\n\r\n", l), "wrong address")); CHECK(same(bad("HTTP/1.1 500 x\r\n\r\n", l), "server error")); CHECK(same(bad(std::string(20000, 'A'), l), "no WebDAV there"));
  CHECK(same(bad("HTTP/1.1 200 OK\r\nContent-Length: 50\r\n\r\nshort", l, &t), "connection lost")); CHECK(!bad("HTTP/1.1 200 OK\r\ncontent-length: 5\r\n\r\nshort and more", l, &t) && t.substr(0, 5) == "short"); CHECK(same(bad("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5\r\nshort\r\n0\r\n\r\n", l, &t), "server not supported"));
  for (int i = 0; i < 3000; i++) { std::string x = body.substr(60); for (int k = rand() % 20; k >= 0; k--) { size_t p = rand() % x.size(); if (rand() & 1) x[p] = rand(); else x.erase(p, rand() % 30); } DavList q; DavXml r(q, "/dav/"); for (size_t p = 0; p < x.size();) { size_t k = std::min<size_t>(1 + rand() % 50, x.size() - p); r.feed(&x[p], k); p += k; } CHECK(q.items.size() <= 20); }       // damaged answers
  // The same words as Apache uses, as on many storage servers.
  { DavList q; DavXml r(q, "/"); std::string x = "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<D:multistatus xmlns:D=\"DAV:\" xmlns:ns0=\"DAV:\">\n"; auto one = [&](const char* href, const char* kind, const char* size) { x += std::string("<D:response xmlns:lp1=\"DAV:\" xmlns:lp2=\"http://apache.org/dav/props/\">\n<D:href>") + href + "</D:href>\n<D:propstat>\n<D:prop>\n" + kind + "\n" + (*size ? std::string("<lp1:getcontentlength>") + size + "</lp1:getcontentlength>\n" : "") + "</D:prop>\n<D:status>HTTP/1.1 200 OK</D:status>\n</D:propstat>\n" + (*size ? "" : "<D:propstat>\n<D:prop>\n<D:getcontentlength/>\n</D:prop>\n<D:status>HTTP/1.1 404 Not Found</D:status>\n</D:propstat>\n") + "</D:response>\n"; };
    one("/", "<lp1:resourcetype><D:collection/></lp1:resourcetype>", ""); one("/docs/", "<lp1:resourcetype><D:collection/></lp1:resourcetype>", ""); one("/h%c3%adr.txt", "<lp1:resourcetype/>", "123"); x += "</D:multistatus>\n"; r.feed(x.data(), x.size()); CHECK(r.complete && q.items.size() == 2 && q.items[0].name == "docs" && q.items[0].dir && q.items[1].name == "hír.txt" && !q.items[1].dir && q.items[1].size == 123); }
  printf("OK: WebDAV over %s, %d checks\n", tls ? "HTTPS" : "HTTP", n);
}
