# Smart Bin: Solar-Powered Edge-AI Smart Waste Segregation System with Remote Monitoring

Thesis project (BS Computer Engineering, DEBESMSCAT). A solar-powered bin
identifies each item with an on-device camera model (Edge Impulse FOMO) plus an
inductive sensor, sorts it into plastic / paper / metal / unknown, and reports
everything over LTE to a web app. There, admins monitor the bins and students
see the points they earned (5 plastic or metal items = 1 point = ₱1).

```
 ESP32-S3-CAM (vision node)                     ESP32 DevKit (main controller)
 camera + FOMO, IR, inductive,   <-- UART -->   RC522, 2 servos, 4x HC-SR04, LCD,
 microSD log, A7670E LTE modem                  solenoid lock, INA226 x2, buzzer
          |
          | HTTPS (device key)
          v
 Next.js on Vercel (web/)  <---->  Supabase (Postgres, Auth, Realtime)
```

| folder | what |
|---|---|
| `firmware/shared` | protocol, fusion, fill and points logic (pure C++, host-tested) |
| `firmware/vision-node` | ESP32-S3-CAM firmware (PlatformIO) |
| `firmware/main-controller` | ESP32 DevKit firmware (PlatformIO) |
| `web` | Next.js app: admin and student pages + device API |
| `supabase` | database migrations, seed (dev only), SQL tests |
| `tools/device-sim` | pretends to be a bin against the web API |
| `tools/uart-sim` | pretends to be one board on a USB-serial adapter |
| `ml` | Edge Impulse model notes and retraining steps |
| `docs` | `PROTOCOL.md` (UART + HTTP spec), `WIRING.md` + `wiring/` (wiring diagram), `DECISIONS.md`, `BENCH_TESTS.md`, `TEST_RESULTS.md` |

---

## 1. Install the tools (once)

