/* Cyberdeck patch: no PSRAM. Reads a Tailscale MapResponse stream (4-byte little-endian length + JSON, repeated) in pieces of any size and
 * keeps only the parts that MicroLink uses, so the whole answer (often > 25 KB) never has to be in memory. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifndef ML_KEEP_REGIONS
#define ML_KEEP_REGIONS {4, 14, 22, 26, 28}     /* Frankfurt, Amsterdam, Warsaw, Nuremberg, Helsinki */
#endif
#define SLIM_DEPTH 24
enum { SLIM_OBJ = 1, SLIM_ARR, SLIM_DERP, SLIM_REGIONS };       /* kinds of containers */
typedef struct {
    char *out; size_t len, cap;                 /* the slim message; out[len] is always 0 */
    size_t raw, left;                           /* bytes of this message: total, still to come */
    uint8_t head[4]; uint8_t nhead;
    uint8_t kind[SLIM_DEPTH + 1]; bool any[SLIM_DEPTH + 1]; int depth;
    char key[40]; uint8_t nkey;                 /* the current key, held back until we know if we want it */
    bool str, esc, inkey, wantkey; int skip;    /* skip: 0 = no, else 1 + open brackets inside the skipped value */
    bool failed;
} ml_slim_t;
typedef void (*ml_slim_done_t)(void *arg, char *json, size_t len);

