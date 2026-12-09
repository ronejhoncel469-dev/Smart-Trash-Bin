import { devicePost, json } from "@/lib/device-api";
import { tapBody } from "@/lib/schemas";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

// {device_id, seq, ts, uid} -> {ok, acked_seq}
export const POST = devicePost(tapBody, async (store, id, body) => {
  await store.ingestTap(id, { seq: body.seq, ts: body.ts, uid: body.uid });
  return json({ ok: true, acked_seq: body.seq });
});
