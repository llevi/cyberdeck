#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "band_screen.h"
#include "band_spectrum.h"
#include "oled_ssd1306.h"
#include "driver/gpio.h"
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } checks++; } while (0)
static int checks;
/* ---- simulated SSD1306 on a decoded I2C bus ---- */
static uint32_t cycles, last_rise, shortest = 1e9;
static int level[49], sda_low_by_display, bits, count, active, control, present = 1, powered, page, column, on;
static uint8_t byte_, ram[8][128];
uint32_t esp_cpu_get_cycle_count(void) { return cycles += 20; }
void vTaskDelay(int t) { cycles += t * 240000; }
esp_err_t gpio_config(const gpio_config_t *c) { (void)c; return ESP_OK; }
int gpio_get_level(int pin) { return pin == 17 ? level[17] && !sda_low_by_display : level[pin]; }
static void got(uint8_t v) {
    static int skip;
    if (count == 0) { active = v == 0x78 && present && level[21] && !level[36]; return; }
    if (!active) return;
    if (count == 1) { control = v; skip = 0; return; }
    if (control == 0x40) { ram[page][column] = v; column = (column + 1) & 127; return; }
    if (skip) { skip--; return; }
    if (v == 0xd5 || v == 0xa8 || v == 0xd3 || v == 0x8d || v == 0x20 || v == 0xda || v == 0x81 || v == 0xd9 || v == 0xdb) skip = 1;
    else if (v >= 0xb0 && v <= 0xb7) page = v & 7;
    else if (v < 0x10) column = (column & 0xf0) | v;
    else if (v < 0x20) column = (column & 15) | (v & 15) << 4;
    else if (v == 0xaf) on = 1; else if (v == 0xae) on = 0;
}
esp_err_t gpio_set_level(int pin, uint32_t v) {
    int old = level[pin]; level[pin] = v; cycles += 20;
    if (pin == 17 && level[18] && old != (int)v) { bits = 0; count = 0; sda_low_by_display = 0; active = !v; byte_ = 0; }
    if (pin == 18 && v && !old) {
        if (last_rise && cycles - last_rise < shortest) shortest = cycles - last_rise;
        last_rise = cycles;
        if (bits < 8) byte_ = byte_ << 1 | level[17];
        bits++;
    }
    if (pin == 18 && !v && old) {
        if (bits == 8) { got(byte_); count++; sda_low_by_display = active; }
        else if (bits == 9) { bits = 0; byte_ = 0; sda_low_by_display = 0; }
    }
    (void)powered; return ESP_OK;
}
/* ---- simulated radio ---- */
static double gauss(void) { return sqrt(-2 * log((rand() + 1.0) / (RAND_MAX + 2.0))) * cos(2 * M_PI * rand() / RAND_MAX); }
static uint32_t iq[4096];
typedef struct { double offset, width, amp; } sig_t; /* MHz from center */
static void make(double fs, double noise, const sig_t *s, int ns) {
    static double phase[16][64];
    int car = 40;
    for (int k = 0; k < ns; k++) for (int c = 0; c < car; c++) phase[k][c] = 2 * M_PI * rand() / RAND_MAX;
    for (int j = 0; j < 4096; j++) {
        double i = gauss() * noise + 6, q = gauss() * noise - 4;
        for (int k = 0; k < ns; k++) {
            if (s[k].width == 0) { double a = 2 * M_PI * s[k].offset * j / fs; i += s[k].amp * cos(a); q += s[k].amp * sin(a); continue; }
            for (int c = 0; c < car; c++) { double f = s[k].offset + s[k].width * ((c + .5) / car - .5), a = 2 * M_PI * f * j / fs + phase[k][c]; i += s[k].amp / sqrt(car) * cos(a); q += s[k].amp / sqrt(car) * sin(a); }
        }
        q = -q; /* the receiver delivers inverted Q */
        int I = lrint(i), Q = lrint(q); I = I > 511 ? 511 : I < -512 ? -512 : I; Q = Q > 511 ? 511 : Q < -512 ? -512 : Q;
        iq[j] = (I & 1023) | (Q & 1023) << 10 | 0xabc00000u;
    }
}
static void shot(const char *name) {
    char f[80]; snprintf(f, sizeof f, "out/%s.pgm", name); FILE *o = fopen(f, "wb"); fprintf(o, "P5 128 64 255\n");
    for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) fputc(ram[y / 8][x] >> (y & 7) & 1 ? 255 : 0, o);
    fclose(o);
}
static void show(const band_screen_t *s) { for (int p = 0; p < 8; p++) oled_send_page(p, s->image[p]); CHECK(!memcmp(ram, s->image, 1024)); }
static band_spectrum_t sp; static band_screen_t sc; static uint8_t lv[128];
static int top(void) { int b = 0; for (int c = 0; c < 128; c++) if (lv[c] > lv[b]) b = c; return b; }
int main(void) {
    present = 0; CHECK(!oled_init()); present = 1; memset(ram, 0x55, sizeof ram); CHECK(oled_init()); CHECK(on);
    for (int p = 0; p < 8; p++) for (int c = 0; c < 128; c++) CHECK(!ram[p][c]);
    printf("I2C clock up to %.0f kHz\n", 240e3 / shortest);
    band_spectrum_init(&sp); CHECK(!band_spectrum_finish(&sp, lv));
    /* noise only: nothing visible */
    for (int k = 0; k < 40; k++) { make(80, 5, 0, 0); band_spectrum_add(&sp, iq, 4096); }
    CHECK(fabs(sp.quiet_rms - 5 * sqrt(2)) < .4); CHECK(band_spectrum_finish(&sp, lv));
    printf("noise only: highest column %d dB above the floor\n", lv[top()]); CHECK(lv[top()] <= 5);
    /* tones land in the right column, on the right side, with the right height */
    const double off[] = {-38, -30, -10.3, 5, 20, 38}; int h[6];
    for (int t = 0; t < 6; t++) { sig_t s = {off[t], 0, 60}; make(80, 5, &s, 1); band_spectrum_add(&sp, iq, 4096); band_spectrum_finish(&sp, lv); int want = (int)floor((off[t] + 40) / 80 * 128); h[t] = lv[top()]; if (abs(top() - want) > 1) printf("tone %g: column %d, expected %d\n", off[t], top(), want); CHECK(abs(top() - want) <= 1); }
    printf("tone 60 steps: %d..%d dB\n", h[0], h[5]);
    { sig_t s = {20, 0, 6}; make(80, 5, &s, 1); band_spectrum_add(&sp, iq, 4096); band_spectrum_finish(&sp, lv); printf("tone 6 steps: %d dB (want about 20 less)\n", lv[top()]); CHECK(abs(h[4] - lv[top()] - 20) <= 2); }
    /* one short burst among many quiet captures is kept */
    { sig_t s = {-5, 18, 80}; for (int k = 0; k < 25; k++) { make(80, 5, &s, k == 12); band_spectrum_add(&sp, iq, 4096); } band_spectrum_finish(&sp, lv); CHECK(lv[56] > 15 && lv[110] < 6 && lv[5] < 6); }
    /* a constantly busy band: floor rises only slowly */
    { sig_t s = {0, 70, 80}; float f = sp.floor; for (int u = 0; u < 10; u++) { make(80, 5, &s, 1); band_spectrum_add(&sp, iq, 4096); band_spectrum_finish(&sp, lv); } CHECK(sp.floor < f + 1.1f && lv[40] > 12); }
    /* gain control */
    { band_gain_t g; band_gain_init(&g, 60); int64_t t = 0; band_spectrum_restart(&sp); CHECK(!band_gain_step(&g, &sp, 80, t));
      for (int u = 0; u < 100; u++, t += 100000) { double nz = pow(10, (g.gain - 70) / 20.) * 4; make(80, nz, 0, 0); band_spectrum_restart(&sp); band_spectrum_add(&sp, iq, 4096); band_gain_step(&g, &sp, 80, t); }
      printf("gain settles at %d\n", g.gain); CHECK(g.gain >= 66 && g.gain <= 74); int quiet = g.gain;
      sig_t s = {10, 18, 900}; for (int u = 0; u < 3; u++, t += 100000) { band_spectrum_restart(&sp); for (int k = 0; k < 3; k++) { make(80, 4, &s, 1); band_spectrum_add(&sp, iq, 4096); } CHECK(sp.clipped >= 2); CHECK(band_gain_step(&g, &sp, 80, t)); }
      CHECK(g.gain == quiet - 18); for (int u = 0; u < 200; u++, t += 100000) { make(80, .5, 0, 0); band_spectrum_restart(&sp); band_spectrum_add(&sp, iq, 4096); band_gain_step(&g, &sp, 80, t); } CHECK(g.gain == quiet - 16);
      for (int u = 0; u < 400; u++, t += 100000) { make(80, .5, 0, 0); band_spectrum_restart(&sp); band_spectrum_add(&sp, iq, 4096); band_gain_step(&g, &sp, 74, t); } CHECK(g.gain == 74); }
    /* pictures: a typical home: strong channel 1, weak 6, medium 11, Bluetooth */
    const band_view_t all = {2442, 80, "ALL"}, ch6 = {2437, 40, "CH6"}, ch11 = {2462, 40, "CH11"};
    for (int wf = 0; wf < 2; wf++) {
        band_spectrum_init(&sp); band_screen_start(&sc, &all, wf); show(&sc);
        for (int u = 0; u < 60; u++) {
            for (int k = 0; k < 8; k++) { sig_t s[4]; int n = 0; int r = rand() % 10; if (r < 2) s[n++] = (sig_t){-30, 17, 220}; else if (r == 3) s[n++] = (sig_t){20, 17, 60}; else if (r == 4) s[n++] = (sig_t){-5, 17, 18}; if (rand() % 6 == 0) s[n++] = (sig_t){rand() % 78 - 39, 1, 25}; make(80, 5, s, n); band_spectrum_add(&sp, iq, 4096); }
            band_spectrum_finish(&sp, lv); band_screen_update(&sc, &all, lv);
        }
        show(&sc); shot(wf ? "2-all-waterfall" : "1-all-bars");
    }
    band_spectrum_init(&sp); band_screen_start(&sc, &ch6, false);
    for (int u = 0; u < 10; u++) { sig_t s = {0, 17, 90}; for (int k = 0; k < 6; k++) { make(40, 5, &s, k == 2); band_spectrum_add(&sp, iq, 4096); } band_spectrum_finish(&sp, lv); band_screen_update(&sc, &ch6, lv); }
    show(&sc); shot("3-ch6-bars");
    memset(lv, 255, 128); band_screen_start(&sc, &ch11, false); band_screen_update(&sc, &ch11, lv); show(&sc); shot("4-extreme");
    band_screen_message(&sc, "USED BY", "COMPUTER"); show(&sc); shot("5-message");
    band_screen_message(&sc, "RECEIVER", "ERROR"); show(&sc); shot("6-error");
    for (int r = 0; r < 2000; r++) { for (int j = 0; j < 4096; j++) iq[j] = rand() * 2u ^ rand(); band_spectrum_add(&sp, iq, rand() % 4097); band_spectrum_finish(&sp, lv); band_screen_update(&sc, r & 1 ? &all : &ch11, lv); if (r % 50 == 0) band_screen_start(&sc, &all, r % 100 == 0); }
    printf("all %d checks passed\n", checks); return 0;
}
