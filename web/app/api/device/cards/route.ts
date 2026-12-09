import { deviceGet, json } from "@/lib/device-api";

export const runtime = "nodejs";
export const dynamic = "force-dynamic";

// GET ?device_id= -> {version, cards:[{uid, user_ref, name, role, points, progress}]}
export const GET = deviceGet(async (store, id) => {
  const cards = await store.cards(id);
  return cards ? json(cards) : json({ error: "unknown device" }, 404);
});
