// Checks a real version.json and its .bin with the same code and key as the board. Usage: update_file_test <folder>
#include <fstream>
#include <iterator>
#include <stdio.h>
#include "../src/core/update.h"
#include "../src/signature.h"
#include "../src/update_key.h"
static std::string file(const std::string& p) { std::ifstream f(p, std::ios::binary); return {std::istreambuf_iterator<char>(f), {}}; }
int main(int, char** a) {
  std::string dir = a[1]; UpdateInfo u; int bad = 0;
  auto check = [&](const char* what, bool ok) { printf("%s: %s\n", ok ? "ok" : "FAILED", what); bad += !ok; };
  const char* p = readUpdate(file(dir + "/version.json"), "heltec-v3", 0x330000, u);
  check(p ? p : "version.json", !p); if (p) return 1;
  auto good = [&](const UpdateInfo& x, const char* board) { return signatureOk(updateMessage(x, board), x.sig, UPDATE_KEY, sizeof UPDATE_KEY); };
  check("signature", good(u, "heltec-v3"));
  UpdateInfo x = u; x.version = "9.9"; check("changed version refused", !good(x, "heltec-v3"));
  x = u; x.sha256[5] ^= 1; check("changed file refused", !good(x, "heltec-v3"));
  x = u; x.sig[40] = x.sig[40] == 'a' ? 'b' : 'a'; check("changed signature refused", !good(x, "heltec-v3"));
  x = u; x.sig = ""; check("missing signature refused", !good(x, "heltec-v3"));
  check("other board refused", !good(u, "other"));
  std::string bin = file(dir + "/" + u.file); uint8_t h[32]; char hex[65];
  mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), (const uint8_t*)bin.data(), bin.size(), h);
  for (int i = 0; i < 32; i++) snprintf(hex + 2 * i, 3, "%02x", h[i]);
  check("size and sha256 of the file", bin.size() == u.size && u.sha256 == hex);
  return bad != 0;
}
