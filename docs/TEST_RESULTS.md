# Test results (templates for thesis Chapter 4)

Fill these tables during the evaluation. Where a table says **export**, the web
app produces the numbers: admin **Reports** page, or the CSV buttons
(`/admin/reports/export?kind=events|daily|confusion|status|locks`).

Date range of the evaluation: ____ to ____  ·  Firmware: vision `____` / main `____`  ·  Model: `ei-____-v__`

---

## T1. Classification: vision only vs sensor fusion (confusion matrices)

How: before the session, open **Disposals → Test-session labelling mode**. Drop
each test item once, then set "Really was" for that row. "Vision only" is what
the camera alone would have decided with the current thresholds; "Fusion" is the
final decision with the inductive sensor. Export: `kind=confusion`.

Test set: ___ plastic, ___ paper, ___ metal, ___ other (unknown) items, each dropped ___ times.

**Vision only** (rows = truth, columns = predicted)

| truth \ predicted | plastic | paper | metal | unknown | recall |
|---|---|---|---|---|---|
| plastic | | | | | |
| paper | | | | | |
| metal | | | | | |
| unknown | | | | | |
| **precision** | | | | | **accuracy:** |

**Fusion (camera + inductive)**

| truth \ predicted | plastic | paper | metal | unknown | recall |
|---|---|---|---|---|---|
| plastic | | | | | |
| paper | | | | | |
| metal | | | | | |
| unknown | | | | | |
| **precision** | | | | | **accuracy:** |

Recall = diagonal ÷ row total. Precision = diagonal ÷ column total. Accuracy = diagonal sum ÷ all.

## T2. Sorting: success rate and cycle time

Cycle time = item detected (IR) → flap back to level. Use a stopwatch or the
serial log timestamps. A sort is successful if the item lands in the compartment
of the final class.

| # | final class | landed in correct compartment (Y/N) | cycle time (s) | notes |
|---|---|---|---|---|
| 1 | | | | |
| … | | | | |
| 20 | | | | |
| **total** | | success: __ / 20 = __ % | mean: __ s, max: __ s | |

## T3. Fill-level measurement error

Empty depth from the admin **Settings** page. True fill = (empty depth − measured
distance to the top of the material by ruler) ÷ empty depth.

| compartment | true fill | measured fill (web) | error (pts) |
|---|---|---|---|
| plastic | 25 % | | |
| plastic | 50 % | | |
| plastic | 75 % | | |
| plastic | 100 % | | |
| paper | 25 / 50 / 75 / 100 % | | |
| metal | 25 / 50 / 75 / 100 % | | |
| unknown | 25 / 50 / 75 / 100 % | | |
| **mean absolute error** | | | |

## T4. RFID access control (solenoid lock)

20 taps with admin cards, 20 taps with non-admin (student/unknown) cards.
Export: `kind=locks` (action UNLOCK / DENIED).

| card type | taps | lock opened | lock stayed closed | logged correctly | unlock time (s) |
|---|---|---|---|---|---|
| admin | 20 | | | | mean: |
| non-admin | 20 | (must be 0) | | | – |

## T5. Points accuracy

| student | counted items (web) | expected points = ⌊items ÷ 5⌋ | points shown on `/me` | LCD progress matches (Y/N) |
|---|---|---|---|---|
| | | | | |

## T6. Upload latency

Latency = server `received_at` − bin `device_ts` (needs the bin clock from network
time). The Reports page shows median / p95 / max. Export: `kind=events`, column
`upload_latency_s`.

| condition | items | median (s) | p95 (s) | max (s) |
|---|---|---|---|---|
| online, good signal | | | | |
| weak signal (CSQ < 10) | | | | |
| after 1 h offline (backlog) | | | | |

## T7. Offline sync completeness

Remove the antenna (or SIM) for the stated time while sorting, then reconnect.
Reports → **Sync completeness** shows stored vs missing seq numbers.

| offline period | events made offline | events stored after reconnect | duplicates | missing | time to fully sync |
|---|---|---|---|---|---|
| 10 min | | | 0 expected | 0 expected | |
| 1 h | | | | | |
| 24 h (or simulated with uart-sim `burst 500`) | | | | | |

## T8. SMS alert delay

Time from the event (bin full / low battery) to the SMS arriving on the admin phone.

| alert | trigger time | SMS received | delay (s) | web alert shown (Y/N) |
|---|---|---|---|---|
| BIN_FULL | | | | |
| LOW_BATT | | | | |
| FAULT | | | | |

## T9. Power

From the INA226 readings (Reports → **Power, last 24 h**; export `kind=status`).
Energy (Wh) = Σ V × I × Δt over the status samples (every 5 min).

| day | weather | solar energy in (Wh) | load energy out (Wh) | battery V at 6 AM | battery V at 6 PM | min battery V |
|---|---|---|---|---|---|---|
| 1 | | | | | | |
| 2 | | | | | | |
| 3 | | | | | | |

Average load current: idle ___ mA, during a sort ___ mA (peak ___ mA).

## T10. Usage summary

Export: `kind=daily` (items per class per day, Manila time).

| day | plastic | paper | metal | unknown | total |
|---|---|---|---|---|---|
| | | | | | |
