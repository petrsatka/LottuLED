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
| 0 | 🎲 Dice | ACTION starts a 3–9 s random roll shown on the LEDs; every DICE console in range (the sender included) rolls its **own** number locally — the numbers are not cross-unit synchronized |
| 1 | 📡 Telegraph | Hold ACTION = continuous IR transmission (e.g. Morse, one transmitter at a time); receivers light **all** LEDs while the carrier is detected |
| 2 | 💡 Light | ACTION sends a 3× LIGHT burst; partner consoles toggle their lights with a 100 ms/step animation |
| 3 | 🔎 Detector | No own TX. All LEDs blink while **any** IR reception is detected (TV remotes, phone proximity sensors, robot dock stations…) |
| 4 | ⏱️ Timer | ACTION sends code 3× → receivers run a 30 s countdown (one LED down every 5 s + 5 s closing flash); the sender itself does not count down |
| 5 | 🎯 Game | Single player (RX muted the whole mode): a random target LED is lit dimly (25 % PWM duty), a "sight" LED sweeps between ends; hit the target with ACTION; miss = same target stays; the sweep speeds up by 5 ms per hit (250 ms → 40 ms floor) |

Mode LED mapping: index 0..5 = LED1..LED6 (mode 0 = PA7, 1 = PA6, 2 = PA5,
3 = PA4, 4 = PA1, 5 = PB0). Number n lights the first n LEDs.

---

## 2. Electrical design (verified netlist)

### Power

- **BT1** — 3×AAA battery holder, ≈ 4.5 V alkaline / 3.6 V NiMH. **KiCad proxy only:** the footprint is `Battery:BatteryHolder_Keystone_2479_3xAAA` (solder pins + snap-in slots), but the **actually supplied holder has red (+) / black (−) wire leads and is screw-mounted** — see §4 item 1.
- **S1** (SLW-121586-5A-D slide switch, silkscreen ON/OFF) — power source
  selector on the `VCC` rail: ON = 3×AAA battery, OFF = external supply fed to
  `PRG_VCC` (J1 pin 2) with the battery disconnected
- Bulk decoupling: C1 100 nF (MCU), C3 10 µF electrolytic, C2 4.7 µF + R9 100 Ω
  RC filter dedicated to the IR receiver supply (TSOP needs clean VCC)
- Capacitor types: **C2 and C3 are radial electrolytics — polarized.** The
  white minus stripe on the can marks the − pin, which goes to `GND`
  (netlist-verified: pin 1 = + to `VCC`/Vs, pin 2 = − to `GND`); reversed
  polarity vents the can through the cross pressed on top. **C1 is a small
  ceramic capacitor with a teardrop-shaped body — non-polarized, no
  orientation worries** (the EAGLE-style footprint name says "disc", the
  physical part looks like a drop).
- Design status (rev 1.2): **ERC/DRC clean** (0 violations, 0 unconnected,
  KiCad 10.0.8), board size **45 × 80 mm**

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
| C1 | 100 nF | MCU decoupling (ceramic, teardrop-shaped body, non-polarized) |
| C2 | 4.7 µF | TSOP supply filter (with R9) — radial electrolytic, − stripe to `GND` |
| C3 | 10 µF | Bulk electrolytic — radial electrolytic, − stripe to `GND` |
| J1 | 5-pin socket 2.54 | Programming/serial: 1 GND, 2 PRG_VCC, 3 UPDI, 4 GND, 5 TX |
| S1 | SLW-121586-5A-D | Battery / PRG power selector |
| SW1, SW2 | 6 mm push | ACTION, MODE buttons |
| BT1 | 3×AAA | Battery holder — actual kit: wire leads (+ red / − black), screw-mounted; KiCad proxy: Keystone 2479 with solder pins |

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

### Flash / RAM budget (measured 2026-12-02 on this exact state)

- **Flash: 3948 / 4096 B (96.4 %)** — about 148 B headroom
- **RAM: 89 / 256 B (34.8 %)**

Any firmware modification must pay for its own bytes (LTO-friendly
direct-register IO is already applied everywhere). If the image grows, find an
equivalent saving first — typical past levers: direct-port LED write/read
instead of digitalWrite (~158 B), single-write segment masks — and re-measure
with `pio run -d Firmware/attiny414-lottuLED`.

