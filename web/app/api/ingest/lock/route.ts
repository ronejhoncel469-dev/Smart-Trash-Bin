import { devicePost, json } from "@/lib/device-api";
import { lockBody } from "@/lib/schemas";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

// {device_id, events:[{seq, ts, uid, action}]} -> {acked_seq}
export const POST = devicePost(lockBody, async (store, id, body) =>
  json({ acked_seq: await store.ingestLock(id, body.events) }),
);
