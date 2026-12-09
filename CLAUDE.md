# CLAUDE.md: Smart Bin thesis project

Solar-powered edge-AI waste segregation bin with remote monitoring. Two ESP32
boards + a Next.js/Supabase web app. Read `README.md` for setup and
`docs/PROTOCOL.md` for every wire format (it is the source of truth).

## Architecture

- **Vision node** (`firmware/vision-node`, ESP32-S3-CAM N16R8): camera + Edge
  Impulse FOMO (96×96 grayscale; labels metal/paper/plastic/unknown), IR item
  sensor, inductive sensor, microSD log, A7670E LTE modem (AT commands, HTTPS,
  SMS). FreeRTOS tasks: `link` (UART to main) and `vision` on core 1, `cloud` on
  core 0. It owns the internet connection: EVT/LOCK/TAP records are appended to
  the SD **before** they are ACKed to the main board, then uploaded in batches
  (`sync::plan`) and trimmed by the server's `acked_seq`.
- **Main controller** (`firmware/main-controller`, ESP32 DevKit): state machine
  (`lib/core/controller.cpp`: BOOT → IDLE → SESSION → AWAIT_DET → SORTING →
  RESULT, plus ADMIN_UNLOCK / BIN_FULL / LOW_POWER / FAULT), RC522 cards, 2 servos,
  4 ultrasonic fill sensors, 20×4 LCD, PCF8574 LEDs, solenoid lock (5 s hard
  cap), INA226 power monitors, buzzer. Unsent frames persist in a LittleFS outbox.
- **UART protocol** (`firmware/shared/protocol`): `$TYPE,seq,fields*XX\n`, XOR
  checksum, `$ACK,0,seq,TYPE`. Flow per item: ITEM (S3) → CAP (main) → DET (S3)
  → fusion on main (`firmware/shared/fusion`) → EVT (main → S3 → cloud).
- **Web** (`web/`, Next.js 16 App Router, `proxy.ts` not middleware): device API
  under `app/api/ingest/*` and `app/api/device/*` (header `X-Device-Key`, HMAC
  with `DEVICE_KEY_PEPPER`, zod schemas in `lib/schemas.ts`, data access behind
  `lib/device-store.ts`); admin pages `app/admin/*`; student pages `app/me/*`.
- **Database** (`supabase/migrations`): points are awarded only by the server
  (`award_points`: ⌊counted ÷ items_per_point⌋ minus existing EARNED rows, under a
  per-user advisory lock). Device writes go through `ingest_*` SECURITY DEFINER
  RPCs (service role only). RLS everywhere; students see only their own rows.

## Commands

Firmware: run `pio` from **PowerShell** (Git Bash breaks the ESP32 toolchain installer).

| what | command |
|---|---|
| host tests | `cd firmware/<project>; pio test -e native` (Windows needs WinLibs GCC on PATH) |
| build main | `pio run -e esp32dev` |
| build vision | `pio run -e s3cam` (real model) / `pio run -e s3cam_stub` (CI) |
| bench sketch | `pio run -e bench_<module> -t upload -t monitor` |
| web checks | `cd web; npm run lint; npm run typecheck; npm test; npm run build` |
| e2e smoke | `cd web; npm run test:e2e` |
| SQL tests only | `cd web; npm run test:sql` (runs `supabase/tests/*.sql` on PGlite) |
| simulators | `tools/device-sim`: `npm test`, `npm run sim -- <flags>` (flags in `src/sim.ts` header); `tools/uart-sim`: `py -m unittest` |

Golden frames are shared by `firmware/main-controller/test/test_protocol` and
`tools/uart-sim/test_sbproto.py`: change both together.

## Rules

- Pins **only** in `include/pins.h`; tunables **only** in `include/config.h`
  defaults + the cloud config (`default_device_config()` in SQL, admin Settings
  form, `parseConfig` in the vision node, CFG keys in `PROTOCOL.md`). No magic
  numbers in logic.
- Hardware-independent logic lives in `firmware/shared` or a `lib/` module with
  host tests; drivers stay thin.
- **Never commit secrets.** Device keys live in the S3's NVS (`set key` over USB);
  Supabase keys and `DEVICE_KEY_PEPPER` live in Vercel / `.env.local`. The seed's
  dev key and passwords are local-only.
- When an API may have changed (pioarduino / Arduino-ESP32 3.x, esp32-camera,
  Edge Impulse, SIMCom A76XX AT, Next.js, `@supabase/ssr`), check current docs.
- When a test fails, fix the code, not the test, unless the test is wrong (say so).
- Record every default or choice not in the brief in `docs/DECISIONS.md`.
- Anything needing real hardware gets a bench sketch + checklist in `docs/BENCH_TESTS.md`.
- Thesis tables live in `docs/TEST_RESULTS.md`; the admin Reports page and
  `/admin/reports/export` CSVs must stay in sync with them.
