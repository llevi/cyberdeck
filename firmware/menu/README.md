# Deck menu (Heltec WiFi LoRa 32 V3)

Start menu for the built-in screen, controlled with a Bluetooth LE keyboard: notes, Wi-Fi scan,
Bluetooth scan, Snake, and updates over Wi-Fi. Keys: see KEYS.md.

## Install with USB (needed once)
1. Open https://espressif.github.io/esptool-js/ in Chrome or Edge. Baudrate 460800, Connect.
2. Choose the file and the Flash Address from this table, then Program. Do not use "Erase Flash".
3. Press RST.

| You have now | File | Address | Keyboard pairing | Notes |
|---|---|---|---|---|
| Deck menu 1.0 | `deck-menu-1.1-update-0x10000.bin` | `0x10000` | kept | kept |
| anything else | `deck-menu-1.1.bin` | `0x0` | erased, pair again | kept |

After the first update over Wi-Fi, do not use the `0x10000` file any more: the board may then run from its second
program area and would ignore it. The `0x0` file always works. It also erases the saved Wi-Fi network.
"Erase Flash" deletes everything, notes too. "Storage error" at the very first start means old data from another
firmware is in the notes area: then use "Erase Flash" once and install again (not if you already have notes!).

## Update over Wi-Fi
Open **Update** in the menu, choose **Check for update**, choose your network and type its password. The deck shows
the new version and asks before it installs. Notes, pairing and Wi-Fi stay. Nothing happens by itself: Wi-Fi is on
only during a scan, a check or an install.

- The program comes from the `ota/` folder of this repo over HTTPS. The deck checks the certificate of the server,
  the size and the SHA-256 of the file. Updates are not signed: who can write to this repo can update the decks.
- It goes to the second program area. If you stop or lose power, the old version is still there.
- A new version must run for 15 seconds. If it crashes or is restarted before that, the old version comes back.
- Only WPA/WPA2/WPA3 and open networks with a visible name. No hotel login pages, no 5 GHz (the chip has 2.4 GHz only).
- The Wi-Fi password is saved on the board without encryption: a person with the board can read it. It is never sent
  to the serial port. "Forget Wi-Fi" deletes it.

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

New version for all decks: change `src/core/version.h`, build, try it on a board with USB, then `./make_ota.sh ../../ota`
and push. For your own repo, change the address in `src/net.cpp`.
Versions 1.1 and 1.1.1 still want a signature. The `sig` line in the 1.1.2 file is only for them; later files have
none, so a deck with 1.1 or 1.1.1 must install 1.1.2 first, or use USB.
