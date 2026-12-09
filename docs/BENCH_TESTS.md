# Bench tests (hardware checklists)

Everything in this repo compiles and passes host tests, but nothing has run on
the real boards yet. Each module below has a bench sketch (its own PlatformIO
env) and a short checklist. Run them **in this order**, tick the boxes, and send
back anything that fails (copy the serial monitor output).

How to run a bench sketch (PowerShell, from the project folder):

```powershell
cd firmware\main-controller        # or firmware\vision-node
pio run -e bench_servos -t upload -t monitor
```

Serial monitor: 115200 baud. Type commands, then Enter. `Ctrl+C` quits.
Use PowerShell (not Git Bash) for every `pio` command: the ESP32 toolchain
installer refuses to run under MSYS/Git Bash.

> Safety: the solenoid and the servos take 12 V / 5 V from the power board.
> Keep fingers out of the tray while the servo sketch runs.

---

## A. Main controller (ESP32 DevKit, `firmware/main-controller`)

### A1. I2C scan: `bench_i2c_scan`
- [ ] Prints `0x20` (PCF8574 LED panel)
- [ ] Prints `0x27` (LCD backpack). If it shows `0x3F` instead, change `I2C_ADDR_LCD` in `include/pins.h`
- [ ] Prints `0x40` (INA226 load) and `0x41` (INA226 solar)
- [ ] Nothing else, and no bus errors

### A2. LCD: `bench_lcd`
- [ ] All 4 rows show text, no garbage characters
- [ ] Backlight blinks
- [ ] Contrast pot adjusted so text is readable from 1 m

### A3. PCF8574 LED panel: `bench_pcf8574`
- [ ] Red "full" LEDs light one by one: plastic, paper, metal, unknown (bits 0-3)
- [ ] RGB shows red, then green, then blue (bits 4-6, active-low)
- [ ] No LED is dimly on when it should be off

### A4. RC522 RFID: `bench_rc522`
- [ ] Prints a firmware version (`0x91` or `0x92`); `0x00`/`0xFF` means wiring or 3.3 V problem
- [ ] Every card tap prints a UID (8 hex digits for MIFARE Classic)
- [ ] Read range at least 2 cm through the bin's front panel
- [ ] Write the UIDs of your test cards down: add them on the admin **Students** page (or `supabase/seed.sql` for local tests)

### A5. Ultrasonic sensors: `bench_ultrasonic`
- [ ] Each of the 4 sensors (plastic, paper, metal, unknown) gives a stable distance (±1 cm) to a flat target
- [ ] Empty compartment: note the distance per compartment, then enter it as **empty depth** on the admin **Settings** page
- [ ] Fill test: fill to 25 / 50 / 75 / 100 % of the height, note measured fill % → `TEST_RESULTS.md` table T3
- [ ] Sensor unplugged: the raw samples show the timeout value and fill % stays sane (not a random number)

### A6. Servos: `bench_servos`
- [ ] Main servo rotates to each compartment angle; tray lines up with each opening
- [ ] Flap tilts and returns to level
- [ ] Fine-tune with `m <deg>` (main) and `f <deg>` (flap); write the final angles into admin **Settings → Servos**
- [ ] No buzzing or jitter at rest; supply voltage stays above 4.8 V during moves (brown-out check)
- [ ] One full cycle per compartment takes less than 3 s

### A7. Solenoid lock: `bench_solenoid`
- [ ] `o` opens the lock for 5 s, then it closes by itself
- [ ] `o 9000` still closes after **5 s** (hard cap in the driver)
- [ ] MOSFET / solenoid not hot after 10 openings in a row
- [ ] Lock stays closed during boot and reset (GPIO2 stays LOW)

### A8. Buzzer: `bench_buzzer`
- [ ] TAP, OK, ERROR, ALERT and UNLOCK patterns are distinguishable
- [ ] The board still boots normally with the buzzer connected (GPIO12 is a strapping pin and must stay LOW at reset)

### A9. INA226 power monitors: `bench_ina226`
- [ ] Bus voltage matches a multimeter on the battery (±0.05 V)
- [ ] Load current matches a clamp/series meter (±5 %)
- [ ] Solar current is about 0 at night and positive in sunlight
- [ ] Note the readings in `TEST_RESULTS.md` table T9 (power)

---

## B. Vision node (ESP32-S3-CAM, `firmware/vision-node`)

### B1. Pins: `bench_pins` (open question 1: are these pins broken out?)
- [ ] Chamber LED (GPIO14) blinks
- [ ] Status RGB (GPIO48) cycles colours
- [ ] IR sensor (GPIO1): hand in the chamber → level changes (active LOW)
- [ ] Inductive sensor (GPIO2): can near the sensor → LOW
- [ ] UART1 loopback: jumper GPIO41↔GPIO42 → `UART1 rx:` lines spelling `loop-test`
- [ ] UART2 (GPIO21 TX, GPIO47 RX) to the A7670E: the periodic `AT` is answered with `OK`
- [ ] If any pin is missing on your board: choose a free pin, change only `include/pins.h`, re-run (the compile-time checks reject camera/flash/PSRAM pins)

