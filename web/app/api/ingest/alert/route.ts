import { devicePost, json } from "@/lib/device-api";
import { alertBody } from "@/lib/schemas";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

// {device_id, type, detail} -> {ok}. type CLEAR resolves the matching open alert.
export const POST = devicePost(alertBody, async (store, id, body) => {
  await store.ingestAlert(id, { type: body.type, detail: body.detail });
  return json({ ok: true });
});
