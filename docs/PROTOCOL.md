# Protocols

Two links: the **UART** between the two ESP32 boards, and the **HTTP API** the
vision node calls over the A7670E. Code: `firmware/shared/protocol` (C++),
`tools/uart-sim/sbproto.py` (Python port), `web/app/api` (server).

## 1. UART: ESP32-S3-CAM ↔ main ESP32

115200 8N1, 3.3 V. S3 GPIO42 (TX) → main GPIO16 (RX); main GPIO17 (TX) → S3 GPIO41 (RX); common GND.

### Frame

```
$<TYPE>,<seq>[,<field>...]*<CS>\n
```

- `CS` = XOR of every byte between `$` and `*`, two uppercase hex digits.
- Max line 200 bytes including `\n`; max 12 fields.
- The characters `$ * , \r \n` never appear inside a field. The encoder turns them into spaces
  (for example a name "Cruz, Juan" is sent as "Cruz  Juan").
- `seq` is a decimal `uint32`.

Golden frames (asserted by both the C++ tests and `tools/uart-sim/test_sbproto.py`):

```
$DET,7,plastic,0.91,1,0,412*32
$ACK,0,42,EVT*14
$EVT,12,1765000000,04A1B2C3,none,0.00,0,1,metal,3*4E
```

### Messages

