# LottuLED

A building kit of two IR-linked consoles. Each console is built around an
ATtiny414 (megaAVR 1-series) and talks to the other one with 38 kHz infrared —
press the button and the signal appears on every console within reach that is
set to the same mode.

Full documentation in Czech (building, soldering, bring-up): **[satka.net/lottuLED](https://satka.net/lottuLED)**

For AI assistants: [**AI-CONTEXT.md**](AI-CONTEXT.md) is a self-contained project briefing — paste it into any chat.

## Modes

| Mode | Behaviour |
|---|---|
| 🎲 Dice | Synchronized random number roll on all units in range (same mode) |
| 📡 Telegraph | Transmit a message (e.g. Morse) via the button; receivers light all LEDs; one transmitter at a time |
| 💡 Light | Remote light toggling on other units in range (same mode) |
| 🔎 Detector | LEDs blink when IR traffic is received (universal remotes, phone proximity sensors, robot vacuum docks…) |
| ⏱️ Timer | 30 s synchronized countdown on all units in range (same mode) |
| 🎯 Game | Single-player: hit the random target with the moving sight; sight speeds up on every hit |

## Repository layout

| Path | Content |
|---|---|
| `KiCad/` | Schematic, PCB, project and design-rule files, custom SOIC-14 footprint (`My.pretty/`) |
| `Firmware/attiny414-lottuLED/` | PlatformIO firmware project (one firmware for both consoles) |

Manufacturing outputs (Gerbers, drill files, PDF plots) are **not** tracked in
this repository — regenerate them from the KiCad sources.

## Firmware

Toolchain: [PlatformIO](https://platformio.org/) with `megaTinyCore` (Arduino framework).

```sh
pio run                 # build
pio run -t upload       # flash via Adafruit UPDI Friend (serialupdi, /dev/ttyUSB0 @ 115200)
pio device monitor      # 115200
```

Notes (all configured in `platformio.ini`):

- internal 20 MHz oscillator + prescaler /2 = **10 MHz** (max frequency at 2.7 V VCC)
- `EESAVE` fuse off → a re-flash also wipes EEPROM, so the board always boots
  back to mode 0 after flashing
- brown-out detection at 2.6 V
- IR protocol is TX/RX-side-shared: the receiver decodes symbol timing from the
  transmitter's nominal lengths, so protocol changes on TX propagate
  automatically (see `Firmware/attiny414-lottuLED/src/ir_protocol.h`)
- selected mode is persisted in EEPROM across power cycles

## Hardware

Open `KiCad/LottuLED.kicad_pro` in KiCad — or browse it interactively via the
KiCanvas viewer section below.

### 3D render

![LottuLED board — 3D render of the top side](assets/3d-top.png)

Generate manufacturing outputs locally from the sources, e.g.:

```sh
cd KiCad
kicad-cli pcb export gerbers --layers F.Cu,B.Cu,F.Mask,B.Mask,F.Silkscreen,B.Silkscreen,Edge.Cuts LottuLED.kicad_pcb -o FabricationData/
kicad-cli pcb export drill LottuLED.kicad_pcb -o FabricationData/
```

(or use *Plot* in the KiCad PCB editor). The output directory
`KiCad/FabricationData/` is git-ignored.

Regenerate the `assets/` render when the board changes:

```sh
kicad-cli pcb render --output assets/3d-top.png --quality high --floor \
  --perspective --rotate '-45,0,90' --background opaque KiCad/LottuLED.kicad_pcb
```

## Schematic viewer

The schematic (and PCB) can be viewed interactively (pan/zoom, net hover)
with [KiCanvas](https://kicanvas.org), rendering directly from this
repository — no export needed:

- Schematic: <https://kicanvas.org/?github=https%3A%2F%2Fgithub.com%2Fpetrsatka%2FLottuLED%2Fblob%2Fmain%2FKiCad%2FLottuLED.kicad_sch>
- PCB: <https://kicanvas.org/?github=https%3A%2F%2Fgithub.com%2Fpetrsatka%2FLottuLED%2Fblob%2Fmain%2FKiCad%2FLottuLED.kicad_pcb>
