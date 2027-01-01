# Deck menu (Heltec WiFi LoRa 32 V3)

Start menu for the built-in screen, controlled with a Bluetooth LE keyboard: notes, Wi-Fi scan,
Bluetooth scan, LoRa playground, Snake, updates over Wi-Fi, a VPN mode (Tailscale) with an AI chat, and a programmer for the ATtiny85. Keys: see KEYS.md.

## Install with USB (once for every board)
1. Open https://espressif.github.io/esptool-js/ in Chrome or Edge. Baudrate 460800, Connect.
2. Flash Address `0x0`, file `deck-menu-1.15-usb-0x0.bin` (not the file from `ota/`), Program. Do not use "Erase Flash".
3. Press RST.

This file keeps the notes, but erases the keyboard pairing and the saved Wi-Fi network. Later versions come over Wi-Fi.
"Erase Flash" deletes everything, notes too. "Storage error" at the very first start means old data from another
firmware is in the notes area: then use "Erase Flash" once and install again (not if you already have notes!).

## Update over Wi-Fi
Open **Settings > Update** in the menu, choose **Check for update**, choose your network and type its password. The deck shows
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

## VPN (Tailscale)
Connects the deck to your own Tailscale network with [MicroLink](https://github.com/CamM2325/microlink), an unofficial library
that is still young. Tailscale Inc. has nothing to do with this project.

1. Save your Wi-Fi in **Settings > Update** first. Then open **VPN** and press Enter: the deck restarts into the VPN mode, because
   Tailscale needs most of the memory. The other apps do not run there.
2. The first time, a QR code appears. Scan it and log in to Tailscale. No key has to be typed. The deck is called `cyberdeck`.
3. The screen shows the address in the tailnet, the devices (`direct`, or through a `relay`) and the free memory in KB.
4. Esc or a long press on PRG restarts into the menu. After a crash or a power loss the deck starts in the menu too.

- The login (node key) is saved on the board **without encryption**, unless you make a passphrase (see below): a person with the board can use it. Limit what
  `cyberdeck` may reach with an access rule in the Tailscale admin console, and remove it there if you lose the board.
- Subnet routes of your other devices work (private IPv4 networks, up to 3 for each device): `routes` shows them. Nothing is
  written in the code: Tailscale sends them, and your access rules must allow them. No exit nodes and no names behind a subnet router.
- `logout` deletes the login from the board. Remove the device in the admin console too.
- Only the European relay regions (Frankfurt, Amsterdam, Warsaw, Nuremberg, Helsinki) are used: see `idf/patches/ml_slim.h`.
- In the VPN mode the serial port shows addresses of your devices, and at the first start the login link. Do not share that log.

## AI chat
Runs inside the VPN mode and opens when the deck is online. It needs a small relay service of your own in your tailnet
(or behind a subnet router); this repo does not contain one. Try the screen without it: `/relay fake`.

- `/relay ADDRESS:PORT` and `/token TOKEN` are typed once on the deck and saved there. `/relay off` and `/token off` delete them.
- `POST /ask` with `{"text": "..."}` answers 202 and `{"id": "..."}`. `GET /answer/<id>` answers 202 (not ready) or 200 and
  `{"text": "..."}`. The token is sent as the header `X-Deck-Token`. The deck asks every 3 seconds, for 60 seconds.
- Plain HTTP: Tailscale encrypts it up to your device or subnet router, not behind it.
- The token is saved **without encryption**: a person with the board can read it. It and the chat never go to the serial port.
- The chat is not saved: it is gone when you go back to the menu.

## SDR
**SDR** in the menu starts a second program: ESP-SDR (`firmware/esp-sdr`), a live 2.4 GHz spectrum. It is a separate
program under the GPL-3.0 in its own place in the flash. There is no Bluetooth keyboard in it, only the PRG button:
click = band, hold 1 second = bars or waterfall, **hold 3 seconds and release = back to the menu**. If a computer uses
the SDR over USB, press RST instead.

- The SDR never confirms itself, so the bootloader starts the menu again after every restart, crash or power loss.
- It needs the flash layout of 1.8. A deck with an older menu gets it once by USB, in four parts. This keeps the notes,
  the pairing, Wi-Fi and the logins, because nothing is written at 0x9000 (settings) and 0x670000 (notes):

      esptool --chip esp32s3 --baud 460800 write-flash 0x0 deck-1.12-bootloader.bin 0x8000 deck-1.12-partitions.bin \
        0xe000 deck-menu-1.15-usb-0xe000.bin 0x510000 esp-sdr-1.0-deck-0x510000.bin

- Without the new layout everything else works; the SDR page then says "No place for the SDR".
- Repair: write the same four parts again. The menu does not start after that? Use `deck-menu-1.15-usb-0x0.bin` at 0x0;
  this deletes pairing, Wi-Fi and logins, but not the notes.
- "Check for update" on the SDR page gets a newer SDR over Wi-Fi (`ota/sdr.json`).

| Flash | What |
|---|---|
| 0x9000 / 0xe000 | settings / which program starts |
| 0x10000 / 0x290000 | menu A / menu B, 2.5 MB each |
| 0x510000 | SDR, 1.375 MB |
| 0x670000 | notes, 1.5 MB |

## Files (WebDAV)
**Files** opens folders on a WebDAV server: a storage box on the internet (HTTPS), or a NAS in your own network.
1. Save your Wi-Fi in **Settings > Update** first.
2. **Files > Set up the server**: address (`https://SERVER/FOLDER`), user, password. They stay in the deck's own memory.
3. **Open the server**: read a text (16 KB at most), save a copy of it in Notes (4000 letters at most, without accents), or send a note
   as a `.txt` file. The deck asks before it replaces a file, and it never deletes one of your files.

- With `https://` the certificate of the server is checked. The deck has no clock, so it does not notice an expired certificate.
- `http://` works too, but **without encryption**: only for your own network.
- The password is saved on the board without encryption, unless you make a passphrase (see below). Use a user of its own that sees only one folder.
- Every step makes a new connection, so it can take a few seconds. A folder shows 150 entries at most. Wi-Fi goes off when you leave.
- The first page of Files shows the free memory of the last connection in KB.
- It does not work in the VPN mode.

Works on a real deck with an HTTPS storage box (2027-01-01).

## Passphrase
**Settings > Passphrase** locks the Tailscale login, the chat token and the password of Files. What is already saved is locked too:
nothing has to be typed again. The deck asks only when you open Files, or start the VPN mode with the AI chat. Files then stays open until
the next restart, or **Lock now**. Notes, Wi-Fi and updates work without it.

- The secrets are encrypted (AES-256-GCM). The key comes from the passphrase with PBKDF2, about 1.5 seconds for one try on the deck.
- A person who copies the flash memory can guess on a fast computer, without the waiting times. So **a short PIN does not help much there**:
  three or four random words are good.
- After 3 wrong tries you wait 30 seconds, then longer, up to one hour. A restart does not make it shorter.
- After you make or change it, the deck restarts and writes its settings memory new, so the old values are really gone. Keep the power on.
- Forgotten? **Forget all secrets** deletes them and the passphrase. The notes, the keyboard and Wi-Fi stay. Nobody can get them back.
- Not locked: the notes, the Wi-Fi password, server addresses and user names.
- With a passphrase, do not go back to a version before 1.15: it can't read the locked values, and makes a new Tailscale login.

Tested on a PC; not yet on a real deck.

## ATtiny85 programmer
**Settings > ATtiny85** writes small programs to an ATtiny85 chip and checks every byte. The blink test works on a real chip (2026-12-31).

| Heltec | ATtiny85 leg |
|---|---|
| 34 | 1 RESET |
| 33 | 7 SCK |
| 48 | 6 MISO |
| 26 | 5 MOSI |
| 3V3 / GND | 8 VCC / 4 GND |

Leg 1 is next to the dot or the notch. Connect the wires while the deck has no power. Only 3V3, never 5V: the ESP32 pins
can't take 5 V. A 100 nF capacitor between legs 8 and 4 helps. For the test: leg 3 - 330 ohm to 1 k - LED (long leg) - LED (short leg) - GND.

- **Write button + LED**: one program for a push button (leg 2 - button - GND, no resistor) and the LED. A short press switches the LED on
  or off. Holding the button for 5 seconds always ends with the LED off. It is off after power-up. The chip sleeps when nothing happens. Button and LED work on a real chip (2026-12-31).
- **Write power switch**: the same for a PNP transistor or a P-channel MOSFET in the plus wire (leg 3 low = on, off after every start).
  A press switches on; only a press of 1 second switches off; 5 seconds is always off. Not tested on hardware yet.
- Both count a press only after about 50 ms without a break, and ignore new presses for 0.3 s after a change.
- Take the four signal wires (legs 1, 5, 6, 7) and 3V3 away before the chip gets 5 V in another circuit. For a steady start there: 100 nF
  between legs 8 and 4, 100 to 470 uF between 5 V and GND, 10 k from leg 1 to leg 8.
- **Button FW live** shows the voltage of the chip, the LED and the button about once a second, over the same wires, without a restart of the
  chip (protocol: `src/core/avr_link.h`). Check chip, Measure voltage and writing do restart the chip, so the LED goes off.
- **Write blink test** erases the whole chip first, then writes, reads everything back, and starts the chip: 1 blink per second.
- **Check chip** changes nothing. It reads the type (1E 93 0B) and the fuses; a new chip says `62 DF FF`.
- **Measure voltage** erases the chip too, and writes a program that measures the chip's own supply (legs 8 and 4) with its internal
  1.1 V reference. Not tested on hardware yet. That reference can be 10 % wrong, so the deck says NOT CALIBRATED at first: measure legs 8 and 4
  with a multimeter, press Enter and set that number. The deck saves it for this chip (it knows the chip by two factory numbers; two chips can have the same).
- Fuses and lock bits are never written. While the page does not work with the chip, the four pins are inputs.
- A Digispark board: writing erases its USB bootloader, and if its reset leg is switched off, the deck finds no chip.
- `src/core/avr_isp.h` can write any program up to 8 KB; `avr/*.S` are the sources of the small programs, `avr/check.sh` compares them with the menu.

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
Build (Linux): `idf/get_idf.sh <folder>` once, set the two variables that `idf/build.sh` names, `idf/build.sh <build folder>`,
then `./make_bin.sh <build folder>`. PC test: `test/run.sh <work folder>`. Since 1.6 the menu is built with ESP-IDF 5.5 and
Arduino 3.3 as a component, because MicroLink needs it. Licenses of the libraries: THIRD-PARTY-NOTICES.md.

New version for all decks: change `src/core/version.h`, build, try it on a board with USB, then `./make_ota.sh <build folder> ../../ota`
and push. For your own repo, change the address in `src/net.cpp`.
Versions 1.1 and 1.1.1 still want a signature. The `sig` line in the 1.1.2 file is only for them; later files have
none, so a deck with 1.1 or 1.1.1 must install 1.1.2 first, or use USB.
