# LottuLED — AI Project Context

This file is a self-contained briefing for AI assistants. Anyone can copy and
paste it (or attach it) into an AI chat (ChatGPT, Claude, Gemini, Copilot, …)
and the assistant gets everything needed to help with assembling the board,
answering questions about the design, or modifying the firmware.

Everything essential is offline in this file. Links to the live sources are
listed at the bottom [Online resources](#online-resources) and are only needed
for browsing or deeper analysis.

**How to use with an AI:** paste this file into the chat and start your request,
e.g. *"I want to solder this kit — in which order do I mount the parts?"*,
*"Why does my dice roll different numbers on each console?"* (that is by
design), or *"Add a strobe mode to the firmware"*.

---

## 1. What it is

LottuLED is a building kit of **two identical IR-linked consoles**. Each
console: ATtiny414 MCU + 6 indicator LEDs + 2 buttons + one 38 kHz IR LED
(transmitter) + one TSOP38438 (receiver). Two completed consoles talk to each
other over infrared: press the button and the signal appears on the partner
within IR range that is set to the same mode.

- Schematic/PCB: KiCad 10, through-hole kit (beginner friendly), rev 1.2
- Firmware: PlatformIO + Arduino (`megaTinyCore`) for ATtiny414
- One firmware runs on **both** consoles (mode is user-selectable)
- Full Czech documentation (soldering, bring-up, usage):
  <https://satka.net/lottuLED>
- Schematic revision 1.2, title "Random Picker Game Kit", author Petr Šatka

### The 6 modes (switchable with the MODE button, persisted in EEPROM)

| # | Mode | Behaviour |
|---|---|---|
| 0 | 🎲 Dice | ACTION starts a shared random roll: all consoles in reach, same mode, show the same number 1–6 on the LEDs |
| 1 | 📡 Telegraph | Hold ACTION = continuous IR transmission (e.g. Morse, one transmitter at a time); receivers light **all** LEDs while the carrier is detected |
| 2 | 💡 Light | ACTION toggles the LEDs on partner consoles in reach (same mode); received LIGHT code animates light on / off in 100 ms steps |
| 3 | 🔎 Detector | No transmitter. All LEDs blink while **any** IR reception is detected (TV remotes, phone proximity sensors, robot dock stations…) |
| 4 | ⏱️ Timer | ACTION sends code 3× → 30-second synchronized countdown on all consoles in range (same mode) |
| 5 | 🎯 Game | Single player: a random target LED is lit dimly (25 % PWM duty), a "sight" LED sweeps between ends; hit the target with ACTION; the sweep speeds up by 5 ms per hit (250 ms → 40 ms floor) |

Mode LED mapping: index 0..5 = LED1..LED6 (mode 0 = PA7, 1 = PA6, 2 = PA5,
3 = PA4, 4 = PA1, 5 = PB0). Number n lights the first n LEDs.

---

## 2. Electrical design (verified netlist)

### Power

- **BT1** — 3×AAA battery holder (Keystone 2479), ≈ 4.5 V alkaline / 3.6 V NiMH
- **S1** (SLW-121586-5A-D slide switch, silkscreen ON/OFF) — power source
  selector on the `VCC` rail: ON = 3×AAA battery, OFF = external supply fed to
  `PRG_VCC` (J1 pin 2) with the battery disconnected
- Bulk decoupling: C1 100 nF (MCU), C3 10 µF electrolytic, C2 4.7 µF + R9 100 Ω
  RC filter dedicated to the IR receiver supply (TSOP needs clean VCC)

### MCU — U2 = ATtiny414 (SOIC-14)

- Internal RC oscillator 20 MHz, prescaler /2 → **F_CPU = 10 MHz**
  (max frequency for 2.7 V supply margin)
- Brown-out 2.6 V, `EESAVE` fuse **off** (see firmware notes)
- Custom soft-easy soldering footprint `My:SOIC-14_..._manual_soldering`
- **PA0 = UPDI** programming/debug interface

### Pin map (do not re-assign without a hardware change)

| Pin | Net | Function / peripheral | Details |
|---|---|---|---|
| PA0 | `UPDI` | UPDI programming | J1 pin 3 |
| PA1 | `PA1_LED5` | Mode LED 5 (mode 4) | active HIGH, series R1..R6 = 220 Ω |
| PA2 | `PA2_RCVR_DATA` | TSOP38438 IR receiver OUT | input + both-edge interrupt; **no external pull-up fitted — the TSOP384xx output integrates one** (do not swap for TSOP382xx without adding a pull-up) |
| PA3 | `PA3_IRLED` | IR transmitter LED | 38.2 kHz carrier from TCA0.SPLIT **WO3** PWM, duty 50 % = burst / 0 % = off |
| PB0 | `PB0_LED6` | Mode LED 6 (mode 5) | active HIGH |
| PB1 | `PB1_SW1` | **ACTION button** (6 mm push) | active LOW, **internal pull-up required** (`PORT_PULLUPEN_bm`), both-edge interrupt |
| PB3 | `PB3_SW2` | **MODE button** (6 mm push) | active LOW, internal pull-up, both-edge interrupt |
| PB4 | `TX` | UART TX (debug output) | J1 pin 5; serial RX not fitted |

### IR transmitter circuit

`VCC — R7 27 Ω 0.5 W — D7 IR LED 940 nm (5 mm horizontal, clear) — Q1 BC337
collector — Q1 emitter — GND`, base driven from PA3 through R8 560 Ω. The
carrier never stops; bursts are made by switching the PWM duty cycle, which is
buffered and takes effect at the next carrier period (durations are quantized
to whole 26 µs carrier periods).

### Complete BOM (all through-hole)

| Ref | Value | Role |
|---|---|---|
| U2 | ATtiny414-SS | MCU (SOIC-14) |
| D1–D6 | LED 5 mm | Mode indicator LEDs 1–6 |
| D7 | IR LED 940 nm | Transmitter (horizontal THT) |
| Q1 | BC337 | IR LED driver (TO-92) |
| RCV1 | TSOP38438 | IR receiver (MINICAST-3Pin, vertical) |
| R1–R6 | 220 Ω / 0.25 W | LED series resistors |
| R7 | 27 Ω / 0.5 W | IR LED current limiting |
| R8 | 560 Ω | Q1 base resistor |
| R9 | 100 Ω | IR receiver supply filter |
| C1 | 100 nF | MCU decoupling |
| C2 | 4.7 µF | TSOP supply filter (with R9) |
| C3 | 10 µF | Bulk electrolytic |
| J1 | 5-pin socket 2.54 | Programming/serial: 1 GND, 2 PRG_VCC, 3 UPDI, 4 GND, 5 TX |
| S1 | SLW-121586-5A-D | Battery / PRG power selector |
| SW1, SW2 | 6 mm push | ACTION, MODE buttons |
| BT1 | 3×AAA | Battery holder (Keystone 2479) |

### Connectivity map (per reference, from the verified netlist)

How the parts are actually wired — use this to answer "what is this
component/resistor for?" questions:

| Ref(s) | Wiring | Purpose |
|---|---|---|
| U2 (ATtiny414) | VDD ← `VCC`, GND ← `GND` (net names match firmware comments) | MCU; all firmware-visible pad functions in the pin map above |
| D1–D6 | anode → R1..R6 (220 Ω) → mode pad (PA7/PA6/PA5/PA4/PA1/PB0); cathode → `GND` | mode indicator LEDs, lit when pad = HIGH (pad sources the current) |
| D7 (IR LED 940 nm) | anode → R7 (27 Ω) → `VCC`; cathode → Q1 collector | transmitter emitter, switched low-side |
| R7 | `VCC` → D7 anode | limits the IR LED burst current (0.5 W part for the peak duty) |
| Q1 (BC337) | base → R8 (560 Ω) → PA3; emitter → `GND`; collector → D7 cathode | low-side driver for D7; the transmitter LED "emits" only while the 38.2 kHz PWM runs on PA3 |
| R8 | PA3 → Q1 base | base current limiting |
| RCV1 (TSOP38438) | pin 1 OUT → PA2 (both-edge IRQ); pin 2 → `GND`; pin 3 Vs ← R9 ← `VCC` | demodulates 38 kHz bursts to logic levels; output is actively driven both ways — no external pull-up fitted |
| R9 | `VCC` → RCV1 Vs | series filter resistor for the receiver supply |
| C2 | RCV1 Vs → `GND` (4.7 µF) | reservoir smoothing the TSOP supply (the receiver draws supply spikes during bursts) |
| C1 | `VCC` → `GND` (100 nF) | MCU decoupling |
| C3 | `VCC` → `GND` (10 µF) | bulk rail reservoir |
| BT1 | − → `GND`; + → S1 common | 4.5 V nominal rail source |
| S1 | BT1+ (common) → ON: `VCC` / OFF: `PRG_VCC` | chooses battery vs external power from J1.2 |
| J1 (5-pin socket) | 1 GND, 2 PRG_VCC → S1.OFF, 3 UPDI → PA0, 4 GND, 5 TX → PB4 (UART debug) | programming/serial interface for the USB UPDI adapter |
| SW2 (MODE) | one lead → PB3 (internal pull-up in firmware), other → `GND` | mode cycling button, pressed = LOW |
| SW1 (ACTION) | one lead → PB1 (internal pull-up in firmware), other → `GND` | action button, pressed = LOW |

Net names in the schematic are self-documenting (`PA3_IRLED`,
`PA2_RCVR_DATA`, `PB3_SW2`, `PA1_LED5`…) and correlate 1:1 with the pad names
in the firmware comments — cross-reference them with the pin map in section 2.

---

## 3. Firmware (PlatformIO project)

Project: `Firmware/attiny414-lottuLED/`, environment `attiny414`
(atmelmegaavr platform, Arduino framework, `megaTinyCore`).

```sh
pio run                # build
pio run -t upload      # flash (Adafruit UPDI Friend, serialupdi, /dev/ttyUSB0, 115200)
pio device monitor     # 115200 baud
```

### Fuses / board options (set in `platformio.ini`, important!)

- `board_hardware.oscillator = internal` + `f_cpu = 10000000L`
- `board_hardware.bod = 2.6v`
- `board_hardware.eesave = no` → **every chip erase (incl. every re-flash)
  wipes the EEPROM**, the board boots back to mode 0 after flashing. EEPROM
  persistence (last mode, one byte) survives only power cycles, never re-flashes.
- `upload_flags = -e` (chip erase before upload), `upload_protocol = serialupdi`,
  `upload_speed = 115200`

### Module map (`src/`)

| File | Responsibility |
|---|---|
| `main.cpp` | Modes state machine, LED pad IO, EEPROM mode persistence, mode actions |
| `ir_protocol.h` | **Single source of truth for the IR protocol** — shared by TX and RX |
| `ir_tx.cpp/h` | TCA0.SPLIT carrier (38.2 kHz, PA3/WO3), frame builder, burst sender |
| `ir_rx.cpp/h` | Both-edge interrupt decoder on PA2, tolerance ±30 %, code pickup by main loop |
| `buttons.cpp/h` | Internal-pullup buttons, heuristic debounce (65 ms settle), exclusivity, global enable/disable |
| `rng.cpp/h` | 16-bit xorshift RNG (shifts 7/9/8), dice() = 1..6, six() = LED index 0..5 without modulo |

### IR protocol (exact specification)

A frame = identification preamble + 4-bit action code, MSB first.
Each symbol: HIGH = 38.2 kHz carrier burst, LOW = silence.

```
PULSE_S  =  300 us  (bit 0, ~12 carrier periods)
PULSE_L  =  600 us  (bit 1, ~23 periods — AGC-safe maximum; longer HIGH wakes TSOP AGC)
GAP_BIT  = 1400 us  (between code bits, TSOP AGC idle)
GAP_SECTION = 4400 us (between preamble elements)
GAP_END  = 5400 us  (after last bit — longer than any inner gap on purpose)
```

- Preamble: 3× (long burst + GAP_SECTION), wakes the receiver, cannot be
  confused with data
- Action codes: `CMD_DICE 0b1010`, `CMD_MORSE 0b0101`, `CMD_LIGHT 0b1100`,
  `CMD_TIMER 0b0011`
- One-shot actions send the frame **3× in a row** (`BURST_TX_COUNT`); RX must
  be disabled during own TX and re-enabled after
- Receiver tolerance: ±30 % of nominal symbol lengths; the decoder has no fixed
  windows — it compares element lengths directly against the shared nominals,
  so **any protocol change in `ir_protocol.h` propagates to TX and RX
  automatically**
- The final GAP_END is not checked; the sync before the next frame covers it
- The TSOP output inverts: carrier burst = LOW on PA2, pause = HIGH

### Coding style / constraints (for AI code modifications)

- Arduino API is used only for setup and micros/EEPROM; GPIO, PWM and the RX
  interrupt are written directly against AVR port registers
  (`PORTA.OUTSET/PINCTRL/DIRSET`, `VPORTA.IN`…) so LTO can drop the generic
  core call graph. Keep this style; a `ledWrite()` register-write mirror exists
  on purpose.
- Buttons: debouncing is heuristic (no timer) — edges update `lastEdgeUs`,
  the main loop evaluates after 65 ms of silence; callbacks run in the main
  loop context (delay() is allowed inside them, but keep them fast). Do not
  move button processing into ISRs.
- Buttons are exclusive and globally disablable (`buttonDisable()` around
  actions where stray presses must be ignored).
- PORTA interrupt is reserved for the IR receiver; buttons must stay on PORTB
  (a new button on PORTA would need its own ISR that skips PA2).
- Mode byte: EEPROM slot 0, written on every mode change.
- The carrier generation is hard wired to TCA0.SPLIT HCMP0/WO3 on PA3 with
  HPER=130 ticks (5 MHz timer clock); changing carrier frequency means
  recomputing `IR_TCA_HPER`.
- Do not block or busy-wait inside the RX ISR; the code is picked up in the
  main loop via `irRxGetCommand()`.
- PA0 is UPDI — never re-purpose it; PB0 is the last LED, PA1..PA7 except PA2/PA3
  are LEDs — check the pin map before using any GPIO.

---

## 4. Hardware bring-up / assembly notes (for assembly help)

Assembly (source: satka.net soldering guide + footprints):

1. Solder in order low → tall: resistors, then diodes/LEDs (mind polarity:
   indicator LED cathodes go to GND; D7 is horizontal, body protrudes over the
   board edge as the IR window), then transistors, buttons, socket and the
   battery holder. Clean the tip before each joint, use flux —
   drag-soldering with paste/flux and isopropanol cleanup for the MCU.
2. The MCU is a plain SOIC-14 with widened pads (`My.pretty` footprint
   `SOIC-14_3.9x8.7mm_P1.27mm_manual_soldering`) — drag-solder + flux +
   isopropanol, no hot air needed. The only fragile part.
3. TSOP38438 in the vertical MINICAST-3Pin footprint: check the orientation
   against the silkscreen outline **before** soldering — the dome lens must
   face outward (front edge of the board).
4. J1 is a **female** 2.54 mm socket for the programming/serial cable:
   pin 3 = UPDI (PA0), pins 1/4 = GND, pin 5 = UART TX (PB4), pin 2 = PRG_VCC
   (external supply input). S1 (silkscreen ON/OFF): ON = 3×AAA batteries power
   the board; OFF = VCC is fed from J1.2 instead and the batteries are
   isolated. When flashing from a UPDI adapter: with S1 ON the board self-powers
   from batteries (common setup, the UPDI signal path needs no supply); with
   S1 OFF, the programmer/adapter must actually provide rail voltage on J1.2.

Bring-up (source: satka.net oživení section):

1. Before inserting batteries: check for a supply short with a multimeter.
2. Insert batteries: mode 0 LED must light immediately (no smoke, batteries
   cold). ACTION in mode 0 starts the dice roll; the MODE button cycles the
   6 modes.
3. Verify the IR transmitter in Telegraf mode by looking at D7 from the front
   through a phone camera (the 940 nm burst shows as white flicker).
4. Verify the receiver in Detector mode: any 38 kHz remote (TV, aircon) makes
   the LEDs blink; use the second console in Telegraf mode for the full test.
5. Troubleshooting (most common): battery not pushing against the holder
   spring, cold solder joints, reversed LED, flux pool inside buttons
   (isopropanol).

---

## 5. Online resources (optional; the file above works offline)

- Source repository: <https://github.com/petrsatka/LottuLED>
  - schematic: `KiCad/LottuLED.kicad_sch`
  - PCB: `KiCad/LottuLED.kicad_pcb`
  - design rules: `KiCad/LottuLED.kicad_dru`
  - firmware: `Firmware/attiny414-lottuLED/`
- Interactive schematic viewer (KiCanvas):
  <https://kicanvas.org/?github=https%3A%2F%2Fgithub.com%2Fpetrsatka%2FLottuLED%2Fblob%2Fmain%2FKiCad%2FLottuLED.kicad_sch>
- Interactive PCB viewer (KiCanvas):
  <https://kicanvas.org/?github=https%3A%2F%2Fgithub.com%2Fpetrsatka%2FLottuLED%2Fblob%2Fmain%2FKiCad%2FLottuLED.kicad_pcb>
- Full project documentation (Czech): <https://satka.net/lottuLED>
- Manufacturing outputs are intentionally not stored — generate Gerbers/drills
  from the KiCad sources (`kicad-cli pcb export gerbers/drill …`).

---

*File version: 2026-12-02, hardware rev 1.2, matching repository state.
Maintained in the repository root as `AI-CONTEXT.md`.*
