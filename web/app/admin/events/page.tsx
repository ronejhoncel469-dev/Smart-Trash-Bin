import type { Metadata } from "next";

import { Card, ClassBadge, fmtTime, inputCls } from "@/components/ui";
import { EventFeed, type FeedEvent } from "@/components/live/event-feed";
import { createClient } from "@/lib/supabase/server";

import { setTestLabel } from "../actions";

export const metadata: Metadata = { title: "Disposals" };
export const dynamic = "force-dynamic";

const LABELS = ["", "plastic", "paper", "metal", "unknown"];

export default async function EventsPage({ searchParams }: { searchParams: Promise<{ label?: string }> }) {
  const { label } = await searchParams;
  const supabase = await createClient();
  const labelling = label === "1";
  const { data } = await supabase
    .from("event_analysis")
    .select("*")
    .order("received_at", { ascending: false })
    .limit(labelling ? 100 : 200);

  if (!labelling) {
    return (
      <Card title="Disposals (live)">
        <p className="mb-3 text-sm">
          <a className="text-teal-700 underline" href="?label=1">
            Test-session labelling mode
          </a>{" "}
          records what each item really was, for the confusion matrices on the Reports page.
        </p>
        <EventFeed initial={(data ?? []) as FeedEvent[]} max={200} />
      </Card>
    );
  }

  return (
    <Card title="Label test items (ground truth)">
      <p className="mb-3 text-sm text-slate-600">
        For each test item pick what it really was. Vision-only = what the camera alone would have decided.{" "}
        <a className="text-teal-700 underline" href="?">
          Back to the live feed
        </a>
      </p>
      <div className="overflow-x-auto">
        <table className="w-full text-sm">
          <thead className="text-left text-xs uppercase text-slate-500">
            <tr>
              <th className="py-1 pr-3">#</th>
              <th className="pr-3">Time</th>
              <th className="pr-3">Vision only</th>
              <th className="pr-3">Fusion (final)</th>
              <th className="pr-3">Really was</th>
            </tr>
          </thead>
          <tbody>
            {(data ?? []).map((e) => (
              <tr key={e.id} className="border-t border-slate-100">
                <td className="py-1 pr-3 tabular-nums">{e.seq}</td>
                <td className="pr-3 whitespace-nowrap">{fmtTime(e.received_at)}</td>
                <td className="pr-3">
                  <ClassBadge cls={e.vision_class} />
                </td>
                <td className="pr-3">
                  <ClassBadge cls={e.final_class} />
                </td>
                <td className="pr-3">
                  <form action={setTestLabel} className="flex gap-1">
                    <input type="hidden" name="id" value={e.id} />
                    <select name="label" defaultValue={e.test_label ?? ""} className={inputCls} aria-label={`label for item ${e.seq}`}>
                      {LABELS.map((l) => (
                        <option key={l} value={l}>
                          {l || "–"}
                        </option>
                      ))}
                    </select>
                    <button className="rounded-lg px-2 text-xs ring-1 ring-slate-300">save</button>
                  </form>
                </td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
    </Card>
  );
}
