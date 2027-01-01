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
| `firmware/menu` | Deck menu: Notes, Wi-Fi scan, Bluetooth scan, LoRa playground, Snake, Update, VPN (Tailscale), AI chat, SDR, Files (WebDAV), ATtiny85 programmer | 1.9 yes, with the ATtiny85 blink test; the button program and Settings (1.11) work too; **the power switch program and the better button filter (1.12) and the passphrase lock (1.15) only on the PC, not on hardware yet**; Files (1.14) works with an HTTPS storage box. Tested before: it starts, the SDR and the way back, notes, keyboard pairing and AI chat work; VPN and subnet routes work; the LoRa range test, the spectrum and "sniff from the spectrum" worked before 1.6; the one-button control (1.3) and "Auto watch" (1.5) not yet |
| `firmware/ble-test` | Keyboard and touchpad test 1.0 | yes |
| `firmware/esp-sdr` | Our changes to ESP-SDR: serial at 921600, and a spectrum on the OLED. The menu starts it as a second program | yes |
| `ota` | The newest deck menu and SDR, for updates over Wi-Fi | downloading the SDR over Wi-Fi: not yet |

## Flash a board
The .bin files for USB belong on the **Releases** page of this repo. They are uploaded by hand, so that page can still
be empty. After the first installation, the deck menu can update itself: open **Settings > Update** in the menu.

1. Open https://espressif.github.io/esptool-js/ in Chrome or Edge.
2. Baudrate **460800**, click **Connect**, choose the CP2102 port.
3. Set the Flash Address from the table, choose the file, click **Program**. Do not click "Erase Flash".
4. Press **RST**.

If Connect fails: hold PRG, press and release RST, release PRG, try again.

| File | Address | Keyboard pairing | Notes |
|---|---|---|---|
| `deck-menu-1.15-usb-0x0.bin` (new board) | `0x0` | erased | kept |
| `deck-menu-1.15-usb-0xe000.bin` (a board with the deck menu) | `0xe000` | kept | kept |
| `esp-sdr-1.0-deck-0x510000.bin` (the SDR, only with the flash layout of 1.8) | `0x510000` | kept | kept |
| `deck-test-1.0.bin` | `0x0` | erased | not touched |
| `esp-sdr-esp32s3-uart-921600.bin` | `0x0` | erased | not touched |
| `esp-sdr-heltec-v3-oled.bin` | `0x0` | erased | not touched |

A board with menu 1.7 or older needs the new flash layout once, before the SDR fits: see "SDR" in
[firmware/menu/README.md](firmware/menu/README.md). The update over Wi-Fi does not change the layout.

Compare the result of `sha256sum` with this list:

    da45be159ad5f3317e19d0ae005da60c58a6cd37c60bb21f8409edd7ddcbc4d2  deck-menu-1.15-usb-0x0.bin
    cf44b37775e29819b22b0f7482d10d5e9f4b291280b21e7d6cfc7db4a9ef539f  deck-menu-1.15-usb-0xe000.bin
    08fbc838f805f2c12906929c17171e6ed2ff8ed2d565d8d946c3615fad871d84  deck-1.15-bootloader.bin
    6dbbac32fb608e6966d90cc813a1319ea9e9a419987e4214e1da4e3b61b57b1c  deck-1.15-partitions.bin
    cb9d6424c93b4d3a23c07bb9875ea28de8e639c268cdcaad56cbdc4782b5894e  esp-sdr-1.0-deck-0x510000.bin
    368d3030d93d79eae9bd2c77dabb6f42215e6ea0e79dbde7422385c2bb765abd  deck-test-1.0.bin
    b43928f127db851e750e97d2b29596347037ddddcca2e799fec0e538705907a9  esp-sdr-esp32s3-uart-921600.bin
    87632bdb55988d08ab9422d04897899ed072979d65664a98aed686425f9b69eb  esp-sdr-heltec-v3-oled.bin

## Keys
See [firmware/menu/KEYS.md](firmware/menu/KEYS.md). The short version: arrows and Enter to choose, Esc to go back,
PRG button: click = next, double click = open, long press = back.

## Known limits
- The CP2102 USB chip really runs at **921600** at most. A request for 1000000 gives garbage.
- The ESP32-S3 sees only Bluetooth **LE**, so many headphones are not in the Bluetooth scan.
- US keyboard layout, no accented letters. Notes are not encrypted.
- The keyboard test (`ble-test`) writes every pressed key to the USB log. Do not type passwords, and do not put its
  logs in this repo. The deck menu does not log keys.
- The Wi-Fi and Bluetooth scanners only listen and scan. They do not connect, disturb or attack anything.
  Only **Update** and the **VPN** join a Wi-Fi network: the one you choose.
- The Wi-Fi password, the Tailscale login and the token of the AI chat are saved on the board without encryption.
- The AI chat needs your own relay service. It is not in this repo.
- LoRa: connect an 868 MHz antenna before you send anything. The chat is not encrypted, and the sniffer does not
  decrypt anything. The settings follow the EU rules for 869.4-869.65 MHz.

## Licenses
`firmware/esp-sdr` and `ota/esp-sdr-*.bin` are GPL-3.0-or-later (from ESP-SDR by ESPARGOS). The other folders have no license yet.
The deck menu uses open-source libraries: see `firmware/menu/THIRD-PARTY-NOTICES.md`.
