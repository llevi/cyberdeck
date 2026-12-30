#include "oled.h"
#include "driver/gpio.h"
#include "driver/i2c_master.h"
#include "esp_rom_sys.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
constexpr gpio_num_t SDA = GPIO_NUM_17, SCL = GPIO_NUM_18, RST = GPIO_NUM_21, VEXT = GPIO_NUM_36;
u8g2_t oled;
static i2c_master_dev_handle_t dev;
static uint8_t sendBytes(u8x8_t*, uint8_t msg, uint8_t n, void* p) {
  static uint8_t buf[64]; static size_t len;
  switch (msg) {
    case U8X8_MSG_BYTE_START_TRANSFER: len = 0; break;
    case U8X8_MSG_BYTE_SEND: for (int i = 0; i < n && len < sizeof buf; i++) buf[len++] = ((uint8_t*)p)[i]; break;
    case U8X8_MSG_BYTE_END_TRANSFER: i2c_master_transmit(dev, buf, len, 100); break;
  }
  return 1;
}
static uint8_t gpioDelay(u8x8_t*, uint8_t msg, uint8_t n, void*) {
  if (msg == U8X8_MSG_DELAY_MILLI) vTaskDelay(pdMS_TO_TICKS(n) + 1);
  if (msg == U8X8_MSG_GPIO_RESET) gpio_set_level(RST, n);
  return 1;
}
void oledBegin() {
  gpio_config_t g = {}; g.pin_bit_mask = 1ULL << VEXT | 1ULL << RST; g.mode = GPIO_MODE_OUTPUT; gpio_config(&g);
  gpio_set_level(VEXT, 0); vTaskDelay(pdMS_TO_TICKS(50));
  i2c_master_bus_config_t b = {}; b.i2c_port = I2C_NUM_0; b.sda_io_num = SDA; b.scl_io_num = SCL; b.clk_source = I2C_CLK_SRC_DEFAULT; b.glitch_ignore_cnt = 7; b.flags.enable_internal_pullup = true;
  i2c_master_bus_handle_t bus; ESP_ERROR_CHECK(i2c_new_master_bus(&b, &bus));
  i2c_device_config_t d = {}; d.dev_addr_length = I2C_ADDR_BIT_LEN_7; d.device_address = 0x3C; d.scl_speed_hz = 400000;
  ESP_ERROR_CHECK(i2c_master_bus_add_device(bus, &d, &dev));
  u8g2_Setup_ssd1306_i2c_128x64_noname_f(&oled, U8G2_R0, sendBytes, gpioDelay);
  u8g2_InitDisplay(&oled); u8g2_SetPowerSave(&oled, 0); u8g2_ClearBuffer(&oled); u8g2_SendBuffer(&oled);
}
