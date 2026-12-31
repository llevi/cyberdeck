# ESP-SDR builds for the cyberdeck

[ESP-SDR](https://github.com/ESPARGOS/esp-sdr) by ESPARGOS turns the radio of an ESP32 into a receive-only SDR.
This folder has only our changes, not the whole program.

- Upstream commit: `1e8715f04a7776cadf5767db8613c9cd23200b75` (submodule esp-dsp `a53a0756833c045311ea1d79a2badf495cdfde4c`)
- ESP-IDF commit: `25fe69f946311abdaf9ad56591f25fedbc20ac98`
- License: **GPL-3.0-or-later**, see `LICENSE`. It covers the patches, `pc-tests` and the built files.
  If you give a built .bin file to someone, give them the source archive from the same release too.

| Patch (use one, on the clean upstream commit) | Changes, made 2026-12-29 | Built file |
|---|---|---|
| `patches/uart-921600.patch` | serial speed 2000000 -> 921600; `UARTBAUD` removed from the `CAPS` reply | `esp-sdr-esp32s3-uart-921600.bin` |
| `patches/heltec-oled.patch` | the same, plus a live spectrum on the Heltec V3 OLED (`main/oled`), and since 2026-12-30: hold PRG 3 seconds = restart, settings (NVS) are never opened or erased | `ota/esp-sdr-1.0.bin` = `esp-sdr-1.0-deck-0x510000.bin` |

The full source of SDR 1.0 is `source/esp-sdr-1.0-deck-source.tar.gz`. The older `esp-sdr-heltec-v3-oled.bin` (a board with
only the SDR) was built from an earlier version of this patch; its source archive belongs to the same release as that file.

Why 921600: the CP2102 USB chip on the board really runs at 921600, even if the computer asks for 1000000.
Why no `UARTBAUD`: with it, the web viewer refuses to connect.

## Build (Linux)
    ./build.sh uart-921600     # or: ./build.sh heltec-oled

It downloads ESP-SDR, ESP-IDF and the compiler into `work/` (several GB) and applies the patch.
The merged file for address 0x0 is made from the parts in `work/out-*` with `esptool merge-bin`:
bootloader at 0x0, partition table at 0x8000, program at 0x10000.
`build.sh` puts our known build steps in one script. The script itself has not been run from start to end yet.

PC tests of the OLED code: `pc-tests/run.sh work/sdr-heltec-oled`.

## Use the OLED build
- PRG, short press: ALL (2402-2482 MHz) -> CH1 -> CH6 -> CH11
- PRG, hold 1 second: bars <-> waterfall
- PRG, hold 3 seconds and release, or press RST: back to the deck menu
- `PKxxxx` is the frequency of the strongest signal in MHz. Bar height is relative, not calibrated.
- The web viewer still works; the screen then shows USED BY COMPUTER.

Limits: signals near the edges of the ALL view look weaker, the two middle dots are filled in, and very short
signals can be missed. With the `uart-921600` build the OLED stays dark; that is normal.
