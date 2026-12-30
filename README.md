# Cyberdeck

Firmware for a small home-made computer: Heltec boards, a Bluetooth mini keyboard and, later, a 3D-printed case.

![Screens of the deck menu](docs/menu-screens.png)

## Hardware
- 2 x Heltec WiFi LoRa 32 **V3** (HTIT-WB32LAF): ESP32-S3FN8, 8 MB flash, no PSRAM, 128x64 OLED, SX1262 LoRa, CP2102 USB
- Bluetooth LE mini keyboard with touchpad

Pins from the Heltec V3.2 schematic: OLED SDA 17, SCL 18, RST 21; Vext 36 (LOW = OLED power on); PRG button 0;
LoRa NSS 8, RST 12; USB serial (UART0) 43 / 44.

## What is in this repo
| Folder | What it is | Tested on the real board |
|---|---|---|
| `firmware/menu` | Deck menu: Notes, Wi-Fi scan, Bluetooth scan, Snake, Update | 1.0 yes; 1.1 and updates over Wi-Fi not yet |
| `firmware/ble-test` | Keyboard and touchpad test 1.0 | yes |
| `firmware/esp-sdr` | Our changes to ESP-SDR: serial at 921600, and a spectrum on the OLED | yes, both |
| `ota` | The newest deck menu, signed, for updates over Wi-Fi | see above |

## Flash a board
The .bin files for USB belong on the **Releases** page of this repo. They are uploaded by hand, so that page can still
be empty. After the first installation, the deck menu can update itself: open **Update** in the menu.

1. Open https://espressif.github.io/esptool-js/ in Chrome or Edge.
2. Baudrate **460800**, click **Connect**, choose the CP2102 port.
3. Set the Flash Address from the table, choose the file, click **Program**. Do not click "Erase Flash".
4. Press **RST**.

If Connect fails: hold PRG, press and release RST, release PRG, try again.

| File | Address | Keyboard pairing | Notes |
|---|---|---|---|
| `deck-menu-1.1.bin` | `0x0` | erased | kept |
| `deck-menu-1.1-update-0x10000.bin` (only over deck menu 1.0) | `0x10000` | kept | kept |
| `deck-test-1.0.bin` | `0x0` | erased | not touched |
| `esp-sdr-esp32s3-uart-921600.bin` | `0x0` | erased | not touched |
| `esp-sdr-heltec-v3-oled.bin` | `0x0` | erased | not touched |

Check a file: run `sha256sum -c SHA256SUMS` in its folder, or compare with this list:

    d52a8464b7f93b20c2031fc771a591c28769429d84742e8336af312f1239d6bc  deck-menu-1.1-update-0x10000.bin
    b0edecff6c530a0111c050f3464b180b109908962c0a61708996d454c3c748c5  deck-menu-1.1.bin
    368d3030d93d79eae9bd2c77dabb6f42215e6ea0e79dbde7422385c2bb765abd  deck-test-1.0.bin
    b43928f127db851e750e97d2b29596347037ddddcca2e799fec0e538705907a9  esp-sdr-esp32s3-uart-921600.bin
    87632bdb55988d08ab9422d04897899ed072979d65664a98aed686425f9b69eb  esp-sdr-heltec-v3-oled.bin

## Keys
See [firmware/menu/KEYS.md](firmware/menu/KEYS.md). The short version: arrows and Enter to choose, Esc to go back,
PRG button = back to the menu.

## Known limits
- The CP2102 USB chip really runs at **921600** at most. A request for 1000000 gives garbage.
- The ESP32-S3 sees only Bluetooth **LE**, so many headphones are not in the Bluetooth scan.
- US keyboard layout, no accented letters. Notes are not encrypted.
- The keyboard test (`ble-test`) writes every pressed key to the USB log. Do not type passwords, and do not put its
  logs in this repo. The deck menu does not log keys.
- The Wi-Fi and Bluetooth scanners only listen and scan. They do not connect, disturb or attack anything.
  Only **Update** joins a Wi-Fi network: the one you choose.
- LoRa is not used yet; its chip is held in reset by our own firmware.

## Licenses
`firmware/esp-sdr` is GPL-3.0-or-later (from ESP-SDR by ESPARGOS). The other folders have no license yet.
