// Device API route handlers against the real SQL (PGlite). Phase-4 acceptance:
// 100 events with duplicates -> exactly 100 rows and correct points; bad key ->
// 401; bad JSON -> 400.
import type { PGlite } from "@electric-sql/pglite";
import { afterAll, beforeAll, describe, expect, it } from "vitest";

import { GET as cardsGET } from "../app/api/device/cards/route";
import { GET as configGET } from "../app/api/device/config/route";
import { POST as alertPOST } from "../app/api/ingest/alert/route";
import { POST as eventsPOST } from "../app/api/ingest/events/route";
import { POST as lockPOST } from "../app/api/ingest/lock/route";
import { POST as statusPOST } from "../app/api/ingest/status/route";
import { POST as tapPOST } from "../app/api/ingest/tap/route";
import { setDeviceStore } from "../lib/device-store";
import { freshDb, pgliteDeviceStore } from "./pglite";

const KEY = "dev-key-BIN-001-local-only"; // seed.sql, with DEVICE_KEY_PEPPER=dev-pepper-local-only
const BASE = "http://localhost/api";
const CARDS = ["04A1B2C3", "04A1B2C4", "04A1B2C5", "-"];
const CLASSES = ["plastic", "metal", "paper", "unknown", "plastic"] as const;
const COMP: Record<string, number> = { plastic: 1, paper: 2, metal: 3, unknown: 4 };

let db: PGlite;

function post(path: string, body: unknown, key: string | null = KEY) {
  const headers: Record<string, string> = { "content-type": "application/json" };
  if (key) headers["x-device-key"] = key;
  return new Request(`${BASE}${path}`, {
    method: "POST",
    headers,
    body: typeof body === "string" ? body : JSON.stringify(body),
  });
}

function get(path: string, key: string | null = KEY, id = "BIN-001") {
  return new Request(`${BASE}${path}?device_id=${id}`, { headers: key ? { "x-device-key": key } : {} });
}

function event(seq: number) {
  const cls = CLASSES[seq % CLASSES.length];
  return {
    seq,
    ts: 1765000000 + seq,
    uid: CARDS[seq % CARDS.length],
    fomo_class: cls,
    conf: 0.9,
    objects: 1,
    inductive: cls === "metal",
    final_class: cls,
    compartment: COMP[cls],
  };
}

async function q<T>(sql: string): Promise<T[]> {
  return (await db.query<T>(sql)).rows;
}

beforeAll(async () => {
  db = await freshDb();
  setDeviceStore(pgliteDeviceStore(db));
});
afterAll(() => setDeviceStore(null));

describe("device auth + validation", () => {
  it("bad key -> 401, missing key -> 401", async () => {
    expect((await eventsPOST(post("/ingest/events", { device_id: "BIN-001", events: [event(1)] }, "nope"))).status).toBe(401);
    expect((await eventsPOST(post("/ingest/events", { device_id: "BIN-001", events: [event(1)] }, null))).status).toBe(401);
    expect((await configGET(get("/device/config", "nope"))).status).toBe(401);
  });

  it("key of another device -> 401", async () => {
    expect((await eventsPOST(post("/ingest/events", { device_id: "BIN-002", events: [event(1)] }))).status).toBe(401);
  });

  it("bad JSON -> 400, schema errors -> 400", async () => {
    expect((await eventsPOST(post("/ingest/events", "{nope"))).status).toBe(400);
    expect((await eventsPOST(post("/ingest/events", { device_id: "BIN-001", events: [] }))).status).toBe(400);
    const tooMany = Array.from({ length: 21 }, (_, i) => event(i + 1));
    expect((await eventsPOST(post("/ingest/events", { device_id: "BIN-001", events: tooMany }))).status).toBe(400);
    const bad = { ...event(1), final_class: "glass" };
    const r = await eventsPOST(post("/ingest/events", { device_id: "BIN-001", events: [bad] }));
    expect(r.status).toBe(400);
    expect((await r.json()).issues[0]).toContain("final_class");
    expect((await configGET(get("/device/config", KEY, "bad id!"))).status).toBe(400);
  });

  it("nothing was stored by rejected requests", async () => {
    expect((await q<{ n: number }>("select count(*)::int as n from disposal_events"))[0].n).toBe(0);
  });
});

