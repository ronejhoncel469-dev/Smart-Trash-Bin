# Decisions

Everything chosen here that the build brief did not specify, with the reason. Newest first within
each section.

## Answers to the open questions (brief §12)

| # | Question | Decision |
|---|---|---|
| 1 | Non-camera S3 pins broken out? | Assumed yes (1, 2, 14, 21, 47, 41, 42, 48). All marked `// CHECK ON BOARD`; verify with `pio run -e bench_pins -t upload`. |
| 2 | A7670E board | 3.3 V UART, auto power-on, **no PWRKEY** (`PIN_MODEM_PWRKEY = -1`). |
| 3 | SIM / APN | **Smart / TNT, APN `internet`** (owner's answer). Changeable from the cloud config (`apn`) or the USB console (`set apn …`). |
| 4 | Edge Impulse model | Already exported: project 1179211, deploy v11, **FOMO 96×96 grayscale**, labels `metal, paper, plastic, unknown`, threshold 0.5. Kept in `firmware/vision-node/lib/Image_Recognition_inferencing`. |
| 5 | Repo / Vercel name | `smart-bin`. Default base URL `https://smart-bin.vercel.app`; set the real one in NVS. |
| 6 | Admin SMS numbers | None by default; set them on the admin Settings page (`admin_sms`). |
| 7 | Daily points cap | Off. Not implemented yet. A cap would need a rule for items made on capped days, so it should be decided first. |
| 8 | Night sleep | No. |

## Firmware: both boards

- **DENIED lock events.** An admin card opens the lock (UNLOCK). A student or unknown card never
  energises the solenoid. Tapping a card starts a sorting session, so a single tap is not "an
  attempt to open the lock". The rule: a **second tap of the same non-admin card while its own
  session is active** (more than 2 s after the first, so a card left on the reader doesn't repeat)
  counts as an unlock request and is logged as `DENIED`. That gives the 20 admin / 20 non-admin tap
  test in TEST_RESULTS.md a clear procedure.
- **ACK carries the acked type** (`$ACK,0,<seq>,<TYPE>`). Seqs are per type (EVT/LOCK/TAP each have
  their own counter), so a bare seq could clear the wrong frame.
- **`CLEAR` alert type** (`BIN_FULL plastic`, `LOW_BATT`, `FAULT camera`) lets the server resolve
  alerts and re-arms the one-SMS-per-alert gate.
- **CARD frames carry `points` and `progress`** (optional fields 5, 6), so the LCD can show "3/5"
  offline. They are the server values at download time plus the items counted locally in the
  session. The server stays the authority. Points changes do **not** bump `cards_version` (that
  would re-download the whole list after every 5th item over 4G). The LCD value catches up at the
  next card-list download.
- **"Dim LCD" on low power** means the backlight turns off sooner (no PWM dimming on a PCF8574
  backpack).
- **Buzzer is an active buzzer**, driven on/off by patterns. No tone generation.
- **Battery voltage comes from the load INA226 (0x40)** bus voltage, measured at the battery side.
  The solar INA226 is 0x41.
- **Main-board strapping pins.** GPIO12 (buzzer) must be LOW at boot (flash voltage strap) and is
  driven LOW first thing. GPIO2 (solenoid) shares the onboard LED and is LOW at boot. GPIO5 (RC522
  CS) has a pull-up, which is fine for chip select.
- **Erasing NVS resets the EVT/LOCK/TAP seq counters.** The server and the S3 would then treat new
  events as duplicates of old seqs. Never erase NVS on a deployed main board. If it happens, also
  delete `/sync.idx` on the SD and contact the admin to clear that device's rows, or give the bin a
  new device id.

## Firmware: vision node

- **Image pipeline** = the owner's working Edge Impulse sketch: JPEG QVGA capture → RGB888 →
  `crop_and_interpolate_rgb888` to 96×96. The impulse's own DSP block converts to grayscale, so the
  camera is not switched to grayscale mode (the brief said grayscale; the result is the same input to
  the model, and the proven code path is kept).
- **The `unknown` label** in the model maps to the fusion table's `other` row (Unknown, no points).
- **Three tasks instead of two:** `vision` (core 1), `link` (core 1) and `cloud` (core 0). The UART
  must ACK within 500 ms, but inference takes hundreds of ms and an HTTPS call can take a minute. With
  a separate link task, PING/ACK never wait behind either. The microSD is shared through a mutex. The
  link task appends (before ACKing) and the cloud task plans uploads.
- **The DET result when the camera fails** is `none` plus the inductive reading, so metal is still
  sorted correctly and everything else becomes Unknown.
- **FOMO object count:** boxes above the threshold whose centres are within 16 px are merged into one
  object, because FOMO can split one large item across neighbouring 8 px cells.
- **HTTPS without certificate checks** (`AT+CSSLCFG="authmode",0,0`, SNI on, TLS 1.2). The modem
  would need the CA uploaded and renewed. The device key and HMAC protect the API. Revisit if the
  threat model changes.
- **Device key provisioning** happens over the USB console (`set key …`) and is stored in NVS, never
  compiled in. `config.h` only holds an empty default.
- **Collect-mode file names** are `/collect/<ts>_<millis>.jpg`, so names stay unique before network
  time is known.
- **The TAP upload** is one record per request (the brief's API shape). The reply also carries
  `acked_seq` for symmetry.

## Database / web

- **`devices.id` is text** (`BIN-001`). It matches the firmware config and appears in SMS texts.
- **The device API calls SQL functions** (`ingest_events`, `ingest_status`, …) through the service
  role. All the rules (dedupe, `acked_seq`, points) live in SQL, so the same code is tested by the SQL
  tests, the API tests and production.
- **Points** are computed by `award_points(user)`: `floor(counted / items_per_point)` EARNED rows,
  each pointing at the event that completed the point. A partial unique index on `ref_event_id` and
  a per-student advisory lock make it idempotent and safe under concurrent uploads. A relink calls the
  same function.
- **Items per point** live in `app_settings` (default 5, ₱1 per point), not in code.
- **Leaderboard** is a security-definer function that returns first name + initial and points
  earned (not the balance after redemptions). Ids and student numbers never leave the database.
- **The local test database is PGlite** (real Postgres in WASM), because Docker isn't available on the
  development PC. `web/tests/supabase-shim.sql` recreates the parts of Supabase the migrations use
  (roles, `auth.users`, `auth.uid()`). The same SQL test files run unchanged with `psql` against
  `supabase start`.
- **Device key rotation** is done by the admin Settings page through a server action using the
  service role. The new key is shown once and only its HMAC is stored. Admins cannot read or write
  `api_key_hash` directly (column grants).
- **Students log in** with their student number, mapped to `<student_no>@students.smartbin.local`.
  Signups are disabled. Admins create accounts.
- **Ground truth for the thesis confusion matrices** is an admin-set `disposal_events.test_label`
  (Disposals → labelling mode), not a separate table. The view `event_analysis` recomputes the
  "vision only" decision from the stored camera class/confidence with the bin's current thresholds,
  so vision-only and fusion are compared on exactly the same items. `sync_completeness` counts
  missing seq numbers per device.
- **Times shown and grouped in Asia/Manila** (UTC+8, no DST). The database stores UTC.
- **Live updates:** the dashboards subscribe to Supabase Realtime (`postgres_changes`) and either
  prepend the new row (disposal feed) or re-render the server page (`router.refresh`, debounced
  500 ms). RLS applies to Realtime, so a student only receives their own rows.
- **First device registration** uses `web/scripts/new-device.mjs` (prints the key once and the SQL
  insert). Later rotations use the admin Settings page.
- **CSV exports** (`/admin/reports/export?kind=…`) are admin-only route handlers that reuse the
  same pure helpers as the Reports page (`web/lib/reports.ts`, unit-tested).

## Build tooling

- **pioarduino platform** (Arduino-ESP32 core 3.x / IDF 5). `pio` must run from PowerShell or cmd on
  Windows: under Git Bash the ESP32 tool installer stops with "MSys/Mingw is not supported".
- **Vision node uses `lib_ldf_mode = chain`, not `chain+`.** `chain+` evaluates `#if` in the
  framework's `SD_MMC.h` without the SoC capability macros and drops its `FS.h` dependency. With plain
  `chain` both model libraries would be found, so each env ignores the one it does not use
  (`s3cam`: `ei_stub`; `s3cam_stub`: `Image_Recognition_inferencing`).
- **CI builds `s3cam_stub`**, so the build does not depend on the 24 MB model library. The real
  `s3cam` env is built locally.

## Security review (2026-12-10)

- **Card and points RPCs are closed to visitors who are not signed in.** Supabase grants EXECUTE on
  new functions to `anon`, and `assign_card` / `mark_card_lost` only checked for an admin when
  `auth.uid()` was set, so an anonymous API call skipped the check. Migration
  `20261210000005_security.sql` revokes `anon`/PUBLIC and makes both functions accept only admins,
  the service role, or a session without a JWT (`can_manage_cards()`); `supabase/tests/06_security.sql`
  covers it. The same migration clears the Supabase advisor warnings (fixed `search_path`, trigger
  functions not callable over the API, `(select auth.uid())` in policies, FK indexes).
- **Post-login redirect** goes through `safeNext` (same-site paths only; `//host`, `/\host`,
  absolute URLs and control characters fall back to `/`).
- **CSV exports** prefix text cells that start with `= + - @` (tab, CR) with `'`, so a value sent by a
  device cannot run as a spreadsheet formula. Numbers, negative numbers and `-` stay unchanged.
- **Security headers** on every page (`next.config.ts`): no framing, nosniff, HSTS, strict referrer,
  no camera/mic/location. No full script CSP: Next.js inline scripts would need nonces on every page.
- **Admin student form** edits and resets passwords for student profiles only.
- **Dependencies:** `npm audit` reports nothing. ESLint 10, TypeScript 7 and `@types/node` 26 are
  newer majors; they stay pinned (`^9`, `^5`, `^22`) until `eslint-config-next` supports them and
  Vercel's Node runtime moves past 22.
- **Not changed in code:** Supabase Auth's leaked-password check (HaveIBeenPwned) is a dashboard
  setting on paid plans; device-key brute force is infeasible (256-bit keys), so the device API has no
  rate limit of its own.

## Wiring diagram

- **Generated from the pin maps.** `tools/wiring/gen-wiring.mjs` reads both `pins.h` and `config.h`
  files and writes `docs/wiring/wiring-diagram.svg`. CI regenerates it and fails on any difference,
  so the drawing cannot drift from the firmware. The PNG beside it is rendered from the SVG for
  Word.
- **Power and driver parts are typical, not prescribed.** The build brief kept power and wiring
  design separate, so the battery, charge controller, bucks, MOSFETs, transistor, resistor values
  and sensor models are drawn in dashed boxes as reasonable defaults: logic-level N-MOSFETs with
  220 Ω / 10 kΩ gates, NPN buzzer driver with a 10 kΩ strap pull-down on GPIO12, 1 kΩ / 2 kΩ echo
  dividers, NPN inductive sensor through a PC817 with 1.2 kΩ at 12 V, separate servo and logic bucks.
  `docs/WIRING.md` lists each one to confirm.
- **Pins drawn by function, not header order.** 38-pin DevKit and S3-CAM boards differ in header
  layout between makers, so the drawing names GPIO numbers and leaves the physical position to the
  silkscreen.
