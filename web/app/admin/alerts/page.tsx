import type { Metadata } from "next";

import { LiveRefresh } from "@/components/live/live-refresh";
import { Card, btnGhost, fmtTime } from "@/components/ui";
import { createClient } from "@/lib/supabase/server";

import { resolveAlert } from "../actions";

export const metadata: Metadata = { title: "Alerts" };
export const dynamic = "force-dynamic";

export default async function AlertsPage() {
  const supabase = await createClient();
  const { data } = await supabase.from("alerts").select("*").order("created_at", { ascending: false }).limit(200);
  const open = (data ?? []).filter((a) => !a.resolved_at);
  const closed = (data ?? []).filter((a) => a.resolved_at);
  return (
    <>
      <div className="flex items-center justify-between">
        <h1 className="text-xl font-bold">Alerts</h1>
        <LiveRefresh tables={["alerts"]} />
      </div>
      <Card title={`Open (${open.length})`}>
        {open.length === 0 && <p className="text-sm text-slate-500">Nothing open.</p>}
        <ul className="divide-y divide-slate-100">
          {open.map((a) => (
            <li key={a.id} className="flex flex-wrap items-center gap-2 py-2">
              <span className="rounded bg-red-100 px-2 py-0.5 text-xs font-bold text-red-800">{a.type}</span>
              <span>{a.detail}</span>
              <span className="text-sm text-slate-500">
                {a.device_id} · {fmtTime(a.created_at)}
              </span>
              <form action={resolveAlert} className="ml-auto">
                <input type="hidden" name="id" value={a.id} />
                <button className={btnGhost}>Resolve</button>
              </form>
            </li>
          ))}
        </ul>
      </Card>
      <Card title="Resolved">
        <ul className="divide-y divide-slate-100 text-sm">
          {closed.map((a) => (
            <li key={a.id} className="flex flex-wrap gap-2 py-1.5 text-slate-600">
              <span className="font-semibold">{a.type}</span> {a.detail}
              <span className="ml-auto">
                {fmtTime(a.created_at)} → {fmtTime(a.resolved_at)}
                {a.resolved_by ? " (admin)" : " (bin)"}
              </span>
            </li>
          ))}
        </ul>
      </Card>
    </>
  );
}
