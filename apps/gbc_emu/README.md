# GBC

A Game Boy Color emulator app for the Kode Dot. Walnut-CGB runs the guest CPU. minigb_apu is resampled to 48 kHz mono and played on the ES8311 speaker stream. On launch the app shows a scrollable ROM picker for `sd/gbc/`. The research note is [FEASIBILITY.md](FEASIBILITY.md). Licences are in [NOTICE.md](NOTICE.md).

The long-term home of this app is its own repository, made from [kode-app-template](https://github.com/kodediy/kode-app-template), with `project(gbc_emu)`. The catalogue ([kode-apps](https://github.com/kodediy/kode-apps)) only accepts that shape. It is kept in this fork so the note and the code can be reviewed together. It is not part of the kodeOS link.

## What an app is

An app is a separate firmware. kodeOS stores it in the `apps` region of flash and the bootloader maps and runs it in place. It is not loaded into PSRAM from the microSD card. The card holds ROMs, battery saves and savestates. [FEASIBILITY.md](FEASIBILITY.md) has the partition table and the correction of the "loaded into PSRAM" picture.

## Layout

| Path | What it is |
|---|---|
| `main/app_main.c`, `main/app_ao.c` | `kode_init()`, then one Active Object and the SD worker |
| `main/gbc_frame.c` | The frame task on core 1: picker, gameplay, in-game menu |
| `main/gbc_display.c` | 2× blit into the panel back buffer, plus picker and menu text. Includes `kdrv_display.h` (catalogue rule C3 warns on that) |
| `main/gbc_input.c` | Pad to the D-pad, top to A, bottom to B, two touch zones for Start and Select, top bar for the menu |
| `main/gbc_audio.c` | Writes resampled frames to the codec stream once the app AO has opened it |
| `main/gbc_rom.c`, `main/gbc_list.c` | Pages `sd/gbc` with `kode_file_list_from()`, loads the chosen `.gb` or `.gbc` |
| `main/gbc_save.c` | Battery saves under `sd/gbc/saves/`, savestates under `sd/gbc/states/` |
| `main/gbc_header.c` | Cartridge header parser. No SDK calls |
| `main/gbc_core.c` | Walnut-CGB, RGB565 lines, APU, savestate blob |
| `main/gbc_menu.c` | In-game menu cursor, speed, volume, mute |
| `third_party/walnut-cgb/` | Walnut-CGB and minigb_apu, MIT, linked |
| `host/test_header.c`, `host/test_run.c`, `host/test_ui.c` | Host tests: parser, Walnut plus savestate round-trip, picker paging and menu |

## Requirements

- ESP-IDF **v6.1**, the version kodeOS is built with. Older than 6.0 does not support this chip properly.
- The `sdk/` submodule checked out at the KodeOS root (`git submodule update --init sdk`). This project points at that checkout and turns the component manager off, so it matches the headers `FEASIBILITY.md` was written from.
- A Kode Dot with kodeOS already installed, for anything past the compile. The app does not replace kodeOS.

## Build

From this directory, with IDF exported:

```bash
. "$HOME/esp/esp-idf/export.sh"
idf.py set-target esp32p4
idf.py build
```

The image is `build/gbc_emu.bin`. `set-target` is only needed on a fresh tree. `idf.py build` is enough after that.

The host tests do not need IDF. From `apps/gbc_emu/host`:

```bash
python3 gen_scroll_rom.py   # rewrites roms/scroll.gb; already committed
make run                    # Walnut on roms/scroll.gb, writes frame_30.ppm and frame_90.ppm
make run ROM=/path/to/your.gbc
make header                 # cartridge header parser
make ui                     # ROM list paging and menu cursor
```

`make run` prints average and worst microseconds per guest frame on this machine. Those numbers are not an ESP32-P4 prediction. It also saves a Walnut state, runs more frames, loads the state, and checks that the next frame matches. `roms/scroll.gb` is a DMG program written for this tree (see `roms/LICENSE`). It paints a stripe and scrolls it. Pass any other ROM path you are allowed to use. Do not commit a commercial ROM.

## Install and run

From this directory, with kodeOS already on the Dot:

```bash
idf.py -p PORT flash
```

`sdk/components/kbsp/project_include.cmake` retargets that command when `CONFIG_KODEOS_BOOT_ROLE_APP` is set. It writes `build/gbc_emu.bin` to the mailbox (`app_pending`) and nothing else. On this tree the mailbox is `0x1A00000`. kodeOS adopts the image at the next boot, installs it in the apps region and runs it. The build checks the image against the apps region and refuses `idf.py flash` if the file is bigger than the mailbox (`0x5FF000`). A larger image can still be installed over the console.

**Do not `idf.py erase-flash`.** That is not the retargeted flash target. It erases the whole chip, including kodeOS and every installed app.

The same image over the console, from the KodeOS root:

```bash
python3 tools/kcli.py -p PORT install apps/gbc_emu/build/gbc_emu.bin --dst app
```

The boot from the mailbox is sticky: opening the serial port starts the app again. Hold the bottom button and left together for about a second to return to kodeOS. The app stays installed. Holding bottom alone, for the SDK's home gesture, also returns. The app hears `HOME_SIG`, asks for a moment, writes the battery save, then resets.

The upstream template README currently says `write-flash` at `0x1C00000`, and says never to `idf.py flash`. Neither matches this SDK commit. `0x1C00000` is 2 MB into the mailbox. `idf.py flash` here is the mailbox write described above. Use the offset in `build/flasher_args.json` if you call esptool yourself. A project that does not link this `kbsp` still flashes over kodeOS's factory slot. Do not point a plain ESP-IDF app at this board and flash it.

Put ROMs on the card yourself. Nothing in this repository is a ROM.

```text
sd/gbc/your-game.gbc
sd/gbc/saves/your-game.sav              created when a save exists
sd/gbc/saves/your-game.rtc              8 little-endian bytes, Unix seconds
sd/gbc/states/your-game_slot0.state     savestate slot 0
sd/gbc/states/your-game_slot1.state
sd/gbc/states/your-game_slot2.state
sd/gbc/states/your-game_slot3.state
```

On launch the app pages every name in `sd/gbc` (`kode_file_list_from`, 24 names at a time) and lists the `.gb` and `.gbc` files with their sizes. Up to 128 ROMs are kept. The last row is **Exit to kodeOS**. With no card or no ROM the list is only that Exit row.

A header Walnut refuses stays on the picker with `LOAD FAILED`. Cart RAM is written back about every 300 guest frames, and again when leaving the game for the picker or for kodeOS.

Every 120 presented frames the frame task logs, at info, one line from core 1:

```text
gbc.frame: emu last N us avg N us worst N us loop N us drops N frames N audio N speaker_drop N psram lcd N gb N rom N ram N
```

`emu` is `gb_run_frame_dualfetch` plus the resampler, in microseconds. `loop` is that plus the panel flip. `drops` counts presents the panel did not accept. `speaker_drop` counts resampled frames that did not fit the codec ring. `psram` is 1 when that pointer is in external RAM.

Sound comes out of the speaker once `gbc.audio: speaker stream open` is in the log. The app asks for volume 80 (0 is quiet, 100 is the speaker's cap) and leaves mute off. The in-game menu changes both. Over the cable console, `audio field=vol value=80` and `audio field=out_mute value=1` still work. The amplifier enable is a pin on the C5. This app does not start Wi-Fi; it resets the C5 and leaves it running so that pin goes high. The first part of a second can be quiet while that boot finishes. `scroll.gb` itself is silent. A game ROM is what makes noise.

`idf.py -p PORT monitor` shows `gbc.ao` and `gbc.frame`. The frame task logs every 120 presents.

## Controls

### ROM picker

| | |
|---|---|
| Pad up / down, or left / right | Move the highlight |
| Top (A) | Load the highlighted ROM, or Exit when that row is highlighted |
| Bottom tap (B) | Exit to kodeOS |
| Bottom hold | Home to kodeOS. Not remapped |
| Tap a row | Highlight and load that ROM, or Exit |

### In game

| | |
|---|---|
| Pad | D-pad |
| Top | A |
| Bottom, tap | B |
| Bottom, hold | Home to kodeOS, after a battery save. Not remapped |
| Touch, left zone | Start |
| Touch, right zone | Select |
| Tap the bar above the picture (`TAP HERE FOR MENU`) | Open the in-game menu |

The menu pauses the guest. D-pad up/down moves, A activates, B or another tap on the top bar goes back (from a slot page) or resumes (from the root). A tap on a row activates it.

| Menu row | What it does |
|---|---|
| Resume | Close the menu |
| Save state | Slot 0 to 3, written to `sd/gbc/states/<stem>_slotN.state` |
| Load state | Slot 0 to 3. A missing or foreign file is refused |
| Speed | Cycle `x1`, `x2`, `x4`. Extra guest frames run; only the last one of each present feeds the speaker |
| Volume up / Volume down | Steps of 10, from 0 to 100, through `kode_sys_audio_volume()` |
| Mute | Toggle, through `kode_sys_audio_mute()` |
| Exit to ROM picker | Flush `.sav` and `.rtc`, unload the ROM, show the picker |

A savestate holds Walnut's WRAM, VRAM, OAM, HRAM, registers, MBC and RTC, the APU, the mix phase and cart RAM. It is tied to that ROM's header. Battery `.sav` files stay the in-game save; a savestate is a snapshot of the whole machine.

## Moving it to the catalogue

1. Create `kode-app-gbc_emu` from `kode-app-template`.
2. Copy `main/`, `appdata/`, `third_party/`, `host/`, `NOTICE.md`, `FEASIBILITY.md` and this README.
3. Delete the sibling-SDK block in `CMakeLists.txt`. Rename `main/idf_component.catalog.yml` to `main/idf_component.yml` so the component manager fetches the SDK. Point `CONFIG_PARTITION_TABLE_CUSTOM_FILENAME` at `managed_components/kodediy__kbsp/partitions.csv`.
4. Change the `version:` line to a published kode-sdk tag. Rule B1 wants the newest release or the one before it. `v0.1.1` was the newest tag on 2026-11-13 and is not the commit this fork's submodule is on.
5. Run `tools/check_app.py` from a kode-apps checkout. `ram_budget.txt` here is a draft of the SDK's list and has not been checked with `tools/check_ram.sh`.

## Roadmap

Walnut is linked. The picker pages `sd/gbc`, the in-game menu covers savestates, speed and audio, and battery RAM is flushed on the way out. What is left:

1. Flash with `idf.py -p PORT flash` and read the `gbc.frame` line. The budget is about 16.8 ms. If a double-speed CGB scene misses it, try the other Walnut DMA macro, then binjgb. Do not switch to gnuboy unless its licence is GPL-2.0-or-later or the copyright holders relicense. Confirm a game ROM is audible after `speaker stream open`.
2. Run dmg-acid2 and cgb-acid2 once their licences have been read. Do not commit a commercial ROM.
3. Split the app out as above and open the kode-apps pull request. Raise `PROJECT_VER` for every version that pull request publishes. Capture a 410×502 screenshot for rule D9.

## Known gaps

- `scroll.gb` does not play a tone. Speaker checkout needs a game ROM you supply.
- `ram_budget.txt` is unchecked against a link. The `gb_s` context (about 50 KB) and the LCD buffer are allocated, not static.
- No screenshot from a Dot. Rule D9 needs one.
- Tilt is not mapped. The D-pad is the D-pad.
- Host frame times do not predict the P4. The on-device log is the measurement that does.
- The picker keeps at most 128 ROMs. Names past that are dropped and logged.
- Savestates are this build's Walnut layout. A blob from another build is refused.
- Fast-forward (`x2`, `x4`) can miss the 16.8 ms frame budget on a heavy CGB scene. Drop back to `x1` if the picture stutters.
