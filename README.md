# NanoVNA Field

By Jouni, OH3CUF.

**Antenna analyzer firmware for the original NanoVNA-H (STM32F072, 320 × 240).** Switch it on and read SWR at your frequency. No stock VNA screen, no menus to dig through, and the result is put into words.

**[Install from the browser: cuf.fi/nanovna](https://cuf.fi/nanovna/)** (Chrome or Edge, with a backup first). Details under [Install](#install).

| Tune | Band | Return loss | Meter |
|---|---|---|---|
| ![Tune view](previews/firmware/tune.png) | ![Band view](previews/firmware/band.png) | ![Return loss view](previews/firmware/rl.png) | ![Meter view](previews/firmware/meter.png) |

> **Status: experimental.** Field-20261230-H15 runs on one NanoVNA-H and is being tested there; its full calibration and the cable test have not been checked on a device yet. Earlier builds have been tried by a few other owners. RF accuracy, timing and stack margin have not been verified on hardware. See [Status](#status). Flashing replaces the stock firmware and its saved calibrations.

## Features

- **Instant on.** Powers up in the same band, view, frequency and SWR limit it was switched off in, with that band's saved calibration and a live reading.
- **Five views of one sweep.** Tune, Band, Return loss, R,X and Meter, cycled with one key.
- **Says what the number means.** "Best 1.09 is 78 kHz higher", "Good · 89% of power accepted", "Better match above the band ▶".
- **Pin A and compare.** Store a sweep, adjust the antenna, and see the signed change at the same frequency.
- **Band scan.** One tap sweeps all fourteen bands and lists them best first: lowest SWR, where it is, and whether the band is tuned, within reach of the radio's own tuner, needs an external tuner, or cannot be matched.
- **One calibration pass for all bands.** Fit OPEN, SHORT and LOAD once each; all fourteen bands (160, 80, 60, 40, 30, 20, 17, 15, 12, 10, 6, 4 and 2 m and 70 cm) are measured and saved. Or skip it and measure uncalibrated, clearly marked `UNCAL`.
- **Cable test.** Length of a coax, or the distance to a break, short or damaged spot, in centimetres.
- **Selectable 70 cm range.** 430–440, 435–438 (satellites), 400–406 (radiosondes) or 400–480 MHz (balloons and satellites on one antenna).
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

### Return loss

The same match in dB, the way most analyzers and VNAs report it. Higher is better: 10 dB is about SWR 1.9, 20 dB SWR 1.22 (see [What the readings mean](#what-the-readings-mean)). The sentence translates the reading into SWR and the share of power accepted at the calibration point, so the two scales are easy to learn side by side. The dashed line is the SWR limit in dB.

![Return loss](previews/firmware/rl.png)

### Meter and R,X

**Meter** measures only your frequency and averages it, for fast feedback while you adjust. It shows the share of power accepted and the mismatch loss in dB. The share is measured where you calibrated: calibrate at the antenna end of the feed cable, because a lossy cable measured from the radio end makes a poor antenna look good. **R,X** plots resistance and reactance and names the frequency where reactance crosses zero.

| Meter | R,X |
|---|---|
| ![Meter](previews/firmware/meter.png) | ![R,X](previews/firmware/rx.png) |

### Menu and bands

| Menu | Band groups | Bands in a group | System |
|---|---|---|---|
| ![Menu](previews/firmware/menu.png) | ![Band groups](previews/firmware/bands.png) | ![Bands](previews/firmware/band-pick.png) | ![System](previews/firmware/system.png) |

Bands are picked in two steps so the keys stay large: a group, then the band. A dot on a band means it has a saved calibration. Band edges follow IARU Region 1; 60 m uses a 5.350–5.370 MHz window around the allocation. 4 m is 70.0–70.5 MHz, 2 m 144–146 MHz and 70 cm 430–440 MHz; national allocations are often narrower (Finland: 70.0–70.3 and 432–438 MHz). 70 cm is measured on the third harmonic of the signal source, so expect more noise there. **System** holds touch setup, the SWR limit (2.0 or 1.5), firmware update mode, PC control and the 70 cm range.

### 70 cm range

**System → 430–440 MHz** steps the 70 cm band through four ranges:

| Range | Shown as | For | Step |
|---|---|---|---|
| 430–440 MHz | 70 cm | Amateur band | 125 kHz |
| 435–438 MHz | Sat | Amateur satellites | 37.5 kHz |
| 400–406 MHz | Sonde | Radiosondes (weather balloons) | 75 kHz |
| 400–480 MHz | UHF | Balloons and satellites on one antenna | 1 MHz |

On 400–480 MHz every sweep is followed by a second one, ±5 MHz around the lowest SWR in 100 kHz steps. Tune then gives the best frequency from the close sweep, while the chart keeps the whole range. The error terms are interpolated between the 1 MHz calibration points; that works when the calibration point is at most about 10 m of cable away from the device, and gets worse with a longer cable.

The ranges share one calibration page. After changing the range, calibrate again; until the new one is complete, going back to the earlier range finds its calibration intact.

| Range in System | Close sweep result |
|---|---|
| ![Range](previews/firmware/system-uhf.png) | ![400–480 MHz](previews/firmware/uhf.png) |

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

Fit OPEN, SHORT and 50 Ω LOAD at the antenna end of the feed cable and tap **Capture** for each. Each standard is swept on all fourteen bands before you change it. Results are saved per band and read back before they are trusted. The cable test has its own calibration.

**Calibrate** asks for confirmation first. The old calibration stays in use until the LOAD capture: Cancel after OPEN or SHORT, or switching the device off between captures, keeps it. LOAD then replaces the bands one after another, so leave the device on until it says Saved.

![Confirm calibration](previews/firmware/cal-confirm.png)

**Skip** measures without calibration. The status reads `UNCAL` and the reading is only a rough guide.

| Uncalibrated | What the new calibration changed |
|---|---|
| ![Uncalibrated](previews/firmware/uncal.png) | ![Calibration effect](previews/firmware/cal-effect.png) |

### Cable test

**Menu → Cable** sweeps 1–101 MHz and turns the reflection into distance. Connect one end of the cable and leave the far end open (or shorted), with no antenna on it.

| Cable length | Problem before the end | Calibration |
|---|---|---|
| ![Cable](previews/firmware/cable.png) | ![Fault](previews/firmware/cable-fault.png) | ![Cable calibration](previews/firmware/cable-cal.png) |

- The large number is the distance to the strongest reflection, in centimetres: the end of the cable, or a complete break or short. If it is shorter than the cable you have, that is where the problem is.
- A clear smaller reflection before it is reported as **Problem at … cm**, such as a crushed spot, water or a bad joint.
- **VF** is the velocity factor of the cable. Tap it for common values (0.66, 0.70, 0.80, 0.83, 0.85, 0.88) or move the lever for steps of 0.01. Solid polyethylene coax such as RG-58 and RG-213 is 0.66; for foam cables use the maker's figure. The length is only as good as this number: 1 % off is 10 cm in 10 m. Adjust VF until a cable of known length reads right, and use that for the same cable type.
- **Calibrate** takes OPEN, SHORT and LOAD at the device's connector, where the cable will be connected. It is separate from the band calibration and is saved. Without it the reading is marked `UNCAL`, and open and short are not told apart.
- Limits: about 90 m at VF 0.66 (more at a higher VF). A longer cable reads too short. Two reflections closer than about 3 m merge into one, and a problem in the first metre or two is not reported separately. Reflections below 5 % are ignored.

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
| **View** | Tune → Band → Return loss → R,X → Meter |
| **Pin A / Clear A** | Store or drop the reference sweep |
| **Hold / Run** | Freeze or resume the sweep |

## USB

The NanoVNA serial shell is unchanged for the commands that remain, so NanoVNA-Saver and scripts still work.

- `info` also reports the display controller (`Display: ILI9341` or `Display: ST7789`, with the ID it read; both are found on 2.8" NanoVNA-H units), the state the controller reports at boot and now, a boot test of display memory, what started the device, uptime and the current screen. With `capture`, this tells a white panel from firmware that is not drawing.
- Read-only commands (`version`, `info`, `frequencies`, `data 0`, `capture`, `vbat`, `sweep` or `cal` without arguments) leave the display running.
- A command that changes instrument state hands the sweep to the computer. The screen shows **USB control** until you touch it or move the lever.
- Removed with the stock display: `trace`, `marker`, `transform`, `color`, `touchtest`, `test`.
- `save` and `recall` have no slot to use: their flash pages hold band calibrations.

![USB control](previews/firmware/remote.png)

## What the readings mean

Every reading comes from one measurement: the reflection coefficient Γ, the share of the signal that comes back from the antenna, with its phase. The views show it in different units.

| Reading | Where | What it tells you | Good |
|---|---|---|---|
| **SWR** | Tune, Band, Meter, scan | Standing wave ratio, (1 + \|Γ\|) / (1 − \|Γ\|). 1.0 is a perfect match; the higher, the more comes back | Up to 1.5 Excellent, 2 Good, 3 Fair, 6 Poor, above that Mismatch (the words on screen) |
| **Return loss** | Return loss | How much weaker the reflected signal is than the outgoing one, −20 log₁₀ \|Γ\| in dB. Higher is better. The same thing as SWR on another scale | Above 14 dB (SWR 1.5) |
| **Accepted** | Tune, Return loss, Meter | Share of the power that goes into what is connected instead of coming back, 1 − \|Γ\|² | Above 90 % |
| **Loss in dB** | Meter | The same share as a loss, −10 log₁₀(1 − \|Γ\|²). This is the mismatch loss, the part of the power that a poor match turns back toward the radio | 0.5 dB or less |
| **R** | R,X | Resistance: the part of the antenna's impedance that takes power, radiated or lost as heat | Close to 50 Ω |
| **X** | R,X | Reactance: the part that only stores energy and sends it back. Zero at resonance; for a dipole, negative (capacitive) means it is resonant above the frequency, positive (inductive) below | Close to 0 Ω |

The same match in each unit:

| SWR | Return loss | Accepted | Loss |
|---|---|---|---|
| 1.1 | 26.4 dB | 100 % | 0.01 dB |
| 1.22 | 20 dB | 99 % | 0.04 dB |
| 1.5 | 14 dB | 96 % | 0.2 dB |
| 1.93 | 10 dB | 90 % | 0.5 dB |
| 2 | 9.5 dB | 89 % | 0.5 dB |
| 3 | 6 dB | 75 % | 1.25 dB |
| 5 | 3.5 dB | 56 % | 2.6 dB |
| 10 | 1.7 dB | 33 % | 4.8 dB |

A moderate SWR costs little power: SWR 2 loses half a decibel, which no one at the other end can hear. Losses in dB add up, which makes them easier to combine than percentages.

**All of this is measured at the calibration point.** Calibrate at the antenna end of the feed cable and the readings describe the antenna. Measured through a lossy cable from the radio end, the cable eats the reflection twice, on the way out and on the way back, and a poor antenna looks good. Example: a cable that passes 34 % of the power (4.7 dB loss) and an antenna with SWR 3 (6 dB return loss). At the radio end the reflection is 4.7 + 6 + 4.7 = 15.4 dB down, which reads as SWR 1.41 and 97 % accepted, but only 0.34 × 0.75 ≈ 26 % of the power reaches the antenna and is taken by it. "Accepted" is therefore what goes in at the point you calibrated, not what the antenna radiates: antenna efficiency is not included either.

S-units are not shown. By convention one S-unit is 6 dB, but few receivers follow that, so a loss in S-units would look more exact than it is.

## Install

You need a NanoVNA-H with an STM32F072 and a 320 × 240 display.

### From the browser

[flasher/](flasher/) is a step-by-step installer that runs in Chrome, Edge or another Chromium browser (WebUSB; not Firefox or Safari). It detects the operating system and shows what it needs (WinUSB through Zadig on Windows, a udev rule on Linux, nothing on macOS), switches the device to update mode over its serial port, saves a full 128 KiB backup to your downloads, writes the firmware, reads it back to compare and restarts the device. It also restores such a backup. **Check the device** (after installing, or at any time from the device report) asks the running NanoVNA over USB for its firmware, display chip and display state, and shows what it has drawn, read back from display memory. This works even when the screen stays blank. A copyable **device report** collects what the page learned for troubleshooting. It refuses a chip whose bootloader does not report the STM32F072xB memory layout, and it never erases the settings area when installing.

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

Field keeps one 2 KB flash page per band and one for the cable test for calibration (0x08018800–0x0801FFFF) and its settings in the config page. Calibrations saved by other firmware in the stock slots are overwritten on the first calibration. The stock save slots are gone: USB `save` and `recall` only answer that there is no slot. Do not use the upstream `make flash` target; it selects a different build.

## Build

Requires GNU Make, an Arm bare-metal GCC with newlib-nano (the Makefile looks in the PlatformIO toolchain directory first, then PATH; override with `ARM_BIN`; builds with GCC 9.3 and 12.3, and GCC 14 such as Debian's `gcc-arm-none-eabi` is expected to work too), a host C compiler, awk and Node for the tests, and ImageMagick for the screenshots.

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

| Checked, 30 December 2026 | Result |
|---|---|
| Flash (H15) | 95,104 / 98,304 bytes |
| SRAM (H15) | 180 bytes left in the heap region; instrument state 1,844 bytes |
| Stack | Deepest display call chain about 650 of 960 bytes by `-fstack-usage` (worked out for H7; the largest frames have not grown since). Estimate, not measured on the device |
| Host tests and sanitizers | Pass |
| Hardware, Field-20261212-H5 on one NanoVNA-H | Written by DFU and verified by read-back. Boots to "Not calibrated" on 20 m with Menu / Skip / Calibrate, answers USB queries without leaving the display. Earlier builds on the same device: touch works, a saved calibration is restored at power-on |
| Calibration and band scan on the same device (H6) | One calibration pass covered all eleven bands. On a multiband home antenna the scan ranked the bands, and the Tune and Meter views of the same bands agreed with it (owner's photos). Not compared with a reference analyzer |
| H7 (4 m, 2 m, 70 cm) on the same device | Written by DFU and verified by read-back; the eleven earlier calibrations were kept. The owner reports that it works. Accuracy on the new bands, 70 cm in particular, has not been measured |
| H8–H11 on the same device (ILI9341) | Each written by DFU and verified by read-back, calibrations kept. H11 boots to Tune on 20 m, calibrated; `info` reports the display awake, on and 16-bit and its memory test passed, and a screen read back over USB shows the new wording. The Return loss and Meter views have not been checked on the device screen |
| H15 (cable test, 70 cm ranges, confirmed calibration) on the same device | Written by DFU and verified by read-back, settings area unchanged. Boots and measures, with a steady reference signal over 390–490 MHz. A full calibration, cancelling one, the cable test and the close sweep have not been checked on a device. In a simulation, cable lengths are within 1 cm without loss and read about 0.5 % long with RG-58 loss, at the exact VF |
| ST7789 displays (H8–H10, other owners) | Several units show the display. One stays white on H8 and H9 although the firmware answers over USB. H9 waits for the SPI bus to go idle before each command, and H10 switches to SPI mode 3 as DiSlord's firmware uses; whether that fixes this unit is not known yet |
| Not yet verified on hardware | Skip, sweep timing, lever repeat, power-on resume, stack margin, RF accuracy against known loads |

Not implemented: five-band spot check, filter mode, Smith chart on the device, arbitrary spans.

The screenshots above are host renders of the same C display code with synthetic measurements, not photos of the device.

## Credits and license

NanoVNA Field, its instrument screens and the web installer are by Jouni, OH3CUF.

The measurement core, USB shell and drivers come from the [NanoVNA](https://github.com/ttrftech/NanoVNA) firmware, originally by TAKAHASHI Tomohiro (edy555) with contributions from hugen79, cho45 and DiSlord. It runs on [ChibiOS](https://www.chibios.org/). The project is GPL-3.0-or-later, see [LICENSE](LICENSE). Text is set in [Inter](https://github.com/rsms/inter) under the [SIL Open Font License](firmware/LICENSE-Inter.txt). Operating conventions for the band view follow RigExpert analyzers; no RigExpert software or graphics are included.