### B2. Camera: `bench_camera`
- [ ] Prints frame size 320×240 and capture time (expect < 200 ms)
- [ ] Mean brightness with the chamber LED on is roughly 90-170 (not dark, not blown out)
- [ ] `s` saves a JPEG to the SD card. Open it: the whole tray is visible and in focus
- [ ] Repeat with a dark item and a shiny can (glare check)

### B3. SD card: `bench_sd`
- [ ] Card mounts in 1-bit SD_MMC mode
- [ ] 100 JSONL appends succeed and read back identical
- [ ] Average append time printed (expect < 20 ms)
- [ ] Remove the card → the sketch reports a mount error and does not crash

### B4. Modem (A7670E): `bench_modem`
Needs the SIM (Smart/TNT, APN `internet`) and the antenna.
- [ ] `at AT` → OK; `at AT+CPIN?` → READY
- [ ] `net` attaches and prints signal (CSQ ≥ 10 is usable)
- [ ] `time` prints the network time
- [ ] `sms +639XXXXXXXXX test` arrives on the phone; note the delay → table T8
- [ ] `get https://<your-app>.vercel.app/api/device/config?device_id=BIN-001` → 401 (no key); this proves HTTPS works
- [ ] `post https://<your-app>.vercel.app/api/ingest/status` → 401 or 400, not a TLS error

### B5. Model on the device: `bench_ei_original` (optional)
Your original Edge Impulse camera sketch, kept as a reference.
- [ ] Builds with the real library in `lib/Image_Recognition_inferencing`
- [ ] Classification of a plastic bottle, paper, a can and "other" items looks the same as in Edge Impulse live classification

---

## C. Each board alone, using `tools/uart-sim`

You need a 3.3 V USB-serial adapter. **Do not use a 5 V adapter.**

```powershell
cd tools\uart-sim
py -m pip install -r requirements.txt
py uart_sim.py --port COM5 --role vision    # pretend to be the S3: tests the main board
py uart_sim.py --port COM5 --role main      # pretend to be the main board: tests the S3
```

### C1. Main board with simulated vision node (`--role vision`)
Adapter TX → main GPIO16, adapter RX → main GPIO17, GND ↔ GND. Flash `esp32dev`.
- [ ] Main sends `HELLO` and `PING`; the sim answers `PONG`
- [ ] `cards` → LCD shows a demo student's name on a tap of that card
- [ ] Tap a student card, `item`, then the main sends `CAP`; `det plastic 0.9` → tray sorts to plastic; `EVT` arrives with the card UID; the sim ACKs it
- [ ] `det metal 0.4 1 1` (low confidence + inductive) → sorted as metal (fusion)
- [ ] `det plastic 0.9 2` (two objects) → refused, LCD "One item at a time"
- [ ] `nodet` then `item` → after 3 s the item goes to **unknown**
- [ ] `mute` → after 3 missed pings the LCD shows the camera fault; `unmute` recovers
- [ ] `cfg unlock_ms=3000` → admin card unlock lasts 3 s
- [ ] Unplug the adapter, sort 5 items, plug back → the 5 EVTs are re-sent from the outbox (same seq numbers), no gaps

### C2. Vision node with simulated main board (`--role main`)
Adapter TX → S3 GPIO41, adapter RX → S3 GPIO42, GND ↔ GND. Flash `s3cam` (or `s3cam_stub`).
Before: set the cloud values over USB on the S3:
```
set url https://<your-app>.vercel.app
set id BIN-001
set key <device key from the admin Settings page>
reboot
```
- [ ] S3 answers `PING` with `PONG`
- [ ] Put an item in the chamber → S3 sends `ITEM`; the sim answers `CAP`; S3 sends `DET` with a class
- [ ] `evt plastic 04A1B2C3` → S3 ACKs; the event shows on the admin dashboard within a few seconds
- [ ] `burst 50` with the antenna removed → all 50 ACKed (stored on SD); reconnect → all 50 appear in the web app, no duplicates (Reports → Sync completeness shows 0 missing)
- [ ] `alert BIN_FULL plastic 88%` → alert on the web, SMS to the admin number(s)
- [ ] `alert CLEAR BIN_FULL plastic` → alert resolved by "bin"
- [ ] `tap DEADBEEF` with enroll mode on (admin **Students** page) → the card shows up for linking

---

## D. Full cycle (both boards + cloud)

Connect main GPIO17 → S3 GPIO41 and main GPIO16 ← S3 GPIO42, common GND.
- [ ] Boot: LCD shows "SMART WASTE BIN / Tap card (optional)", status RGB green, admin dashboard shows the bin **online**
- [ ] Student card → LCD name + points; drop one plastic bottle → sorted, LCD progress +1
- [ ] After 5 counted items the student's balance on `/me` goes up by 1 point (₱1)
- [ ] Admin card on the lock → unlocks 5 s; Lock log shows UNLOCK; a student card shows DENIED
- [ ] Fill a compartment above 85 % → red LED, LCD message, alert + SMS; empty it → alert clears
- [ ] Pull the antenna for 1 hour while sorting; reconnect → backlog syncs, Reports shows 0 missing
- [ ] Battery below the low-battery voltage (bench supply) → LOW_BATT alert
- [ ] Measure the cycle time (item in → item dropped) for 20 items → table T2
