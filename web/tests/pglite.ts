// Boots an in-memory Postgres (PGlite, real Postgres compiled to WASM) with a
// Supabase-like shim, then applies supabase/migrations/*.sql and seed.sql.
// Lets the SQL tests and API tests run without Docker or a Supabase stack.
import { readdirSync, readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { fileURLToPath } from "node:url";

import { PGlite } from "@electric-sql/pglite";
import { pgcrypto } from "@electric-sql/pglite/contrib/pgcrypto";

import type { DeviceStore, StatusReply } from "../lib/device-store";

const HERE = dirname(fileURLToPath(import.meta.url));
export const ROOT = join(HERE, "..", "..");
export const SUPABASE_DIR = join(ROOT, "supabase");

export async function freshDb(): Promise<PGlite> {
  const db = new PGlite({ extensions: { pgcrypto } });
  await db.exec(readFileSync(join(HERE, "supabase-shim.sql"), "utf8"));
  const dir = join(SUPABASE_DIR, "migrations");
  for (const f of readdirSync(dir).filter((n) => n.endsWith(".sql")).sort()) {
    try {
      await db.exec(readFileSync(join(dir, f), "utf8"));
    } catch (e) {
      throw new Error(`migration ${f} failed: ${(e as Error).message}`);
    }
  }
  await db.exec(readFileSync(join(SUPABASE_DIR, "seed.sql"), "utf8"));
  return db;
}

async function one<T>(db: PGlite, sql: string, params: unknown[]): Promise<T> {
  const r = await db.query<{ v: T }>(sql, params);
  return r.rows[0]?.v as T;
}

/** The DeviceStore the API routes use, backed by PGlite (as the service role). */
export function pgliteDeviceStore(db: PGlite): DeviceStore {
  return {
    auth: (id, hash) => one<boolean>(db, "select public.device_auth($1, $2) as v", [id, hash]),
    ingestEvents: async (id, events) =>
      Number(await one(db, "select public.ingest_events($1, $2::jsonb) as v", [id, JSON.stringify(events)])),
    ingestLock: async (id, events) =>
      Number(await one(db, "select public.ingest_lock($1, $2::jsonb) as v", [id, JSON.stringify(events)])),
    ingestTap: async (id, t) => {
      await db.query("select public.ingest_tap($1, $2, $3, $4)", [id, t.seq, t.ts, t.uid]);
    },
    ingestStatus: (id, s) =>
      one<StatusReply>(db, "select public.ingest_status($1, $2::jsonb) as v", [id, JSON.stringify(s)]),
    ingestAlert: async (id, a) => {
      await db.query("select public.ingest_alert($1, $2, $3)", [id, a.type, a.detail]);
    },
    config: (id) => one(db, "select public.device_config($1) as v", [id]),
    cards: (id) => one(db, "select public.device_cards($1) as v", [id]),
  };
}