1. **VS Code** + the **PlatformIO IDE** extension (or `py -m pip install platformio`).
2. **Node.js 22 LTS** (https://nodejs.org).
3. **Python 3.12** (for `tools/uart-sim`), and **Git**.
4. For the firmware host tests on Windows: a GCC (`winget install BrechtSanders.WinLibs.POSIX.UCRT`).

> Run `pio` from **PowerShell**, not Git Bash. The ESP32 toolchain installer
> refuses MSYS shells ("MSys/Mingw is not supported").

## 2. Firmware: build, test and flash

```powershell
cd firmware\main-controller
pio test -e native                 # host unit tests (protocol, fusion, controller, outbox)
pio run -e esp32dev -t upload      # build and flash the main controller
pio device monitor                 # 115200 baud
```

```powershell
cd firmware\vision-node
pio test -e native                 # host tests (SD sync index, cloud JSON, modem AT parser)
pio run -e s3cam -t upload         # real Edge Impulse model (lib/Image_Recognition_inferencing)
pio run -e s3cam_stub -t upload    # same firmware with a fake classifier (no model needed)
```

First boot of the vision node: open the serial monitor (115200) and type:

```
set url https://<your-app>.vercel.app
set id BIN-001
set key <device key>
set apn internet
show
reboot
```

These are stored in the S3's NVS, never in the source code. `show` prints them
with the key masked.

Wiring diagram and pin tables: `docs/WIRING.md`. Bench sketches for every module: see `docs/BENCH_TESTS.md`.

## 3. Web app: local development

The web app needs a Supabase database. Pick one:

**A. Supabase CLI (needs Docker Desktop)**

```powershell
npx supabase start            # prints the local URL and keys
npx supabase db reset         # applies supabase/migrations + supabase/seed.sql
```

**B. A free Supabase cloud project used as "dev"**: create it (section 4, steps
B1–B3), then run `supabase/seed.sql` in its SQL Editor as well. The seed's
passwords and device key are **for development only**; never run it on the
production project.

Then:

```powershell
cd web
copy .env.example .env.local   # fill in the URL and keys from Supabase -> Project Settings -> API
npm install
npm run dev                    # http://localhost:3000
```

Seed logins (dev only): admin `admin@smartbin.local`, students `2021-00101` …
`2021-00105`, password `SmartBin-dev-2026`.

Try it without hardware:

```powershell
cd tools\device-sim
npm run sim -- --url http://localhost:3000 --events 100 --dupes --offline-burst 20
npm run sim -- --url http://localhost:3000 --check     # bad key -> 401, bad JSON -> 400
npm run sim -- --url http://localhost:3000 --live 2000 # one item every 2 s: watch /admin update live
```

### Tests

```powershell
cd web
npm run lint; npm run typecheck
npm test            # API + SQL tests on an in-memory Postgres (PGlite), no Docker needed
npm run build
npx playwright install chromium; npm run test:e2e   # smoke test
```

`tools/uart-sim`: `py -m unittest -v`. `tools/device-sim`: `npm test`.
CI (`.github/workflows/ci.yml`) runs all of these on every push.

---

## 4. Deploy (production), click by click

### A. GitHub

1. github.com → **New repository** → name `smart-bin` → Private → **Create**.
2. In this folder:
   ```powershell
   git remote add origin https://github.com/<you>/smart-bin.git
   git push -u origin main
   ```

### B. Supabase (database + login)

1. supabase.com → **New project** → name `smart-bin`, a strong database password
   (save it in your password manager), region **Southeast Asia (Singapore)** → **Create**.
2. Apply the migrations, either way:
   - **CLI:** `npx supabase login`, then `npx supabase link --project-ref <ref>` (the
     ref is in the project URL), then `npx supabase db push`.
   - **No CLI:** **SQL Editor** → **New query** → paste each file of
     `supabase/migrations/` **in filename order** → **Run** each. Use a new query per
     file and per later SQL snippet: if one statement in a query fails, nothing from
     that query is saved.
3. **Authentication → Sign In / Providers → Email**: keep Email enabled, turn
   **Allow new users to sign up** OFF (admins create the student accounts).
4. **Authentication → Users → Add user → Create new user**: your admin e-mail and
   a strong password, tick **Auto Confirm User**.
5. **SQL Editor**, make that user an admin:
   ```sql
   insert into public.profiles (id, role, full_name)
   select id, 'admin', 'Your Name' from auth.users where email = 'you@example.com';
   ```
6. **Project Settings → API Keys**: note the **Project URL**, the **publishable**
   (or legacy `anon`) key and the **secret** (or legacy `service_role`) key.
   The secret key bypasses all security: it goes only into Vercel, never into
   the browser, the firmware or Git.
7. **Database → Publications → supabase_realtime**: check that `disposal_events`,
   `device_status`, `alerts`, `lock_events`, `card_taps` and `points_ledger` are
   listed (the migration adds them).

### C. Vercel (web app)

1. vercel.com → **Add New… → Project** → import the `smart-bin` GitHub repo.
2. **Root Directory**: click **Edit** → choose `web` → Continue. Framework: Next.js (auto).
3. **Environment Variables** (all environments):

   | name | value |
   |---|---|
   | `NEXT_PUBLIC_SUPABASE_URL` | Project URL from B6 |
   | `NEXT_PUBLIC_SUPABASE_ANON_KEY` | publishable / anon key from B6 |
   | `SUPABASE_SERVICE_ROLE_KEY` | secret / service_role key from B6 |
   | `DEVICE_KEY_PEPPER` | a new random string of 32+ characters (e.g. from a password generator). Save it in your password manager: changing it invalidates every device key |

4. **Deploy**. Your URL is `https://smart-bin.vercel.app` (or similar; Vercel
   shows it). Open it and sign in with the admin account from B4.
5. Back in Supabase: **Authentication → URL Configuration → Site URL** = your
   Vercel URL → **Save**.

### D. Register the bin

1. On your PC (same pepper as in Vercel):
   ```powershell
   cd web
   $env:DEVICE_KEY_PEPPER = "<the pepper from C3>"
   node scripts/new-device.mjs BIN-001 "Smart Bin 1" "Main building lobby"
   ```
   It prints a device key (shown once) and an SQL `insert`. Run the SQL in
   Supabase **SQL Editor**.
2. Check the API with the simulator before touching hardware:
   ```powershell
   cd ..\tools\device-sim
   npm run sim -- --url https://<your-app>.vercel.app --key <device key> --check
   npm run sim -- --url https://<your-app>.vercel.app --key <device key> --events 20
   ```
   The 20 items appear on the admin dashboard. (They are test data: delete them
   in Supabase **Table Editor → disposal_events** before the real evaluation, or
   use a second device id like `SIM-001` for simulator runs.)
3. Flash the vision node and enter `set url`, `set id`, `set key`, `reboot`
   (section 2). Within a minute the dashboard shows the bin **online**.
4. Admin **Settings**: enter the servo angles and empty depths from the bench
   tests and the admin SMS number(s), then **Save**. The bin picks them up at its
   next status upload (≤ 5 min).
5. Admin **Students**: add the students, then **Enroll mode on** and tap each
   new card on the bin to link it.

Later key change: admin **Settings → Rotate device key**, then `set key` on the bin.

---

## 5. Where to change things

- **Pins:** only `firmware/*/include/pins.h`.
- **Compile-time defaults:** only `firmware/*/include/config.h`. Most of them
  can be changed at runtime from the admin **Settings** page.
- **Points rule:** `app_settings.items_per_point` / `peso_per_point` in the
  database (default 5 items = 1 point = ₱1).
- **Decisions and defaults** taken while building, and why: `docs/DECISIONS.md`.
