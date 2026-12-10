# Wiring

![Wiring diagram](wiring/wiring-diagram.png)

- **Diagram:** [`wiring/wiring-diagram.svg`](wiring/wiring-diagram.svg) (scalable, for screens and print) and
  [`wiring/wiring-diagram.png`](wiring/wiring-diagram.png) (for Word / the thesis).
- **Source:** `tools/wiring/gen-wiring.mjs` draws the SVG from `firmware/*/include/pins.h` and `config.h`.
  Never edit the SVG by hand: change `pins.h`, run `node tools/wiring/gen-wiring.mjs`, commit both.
  CI fails if the committed SVG no longer matches the pin maps.

**What is exact and what is typical.** Every GPIO, PCF8574 bit, I2C address, baud rate and the
0.01 Ω shunt value comes from the firmware. The power parts and driver parts (battery, charge
controller, buck converters, MOSFETs, transistor, resistor values, sensor models) are **typical
choices**, because the build brief kept power and wiring design separate. They are drawn in dashed
boxes. Check them against your own power design before buying or soldering (see
[Assumptions to confirm](#assumptions-to-confirm)).

## Safety rules

1. Wire with everything unplugged: battery, solar panel and USB.
2. **One common ground.** Battery −, charge controller, both buck converters, both ESP32 boards, the
   modem and every module share GND. The UART link does not work without it.
3. **No 5 V on any ESP32 GPIO.** HC-SR04 echoes go through dividers, the LCD goes through the BSS138
   shifter, the inductive sensor goes through the PC817.
4. **RC522 at 3.3 V only.** 5 V destroys it.
5. Servos get their own 5-6 V buck. Never power them from an ESP32 5 V or 3V3 pin.
6. Vision-node pins marked `CHECK ON BOARD` in `pins.h` (shown with `*`): flash the `bench_pins`
   sketch first and confirm each pin is broken out on your S3-CAM board
   (`docs/BENCH_TESTS.md`, B1). If one is missing, pick a free pin, change `pins.h`, regenerate.

## Main controller (ESP32 DevKit V1, 38-pin)

| GPIO | Connects to | Notes |
|---|---|---|
| 5 | RC522 SDA (CS) | SPI chip select; strapping pin with pull-up, fine for CS |
| 18 | RC522 SCK | VSPI |
| 23 | RC522 MOSI | VSPI |
| 19 | RC522 MISO | VSPI |
| — | RC522 RST → +3V3_MAIN, IRQ not connected | `RC522_RST_PIN = -1` |
| 21 | I2C SDA: PCF8574, INA226 ×2, BSS138 LV1 → LCD SDA | 4.7 kΩ pull-up to 3.3 V (usually on the modules) |
| 22 | I2C SCL: same devices | |
| 4 | HC-SR04 #1 TRIG (plastic) | direct |
| 13 | HC-SR04 #2 TRIG (paper) | direct |
| 14 | HC-SR04 #3 TRIG (metal) | direct |
| 27 | HC-SR04 #4 TRIG (unknown) | direct |
| 34 | HC-SR04 #1 ECHO | input-only pin; **1 kΩ series + 2 kΩ to GND** (5 V → 3.33 V) |
| 35 | HC-SR04 #2 ECHO | same divider |
| 36 (SVP) | HC-SR04 #3 ECHO | same divider |
| 39 (SVN) | HC-SR04 #4 ECHO | same divider |
| 32 | MG996R #1 signal (tray, rotate) | 50 Hz PWM, direct |
| 33 | MG996R #2 signal (flap, tilt) | 50 Hz PWM, direct |
| 2 | Solenoid MOSFET gate | 220 Ω series, 10 kΩ gate → GND; HIGH = open, firmware cap 5 s; shares the onboard LED |
| 12 | Buzzer NPN base | 1 kΩ series, **10 kΩ GPIO12 → GND** (strapping pin: must be LOW at reset) |
| 17 (TX) | S3-CAM GPIO41 (RX) | UART1, 115200 8N1 |
| 16 (RX) | S3-CAM GPIO42 (TX) | UART1 |
| VIN | +5V_LOGIC | |
| 3V3 | +3V3_MAIN out | RC522, INA226 ×2, PCF8574 + LEDs, BSS138 LV |
| GND | common GND | |
| 15, 25, 26 | spare | |

### PCF8574 LED panel (address 0x20, A0-A2 → GND)

All LEDs are **active-LOW**: anode to +3V3_MAIN through the resistor, cathode to the PCF8574 pin,
which sinks the current.

| Bit | LED | Typical resistor |
|---|---|---|
| P0 | red "FULL" plastic | 220 Ω |
| P1 | red "FULL" paper | 220 Ω |
| P2 | red "FULL" metal | 220 Ω |
| P3 | red "FULL" unknown | 220 Ω |
| P4 | RGB red (common anode) | 220 Ω |
| P5 | RGB green | 47 Ω |
| P6 | RGB blue | 47 Ω |
| P7 | spare | |

A PCF8574**A** chip answers at 0x38 instead of 0x20; change `I2C_ADDR_PCF8574` if you have one.
Green and blue need about 3 V, so they are dim from 3.3 V: adjust the resistors to your LEDs.

### I2C devices

| Device | Address | Address pins | Supply |
|---|---|---|---|
| PCF8574 LED expander | 0x20 | A0, A1, A2 → GND | +3V3_MAIN |
| INA226 #1 load | 0x40 | A0 → GND, A1 → GND | +3V3_MAIN |
| INA226 #2 solar | 0x41 | A0 → VS (+3V3), A1 → GND | +3V3_MAIN |
| LCD 20×4 backpack | 0x27 (0x3F on some) | on the backpack | +5V_LOGIC, behind the BSS138 shifter |

The `bench_i2c_scan` sketch must list exactly 0x20, 0x27, 0x40 and 0x41 (`docs/BENCH_TESTS.md`, A1).

## Vision node (ESP32-S3-CAM N16R8)

| GPIO | Connects to | Notes |
|---|---|---|
| 41* (RX) | main GPIO17 (TX) | UART1, 115200 8N1 |
| 42* (TX) | main GPIO16 (RX) | UART1 |
| 1* | IR item sensor OUT | `INPUT_PULLUP`, falling edge = item. Sensor powered from +3V3_S3; a 5 V sensor needs a 1 kΩ / 2 kΩ divider on OUT |
| 2* | PC817 pin 4 (collector) | `INPUT_PULLUP`, LOW = metal. PC817 pin 3 (emitter) → GND |
| 14* | Chamber LED MOSFET gate | 220 Ω series, 10 kΩ gate → GND, HIGH = on |
| 21* (TX) | A7670E RXD | UART2, 115200 8N1, 3.3 V logic |
| 47* (RX) | A7670E TXD | UART2 |
| 5V | +5V_LOGIC | |
| 3V3 | +3V3_S3 out | IR sensor |
| GND | common GND | |

On the board, no wiring needed: camera (ESP32S3_EYE pin set: XCLK 15, SIOD 4, SIOC 5, PCLK 13,
VSYNC 6, HREF 7, Y2-Y9 = 11, 9, 8, 10, 12, 18, 17, 16), microSD in SD_MMC 1-bit mode (CMD 38,
CLK 39, D0 40), status RGB LED (GPIO48). Never use 0, 3, 19, 20, 35-37 or 43-46 (strapping, USB,
octal PSRAM, console).

### Inductive sensor through the PC817 (NPN sensor)

```
+12V ── 1.2 kΩ ── PC817 pin 1 (anode)
                  PC817 pin 2 (cathode) ── sensor BLK (NPN output)
sensor BRN ── +12V        sensor BLU ── GND
PC817 pin 4 (collector) ── S3 GPIO2 (internal pull-up)
PC817 pin 3 (emitter) ── GND
```

Metal near the sensor pulls BLK low, the PC817 LED lights, its transistor pulls GPIO2 LOW. With
1.2 kΩ at 12 V the LED current is about 9 mA. This wiring is for an **NPN** sensor. A PNP sensor
needs the PC817 LED between BLK and GND instead.

## Power

| Net | Source | Feeds |
|---|---|---|
| +12V | battery, through the fuse and INA226 #1 shunt | solenoid coil, chamber LED, inductive sensor (BRN), PC817 LED resistor, both bucks |
| +5V_SERVO | buck A, 12 → 5-6 V, ≥ 5 A | MG996R #1 and #2 (1000 µF at the servo plugs) |
| +5V_LOGIC | buck B, 12 → 5 V, ≥ 3 A | ESP32 VIN, S3-CAM 5V, A7670E VIN, HC-SR04 ×4, LCD, BSS138 HV, buzzer |
| +3V3_MAIN | main ESP32 3V3 pin | RC522, INA226 ×2, PCF8574 + LEDs, BSS138 LV |
| +3V3_S3 | S3-CAM 3V3 pin | IR sensor |
| GND | battery − (star point) | everything |

**INA226 orientation (0.01 Ω shunts, `kShuntOhms`).**
- **#1 load (0x40):** in series in the battery + line, between the fuse and the +12 V load bus.
  IN+ goes to the battery side, IN− to the load side. **VBUS connects to IN+**: the firmware reads
  the battery voltage from it. The firmware's full scale is 8 A (`kInaMaxCurrentA`).
- **#2 solar (0x41):** in series in the panel + line, IN+ toward the panel, IN− toward the charge
  controller. The firmware only reads its current: about 0 at night, positive in sunlight. Panel Voc
  must stay below 36 V (the INA226 limit). A 12 V panel is about 22 V.
- Both shunts sit on the + side, so the charge controller must be **common-negative**: its PV−,
  BAT− and LOAD− are joined inside. Many cheap PWM controllers switch the negative side instead;
  with one of those, move INA226 #2 to the battery side and check the readings.

**Battery thresholds.** Low battery 12.3 V and critical 11.6 V (firmware defaults, editable in the
admin Settings) suit a 12 V battery. Set them to match your chemistry.

**Modem supply.** The A7670E draws 2 A peaks when it transmits. Use short, thick wires from buck B
and a 1000 µF capacitor at the module. Brown-outs there show up as random modem resets.

## Assumptions to confirm

These parts and values are not fixed by the code. They are drawn because a wiring diagram needs
them; replace any that differ from your design.

| Item | Drawn as | Check |
|---|---|---|
| Battery | 12 V | chemistry, capacity, fuse size |
| Solar panel | 12 V nominal | Voc < 36 V |
| Charge controller | 12 V PWM/MPPT, common-negative | which rail it switches |
| Buck A (servos) | 12 → 5-6 V, ≥ 5 A | two MG996R stall at about 2.5 A each |
| Buck B (logic) | 12 → 5 V, ≥ 3 A | modem peaks plus both boards |
| Solenoid driver | logic-level N-MOSFET (IRLZ44N), 220 Ω, 10 kΩ, 1N5819 flyback | coil current |
| Chamber LED | 12 V white module, logic-level N-MOSFET | module voltage and current |
| Buzzer | active 5 V buzzer, NPN S8050, 1 kΩ, 10 kΩ | the firmware expects an **active** buzzer |
| IR item sensor | 3.3 V module, active-LOW output | 5 V module → add a divider |
| Inductive sensor | NPN NO, 6-36 V (LJ12A3-4-Z/BX) | NPN vs PNP |
| A7670E board | 5 V input, 3.3 V UART, auto power-on, no PWRKEY | from `docs/DECISIONS.md` |
| LED resistors | 220 Ω red, 47 Ω green/blue | your LEDs' forward voltage |

## Bring-up order

Wire and test one block at a time with the bench sketches (`docs/BENCH_TESTS.md`):

1. Power only: battery → fuse → INA226 #1 → bucks. Measure +12 V, +5V_SERVO and +5V_LOGIC
   before connecting any board.
2. Main ESP32 + I2C devices → `bench_i2c_scan` (A1), then LCD (A2), PCF8574 (A3), INA226 (A9).
3. RC522 (A4), HC-SR04 ×4 with dividers (A5), servos (A6), solenoid (A7), buzzer (A8).
4. S3-CAM alone → `bench_pins` (B1), camera and SD (B2-B3), modem with SIM and antenna (B4).
5. UART link between the boards → full-cycle checks (D).
