// The four wires to an ATtiny85: plain GPIOs, about 25 kHz.
#include <initializer_list>
#include "isp.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
constexpr gpio_num_t RESET = GPIO_NUM_34, SCK = GPIO_NUM_33, MISO = GPIO_NUM_48, MOSI = GPIO_NUM_26;    // 26 is free: this board has no PSRAM
constexpr int HALF_US = 20;

static void mode(gpio_num_t p, gpio_mode_t m, bool up = false) {
  gpio_config_t g = {}; g.pin_bit_mask = 1ULL << p; g.mode = m; g.pull_up_en = up ? GPIO_PULLUP_ENABLE : GPIO_PULLUP_DISABLE; gpio_config(&g);
}
void ispRelease() { for (auto p : {MOSI, SCK, MISO, RESET}) mode(p, GPIO_MODE_INPUT); }       // RESET last: then the chip starts

class Wires : public IspWire {
  void hold(bool on) override {
    if (!on) { ispRelease(); return; }
    gpio_set_level(RESET, 0); mode(RESET, GPIO_MODE_OUTPUT_OD);                                // first stop the chip, so it does not drive our pins
    esp_rom_delay_us(200);
    gpio_set_level(SCK, 0); mode(SCK, GPIO_MODE_OUTPUT); gpio_set_level(MOSI, 0); mode(MOSI, GPIO_MODE_OUTPUT);
    mode(MISO, GPIO_MODE_INPUT, true);                                                        // no chip = all ones
  }
  void reset(bool low) override { gpio_set_level(RESET, !low); }                              // open drain: never drives it high
  uint8_t swap(uint8_t out) override {
    uint8_t in = 0;
    for (int i = 7; i >= 0; i--) {
      gpio_set_level(MOSI, out >> i & 1); esp_rom_delay_us(HALF_US);
      gpio_set_level(SCK, 1); in = in << 1 | gpio_get_level(MISO); esp_rom_delay_us(HALF_US);  // the chip changes MISO when SCK falls
      gpio_set_level(SCK, 0);
    }
    return in;
  }
  void waitMs(int ms) override { vTaskDelay(pdMS_TO_TICKS(ms) + 1); }
  void link(bool on) override {
    if (!on) { ispRelease(); return; }
    gpio_set_level(SCK, 1); mode(SCK, GPIO_MODE_OUTPUT_OD, true); mode(MISO, GPIO_MODE_INPUT, true);
  }
  void sckLow(bool low) override { gpio_set_level(SCK, !low); }
  bool miso() override { return gpio_get_level(MISO); }
  void waitUs(int us) override { esp_rom_delay_us(us); }
};
IspWire& ispWire() { static Wires w; return w; }