### Per-mode implementation notes (for code questions/mods)

| Mode (idx) | ACTION press | On `CMD_*` reception | Key facts |
|---|---|---|---|
| 0 Dice | buttons + RX muted; sends 3× `CMD_DICE` then a **blocking local roll for 3–9 s** (rng reseeded from `micros()` at press, one random number drawn ~every 100 ms; the last number stays shown) | same local roll, nothing sent | numbers are per-console, not synchronized |
| 1 Telegraph | while held: `irTxSend(CMD_MORSE)` every loop iteration; LEDs 1–4 lit via mask `0x72` (one register write); RX muted for own TX | all 6 LEDs lit while the carrier is present | one transmitter at a time; TX-end detected by the silence guard (~`GAP_END`) |
| 2 Light | 3× `CMD_LIGHT` burst (RX muted during TX) | toggles the LEDs in 6 steps × 100 ms (on or off) | |
| 3 Detector | none (TX + ACTION disabled in this mode) | all LEDs blink while any carrier is received | settle gate after a mode change = `GAP_END` (5.4 ms) + loop-level `irRxQuiet(GAP_END)` check |
| 4 Timer | 3× `CMD_TIMER` burst — **the sender does not count down** | 30 s countdown: 6 × 5 s phases (active LED blinks with ~1 s period, one LED goes dark per phase) + 5 s all-LED closing flash; RX + buttons muted during the whole action | |
| 5 Game | first press spawns the game, then hit/miss evaluation; RX muted the whole mode | — | target LED = 25 % duty PWM (tick generated via TCB0); aim sweep 250 → 40 ms, −5 ms per hit; rng reseeded at game start |

Upload/debug wiring (serialupdi, Adafruit UPDI Friend or equivalent): UPDI →
J1.3, GND → J1.1/J1.4; with **S1 = ON** the board self-powers from the
batteries (the adapter only carries the signal). The UART TX pin (PB4, J1.5)
is wired but currently unused in firmware — free for debug prints (115200).

### Environment versions

KiCad 10.0.8 (`kicad-cli`), PlatformIO Core 6.2.0, platform
`atmelmegaavr` 1.10.0, framework `megatinycore` 2.6.11 (megaTinyCore),
toolchain `atmelavr` 3.7.3.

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

1. Recommended order (satka.net, updated 2026-12-12): **MCU first** (the custom footprint has
   deliberately elongated pads for manual work), then resistors, **IR LED (D7)**,
   **red mode LEDs**, C1, Q1, remaining capacitors, **receiver (TSOP)**, buttons,
   slide switch; **battery holder last and on the BACK side** — everything else mounts on
   the same side as the MCU. Clean the tip
   before every joint, use flux.
   **BT1 — KiCad vs. delivered part:** `Battery:BatteryHolder_Keystone_2479_3xAAA` is only a
   footprint proxy (two solder pins + two snap-in slots). The **actually supplied holder is a
   different 3×AAA holder with red (+) / black (−) wire leads**, fastened with two M3 screws
   and nuts through the two Ø3.45 mm BT1 holes (24.4 mm pitch). The wire leads normally pass
   through the BT1 plated holes (red = +, black = −); the pads are on both sides of the
   board, so soldering flat onto the pad is also possible. Do not try to snap the holder in.
   **Screw the holder down last, only after its wires are soldered and the board has been
   functionally tested.** With a pin-type holder this is impossible: you cannot test the
   board before the holder is soldered in, and once it is soldered its body covers the
   solder side, so a cold joint underneath can no longer be reached. The wire-lead +
   screw-mounted holder solves both: solder the wires first, test the board with the holder
   connected, then screw the holder down; if a repair is needed later, unscrew the holder
   for access and reinstall it.
2. **MCU orientation**: the ATtiny414 has a tiny **round dimple pressed into
   the plastic at the pin-1 corner of the package**; the silkscreen prints a
   matching **dot** at that corner. Mount it **dot on dot** (dimple over the
   silk dot). Reversing it costs you hot air (and patience):
   flux paste on the pads → lightly tin them → flux again → place the MCU →
   press with tweezers and heat one leg → then drag-solder every leg outward
   from the body with a little solder → de-bridge by pulling excess solder
   away sideways with a clean tip → isopropanol.