static void slim_free(ml_slim_t *s) { free(s->out); memset(s, 0, sizeof *s); }
static void slim_put(ml_slim_t *s, const char *p, size_t n) {
    if (s->failed) return;
    if (s->len + n + 1 > s->cap) {
        size_t cap = (s->len + n + 1 + 2047) & ~(size_t)2047;
        char *b = (char *)realloc(s->out, cap);
        if (!b) { s->failed = true; return; }
        s->out = b; s->cap = cap;
    }
    memcpy(s->out + s->len, p, n); s->len += n; s->out[s->len] = 0;
}
static bool slim_unwanted(const ml_slim_t *s) {
    static const char *const drop[] = {"CapMap", "Capabilities", "UserProfiles", "DNSConfig", "SSHPolicy", "ClientVersion", "Hostinfo", "HomeParams", "CapGrant", "KeySignature"};
    static const int keep[] = ML_KEEP_REGIONS;
    if (s->kind[s->depth] == SLIM_REGIONS) {
        int id = atoi(s->key);
        for (size_t i = 0; i < sizeof keep / sizeof *keep; i++) if (keep[i] == id) return false;
        return true;
    }
    for (size_t i = 0; i < sizeof drop / sizeof *drop; i++) if (!strcmp(drop[i], s->key)) return true;
    return false;
}
static void slim_char(ml_slim_t *s, char c) {
    if (s->skip) {                                              /* inside a value we don't want */
        if (s->str) { if (s->esc) s->esc = false; else if (c == '\\') s->esc = true; else if (c == '"') s->str = false; return; }
        if (c == '"') { s->str = true; return; }
        if (c == '{' || c == '[') { s->skip++; return; }
        if (s->skip > 1) { if (c == '}' || c == ']') s->skip--; return; }
        if (c != ',' && c != '}') return;
        s->skip = 0;                                            /* the value ended; c belongs to the object around it */
    }
    if (s->inkey) {
        if (!s->esc && c == '"') { s->inkey = false; s->key[s->nkey] = 0; return; }
        s->esc = !s->esc && c == '\\';
        if (s->nkey >= sizeof s->key - 1) { s->failed = true; return; }     /* no real key is this long... */
        s->key[s->nkey++] = c; return;
    }
    if (s->str) { slim_put(s, &c, 1); if (s->esc) s->esc = false; else if (c == '\\') s->esc = true; else if (c == '"') s->str = false; return; }
    if (c == ' ' || c == '\n' || c == '\r' || c == '\t') return;
    bool obj = s->depth && s->kind[s->depth] != SLIM_ARR;
    if (obj && s->wantkey && c == '"') { s->inkey = true; s->nkey = 0; s->wantkey = false; return; }
    if (obj && c == ':') {
        if (slim_unwanted(s)) { s->skip = 1; return; }
        if (s->any[s->depth]) slim_put(s, ",", 1);
        s->any[s->depth] = true;
        slim_put(s, "\"", 1); slim_put(s, s->key, s->nkey); slim_put(s, "\":", 2); return;
    }
    if (obj && c == ',') { s->wantkey = true; return; }         /* written later, before the next wanted key */
    if (c == '{' || c == '[') {
        if (s->depth >= SLIM_DEPTH) { s->failed = true; return; }
        uint8_t k = c == '[' ? SLIM_ARR : SLIM_OBJ;
        if (c == '{' && s->depth == 1 && !strcmp(s->key, "DERPMap")) k = SLIM_DERP;
        else if (c == '{' && obj && s->kind[s->depth] == SLIM_DERP && !strcmp(s->key, "Regions")) k = SLIM_REGIONS;
        s->depth++; s->kind[s->depth] = k; s->any[s->depth] = false; s->wantkey = c == '{';
    } else if (c == '}' || c == ']') {
        if (!s->depth) { s->failed = true; return; }
        s->depth--; s->wantkey = false;
    } else if (c == '"') s->str = true;
    slim_put(s, &c, 1);
}
/* Feed bytes; done() gets every complete message. false = out of memory or not the format we expect. */
static bool slim_feed(ml_slim_t *s, const uint8_t *p, size_t n, ml_slim_done_t done, void *arg) {
    while (n && !s->failed) {
        if (s->nhead < 4) {
            s->head[s->nhead++] = *p++; n--;
            if (s->nhead == 4) {
                s->raw = s->left = (size_t)s->head[0] | (size_t)s->head[1] << 8 | (size_t)s->head[2] << 16 | (size_t)s->head[3] << 24;
                if (s->raw > 1000000) { s->failed = true; break; }
                if (!s->raw) s->nhead = 0;
                s->depth = 0; s->str = s->esc = s->inkey = s->wantkey = false; s->skip = 0; s->nkey = 0; s->key[0] = 0;
            }
            continue;
        }
        slim_char(s, (char)*p++); n--;
        if (!--s->left && !s->failed) {
            s->nhead = 0;
            if (s->depth || s->str || s->skip || !s->len) { s->failed = true; break; }
            done(arg, s->out, s->len);
            free(s->out); s->out = NULL; s->len = s->cap = 0;
        }
    }
    return !s->failed;
}
/* Takes HTTP/2 frames apart, also in pieces of any size, and passes on the DATA of one stream. */
typedef struct { uint8_t head[9]; uint8_t nhead; uint32_t left; bool ended; } ml_slim_h2_t;
static bool slim_h2_feed(ml_slim_h2_t *h, uint32_t stream, const uint8_t *p, size_t n, ml_slim_t *s, ml_slim_done_t done, void *arg) {
    while (n) {
        if (h->nhead < 9) {
            h->head[h->nhead++] = *p++; n--;
            if (h->nhead < 9) continue;
            h->left = (uint32_t)h->head[0] << 16 | (uint32_t)h->head[1] << 8 | h->head[2];
            if (h->left > 16384) return false;
        }
        uint32_t id = (uint32_t)(h->head[5] & 0x7F) << 24 | (uint32_t)h->head[6] << 16 | (uint32_t)h->head[7] << 8 | h->head[8];
        size_t k = n < h->left ? n : h->left;
        if (k && h->head[3] == 0 && id == stream && !slim_feed(s, p, k, done, arg)) return false;
        p += k; n -= k; h->left -= (uint32_t)k;
        if (!h->left) {
            if (id == stream && ((h->head[3] <= 1 && (h->head[4] & 1)) || h->head[3] == 3)) h->ended = true;
            if (h->head[3] == 7) h->ended = true;               /* GOAWAY */
            h->nhead = 0;
        }
    }
    return true;
}
