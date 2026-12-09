import type { Metadata } from "next";

import { EventFeed, type FeedEvent } from "@/components/live/event-feed";
import { LiveRefresh } from "@/components/live/live-refresh";
import { Card, FillGauge, Stat, fmtTime } from "@/components/ui";
import { createClient } from "@/lib/supabase/server";
import { startOfTodayManila } from "@/lib/time";

export const metadata: Metadata = { title: "Dashboard" };
export const dynamic = "force-dynamic";

interface Overview {
  id: string;
  name: string;
  location: string | null;
  online: boolean;
  last_seen: string | null;
  fill_plastic: number | null;
  fill_paper: number | null;
  fill_metal: number | null;
  fill_unknown: number | null;
  batt_v: number | null;
  load_ma: number | null;
  solar_ma: number | null;
  rssi: number | null;
  backlog: number | null;
  open_alerts: number;
  fw_version: string | null;
  model_version: string | null;
}

function watts(volts: number | null, ma: number | null) {
  return volts != null && ma != null ? `${((volts * ma) / 1000).toFixed(1)} W` : "–";
}

export default async function Dashboard() {
  const supabase = await createClient();
  const [{ data: devices }, { data: events }, { data: today }] = await Promise.all([
    supabase.from("device_overview").select("*").order("id"),
    supabase.from("disposal_events").select("*").order("received_at", { ascending: false }).limit(25),
    supabase
      .from("disposal_events")
      .select("final_class")
      .gte("received_at", startOfTodayManila()),
  ]);
  const counts = { plastic: 0, paper: 0, metal: 0, unknown: 0 } as Record<string, number>;
  for (const e of today ?? []) counts[e.final_class] = (counts[e.final_class] ?? 0) + 1;

  return (
    <>
      <div className="flex items-center justify-between">
        <h1 className="text-xl font-bold">Dashboard</h1>
        <LiveRefresh tables={["device_status", "alerts"]} />
      </div>

      <div className="grid gap-3 sm:grid-cols-4">
        {Object.entries(counts).map(([k, v]) => (
          <Stat key={k} label={`${k} today`} value={v} />
        ))}
      </div>

      {(devices as Overview[] | null)?.map((d) => (
        <Card key={d.id}>
          <div className="mb-3 flex flex-wrap items-center gap-2">
            <h2 className="text-lg font-semibold">{d.name}</h2>
            <span className="text-sm text-slate-500">
              {d.id} · {d.location}
            </span>
            <span
              className={`ml-auto rounded-full px-2 py-0.5 text-xs font-semibold ${d.online ? "bg-emerald-100 text-emerald-800" : "bg-red-100 text-red-800"}`}
            >
              {d.online ? "online" : "OFFLINE"}
            </span>
            {d.open_alerts > 0 && (
              <a href="/admin/alerts" className="rounded-full bg-amber-100 px-2 py-0.5 text-xs font-semibold text-amber-800">
                {d.open_alerts} alert{d.open_alerts > 1 ? "s" : ""}
              </a>
            )}
          </div>
          <div className="grid gap-4 md:grid-cols-2">
            <div className="space-y-3">
              <FillGauge label="plastic" pct={d.fill_plastic} />
              <FillGauge label="paper" pct={d.fill_paper} />
              <FillGauge label="metal" pct={d.fill_metal} />
              <FillGauge label="unknown" pct={d.fill_unknown} />
            </div>
            <div className="grid grid-cols-2 gap-2">
              <Stat label="Battery" value={d.batt_v != null ? `${d.batt_v.toFixed(2)} V` : "–"} />
              <Stat label="Signal" value={d.rssi != null ? `${d.rssi} dBm` : "–"} />
              <Stat label="Solar" value={watts(d.batt_v, d.solar_ma)} hint={d.solar_ma != null ? `${d.solar_ma} mA` : undefined} />
              <Stat label="Load" value={watts(d.batt_v, d.load_ma)} hint={d.load_ma != null ? `${d.load_ma} mA` : undefined} />
              <Stat label="Unsent backlog" value={d.backlog ?? "–"} />
              <Stat label="Last seen" value={<span className="text-sm">{fmtTime(d.last_seen)}</span>} />
            </div>
          </div>
          <p className="mt-3 text-xs text-slate-500">
            firmware {d.fw_version ?? "?"} · model {d.model_version ?? "?"}
          </p>
        </Card>
      ))}

      <Card title="Live disposals">
        <EventFeed initial={(events ?? []) as FeedEvent[]} max={25} />
      </Card>
    </>
  );
}