3. The two 3-leg parts — tell them apart: **BC337 (Q1)** has "BC337"
   clearly printed on the flat half-round face. **TSOP38438 (RCV1)** is
   technically marked too, but the print is tiny/faint — a normal person
   won't find it on the body; identify it by the **visible dome lens
   protruding from the front of the larger rectangular body** (it receives
   through the front edge). Rule: solder them one at a time — pick the part,
   confirm by print/lens, then solder. **The BC337 leads must be gently
   spread with tweezers/plier first — its pads on the board are spaced
   wider apart on purpose, to make soldering easier.** Solder 3-leg parts
   starting from the middle leg (least space around it); stray blobs between
   legs get soaked with a desoldering braid.
4. LEDs: long leg = anode (+) → series resistor → mode pad; cathode = GND.
   Fix each LED (tape/support), solder ONE joint, check the position, then
   reheat to settle. Too much force or heat can lift the pad — repair: scrape
   the solder mask toward the trace with a knife tip, flux, bridge with
   solder; for a missing trace segment a resistor leg works as a jumper.
5. D7 (IR LED 940 nm): horizontal footprint, the body protrudes over the board
   edge — that is the IR window, do not "correct" it.
6. TSOP38438 in the vertical MINICAST-3Pin footprint: check the orientation
   against the silkscreen outline **before** soldering — the dome lens must
   face outward (front edge of the board).
7. J1 is a **female** 2.54 mm socket for the programming/serial cable:
   pin 3 = UPDI (PA0), pins 1/4 = GND, pin 5 = UART TX (PB4), pin 2 = PRG_VCC
   (external supply input). S1 (silkscreen ON/OFF): ON = 3×AAA batteries power
   the board; OFF = VCC is fed from J1.2 instead and the batteries are
   isolated. **Flashing rule: ALWAYS set S1 to OFF first** — the board is then
   powered from the programmer voltage on `PRG_VCC` (J1.2), batteries
   isolated. (The adapter must provide the rail; a signal-only adapter with
   S1 left ON works electrically but is outside this procedure.)
8. Resistor color codes (4-band, 4th band gold = ±5 %): R1–R6 = 220 Ω
   (red–red–brown), R7 = 27 Ω (red–violet–black), R8 = 560 Ω
   (green–blue–brown), R9 = 100 Ω (brown–black–brown). **All resistors have
   visually identical bodies — identify them by the color bands only, never
   by size.** Position helps too: each resistor sits right next to its net
   partner (R7 beside D7 at the board edge, R8 beside Q1, R1–R6 beside their
   LEDs) and the reference designator is printed on the silkscreen.
9. Soldering corrections (satka.net 2026-12-12, satkanet commit 08d23fe):
   - **LEDs have large pads with extra copper pour around them** — the tip
     loses heat fast; put a little flux on the pads **before** soldering and
     the joint goes noticeably easier.
   - **Buttons have short legs** — hold the tip flatter (a sharper angle vs
     the board) and heat the **pad, not the leg**.
   - **Slide switch (S1)**: same approach as LEDs — solder one of the
     **middle pins first**, square the part up, then finish the remaining
     pins (alignment before the rest).
   - **IR LED lead bending**: bend to a right angle **tight just past the
     flattened spot** of the lead (not ~1 mm past it, never right at the
     body); bent at the body the LED will not seat into the board cutout.
     **Pliers** (kleště) were added to the required tools specifically for
     this.
   - **Flux is mandatory for rework**: when touching up a joint — or when
     solder starts refusing to hold or turns brittle ("overcooked") — add
     fresh flux first, then redo the joint.
10. Kit/commerce status (2026-12-12): the first PCB batch is **in
    production, delivery expected January 2027**; hobby project (batch
    production keeps the price down, not a business); firmware, board
    files and **TME part codes in the BOM are public at
    github.com/petrsatka/LottuLED**; self-assembly is viable, example EU
    fab: CircuitNinja. Order interest → petr.satka@gmail.com.

Bring-up (source: satka.net oživení section):

1. Before inserting batteries: check for a supply short with a multimeter.
2. Insert batteries: mode 0 LED must light immediately (no smoke, batteries
   cold). ACTION in mode 0 starts the dice roll; the MODE button cycles the
   6 modes.
