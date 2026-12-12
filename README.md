# NanoVNA Field

By Jouni, OH3CUF.

**Antenna analyzer firmware for the original NanoVNA-H (STM32F072, 320 × 240).** Switch it on and read SWR at your frequency. No stock VNA screen, no menus to dig through, and the result is put into words.

**[Install from the browser: cuf.fi/nanovna](https://cuf.fi/nanovna/)** (Chrome or Edge, with a backup first). Details under [Install](#install).

| Tune | Band | Meter |
|---|---|---|
| ![Tune view](previews/firmware/tune.png) | ![Band view](previews/firmware/band.png) | ![Meter view](previews/firmware/meter.png) |

> **Status: experimental.** Field-20261212-H7 runs on one NanoVNA-H and is being tested there. RF accuracy, timing and stack margin have not been verified on hardware. See [Status](#status). Flashing replaces the stock firmware and its saved calibrations.

## Features

- **Instant on.** Powers up in the same band, view, frequency and SWR limit it was switched off in, with that band's saved calibration and a live reading.
- **Four views of one sweep.** Tune, Band, R,X and Meter, cycled with one key.
- **Says what the number means.** "Best 1.09 is 78 kHz higher", "Good · 89% of power to antenna", "Better match above the band ▶".
- **Pin A and compare.** Store a sweep, adjust the antenna, and see the signed change at the same frequency.
- **Band scan.** One tap sweeps all fourteen bands and lists them best first: lowest SWR, where it is, and whether the band is tuned, within reach of the radio's own tuner, needs an external tuner, or cannot be matched.
- **One calibration pass for all bands.** Fit OPEN, SHORT and LOAD once each; all fourteen bands (160, 80, 60, 40, 30, 20, 17, 15, 12, 10, 6, 4 and 2 m and 70 cm) are measured and saved. Or skip it and measure uncalibrated, clearly marked `UNCAL`.
- **Wire helper.** Reversible trial lengths for dipoles and end-fed half waves, diagnostics for random wires.
- **Touch and lever.** Everything works with either.
- **USB stays compatible.** The NanoVNA shell is still there for NanoVNA-Saver and scripts.

## Screens

### Tune

Large SWR at your operating frequency, a linear SWR chart and one sentence. The triangle marks the best match, the dashed line is the SWR limit, blue lines are the band edges.

| Tuning | Matched | Comparing with pinned sweep A |
|---|---|---|
| ![Tune](previews/firmware/tune.png) | ![Matched](previews/firmware/tune-matched.png) | ![Compare](previews/firmware/tune-compare.png) |

### Band

How well the antenna covers the band, on the expanded low-SWR scale familiar from RigExpert analyzers. If the minimum lies outside the band, it says which way.

| Coverage | Better match outside the band |
|---|---|
| ![Band](previews/firmware/band.png) | ![Band edge](previews/firmware/band-edge.png) |

### Meter and R,X

**Meter** measures only your frequency and averages it, for fast feedback while you adjust. It shows the share of power the antenna accepts and the loss in S-units. **R,X** plots resistance and reactance and names the frequency where reactance crosses zero.

| Meter | R,X |
|---|---|
| ![Meter](previews/firmware/meter.png) | ![R,X](previews/firmware/rx.png) |

### Menu and bands

| Menu | Band groups | Bands in a group | System |
|---|---|---|---|
| ![Menu](previews/firmware/menu.png) | ![Band groups](previews/firmware/bands.png) | ![Bands](previews/firmware/band-pick.png) | ![System](previews/firmware/system.png) |

Bands are picked in two steps so the keys stay large: a group, then the band. A dot on a band means it has a saved calibration. Band edges follow IARU Region 1; 60 m uses a 5.350–5.370 MHz window around the allocation. 4 m is 70.0–70.5 MHz, 2 m 144–146 MHz and 70 cm 430–440 MHz; national allocations are often narrower (Finland: 70.0–70.3 and 432–438 MHz). 70 cm is measured on the third harmonic of the signal source, so expect more noise there. **System** holds touch setup, the SWR limit (2.0 or 1.5), firmware update mode and PC control.

### Band scan

**Menu → Scan** sweeps every band once, each with its own calibration, and ranks them by the lowest SWR found inside the band. Tap a row to open that band on that frequency.

| Scanning | Result |
|---|---|
| ![Scanning](previews/firmware/scan-run.png) | ![Scan result](previews/firmware/scan.png) |

| Verdict | SWR | Meaning |
|---|---|---|
| Tuned | up to the SWR limit (2.0 or 1.5) | Use it as it is |
| Rig tuner | up to 3 | Inside the 16.7–150 Ω range that built-in transceiver tuners are specified for |
| Ext tuner | up to 10 | Inside the roughly 6–1000 Ω range of common external automatic tuners |
| No match | above 10 | Beyond typical tuners; expect high feed line loss even if one finds a match |

`<` or `>` before the frequency means the lowest point is on the band edge, so the dip itself lies below or above the band. `≈` before the SWR marks a band measured without calibration. The limits are typical manufacturer figures, not a guarantee for a particular tuner, and a tuner at the radio does not remove the loss a high SWR causes in the coax.

### Calibration

| Not calibrated | One standard, all bands | Saved |
|---|---|---|
| ![Calibration due](previews/firmware/cal-due.png) | ![OPEN](previews/firmware/cal-open.png) | ![Saved](previews/firmware/cal-saved.png) |

Fit OPEN, SHORT and 50 Ω LOAD at the antenna end of the feed cable and tap **Capture** for each. Each standard is swept on all fourteen bands before you change it. Results are saved per band and read back before they are trusted. The first capture replaces the calibration of every band.

**Skip** measures without calibration. The status reads `UNCAL` and the reading is only a rough guide.

| Uncalibrated | What the new calibration changed |
|---|---|
| ![Uncalibrated](previews/firmware/uncal.png) | ![Calibration effect](previews/firmware/cal-effect.png) |

### Wire helper

Pick the antenna type, enter the total wire length, and get a small reversible trial ("Extend 1 cm on EACH leg. Trial only. Do not cut."). Measure again after the change and it learns how far the antenna actually moved. Random wires get diagnostics only, never a cutting instruction. Needs a calibrated band.

| Types | Dipole trial | After trial B | Random wire |
|---|---|---|---|
| ![Types](previews/firmware/wire-types.png) | ![Dipole](previews/firmware/wire-dipole.png) | ![Learned](previews/firmware/wire-learned.png) | ![Random](previews/firmware/wire-random.png) |

## Controls

| Input | Action |
|---|---|
| Tap the chart | Move the frequency cursor there |
| Tap the band chip (top left) | Choose a band group, then the band |
| Lever left / right | Step the frequency. Hold to repeat, faster after ten steps |
| Lever push | Focus the keys; push again to activate |
| Lever long push | Step back, or open the menu |
| **View** | Tune → Band → R,X → Meter |
| **Pin A / Clear A** | Store or drop the reference sweep |
| **Hold / Run** | Freeze or resume the sweep |

## USB

The NanoVNA serial shell is unchanged for the commands that remain, so NanoVNA-Saver and scripts still work.

- Read-only commands (`version`, `info`, `frequencies`, `data 0`, `capture`, `vbat`, `sweep` or `cal` without arguments) leave the display running.
- A command that changes instrument state hands the sweep to the computer. The screen shows **USB control** until you touch it or move the lever.
- Removed with the stock display: `trace`, `marker`, `transform`, `color`, `touchtest`, `test`.
- `save` and `recall` have no slot to use: their flash pages hold band calibrations.

![USB control](previews/firmware/remote.png)

## What the percent and S figures mean

Accepted power is 1 − |Γ|² at the calibration plane. S-units are that loss in dB divided by 6. SWR 2 is 89 % and about 0.1 S-unit. Cable loss and antenna efficiency are not included, so a lossy feed line makes the antenna look better than it is.

## Install

You need a NanoVNA-H with an STM32F072 and a 320 × 240 display.

### From the browser

[flasher/](flasher/) is a step-by-step installer that runs in Chrome, Edge or another Chromium browser (WebUSB; not Firefox or Safari). It detects the operating system and shows what it needs (WinUSB through Zadig on Windows, a udev rule on Linux, nothing on macOS), switches the device to update mode over its serial port, saves a full 128 KiB backup to your downloads, writes the firmware, reads it back to compare and restarts the device. It also restores such a backup. It refuses a chip whose bootloader does not report the STM32F072xB memory layout, and it never erases the settings area when installing.

Browsers allow USB only on https or localhost. Host the `flasher/` folder on any static https site, or locally:

```sh
make -j4 firmware
make flasher         # writes the image and its checksum into flasher/firmware.js
make flasher-serve   # http://127.0.0.1:8137
```

`make flasher-standalone` folds the page, the DFU code and the firmware into one file, `dist/nanovna/index.html`, that can be uploaded to any https address as it is.

The installer has backed up, installed (over NanoVNA Field and over the original 1.2.14 firmware) and restored a backup on one real NanoVNA-H from Chrome on macOS, and is tested against a simulated bootloader ([tests/test_flasher.cjs](tests/test_flasher.cjs)). Windows and Linux are untested.

### With dfu-util

You need `dfu-util` and a built `firmware/build-cuf/ch.bin`.

1. **Back up first.** Put the device in DFU mode (System → Update on Field, or the stock firmware's DFU menu) and read the whole flash:
   ```sh
   dfu-util -a 0 -s 0x08000000:131072 -U nanovna-backup.bin
   ```
2. Write the application and restart:
   ```sh
   dfu-util -a 0 -s 0x08000000:leave -D firmware/build-cuf/ch.bin
   ```
3. To go back, write your backup or a stock image the same way.

Field keeps one 2 KB flash page per band for calibration (0x08019000–0x0801FFFF) and its settings in the config page. Calibrations saved by other firmware in the stock slots are overwritten on the first calibration. The stock save slots are gone: USB `save` and `recall` only answer that there is no slot. Do not use the upstream `make flash` target; it selects a different build.

## Build

Requires GNU Make, an Arm bare-metal GCC with newlib-nano (the Makefile looks in the PlatformIO toolchain directory first, then PATH; override with `ARM_BIN`), a host C compiler, awk and Node for the tests, and ImageMagick for the screenshots.

```sh
git submodule update --init firmware/ChibiOS
make test          # host tests
make sanitize      # the same under ASan and UBSan
make previews      # render every screen to previews/firmware
make -j4 firmware  # firmware/build-cuf/ch.bin
```

Fonts and icons are generated tables that are checked in. Regenerating them needs Python with Pillow: [tools/field_font.py](tools/field_font.py), [tools/field_icons.py](tools/field_icons.py).

## Project layout

| Path | Contents |
|---|---|
| [firmware/field_screen.c](firmware/field_screen.c) | The instrument: views, menu, calibration flow, wire helper |
| [firmware/field_gfx.c](firmware/field_gfx.c) | Antialiased text, rounded keys and icons, drawn flicker-free |
| [firmware/field_measure.c](firmware/field_measure.c), [field_wire.c](firmware/field_wire.c) | Band grids, SWR analysis, wire trial logic |
| [firmware/main.c](firmware/main.c), [ui.c](firmware/ui.c) | Upstream sweep, DSP, shell and storage; lever and touch drivers |
| [flasher/](flasher/) | Browser installer: [dfu.js](flasher/dfu.js) (DfuSe over WebUSB) and the wizard page |
| [tests/](tests/) | Host tests, including a full replay of the display code |
| [previews/firmware/](previews/firmware/) | Screens rendered by the replay with synthetic data |

## Status

| Checked, 12 December 2026 | Result |
|---|---|
| Flash (H7) | 92,588 / 98,304 bytes |
| SRAM | 224 bytes left in the heap region; instrument state 1,820 bytes |
| Stack | Deepest display call chain about 650 of 960 bytes by `-fstack-usage`. Estimate, not measured on the device |
| Host tests and sanitizers | Pass |
| Hardware, Field-20261212-H5 on one NanoVNA-H | Written by DFU and verified by read-back. Boots to "Not calibrated" on 20 m with Menu / Skip / Calibrate, answers USB queries without leaving the display. Earlier builds on the same device: touch works, a saved calibration is restored at power-on |
| Calibration and band scan on the same device (H6) | One calibration pass covered all eleven bands. On a multiband home antenna the scan ranked the bands, and the Tune and Meter views of the same bands agreed with it (owner's photos). Not compared with a reference analyzer |
| H7 (4 m, 2 m, 70 cm) on the same device | Written by DFU and verified by read-back; the eleven earlier calibrations were kept. The owner reports that it works. Accuracy on the new bands, 70 cm in particular, has not been measured |
| Not yet verified on hardware | Skip, sweep timing, lever repeat, power-on resume, stack margin, RF accuracy against known loads |

Not implemented: five-band spot check, cable (distance to fault) and filter modes, Smith chart on the device, arbitrary spans.

The screenshots above are host renders of the same C display code with synthetic measurements, not photos of the device.

## Credits and license

NanoVNA Field, its instrument screens and the web installer are by Jouni, OH3CUF.

The measurement core, USB shell and drivers come from the [NanoVNA](https://github.com/ttrftech/NanoVNA) firmware, originally by TAKAHASHI Tomohiro (edy555) with contributions from hugen79, cho45 and DiSlord. It runs on [ChibiOS](https://www.chibios.org/). The project is GPL-3.0-or-later, see [LICENSE](LICENSE). Text is set in [Inter](https://github.com/rsms/inter) under the [SIL Open Font License](firmware/LICENSE-Inter.txt). Operating conventions for the band view follow RigExpert analyzers; no RigExpert software or graphics are included.
