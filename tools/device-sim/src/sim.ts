// Device simulator: plays the vision node against the web API.
//
//   npm run sim -- --url http://localhost:3000 --events 50 --offline-burst 20
//   npm run sim -- --url https://smart-bin.vercel.app --key <device key> --events 100 --dupes
//   npm run sim -- --check            (bad key -> 401, bad JSON -> 400, etc.)
//   npm run sim -- --live 2000        (one event every 2 s, for the "shows live" check)
//
// Defaults match supabase/seed.sql (BIN-001 + its local-only dev key).
import { existsSync, readFileSync, writeFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { parseArgs } from "node:util";
import { fileURLToPath } from "node:url";

import { batches, countsForPoints, makeEvent, rng, shuffled, type SimEvent } from "./gen.ts";

const { values: args } = parseArgs({
  options: {
    url: { type: "string", default: process.env.SIM_URL ?? "http://localhost:3000" },
    device: { type: "string", default: process.env.SIM_DEVICE ?? "BIN-001" },
    key: { type: "string", default: process.env.SIM_KEY ?? "dev-key-BIN-001-local-only" },
    events: { type: "string", default: "20" },
    "offline-burst": { type: "string", default: "0" },
    dupes: { type: "boolean", default: false },
    live: { type: "string" },
    check: { type: "boolean", default: false },
    seed: { type: "string", default: String(Date.now() % 100000) },
    cards: { type: "string", default: "04A1B2C3,04A1B2C4,04A1B2C5,04A1B2C6,04A1B2C7,-" },
  },
});

const STATE = join(dirname(fileURLToPath(import.meta.url)), "..", ".sim-state.json");
const base = args.url!.replace(/\/+$/, "");
const r = rng(Number(args.seed));
const cards = args.cards!.split(",");

type State = Record<string, { evt: number; lock: number; tap: number }>;
function loadState(): State {
  return existsSync(STATE) ? (JSON.parse(readFileSync(STATE, "utf8")) as State) : {};
}
const state = loadState();
const mine = (state[args.device!] ??= { evt: 0, lock: 0, tap: 0 });
const save = () => writeFileSync(STATE, JSON.stringify(state, null, 2));

async function post(path: string, body: unknown, key = args.key!): Promise<{ status: number; json: any; ms: number }> {
  const t0 = performance.now();
  const res = await fetch(base + path, {
    method: "POST",
    headers: { "content-type": "application/json", "x-device-key": key },
    body: typeof body === "string" ? body : JSON.stringify(body),
  });
  const text = await res.text();
  let json: any = null;
  try {
    json = JSON.parse(text);
  } catch {
    json = text;
  }
  return { status: res.status, json, ms: Math.round(performance.now() - t0) };
}

async function get(path: string, key = args.key!) {
  const res = await fetch(`${base}${path}?device_id=${encodeURIComponent(args.device!)}`, {
    headers: { "x-device-key": key },
  });
  return { status: res.status, json: await res.json().catch(() => null) };
}

function newEvents(n: number): SimEvent[] {
  const now = Math.floor(Date.now() / 1000);
  const out: SimEvent[] = [];
  for (let i = 0; i < n; i++) {
    const seq = ++mine.evt;
    out.push(makeEvent(seq, now - (n - i) * 30, cards[Math.floor(r() * cards.length)], r));
  }
  return out;
}

async function sendBatch(b: SimEvent[]): Promise<number> {
  const res = await post("/api/ingest/events", { device_id: args.device, events: b });
  if (res.status !== 200) throw new Error(`events -> HTTP ${res.status} ${JSON.stringify(res.json)}`);
  console.log(`  batch ${b[0].seq}..${b[b.length - 1].seq} (${b.length}) -> acked_seq ${res.json.acked_seq} in ${res.ms} ms`);
  return res.json.acked_seq;
}

async function status(backlog = 0) {
  const fill = [0, 0, 0, 0].map(() => Math.floor(r() * 90));
  const res = await post("/api/ingest/status", {
    device_id: args.device, fill, batt_v: 12.2 + Math.round(r() * 120) / 100, load_ma: 300 + Math.floor(r() * 200),
    solar_ma: Math.floor(r() * 1500), rssi: -60 - Math.floor(r() * 40), fw: "sim-1.0.0", model: "sim", backlog,
  });
  console.log(`status -> ${res.status} ${JSON.stringify(res.json)} (${res.ms} ms)`);
  return res;
}

async function check() {
  let failures = 0;
  const expect = (name: string, ok: boolean, got: unknown) => {
    console.log(`${ok ? "PASS" : "FAIL"}  ${name}${ok ? "" : `  (got ${JSON.stringify(got)})`}`);
    if (!ok) failures++;
  };
  const ev = newEvents(1);
  let res = await post("/api/ingest/events", { device_id: args.device, events: ev }, "wrong-key");
  expect("bad key -> 401", res.status === 401, res.status);
  res = await post("/api/ingest/events", "{not json", args.key);
  expect("bad JSON -> 400", res.status === 400, res.status);
  res = await post("/api/ingest/events", { device_id: args.device, events: [] });
  expect("empty batch -> 400", res.status === 400, res.status);
  res = await post("/api/ingest/events", { device_id: args.device, events: newEvents(21) });
  expect("21 events -> 400 (max 20)", res.status === 400, res.status);
  mine.evt -= 21; // those were never stored
  res = await post("/api/ingest/events", { device_id: args.device, events: ev });
  expect("valid batch -> 200 + acked_seq", res.status === 200 && res.json.acked_seq >= ev[0].seq, res.json);
  res = await post("/api/ingest/events", { device_id: args.device, events: ev });
  expect("duplicate batch -> same acked_seq", res.status === 200 && res.json.acked_seq >= ev[0].seq, res.json);
  const st = await status();
  expect("status -> versions + time", st.status === 200 && typeof st.json.time === "number", st.json);
  const cfg = await get("/api/device/config");
  expect("config -> 200 with version", cfg.status === 200 && typeof cfg.json.version === "number", cfg.json);
  const crd = await get("/api/device/cards");
  expect("cards -> 200 with version", crd.status === 200 && Array.isArray(crd.json.cards), crd.json);
  const bad = await get("/api/device/cards", "nope");
  expect("cards with bad key -> 401", bad.status === 401, bad.status);
  save();
  console.log(failures === 0 ? "\nall checks passed" : `\n${failures} check(s) FAILED`);
  process.exitCode = failures === 0 ? 0 : 1;
}

async function run() {
  if (args.check) return check();

  if (args.live) {
    const every = Number(args.live);
    console.log(`live mode: one event every ${every} ms (Ctrl+C to stop)`);
    for (;;) {
      await sendBatch(newEvents(1));
      save();
      await new Promise((res) => setTimeout(res, every));
    }
  }

  const n = Number(args.events);
  const burst = Number(args["offline-burst"]);
  await status();

  // 1) normal traffic: one event per upload, like a busy bin with good signal
  const online = newEvents(n);
  console.log(`sending ${n} events one at a time${args.dupes ? " (every 3rd re-sent)" : ""}`);
  for (const [i, e] of online.entries()) {
    await sendBatch([e]);
    if (args.dupes && i % 3 === 0) await sendBatch([e]); // reply lost -> device retries
  }

  // 2) offline burst: backlog piles up, then syncs in batches of 20, out of order
  if (burst > 0) {
    const backlog = newEvents(burst);
    await post("/api/ingest/alert", { device_id: args.device, type: "FAULT", detail: "sim offline test" });
    const order = shuffled(batches(backlog, 20), r);
    console.log(`offline burst: ${burst} events in ${order.length} batches, shuffled order`);
    let acked = 0;
    for (const b of order) acked = Math.max(acked, await sendBatch(b));
    if (args.dupes) for (const b of batches(backlog, 20)) await sendBatch(b);
    await post("/api/ingest/alert", { device_id: args.device, type: "CLEAR", detail: "FAULT sim" });
    console.log(`backlog acked through ${acked} (expected ${mine.evt})`);
    online.push(...backlog);
  }

  // 3) a lock unlock + an unknown tap + a fill alert
  mine.lock++;
  await post("/api/ingest/lock", {
    device_id: args.device,
    events: [{ seq: mine.lock, ts: Math.floor(Date.now() / 1000), uid: "A0000001", action: "UNLOCK" }],
  });
  mine.tap++;
  await post("/api/ingest/tap", { device_id: args.device, seq: mine.tap, ts: Math.floor(Date.now() / 1000), uid: "CAFE" + String(mine.tap).padStart(4, "0") });
  await post("/api/ingest/alert", { device_id: args.device, type: "BIN_FULL", detail: "plastic 88%" });
  await status();
  save();

  const counted = online.filter((e) => e.uid !== "-" && countsForPoints(e)).length;
  console.log(`\nsent ${online.length} unique events (${counted} counted plastic/metal with a card).`);
  console.log("Check: disposal_events rows for this run == unique events; points == floor(per-student counted / 5).");
}

run().catch((e) => {
  console.error(e);
  process.exitCode = 1;
});
