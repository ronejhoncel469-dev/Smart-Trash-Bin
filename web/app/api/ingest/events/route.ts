import { devicePost, json } from "@/lib/device-api";
import { eventsBody } from "@/lib/schemas";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

// {device_id, events:[...<=20]} -> {acked_seq}
export const POST = devicePost(eventsBody, async (store, id, body) =>
  json({ acked_seq: await store.ingestEvents(id, body.events) }),
);
