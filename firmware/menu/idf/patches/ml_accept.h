/* cyberdeck: use the subnet routes of other devices (like "tailscale up --accept-routes").
 * The routes come from the tailnet at run time. Only private IPv4 networks: never an exit node, never a public address. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#define ML_ACCEPT_ROUTES 3      /* for each device; the WireGuard table has one more place, for its own address */
typedef struct { uint32_t net; uint8_t len; } ml_accept_t;
static inline uint32_t ml_accept_mask(uint8_t len) { return len ? 0xFFFFFFFFu << (32 - len) : 0; }
static inline bool ml_accept_has(const ml_accept_t *r, uint32_t ip) { return r->len && (ip & ml_accept_mask(r->len)) == r->net; }
static inline bool ml_accept_parse(const char *s, ml_accept_t *r) {
    unsigned a, b, c, d, n; char end;
    if (!s || sscanf(s, "%3u.%3u.%3u.%3u/%2u%c", &a, &b, &c, &d, &n, &end) != 5 || a > 255 || b > 255 || c > 255 || d > 255 || n > 32) return false;
    static const ml_accept_t private_nets[] = {{0x0A000000u, 8}, {0xAC100000u, 12}, {0xC0A80000u, 16}};
    r->len = (uint8_t)n; r->net = (a << 24 | b << 16 | c << 8 | d) & ml_accept_mask(r->len);
    for (int i = 0; i < 3; i++) if (n >= private_nets[i].len && ml_accept_has(&private_nets[i], r->net)) return true;
    return false;
}
