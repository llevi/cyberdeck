# deck-ble-test
Heltec WiFi LoRa 32 V3 (ESP32-S3FN8): BLE HID host for a mini keyboard with touchpad, shown on the OLED.

- `src/main.cpp`: Bluetooth, serial log, button. `src/hid_parser.h`: report map + reports. `src/ui.h`: screen.
- Build: `pio run`, then `./make_bin.sh` -> `release/deck-test-1.0.bin` (one file, address 0x0).
- `test/run.sh`: decoder checks and screen pictures on a computer.
- Pins come from Heltec's V3.2 schematic: SDA 17, SCL 18, RST 21, Vext 36 (LOW = on), PRG 0, USB = CP2102 on UART0.
- LoRa: no LoRa code; the SX1262 is held in reset.
- Keyboard layout: US. Unknown services (0xAE40) are only listened to, never written.
- Not tested without hardware: Bluetooth (scan, pairing, reconnect), the real OLED, the touchpad.
