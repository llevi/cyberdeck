# Deck menu (Heltec WiFi LoRa 32 V3)

Start menu for the built-in screen, controlled with a Bluetooth LE keyboard: notes, Wi-Fi scan,
Bluetooth scan, LoRa playground, Snake, and updates over Wi-Fi. Keys: see KEYS.md.

## Install with USB (once for every board)
1. Open https://espressif.github.io/esptool-js/ in Chrome or Edge. Baudrate 460800, Connect.
2. Flash Address `0x0`, file `deck-menu-1.5-usb-0x0.bin` (not the file from `ota/`), Program. Do not use "Erase Flash".
3. Press RST.

This file keeps the notes, but erases the keyboard pairing and the saved Wi-Fi network. Later versions come over Wi-Fi.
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

## LoRa playground
**Connect an 868 MHz antenna first.** Sending without an antenna can damage the radio. The deck sends nothing until you
answer the antenna question; before that it only listens. The board must be the HF version (863-928 MHz).

- **Chat**: short messages between decks. `(ok)` = another deck received it. Everybody nearby can read it: no secrets.
  Messages arrive only while the LoRa app is open, and are not saved.
- **Range test**: sends a ping; the other deck answers. `there -71 here -74` = signal in dBm at the other deck and here.
  A number closer to 0 is stronger.
  A deck without a keyboard can do this too, see "PRG button" in KEYS.md.
- **Sniffer**: listens to your own decks, Meshtastic, MeshCore and LoRaWAN (one channel and SF at a time). It shows only what everybody
  can read: sender, type, counters, public names. It does not decrypt, store or send anything.
- **Spectrum**: signal strength from 863 to 870 MHz, about 3 times per second. The low bars are noise; the dots remember
  peaks. The title shows the strongest frequency (MHz) and its level (dBm), or `quiet`. Short signals can be missed.
- **Sniff from the spectrum**: choose a peak and press S (or double click PRG). The deck tests all likely settings near
  that frequency for LoRa chirps, several per second. When it finds some, it stays there and waits for packets. Many
  devices at 868 MHz do not use LoRa: then it finds nothing.
- **Auto watch**: open it and leave the deck alone. It watches the spectrum, hunts at every new signal, and in between
  listens to the usual networks and to the settings that already worked. It lists the last 60 packets and the places
  with signals, with their age. It is one radio: it listens to one thing at a time and will miss packets. Leaving the
  page stops the watch. The list stays until the board restarts; nothing is written to the flash.
- **Settings**: your name, and the speed: fast (SF7), normal (SF9), far (SF11). Both decks need the same speed.

Radio rules (EU): the chat uses 869.475 MHz, 125 kHz, 14 dBm (25 mW), and never sends more than 336 seconds in an hour;
869.40-869.65 MHz allows 10 % (360 seconds). It listens before it sends. Restarting the board resets the counter.
Outside the EU, other rules apply: change `deckChannel()` in `src/core/lora.h` first.

## Good to know
- Notes are saved 3 seconds after the last key, and when you leave the note. Up to 50 notes, 4000 letters each.
- Notes are not encrypted: a person with the board can read them.
- To copy notes to a computer: serial monitor at 115200, press P in the notes list, or send the word `notes`.
- US keyboard layout; no accented letters yet.
- The scanners never connect to anything. The Bluetooth list shows only Bluetooth LE devices. Many headphones
  use classic Bluetooth, and this chip cannot see that.
- Typed keys are never sent to the serial port. The LoRa chip is off when the LoRa app is closed.

## Source
`src/core` knows nothing about the board: apps draw through `Screen` and ask `Board` for everything.
For a color display write a new `Screen` class like `src/oled_screen.h`. For a new app, write a class based on
`App` and add one `deck.add(...)` line in `src/main.cpp`.
Build: `pio run`, then `./make_bin.sh` (needs esptool). PC test: `test/run.sh`.

New version for all decks: change `src/core/version.h`, build, try it on a board with USB, then `./make_ota.sh ../../ota`
and push. For your own repo, change the address in `src/net.cpp`.
Versions 1.1 and 1.1.1 still want a signature. The `sig` line in the 1.1.2 file is only for them; later files have
none, so a deck with 1.1 or 1.1.1 must install 1.1.2 first, or use USB.