| Type | Dir | Fields | Notes |
|---|---|---|---|
| HELLO | S3→Main | fw, model_version | At S3 boot. Main resets its duplicate filter. |
| PING / PONG | Main→S3 / S3→Main | (none) | Every 5 s. PONG echoes the PING seq. 3 missed PONGs: camera faulty, items refused. |
| ITEM | S3→Main | (none) | IR saw an item (100 ms debounce, 1.5 s cooldown). |
| CAP | Main→S3 | (none) | Go ahead and classify. |
| DET | S3→Main | class, conf (2 dp), objects, inductive 0/1, infer_ms | class = best FOMO label or `none`. Must arrive ≤ 3 s after CAP, otherwise the main board treats the item as Unknown. |
| EVT | Main→S3 | ts, uid (`-`), fomo_class, conf, objects, inductive, final_class, compartment | compartment 1..4, **0 = not sorted** (rejected or full). |
| STAT | Main→S3 | fill_plastic, fill_paper, fill_metal, fill_unknown, batt_v (2 dp), load_ma, solar_ma | Fills in %. |
| ALERT | Main→S3 | type, detail | type `BIN_FULL` (detail `plastic 87%`), `LOW_BATT` (`12.10V`), `FAULT` (`camera not responding`), `CLEAR` (see below). |
| LOCK | Main→S3 | ts, uid, action | `UNLOCK` or `DENIED`. |
| TAP | Main→S3 | ts, uid | Unknown card tapped (enroll mode). |
| CFG | S3→Main | key=value … | Settings from the cloud. Several frames if needed. |
| CARDBEGIN | S3→Main | version, count | Starts a card-list download. |
| CARD | S3→Main | uid, user_ref, name, role, **points, progress** | One entry. `points`/`progress` are an extension (fields 5, 6): balance at download time, shown on the LCD offline. |
| CARDEND | S3→Main | version, count | Main swaps the list atomically only if `count` matches the staged entries. |
| TIME | S3→Main | unix_ts | Network time (AT+CCLK, or the server's time as a fallback). |
| ERR | Either | code | e.g. `SD_WRITE`. |
| ACK | Either | acked_seq, acked_type | seq field is always 0. `acked_type` is an extension so one ACK can never clear a frame of another type that has the same seq. |

### `CLEAR` alerts (extension)

When a condition ends the main board sends `ALERT,CLEAR,<what>`:
`BIN_FULL plastic`, `LOW_BATT`, `FAULT camera`. The S3 forwards it to `/api/ingest/alert`, which
resolves the matching open alert. It also re-arms the SMS gate, so the next `BIN_FULL plastic`
sends a new SMS.

### Reliability rules

- Every message except ACK, PING and PONG is ACKed. No ACK within 500 ms: resend once. Still no ACK:
  give up. On the main board that raises a `FAULT uart no ack` alert once per outage.
- A receiver ACKs a duplicate (same type and seq as the last one) again but does not act on it twice.
- **EVT, LOCK and TAP** have their own `seq` counters on the main board, stored in NVS **before** use,
  so a reboot never reuses a seq. The server deduplicates on `(device_id, seq)`.
- The main board puts every EVT/LOCK/TAP in a LittleFS outbox (`/outbox.txt`, up to 100 entries,
  oldest dropped first) **before** the first send. It removes an entry only on its ACK and retries
  every 10 s.
- The S3 ACKs EVT/LOCK/TAP **only after** the line is on the microSD (`/events.jsonl`). If the card
  fails it does not ACK. The record stays in the main board's outbox, and the S3 sends
  `ERR,SD_WRITE` and a `FAULT microSD write failed` alert.
- Bad checksums, truncated lines (a new `$` before `\n`) and over-long lines are dropped and counted
  (`FrameReader` stats).

## 2. HTTP API (vision node → Vercel)

All requests carry `X-Device-Key: <key>`. The server compares
`HMAC-SHA256(DEVICE_KEY_PEPPER, key)` with `devices.api_key_hash` and updates `last_seen`.
POST bodies are JSON with `device_id`. GET requests pass `?device_id=`. Replies are small JSON.

| Route | Body | Reply |
|---|---|---|
| `POST /api/ingest/events` | `{device_id, events:[{seq, ts, uid, fomo_class, conf, objects, inductive, final_class, compartment}]}` (1–20) | `{acked_seq}` |
| `POST /api/ingest/lock` | `{device_id, events:[{seq, ts, uid, action}]}` (1–20) | `{acked_seq}` |
| `POST /api/ingest/tap` | `{device_id, seq, ts, uid}` | `{ok, acked_seq}` |
| `POST /api/ingest/status` | `{device_id, fill:[p,pa,m,u], batt_v, load_ma, solar_ma, rssi, fw, model, backlog}` | `{config_version, cards_version, time}` |
| `POST /api/ingest/alert` | `{device_id, type, detail}` | `{ok}` |
| `GET /api/device/config?device_id=` | (none) | flat config (below) + `version` |
| `GET /api/device/cards?device_id=` | (none) | `{version, cards:[{uid, user_ref, name, role, points, progress}]}` (active cards only, names ≤ 16 chars) |

Errors: `400` bad JSON or schema (`{error, issues}`), `401` bad or missing key, `404` unknown device on
GET, `413` body over 16 KB, `500` server.

### `acked_seq` rule

`acked_seq` = the highest `s ≥ min(batch seq)` such that every seq in `[min, s]` is stored. The device
then sets `acked[kind] = max(acked[kind], acked_seq)` and the next batch starts after it. Effects:

- duplicates and re-sent batches are harmless (`UNIQUE(device_id, seq)`, `ON CONFLICT DO NOTHING`);
- out-of-order batches never move the ack past a hole on the server;
- a seq that never existed on the device (a hole in the SD log) does not stall sync, because the
  next batch starts after it.

Covered by `firmware/vision-node/test/test_sync` (500-event offline backlog with lost replies and a
reboot) and `supabase/tests/02_acked_seq.sql`.

### Timestamps

`ts` = unix seconds from the bin, `0` when the bin has no time yet. It is stored as `device_ts`
(null when 0); `received_at` is always set by the server.

### Config keys

`GET /api/device/config` returns `default_device_config()` merged with the admin's overrides
(`devices.config`) plus `version`. The S3 keeps some keys for itself and forwards the rest to the
main board as `CFG` frames.

| Key | Default | Used by | CFG key(s) on the UART |
|---|---|---|---|
| min_conf | 0.70 | main (fusion) | `min_conf` |
| metal_min_conf | 0.60 | main (fusion) | `metal_min_conf` |
| servo_angles | [0,60,120,180] | main | `servo_angle_1` … `servo_angle_4` |
| servo_home | 0 | main | `servo_home` |
| flap_level / flap_tilt | 90 / 70 | main | same |
| empty_depths | [40,40,40,40] cm | main (fill %) | `empty_depth_1` … `empty_depth_4` |
| full_pct / clear_pct | 85 / 20 | main | same |
| low_batt_v / crit_batt_v | 12.3 / 11.8 | main | same |
| session_s | 60 | main | same |
| unlock_ms | 5000 (capped at 5000) | main | same |
| backlight_s | 30 | main | same |
| items_per_point | 5 | main (LCD progress) | same |
| fomo_threshold | 0.5 | S3 | (not forwarded) |
| collect_mode | false | S3: save every capture as JPEG in `/collect` | (not forwarded) |
| apn | `internet` | S3 (used at the next modem start) | (not forwarded) |
| admin_sms | [] | S3: SMS numbers for BIN_FULL / LOW_BATT | (not forwarded) |

## 3. microSD files (vision node)

- `/events.jsonl` holds one JSON object per line, with `k` = `evt` | `lock` | `tap` plus the API fields.
  It is append-only. A torn last line is skipped as corrupt.
- `/sync.idx` contains `evt=`, `lock=`, `tap=` (last acked seq per kind), `app_evt=` … (last seq
  appended, the duplicate filter) and `off=` (byte offset before which everything is acked, so scans
  start there). It is written through `/sync.tmp` and a rename.
- `/collect/<ts>_<millis>.jpg` holds collect-mode captures.
