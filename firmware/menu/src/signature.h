// Checks who made an update: ECDSA (P-256) signature over the text from updateMessage().
#pragma once
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>
#include <string>

inline bool signatureOk(const std::string& message, const std::string& hexSignature, const char* key, size_t keySize) {
  uint8_t sig[80], hash[32];
  size_t n = hexSignature.size() / 2;
  if (hexSignature.size() % 2 || n < 8 || n > sizeof sig) return false;
  auto digit = [](char c) { return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1; };
  for (size_t i = 0; i < n; i++) {
    int a = digit(hexSignature[2 * i]), b = digit(hexSignature[2 * i + 1]);
    if (a < 0 || b < 0) return false;
    sig[i] = a << 4 | b;
  }
  if (mbedtls_md(mbedtls_md_info_from_type(MBEDTLS_MD_SHA256), (const uint8_t*)message.data(), message.size(), hash)) return false;
  mbedtls_pk_context pk;
  mbedtls_pk_init(&pk);
  bool ok = mbedtls_pk_parse_public_key(&pk, (const uint8_t*)key, keySize) == 0 &&   // keySize includes the final 0
            mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, hash, sizeof hash, sig, n) == 0;
  mbedtls_pk_free(&pk);
  return ok;
}
