// CSV exports for docs/TEST_RESULTS.md. Admin only (checked here, and RLS applies).
import { getMe } from "@/lib/auth";
import { CLASSES, confusion, countsBy, manilaDay, toCsv, type AnalysisRow } from "@/lib/reports";
import { createClient } from "@/lib/supabase/server";

export const dynamic = "force-dynamic";

const LIMIT = 50000;

export async function GET(req: Request) {
  const me = await getMe();
  if (!me || me.role !== "admin") return new Response("forbidden", { status: 403 });
  const kind = new URL(req.url).searchParams.get("kind") ?? "events";
  const supabase = await createClient();
  let rows: Record<string, unknown>[] = [];

  if (kind === "events" || kind === "daily" || kind === "confusion") {
    const { data } = await supabase.from("event_analysis").select("*").order("received_at").limit(LIMIT);
    const all = (data ?? []) as (AnalysisRow & Record<string, unknown>)[];
    if (kind === "events") rows = all;
    if (kind === "daily") rows = countsBy(all, (r) => manilaDay(r.received_at)).map(({ key, ...c }) => ({ day: key, ...c }));
    if (kind === "confusion") {
      for (const [name, pick] of [
        ["vision_only", (r: AnalysisRow) => r.vision_class],
        ["fusion", (r: AnalysisRow) => r.final_class],
      ] as const) {
        const c = confusion(all, pick);
        for (const t of CLASSES) rows.push({ method: name, truth: t, ...c.matrix[t], n: c.n, accuracy: c.accuracy });
      }
    }
  } else if (kind === "status") {
    const { data } = await supabase.from("device_status").select("*").order("ts").limit(LIMIT);
    rows = data ?? [];
  } else if (kind === "locks") {
    const { data } = await supabase.from("lock_events").select("*").order("received_at").limit(LIMIT);
    rows = data ?? [];
  } else {
    return new Response("unknown kind", { status: 400 });
  }

  return new Response(toCsv(rows), {
    headers: {
      "Content-Type": "text/csv; charset=utf-8",
      "Content-Disposition": `attachment; filename="smartbin-${kind}-${new Date().toISOString().slice(0, 10)}.csv"`,
      "Cache-Control": "no-store",
    },
  });
}
