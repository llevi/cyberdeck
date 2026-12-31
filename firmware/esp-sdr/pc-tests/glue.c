/* Runs oled_view.h and the real burst_serial_serve loop order against a fake receiver. */
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#define CHECK(x) do { if (!(x)) { printf("FAILED line %d: %s\n", __LINE__, #x); exit(1); } checks++; } while (0)
#include "band_screen.h"
#include "driver/gpio.h"
#define RING_BANK_BASE 0x3fcb0000u
#define IQ_BUFFER ((uint32_t *)0x3fcd0000)
static int checks;
static int64_t now; static int64_t esp_timer_get_time(void) { return now; }
static int button_down, reserved_ok, oled_ok = 1, pages, fail_capture, gain_fail;
static uint8_t shown[8][128];
esp_err_t gpio_config(const gpio_config_t *c) { (void)c; return 0; }
esp_err_t gpio_set_level(int p, uint32_t v) { (void)p; (void)v; return 0; }
int gpio_get_level(int p) { return p == 0 ? !button_down : 0; }
uint64_t esp_gpio_reserve(uint64_t m) { reserved_ok = m == ((1ull<<0)|(1ull<<8)|(1ull<<12)|(1ull<<17)|(1ull<<18)|(1ull<<21)|(1ull<<36)); return 0; }
bool oled_init(void) { return oled_ok; }
void oled_send_page(unsigned p, const uint8_t d[128]) { memcpy(shown[p], d, 128); pages++; now += 3500; }
typedef enum { GAIN_MANUAL, GAIN_HARDWARE } burst_gain_mode_t;
static burst_gain_mode_t gain_mode = GAIN_HARDWARE; static unsigned gain_code = 40, frequency_mhz = 2412; static int rx_filter = -1, s3_fofs; static bool rx_ready = true, gain_applied = true;
static unsigned gain_max(void) { return 80; }
static uint8_t rx_bandwidth_dcap(unsigned m) { return m ? 11 : 0; }
static unsigned tuned; static int captures;
static void gain_reconfigure(void) { gain_applied = !(gain_fail && gain_mode == GAIN_MANUAL); }
static const char *capture_snapshot(unsigned n, unsigned rate, uint32_t *us) {
    (void)rate; *us = 51; if (!rx_ready) { tuned = frequency_mhz; rx_ready = true; now += 3000; gain_reconfigure(); }
    if (!gain_applied) return "ERR gain\n"; if (fail_capture) { now += 20000; return "ERR"; }
    for (unsigned j = 0; j < n; j++) IQ_BUFFER[j] = (rand() % 13 - 6 & 1023) | (rand() % 13 - 6 & 1023) << 10;
    captures++; now += 2500; return NULL;
}
static int restarts; void esp_restart(void) { restarts++; }
#include "oled_view.h"
static int64_t longest;
static void idle(int ms) { int64_t end = now + ms * 1000ll; while (now < end) { int64_t a = now; oled_view_step(); if (now - a > longest && !fail_capture) longest = now - a; now += 1000; } }
static void press(int ms) { button_down = 1; idle(ms); button_down = 0; idle(50); }
int main(void) {
    CHECK(mmap((void *)0x3fcb0000, 0x40000, PROT_READ | PROT_WRITE, MAP_FIXED_NOREPLACE | MAP_PRIVATE | MAP_ANONYMOUS, -1, 0) == (void *)0x3fcb0000);
    printf("view memory: %zu bytes\n", sizeof(view_memory_t));
    oled_ok = 0; oled_view_init(); idle(100); CHECK(!captures && frequency_mhz == 2412 && gain_mode == GAIN_HARDWARE); /* no display: nothing changes */
    oled_ok = 1; oled_view_init(); CHECK(reserved_ok); now = 1000000;
    idle(3000); CHECK(tuned == 2442 && rx_filter == 0 && gain_mode == GAIN_MANUAL); printf("captures/s %d, display pages/s %d, longest step %.1f ms\n", captures / 3, pages / 3, longest / 1000.); CHECK(pages / 3 >= 60 && longest < 13000);
    press(10); CHECK(tuned == 2442);              /* contact bounce is ignored */
    press(100); CHECK(tuned == 2412 && rx_filter == 11); press(100); CHECK(tuned == 2437); press(100); CHECK(tuned == 2462); press(100); CHECK(tuned == 2442 && rx_filter == 0);
    press(1500); CHECK(view.waterfall && tuned == 2442); press(1500); CHECK(!view.waterfall); press(100); CHECK(tuned == 2412);
    /* the web viewer takes over: its settings come back untouched */
    rx_ready = true; oled_view_suspend(); CHECK(frequency_mhz == 2412 && rx_filter == -1 && gain_mode == GAIN_HARDWARE && gain_code == 40 && !rx_ready);
    frequency_mhz = 2484; rx_filter = 5; gain_mode = GAIN_MANUAL; gain_code = 33; s3_fofs = 250; int p = pages; oled_view_suspend(); CHECK(pages == p && gain_code == 33);
    memset((void *)0x3fcb0000, 0xee, 0x40000);    /* a RING command used the memory */
    idle(1000); CHECK(tuned == 2412 && s3_fofs == 0 && gain_code != 33); oled_view_suspend(); CHECK(frequency_mhz == 2484 && rx_filter == 5 && gain_mode == GAIN_MANUAL && gain_code == 33 && s3_fofs == 250);
    /* failures: message, then recovery */
    idle(300); fail_capture = 1; idle(2000); uint8_t bad[8][128]; memcpy(bad, shown, 1024); fail_capture = 0; idle(500); CHECK(memcmp(bad, shown, 1024)); CHECK(view.failures == 0); { int scale = 0; for (int c = 0; c < 128; c++) scale += shown[7][c] != 0; CHECK(scale > 5); }
    gain_fail = 1; view_select(); idle(1000); CHECK(gain_mode == GAIN_HARDWARE && view.automatic_gain && view.failures == 0); oled_view_suspend(); CHECK(gain_code == 33 && gain_mode == GAIN_MANUAL);
    /* hold PRG 3 seconds: the menu, but only after the release */
    gain_fail = 0; view_select(); idle(500); press(2500); CHECK(!restarts && !view.leaving); button_down = 1; idle(3300); CHECK(view.leaving && !restarts); memcpy(bad, shown, 1024); int seen = captures; idle(2000); CHECK(!restarts && captures == seen && !memcmp(bad, shown, 1024));
    { FILE *f = fopen("out/leave.pgm", "wb"); fprintf(f, "P5 128 64 255\n"); for (int y = 0; y < 64; y++) for (int x = 0; x < 128; x++) fputc(shown[y / 8][x] >> (y & 7) & 1 ? 255 : 0, f); fclose(f); }
    button_down = 0; idle(50); CHECK(restarts == 1);
    printf("all %d checks passed\n", checks); return 0;
}
