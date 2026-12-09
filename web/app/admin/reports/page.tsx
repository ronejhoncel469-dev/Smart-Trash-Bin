import type { Metadata } from "next";

import { ClassBars, PowerLines } from "@/components/charts";
import { Card, Stat } from "@/components/ui";
import { CLASSES, confusion, countsBy, isoWeek, manilaDay, percentile, type AnalysisRow } from "@/lib/reports";
import { createClient } from "@/lib/supabase/server";
import { isoAgo } from "@/lib/time";

export const metadata: Metadata = { title: "Reports" };
export const dynamic = "force-dynamic";

const DAYS = 14;

function Matrix({ title, c }: { title: string; c: ReturnType<typeof confusion> }) {
  return (
    <div>
      <h3 className="mb-1 font-medium">
        {title}: {c.accuracy == null ? "no labelled items yet" : `${(c.accuracy * 100).toFixed(1)}% accurate (n = ${c.n})`}
      </h3>
      <table className="text-sm">
        <thead>
          <tr className="text-xs text-slate-500">
            <th className="pr-2 text-left">truth ↓ / predicted →</th>
            {CLASSES.map((p) => (
              <th key={p} className="px-2 capitalize">
                {p}
              </th>
            ))}
          </tr>
        </thead>
        <tbody>
          {CLASSES.map((t) => (
            <tr key={t}>
              <th className="pr-2 text-left capitalize">{t}</th>
              {CLASSES.map((p) => (
                <td key={p} className={`px-2 text-center tabular-nums ${t === p ? "bg-emerald-50 font-semibold" : ""}`}>
                  {c.matrix[t][p]}
                </td>
              ))}
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}

export default async function ReportsPage() {
  const supabase = await createClient();
  const since = isoAgo(DAYS * 86400_000);
  const [{ data: rows }, { data: labelled }, { data: sync }, { data: status }] = await Promise.all([
    supabase
      .from("event_analysis")
      .select("received_at, device_ts, final_class, vision_class, test_label, compartment, upload_latency_s")
      .gte("received_at", since)
      .order("received_at")
      .limit(20000),
    supabase
      .from("event_analysis")
      .select("received_at, device_ts, final_class, vision_class, test_label, compartment, upload_latency_s")
      .not("test_label", "is", null)
      .limit(20000),
    supabase.from("sync_completeness").select("*"),
    supabase
      .from("device_status")
      .select("ts, batt_v, load_ma, solar_ma")
      .gte("ts", isoAgo(86400_000))
      .order("ts"),
  ]);
  const r = (rows ?? []) as AnalysisRow[];
  const daily = countsBy(r, (x) => manilaDay(x.received_at));
  const weekly = countsBy(r, (x) => isoWeek(x.received_at));
  const vision = confusion((labelled ?? []) as AnalysisRow[], (x) => x.vision_class);
  const fusion = confusion((labelled ?? []) as AnalysisRow[], (x) => x.final_class);
  const agree = r.filter((x) => x.vision_class === x.final_class).length;
  const latencies = r.map((x) => x.upload_latency_s).filter((v): v is number => v != null && v >= 0);
  const power = (status ?? []).map((s) => ({
    t: new Date(s.ts).toLocaleTimeString("en-PH", { timeZone: "Asia/Manila", hour: "2-digit", minute: "2-digit" }),
    batt_v: s.batt_v,
    solar_w: s.batt_v != null && s.solar_ma != null ? +((s.batt_v * s.solar_ma) / 1000).toFixed(2) : null,
    load_w: s.batt_v != null && s.load_ma != null ? +((s.batt_v * s.load_ma) / 1000).toFixed(2) : null,
  }));
  const fmt = (v: number | null) => (v == null ? "–" : `${v.toFixed(1)} s`);

  return (
    <>
      <div className="flex flex-wrap items-center gap-2">
        <h1 className="text-xl font-bold">Reports</h1>
        <div className="ml-auto flex flex-wrap gap-2 text-sm">
          {["events", "daily", "confusion", "status", "locks"].map((k) => (
            <a key={k} href={`/admin/reports/export?kind=${k}`} className="rounded-lg px-3 py-1.5 ring-1 ring-slate-300 hover:bg-white">
              CSV: {k}
            </a>
          ))}
        </div>
      </div>

      <Card title={`Items per class per day (last ${DAYS} days)`}>
        <ClassBars data={daily} />
      </Card>
      <Card title="Items per class per week">
        <ClassBars data={weekly} />
      </Card>

      <Card title="Vision only vs sensor fusion">
        <div className="mb-4 grid gap-3 sm:grid-cols-3">
          <Stat label="Items (14 days)" value={r.length} />
          <Stat label="Fusion changed the decision" value={r.length - agree} hint="mostly metal the camera missed" />
          <Stat label="Not sorted (rejected / full)" value={r.filter((x) => x.compartment === 0).length} />
        </div>
        <p className="mb-3 text-sm text-slate-600">
          Confusion matrices use items labelled in{" "}
          <a href="/admin/events?label=1" className="text-teal-700 underline">
            labelling mode
          </a>
          .
        </p>
        <div className="grid gap-6 md:grid-cols-2">
          <Matrix title="Vision only" c={vision} />
          <Matrix title="Fusion (camera + inductive)" c={fusion} />
        </div>
      </Card>

      <div className="grid gap-4 md:grid-cols-2">
        <Card title="Upload latency (bin clock → server)">
          <div className="grid grid-cols-3 gap-2">
            <Stat label="median" value={fmt(percentile(latencies, 50))} />
            <Stat label="p95" value={fmt(percentile(latencies, 95))} />
            <Stat label="max" value={fmt(latencies.length ? Math.max(...latencies) : null)} />
          </div>
          <p className="mt-2 text-xs text-slate-500">Includes offline backlog time; needs the bin clock (network time) to be set.</p>
        </Card>
        <Card title="Sync completeness">
          <table className="w-full text-sm">
            <thead className="text-left text-xs uppercase text-slate-500">
              <tr>
                <th>Bin</th>
                <th>Seq range</th>
                <th>Stored</th>
                <th>Missing</th>
              </tr>
            </thead>
            <tbody>
              {(sync ?? []).map((s) => (
                <tr key={s.device_id}>
                  <td>{s.device_id}</td>
                  <td>
                    {s.first_seq}–{s.last_seq}
                  </td>
                  <td>{s.stored}</td>
                  <td className={s.missing > 0 ? "font-semibold text-red-700" : ""}>{s.missing}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </Card>
      </div>

      <Card title="Power, last 24 h">
        <PowerLines data={power} />
      </Card>
    </>
  );
}