describe("events: 100 with duplicates and out-of-order batches", () => {
  it("stores exactly 100 rows and awards the right points", async () => {
    const all = Array.from({ length: 100 }, (_, i) => event(i + 1));
    const batches: (typeof all)[] = [];
    for (let i = 0; i < 100; i += 20) batches.push(all.slice(i, i + 20));
    // send batches out of order, then everything again (lost replies -> retries)
    const order = [2, 0, 4, 1, 3, 0, 1, 2, 3, 4];
    const acks: number[] = [];
    for (const i of order) {
      const r = await eventsPOST(post("/ingest/events", { device_id: "BIN-001", events: batches[i] }));
      expect(r.status).toBe(200);
      acks.push((await r.json()).acked_seq);
    }
    // batch 3 (seq 41..60) first: 41..60 contiguous -> 60; batch 1 (1..20) -> 20 (21 missing yet)
    expect(acks[0]).toBe(60);
    expect(acks[1]).toBe(20);
    expect(acks.at(-1)).toBe(100);
    // single re-sent events in the middle
    for (const s of [5, 50, 99]) {
      const r = await eventsPOST(post("/ingest/events", { device_id: "BIN-001", events: [event(s)] }));
      expect((await r.json()).acked_seq).toBe(100);
    }

    expect((await q<{ n: number }>("select count(*)::int as n from disposal_events"))[0].n).toBe(100);

    // expected points per card from the generator
    const counted = new Map<string, number>();
    for (const e of all) {
      if (e.uid !== "-" && (e.final_class === "plastic" || e.final_class === "metal")) {
        counted.set(e.uid, (counted.get(e.uid) ?? 0) + 1);
      }
    }
    const rows = await q<{ uid: string; balance: number }>(
      `select c.uid, b.balance from student_balances b join rfid_cards c on c.user_id = b.user_id
       where c.uid in ('04A1B2C3','04A1B2C4','04A1B2C5')`,
    );
    for (const r of rows) expect(r.balance).toBe(Math.floor((counted.get(r.uid) ?? 0) / 5));
    expect(rows.reduce((a, r) => a + r.balance, 0)).toBeGreaterThan(0);
  });
});

describe("other routes", () => {
  it("status -> versions + server time, last_seen updated", async () => {
    const r = await statusPOST(
      post("/ingest/status", {
        device_id: "BIN-001", fill: [10, 20, 30, 90], batt_v: 12.6, load_ma: 320, solar_ma: 1100,
        rssi: -75, fw: "vision-1.0.0", model: "ei-1179211-v11", backlog: 3,
      }),
    );
    expect(r.status).toBe(200);
    const body = await r.json();
    expect(body).toMatchObject({ config_version: expect.any(Number), cards_version: expect.any(Number) });
    expect(Math.abs(body.time - Date.now() / 1000)).toBeLessThan(120);
    const [d] = await q<{ online: boolean; fill_unknown: number }>("select online, fill_unknown from device_overview");
    expect(d).toEqual({ online: true, fill_unknown: 90 });
  });

  it("alert + CLEAR", async () => {
    expect((await alertPOST(post("/ingest/alert", { device_id: "BIN-001", type: "BIN_FULL", detail: "unknown 90%" }))).status).toBe(200);
    expect((await q<{ n: number }>("select count(*)::int as n from alerts where resolved_at is null"))[0].n).toBe(1);
    await alertPOST(post("/ingest/alert", { device_id: "BIN-001", type: "CLEAR", detail: "BIN_FULL unknown" }));
    expect((await q<{ n: number }>("select count(*)::int as n from alerts where resolved_at is null"))[0].n).toBe(0);
  });

  it("lock + tap", async () => {
    const r = await lockPOST(post("/ingest/lock", {
      device_id: "BIN-001", events: [{ seq: 1, ts: 1765000000, uid: "A0000001", action: "UNLOCK" }],
    }));
    expect(await r.json()).toEqual({ acked_seq: 1 });
    const t = await tapPOST(post("/ingest/tap", { device_id: "BIN-001", seq: 1, ts: 1765000001, uid: "cafe0001" }));
    expect(await t.json()).toEqual({ ok: true, acked_seq: 1 });
    expect((await q<{ status: string }>("select status from rfid_cards where uid = 'CAFE0001'"))[0].status).toBe("unassigned");
  });

  it("config: defaults + version, the shape the firmware parses", async () => {
    const cfg = await (await configGET(get("/device/config"))).json();
    expect(cfg.version).toBeGreaterThan(0);
    expect(cfg.servo_angles).toEqual([0, 60, 120, 180]);
    expect(cfg.apn).toBe("internet");
    expect(cfg.min_conf).toBe(0.7);
  });

  it("cards: active only, names <= 16 chars, admin role", async () => {
    const res = await (await cardsGET(get("/device/cards"))).json();
    expect(res.version).toBeGreaterThan(0);
    expect(res.cards).toHaveLength(6);
    expect(res.cards.every((c: { name: string }) => c.name.length <= 16)).toBe(true);
    expect(res.cards.find((c: { uid: string }) => c.uid === "A0000001").role).toBe("admin");
  });
});

describe("server misconfiguration", () => {
  it("missing pepper -> logged 500 JSON, not a crash", async () => {
    const saved = process.env.DEVICE_KEY_PEPPER;
    delete process.env.DEVICE_KEY_PEPPER;
    try {
      const r = await configGET(get("/device/config"));
      expect(r.status).toBe(500);
      expect(await r.json()).toEqual({ error: "server" });
    } finally {
      process.env.DEVICE_KEY_PEPPER = saved;
    }
  });
});