3. Verify the IR transmitter in Telegraf mode by looking at D7 from the front
   through a phone camera (the 940 nm burst shows as white flicker).
4. Verify the receiver in Detector mode: any 38 kHz remote (TV, aircon) makes
   the LEDs blink; use the second console in Telegraf mode for the full test.
5. Problems: most common cases (battery contact, cold joints, reversed LED,
   flux in buttons) are covered by the symptom→fix table in section 5.

---

## 5. Diagnostics quick reference (for build/bring-up trouble)

- Supply: 3×AAA ≈ 4.5 V on `VCC` (≈3.6 V with NiMH), BOD 2.6 V. Before the
  first battery insertion, check the power rails for a short-circuit with a
  multimeter.
- First power-up: a mode LED must light immediately (boot mode = last value in
  EEPROM; after every re-flash that is mode 0, see `EESAVE = no`).
- Receiver: TSOP OUT idles HIGH; carrier bursts appear as LOW pulses — they are
  invisible on a multimeter. TX test = Telegraph mode + phone camera over D7;
  RX test = Detector mode (any ~38 kHz remote) or a second console in
  Telegraph mode.
- Quick troubleshooting (symptom → cause → fix, from the satka.net bring-up
  guide):

  | Symptom | Likely cause | Fix |
  |---|---|---|
  | Nothing lights at power-up | battery stuck just short of the + contact | the holder is tight — the spring may not press the battery onto the contact; **push each battery with a finger in the direction the spring pushes** (toward the + contact) |
  | Smoke / batteries getting hot | short on the board | disconnect immediately, find the short, fix the joint |
  | One LED dead / strange behaviour | reversed LED, cold joint or lifted pad | long leg = anode (+), reflow the joint; lifted pad → repair in §4 |
  | Reversed electrolytic (C2/C3) | polarity flipped | the vent cross pops — replace it, − stripe to `GND` |
  | Mode/Action presses not registered | flux pool trapped inside the switch body | wash out in isopropanol (soak + press repeatedly) |
  | Bridged MCU / 3-leg legs | solder blob | wick it away sideways with a clean tip or desoldering braid |
  | Partner never reacts (TX dead) | Q1 mis-orientation or cold joint on D7/R7 | phone-camera check on D7 in Telegraph mode (white flicker = carrier); BC337 flat face vs silkscreen |
  | Detector ignores a TV remote (RX dead) | TSOP lens not toward the front, or cold joint on R9/C2/RCV1 | check lens orientation, reflow the receiver supply chain |
  (A reversed battery pack is covered by the polarity bullet below — no
  protection on the board, the kit is likely dead.)
- Battery polarity: there is **no reverse-polarity protection** — a reversed
  battery pack is very likely the end of the board ("a new kit can be
  ordered", says the documentation with a wink).
- Design-tool status: ERC/DRC clean at rev 1.2 (KiCad 10.0.8). If a modified
  PCB misbehaves, re-run `kicad-cli pcb drc --output LottuLED-drc.rpt
  KiCad/LottuLED.kicad_pcb`.

## 6. Online resources (optional; the file above works offline)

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

*File version: 2026-12-19 (r4), hardware rev 1.2, matching repository state
(README/AI-CONTEXT commit level as of 19 Dec 2026). Maintained in the
repository root as `AI-CONTEXT.md`.*

## 7. FAQ (questions builders actually ask)

**Is it OK to flash the board with a 5 V programmer while S1 stays on battery power?**

Procedure rule: **always switch S1 to OFF before flashing** (supply from the
programmer via `PRG_VCC` / J1.2, batteries isolated). Datasheet facts
(tinyAVR 1-series DS40001912C) behind this rule:

- Forgetting the switch does **not** destroy anything: the RESET/UPDI pin
  (PA0) has an absolute maximum of **−0.5 … 13 V relative to GND,
  independent of VDD** (Table 34-1, `VRST`); the I/O injection-current limits
  explicitly exclude the RESET pin ("except RESET pin", Table 34-1).
- Behaviour outside that procedure is simply **not specified**: the datasheet
  publishes no input-level thresholds for UPDI-mode signaling on a mismatched
  supply (only RESET/IO thresholds of 0.7×VDD / 0.3×VDD and the 11.5…12.5 V
  high-voltage-reset window). So the OFF switch is the documented procedure,
  not a safety formality.
