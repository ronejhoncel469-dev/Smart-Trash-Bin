import { deviceGet, json } from "@/lib/device-api";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

// GET ?device_id= -> flat config (defaults + admin overrides + version)
export const GET = deviceGet(async (store, id) => {
  const cfg = await store.config(id);
  return cfg ? json(cfg) : json({ error: "unknown device" }, 404);
});
