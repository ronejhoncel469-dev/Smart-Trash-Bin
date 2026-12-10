// Shared plumbing for the /api/ingest/* and /api/device/* route handlers:
// device-key check, JSON + zod validation, small replies (the modem is slow).
import { NextResponse } from "next/server";
import type { z } from "zod";

import { getPepper, hashDeviceKey } from "./device-key";
import { getDeviceStore, type DeviceStore } from "./device-store";
import { deviceId as deviceIdSchema } from "./schemas";

export const MAX_BODY_BYTES = 16 * 1024;

export function json(body: unknown, status = 200) {
  return NextResponse.json(body, { status, headers: { "Cache-Control": "no-store" } });
}

type Handler<T> = (store: DeviceStore, deviceId: string, body: T) => Promise<Response>;

async function authorise(req: Request, deviceId: string, store: DeviceStore): Promise<boolean> {
  const key = req.headers.get("x-device-key");
  if (!key || key.length > 128) return false;
  return store.auth(deviceId, hashDeviceKey(key, getPepper()));
}

/** Store + key check. Configuration or database failures are logged and become a 500 JSON reply. */
async function checkDevice(req: Request, deviceId: string): Promise<{ store: DeviceStore } | Response> {
  try {
    const store = await getDeviceStore();
    if (!(await authorise(req, deviceId, store))) return json({ error: "unauthorized" }, 401);
    return { store };
  } catch (e) {
    console.error("device api auth", e);
    return json({ error: "server" }, 500);
  }
}

/** POST handler: parse JSON, validate, check the device key, run `fn`. */
export function devicePost<S extends z.ZodType<{ device_id: string }>>(schema: S, fn: Handler<z.infer<S>>) {
  return async (req: Request): Promise<Response> => {
    if (Number(req.headers.get("content-length") ?? 0) > MAX_BODY_BYTES) return json({ error: "too large" }, 413);
    const text = await req.text();
    if (text.length > MAX_BODY_BYTES) return json({ error: "too large" }, 413);
    let raw: unknown;
    try {
      raw = JSON.parse(text);
    } catch {
      return json({ error: "bad json" }, 400);
    }
    const parsed = schema.safeParse(raw);
    if (!parsed.success) {
      return json({ error: "invalid", issues: parsed.error.issues.slice(0, 3).map((i) => i.path.join(".")) }, 400);
    }
    const auth = await checkDevice(req, parsed.data.device_id);
    if (auth instanceof Response) return auth;
    try {
      return await fn(auth.store, parsed.data.device_id, parsed.data);
    } catch (e) {
      console.error("device api", e);
      return json({ error: "server" }, 500);
    }
  };
}

/** GET handler: device id from ?device_id=, then the key check. */
export function deviceGet(fn: (store: DeviceStore, deviceId: string) => Promise<Response>) {
  return async (req: Request): Promise<Response> => {
    const id = new URL(req.url).searchParams.get("device_id") ?? "";
    if (!deviceIdSchema.safeParse(id).success) return json({ error: "device_id required" }, 400);
    const auth = await checkDevice(req, id);
    if (auth instanceof Response) return auth;
    try {
      return await fn(auth.store, id);
    } catch (e) {
      console.error("device api", e);
      return json({ error: "server" }, 500);
    }
  };
}
