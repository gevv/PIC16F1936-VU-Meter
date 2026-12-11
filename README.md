# PIC16F1936 Stereo / Mono LED VU Meter

![PIC16F1936 stereo and mono LED VU meter](Images/pic16f1936-stereo-mono-led-vu-meter-mosfet-triac-multi-mode.jpg)

**Firmware V2.6 · Stereo 2 × 10 LEDs · Mono 1 × 20 LEDs · 9 modes · 5 level scales**

[Project article and demonstration video](https://320volt.com/vu-metre-2x10-led-1x20-led-9-mod-5-seviye/)

Firmware version **2.6** for a two-channel LED audio level display built around a PIC16F1936 and an LM358 analog front end. The same 20 outputs provide **two independent 10-LED rows in stereo** or **one 20-LED bar in mono**. A hardware jumper selects the channel layout. One push button selects the display effect and level scale.

The project offers eight display effects, a Random mode, and five selectable threshold curves. The default build drives the LEDs directly with active-high outputs. Smooth LED transitions are a compile-time option and are disabled by default.

## Prototype and demonstration

| Stereo operation (2 × 10 LEDs) | Mono operation (1 × 20 LEDs) |
|---|---|
| ![Stereo prototype](Images/pic16f1936-vu-meter-stereo-test-circuit.jpg) | ![Mono prototype](Images/pic16f1936-vu-meter-20-led-mono-wiring.jpg) |

### Watch the demonstration

[![Watch the VU meter test video on YouTube](https://img.youtube.com/vi/0AoZlNyp2V4/hqdefault.jpg)](https://www.youtube.com/watch?v=0AoZlNyp2V4)

[Watch the test video on YouTube](https://www.youtube.com/watch?v=0AoZlNyp2V4) · [Try the interactive VU meter simulator](https://320volt.com/wp-content/uploads/2026/12/pic-vu-metre.html)

## Repository files

| File | Purpose |
|---|---|
| [`Stereo_VU_PIC16F1936_v2.6.c`](Stereo_VU_PIC16F1936_v2.6.c) | Firmware source, including configuration bits, threshold tables and pin mapping |
| [Circuit schematic](Images/multi-mode-pic16f1936-vu-meter-circuit-schematic.jpg) | LM358 input stages, 5 V PIC supply, input protection, mode button, stereo/mono jumper and LED output labels |

## Circuit schematic and PCB layouts

### Circuit schematic

[![PIC16F1936 and LM358 VU meter circuit schematic](Images/multi-mode-pic16f1936-vu-meter-circuit-schematic.jpg)](Images/multi-mode-pic16f1936-vu-meter-circuit-schematic.jpg)

### PCB designs

| Standard 5 mm LEDs (93 × 63 mm) | MOSFET power LED version (93 × 100 mm) |
|---|---|
| [![PCB design A](Images/5mm-led-pic16f1936-vu-meter-pcb-layout-board.jpg)](Images/5mm-led-pic16f1936-vu-meter-pcb-layout-board.jpg) | [![PCB design B](Images/pic16f1936-vu-meter-pcb-layout-mosfet-power.jpg)](Images/pic16f1936-vu-meter-pcb-layout-mosfet-power.jpg) |


Both PCB layouts were checked against the schematic but have not been physically tested. The MOSFET-driven LED strip was tested on the prototype; the MOC3063 / BT138 triac driver was not tested. Use logic-level MOSFETs for direct 5 V PIC drive.

## Hardware connections

The LM358 stages rectify the audio inputs and produce an envelope voltage for the ADC. The two front-end gain trimmers allow the left and right channels to be adjusted separately. The firmware uses the PIC supply rails as ADC references. The top display threshold is **ADC count 409**, or approximately **2.00 V at AN0/AN1 with VDD = 5.00 V**. The corresponding voltage at the audio connector depends on the analog front-end gain and the signal waveform.

| Function | PIC16F1936 signal | 28-pin DIP pin | Behavior |
|---|---|---:|---|
| Left input | RA0 / AN0 | 2 | Left envelope in stereo and sole input in mono |
| Right input | RA1 / AN1 | 3 | Right envelope in stereo |
| Stereo/mono jumper | RB6 / ICSPCLK | 27 | High selects stereo. Jumper to GND selects mono. |
| MODE push button | RB7 / ICSPDAT | 28 | Active low |
| Reset and programming voltage | MCLR / VPP | 1 | Follow the schematic and programmer connections |
| PIC supply | VDD | 20 | 5 V |
| Ground | VSS | 8, 19 | Common circuit ground |

RB6 and RB7 use external pull-ups in the schematic. Remove the mono jumper before ICSP so RB6 is free for the programming clock. Use the analog input, protection and LED wiring shown in the schematic. For quick mapping checks, each LED number in the table aligns with the corresponding port and DIP pin in the next columns.

| LED positions | PIC port bits in order | DIP pins in order |
|---|---|---|
| L1–L6 | RB5, RB4, RB3, RB2, RB1, RB0 | 26, 25, 24, 23, 22, 21 |
| L7–L10 | RC7, RC6, RC5, RC4 | 18, 17, 16, 15 |
| R1–R6 | RA2, RA3, RA4, RA5, RA7, RA6 | 4, 5, 6, 7, 9, 10 |
| R7–R10 | RC0, RC1, RC2, RC3 | 11, 12, 13, 14 |

In mono, logical LEDs 1–10 map to L1–L10, followed by R1–R10 as LEDs 11–20. The two center positions are L10 and R1. The jumper is read at power-up and also checked during operation. A confirmed layout change clears the level and peak state and retains the selected effect and scale.

## Controls

![Display mode and dB scale settings](Images/pic16f1936-vu-meter-display-modes-db-scale-settings.jpg)

| Action | Result |
|---|---|
| Short MODE press in normal operation | Select the next display effect |
| Hold MODE (see timing note below) | Enter or exit scale selection |
| Short MODE press in scale selection | Select the next threshold scale |
| Leave scale selection idle | Return to normal operation after approximately five seconds |
| Enter scale selection | All 20 LEDs flash twice |
| Enter Random or boot with Random stored | All 20 LEDs flash three times |

**Timing note:** The original firmware documentation specifies a two-second long press, while the published article specifies approximately five seconds. Confirm the actual long-press duration against the released source code.

The notification alternates about 250 ms on and 250 ms off. Meter sampling continues while the notification controls the output. A new short-press selection dismisses the current notification immediately. Manual changes write the setting to EEPROM when the stored byte changes. The default for an unrecognized EEPROM byte is **Bar + LM3916**.

## Display modes

| Mode | Name | Output |
|---:|---|---|
| 1 | Bar | Fill from the first LED to the current level |
| 2 | Dot | Show one LED at the current level |
| 3 | Bar + Peak Hold | Fill the bar and show a separate decaying peak marker |
| 4 | Dot + Peak Hold | Show the live dot and a separate decaying peak marker |
| 5 | Center Out Bar | Grow a symmetrical bar from the center toward both ends |
| 6 | Outside In Bar | Grow two bars from the ends toward the center |
| 7 | Outside In Dot | Move two dots from the ends toward the center |
| 8 | Center Out Dot | Move two dots from the center toward the ends |
| 9 | Random | Play modes 1–8 from shuffled rounds, with a 60–180 second dwell per effect |

With `SYNC_EFFECTS=1`, stereo modes 5–8 render both rows from the higher displayed level. Modes 1–4 stay channel-independent. With `SYNC_EFFECTS=0`, each stereo row follows its own channel in every effect. Random applies the same synchronization rules to the currently selected effect.

Random uses a 16-bit xorshift generator, rejection sampling for bounded values, and Fisher–Yates shuffling. Each round contains every effect once. The first effect of a new round differs from the previous round’s last effect. The current shuffled position is kept in RAM. Automatic changes do not write EEPROM or flash the LEDs.

## Level scales

| Scale | 10-LED stereo thresholds | 20-LED mono thresholds |
|---|---|---|
| LM3916 | VU-style spacing from −20 to +3 dB | Finer VU-style spacing |
| LM3915 | 3 dB steps from −27 to 0 dB | Finer steps across the same range |
| LM3914 | Equal voltage increments, about 0.20 V per step | Equal voltage increments, about 0.10 V per step |
| KA2281 | Ratios from the 10-dot mono application, with faster firmware response | Original 10 firmware thresholds plus intermediate thresholds |
| KA2284 | Five dB reference points with intermediate thresholds | Original 10 firmware thresholds plus intermediate thresholds |

All curves share a nominal 2 V top threshold at the ADC input. The dB labels describe relative threshold spacing. Analog front-end gain and calibration determine the input level corresponding to each LED. The chip names describe the inspiration for the curves. The hardware envelope and digital timing belong to this project.

## Build and program

1. Create a standalone project in MPLAB X IDE for **PIC16F1936** and select the MPLAB XC8 C compiler. Install or select a device family pack with support for this target.
2. Add `Stereo_VU_PIC16F1936_v2.6.c` to **Source Files** as the application entry point. The file supplies the configuration bit pragmas. Remove any separate generated definitions for the same configuration bits.
3. For the default build, leave `SMOOTH_LED` at `0` and select `-O2`. Build the production HEX, then program it with your PIC programmer.
4. If you want to retain an existing device’s mode and scale, configure your programming tool to preserve data EEPROM.

The firmware was built with **MPLAB XC8 v4.00** using `-O2` for the default digital output and `-O3` for the optional Smooth LED configuration. Example for a shell with `xc8-cc` in PATH:

```sh
xc8-cc -mcpu=16F1936 -mdfp="/path/to/installed/device-pack/xc8" -O2 -o Stereo_VU_v2.6.hex Stereo_VU_PIC16F1936_v2.6.c
```

| Build option | Default | Effect |
|---|---|---|
| `SYNC_EFFECTS` | `1` | Links stereo rows in effects 5–8 |
| `SMOOTH_LED` | `0` | Direct digital LED output. Set to `1` to enable optional PWM transitions. |

The default build occupies **3,274 of 8,192 program words** and **130 of 512 bytes of RAM** with the tested toolchain. Exact usage depends on compiler and optimization settings. See the [PIC16F1936 documentation](https://www.microchip.com/en-us/product/PIC16F1936) and the [XC8 device pack option reference](https://onlinedocs.microchip.com/oxy/GUID-BB433107-FD4E-4D28-BB58-9D4A58955B1A-EN-US-9/GUID-508506FB-BEFB-4101-BA76-26A921891125.html).

## Developer notes

- **Sampling.** The main loop waits for the Timer2 flag, which arrives every 1 ms at the nominal 16 MHz clock. The ADC uses a right-justified 10-bit result, VDD/VSS references, an FOSC/32 conversion clock and a 35 µs acquisition delay after channel selection. Stereo uses AN0 and AN1. Mono samples AN0.
- **Meter state.** Each channel keeps a normal envelope and a faster envelope used to derive the peak marker. Both use fixed-point state with five fractional bits. ADC threshold hysteresis uses three counts. The normal path briefly holds a reached level and then falls in steps. The KA2281-style profile uses faster envelope coefficients and bypasses the normal hold and stepped fall. Its separate Peak Hold path remains available.
- **Threshold tables.** `threshold` contains five 10-entry profiles and `mono_threshold` contains five 20-entry profiles. Entries are ascending raw ADC counts. Keep table order, layout and EEPROM scale IDs aligned when modifying a profile. Stereo and mono pattern generators use 10-bit and 20-bit masks. Keep mono shifts explicitly 32-bit when targeting XC8.
- **Timing.** Timer1 runs at 500 kHz and is read without resetting it. Both Random dwell and notification timing accumulate 16-bit elapsed differences across counter wraps, so service each active timer within one 131.072 ms wrap. Timer2 drives the foreground scheduler. Long loop iterations can miss a Timer2 tick, so software intervals based on that tick are nominal. Random and notification intervals use Timer1 instead.
- **Persistent settings.** EEPROM address `0` holds the encoded mode and scale. The decoder preserves legacy mode IDs for the first three scales, uses a separate range for KA2281 and KA2284, and falls back to defaults for unrecognized bytes. Check backward compatibility before changing `save()` or `load()`. Hardware layout is read from RB6 at boot and never written to EEPROM.
- **LED output.** With `SMOOTH_LED=0`, the firmware writes the port latches directly. With `SMOOTH_LED=1`, Timer0 runs a four-phase PWM scheduler at approximately 3.906 kHz per frame. The foreground publishes a complete inactive buffer, and the ISR swaps buffers at phase zero. Steady LEDs remain steady while transition LEDs use intermediate duty cycles. A small amount of audible interference was observed on the author’s audio system during earlier Smooth LED testing.

## Verification status

Firmware verification covered both LED output configurations, both stereo synchronization settings, nine modes, five scales, and both channel layouts using XC8 builds and software tests. The instruction-level checks included output masks, manual setting changes, LED notification sequences, EEPROM behavior, and Random transitions. Physical testing of V2.6 is in progress according to the original firmware notes. The published article documents prototype and MOSFET-driven LED strip tests; the two PCB layouts and triac driver remain untested.

## Project website

Full project documentation on 320volt.com:

- [English](https://320volt.com/en/pic16f1936-vu-meter-20-led-9-modes-5-scales/)
- [Türkçe](https://320volt.com/vu-metre-2x10-led-1x20-led-9-mod-5-seviye/)
- [Deutsch](https://320volt.com/de/pic16f1936-vu-meter-20-led-9-modi-5-pegelskalen/)
