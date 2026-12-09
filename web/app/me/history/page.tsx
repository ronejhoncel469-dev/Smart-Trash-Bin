import type { Metadata } from "next";

import { Card, ClassBadge, fmtTime } from "@/components/ui";
import { requireUser } from "@/lib/auth";
import { createClient } from "@/lib/supabase/server";

export const metadata: Metadata = { title: "My history" };
export const dynamic = "force-dynamic";

export default async function HistoryPage() {
  const me = await requireUser();
  const supabase = await createClient();
  const { data } = await supabase
    .from("disposal_events")
    .select("id, received_at, device_ts, final_class, compartment, device_id")
    .eq("user_id", me.id)
    .order("received_at", { ascending: false })
    .limit(500);
  return (
    <Card title={`My disposal history (${data?.length ?? 0})`}>
      <ul className="divide-y divide-slate-100 text-sm">
        {(data ?? []).map((e) => (
          <li key={e.id} className="flex items-center justify-between py-1.5">
            <span>
              <ClassBadge cls={e.final_class} />
              {e.compartment === 0 && <span className="ml-2 text-xs text-red-600">not sorted</span>}
              {(e.final_class === "plastic" || e.final_class === "metal") && e.compartment > 0 && (
                <span className="ml-2 text-xs text-emerald-700">counts for points</span>
              )}
            </span>
            <span className="text-slate-500">{fmtTime(e.device_ts ?? e.received_at)}</span>
          </li>
        ))}
      </ul>
    </Card>
  );
}
