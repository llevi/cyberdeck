# Deck menu 1.0 (Heltec WiFi LoRa 32 V3)

Start menu for the built-in screen, controlled with a Bluetooth LE keyboard: notes, Wi-Fi scan,
Bluetooth scan, Snake. Keys: see KEYS.md.

## Install
1. Open https://espressif.github.io/esptool-js/ in Chrome or Edge. Baudrate 460800, Connect.
2. Flash Address `0x0`, file `deck-menu-1.0.bin`, Program. Do not use "Erase Flash".
3. Press RST. Put the keyboard in pairing mode.

| File | Address | Keyboard pairing | Notes |
|---|---|---|---|
| `deck-menu-1.0.bin` | `0x0` | erased, pair again | kept |
| `deck-menu-1.0-update-0x10000.bin` | `0x10000` | kept | kept |

Use the second file only when this firmware is already on the board. "Erase Flash" deletes everything, notes too.
"Storage error" at the very first start means old data from another firmware is in the notes area: then use
"Erase Flash" once and install again. (If you already have notes, do not do this.)

## Good to know
- Notes are saved 3 seconds after the last key, and when you leave the note. Up to 50 notes, 4000 letters each.
- Notes are not encrypted: a person with the board can read them.
- To copy notes to a computer: serial monitor at 115200, press P in the notes list, or send the word `notes`.
- US keyboard layout; no accented letters yet.
- The scanners never connect to anything. The Bluetooth list shows only Bluetooth LE devices. Many headphones
  use classic Bluetooth, and this chip cannot see that.
- Typed keys are never sent to the serial port. The LoRa chip stays switched off (held in reset).

## Source
`src/core` knows nothing about the board: apps draw through `Screen` and ask `Board` for everything.
For a color display write a new `Screen` class like `src/oled_screen.h`. For a new app, write a class based on
`App` and add one `deck.add(...)` line in `src/main.cpp`.
Build: `pio run`, then `./make_bin.sh` (needs esptool). PC test: `test/run.sh`.
