import { devicePost, json } from "@/lib/device-api";
import { statusBody } from "@/lib/schemas";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

// {device_id, fill:[4], batt_v, load_ma, solar_ma, rssi, fw, model, backlog}
//   -> {config_version, cards_version, time}
export const POST = devicePost(statusBody, async (store, id, body) => {
  const { device_id: _ignored, ...status } = body;
  return json(await store.ingestStatus(id, status));
});
