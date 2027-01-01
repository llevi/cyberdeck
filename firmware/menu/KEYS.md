# Deck: keys

| Where | Key | What it does |
|---|---|---|
| Menu | Up / Down, Enter, or 1-9 | choose and open |
| Everywhere | Esc | go back |
| Settings | Enter, or 1-4 | Update, Keyboard, ATtiny85, Passphrase |
| Passphrase | text, then Enter / Esc | open, next / back |
| Notes list | Enter / N / D / P | open / new / delete / print all notes to USB |
| Writing a note | type, arrows, Backspace, Delete, Home, End | edit |
| Writing a note | Esc | save and close |
| Writing a note | Ctrl+S | save now |
| Wi-Fi, Bluetooth | Up / Down, Enter | choose, show details |
| Snake | arrows or WASD | move |
| Snake | Enter or Space | start, pause |
| LoRa chat | type, Enter / Up, Down / Esc | send / scroll / back |
| LoRa range test | Enter / A / C | ping / ping every 10 seconds / clear |
| LoRa sniffer | Left, Right / A | choose the network / change by itself |
| LoRa sniffer | S / F / C | next SF (My decks: next speed) / next LoRaWAN channel / clear |
| LoRa sniffer | Up, Down, Enter | choose a packet, show details |
| LoRa spectrum | S | sniff at the highest peak, or at the line |
| LoRa spectrum | Left, Right | choose another place with the line |
| LoRa spectrum | Enter | clear the peaks and the line |
| LoRa auto watch | Up, Down, Enter | choose a packet or signal, show details |
| LoRa auto watch | C | clear the list |
| LoRa auto watch | any key | wake the screen (it rests after 2 minutes) |
| Update | Enter | choose; on the "New version" page: install |
| Update, password | type, Backspace, Enter | write the password and connect |
| Update, working | Esc | stop |
| Files | Enter / Esc | open / one folder up, at the top: leave |
| Files, a text | Up, Down, Space, PgUp, PgDn, Home, End / Enter | scroll / save a copy in Notes |
| Files, "+ Send a note here" | Enter | choose a note, change the file name, send |
| VPN | Enter | restart into the VPN mode |
| VPN status | Esc, or hold PRG | restart into the menu |
| AI chat | text, then Enter | ask the AI |
| AI chat | Up, Down, PgUp, PgDn, Home, End, or the wheel | scroll |
| AI chat | Esc | delete the text, then: VPN status |
| AI chat | `/relay ADDRESS:PORT`, `/token TOKEN`, `/relay fake` | set up; every VPN command works with a `/` |
| VPN mode | click PRG, or Tab | QR code / status / AI chat |
| VPN mode | `get HOST:PORT/PATH`, Enter | one web request to a device in your tailnet, to test the connection |
| VPN mode | `routes`, `routes 2`, Enter | the networks behind your other devices |
| VPN mode | `logout`, Enter | delete the Tailscale login from the board |
| SDR | Enter | start the SDR, or look for a new version |
| SDR program (only PRG) | click / hold 1 s / hold 3 s | band / bars or waterfall / back to the menu |
| ATtiny85 | Up / Down, Enter | write a program, watch the button program live, check the chip, measure its voltage, show the wires |
| ATtiny85, "erased!" page | Enter | yes, erase and write |
| ATtiny85, voltage or live | Enter | calibrate with your multimeter |
| ATtiny85, multimeter page | digits, or arrows, then Enter | set the volts (PRG: click = +1, double click = next number, then save) |
| Keyboard | F, then Enter | forget the keyboard |

Touchpad: move = arrows, left button = Enter, right button = Esc.
No Esc key on your keyboard? Use the right touchpad button, or hold PRG.

## PRG button (works everywhere, also without a keyboard)

| Press | What it does |
|---|---|
| click | next item (in a text: next lines; LoRa chat: older messages; range test: automatic pings; spectrum: clear) |
| double click | open, or "yes" (spectrum: sniff at the highest peak) |
| long press (more than half a second) | back |

After a click, the deck waits 0.3 seconds for a second click. For two single steps, click slowly.
