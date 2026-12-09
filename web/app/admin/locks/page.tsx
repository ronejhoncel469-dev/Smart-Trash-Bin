import type { Metadata } from "next";

import { LiveRefresh } from "@/components/live/live-refresh";
import { Card, Stat, fmtTime } from "@/components/ui";
import { createClient } from "@/lib/supabase/server";

export const metadata: Metadata = { title: "Lock log" };
export const dynamic = "force-dynamic";

export default async function LocksPage() {
  const supabase = await createClient();
  const [{ data: rows }, { data: admins }] = await Promise.all([
    supabase.from("lock_events").select("*").order("received_at", { ascending: false }).limit(300),
    supabase.from("profiles").select("id, full_name").eq("role", "admin"),
  ]);
  const names = new Map((admins ?? []).map((a) => [a.id, a.full_name]));
  const unlocks = (rows ?? []).filter((r) => r.action === "UNLOCK").length;
  const denied = (rows ?? []).length - unlocks;
  return (
    <>
      <div className="flex items-center justify-between">
        <h1 className="text-xl font-bold">Lock log</h1>
        <LiveRefresh tables={["lock_events"]} />
      </div>
      <div className="grid grid-cols-2 gap-3">
        <Stat label="Unlocks (admin cards)" value={unlocks} />
        <Stat label="Denied (non-admin cards)" value={denied} />
      </div>
      <Card>
        <table className="w-full text-sm">
          <thead className="text-left text-xs uppercase text-slate-500">
            <tr>
              <th className="py-1 pr-3">Time</th>
              <th className="pr-3">Bin</th>
              <th className="pr-3">Action</th>
              <th className="pr-3">Card</th>
              <th className="pr-3">Admin</th>
            </tr>
          </thead>
          <tbody>
            {(rows ?? []).map((r) => (
              <tr key={r.id} className="border-t border-slate-100">
                <td className="py-1.5 pr-3">{fmtTime(r.ts ?? r.received_at)}</td>
                <td className="pr-3">{r.device_id}</td>
                <td className={`pr-3 font-semibold ${r.action === "UNLOCK" ? "text-emerald-700" : "text-red-700"}`}>{r.action}</td>
                <td className="pr-3 font-mono text-xs">{r.card_uid ?? "–"}</td>
                <td className="pr-3">{r.admin_user_id ? names.get(r.admin_user_id) : "–"}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </Card>
    </>
  );
}
