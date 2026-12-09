"use client";

import { useState } from "react";

import { ClassBadge, fmtTime } from "../ui";
import { useRealtime } from "./use-realtime";

export interface FeedEvent {
  id: number;
  device_id: string;
  seq: number;
  received_at: string;
  device_ts: string | null;
  uid: string | null;
  fomo_class: string;
  confidence: number;
  objects: number;
  inductive: boolean;
  final_class: string;
  compartment: number;
}

/** Disposal feed: server-rendered rows + new rows pushed by Realtime (~1-2 s). */
export function EventFeed({ initial, max = 50, showDevice = true }: { initial: FeedEvent[]; max?: number; showDevice?: boolean }) {
  const [rows, setRows] = useState(initial);
  const [fresh, setFresh] = useState<Set<number>>(new Set());
  useRealtime<FeedEvent & Record<string, unknown>>("disposal_events", (row, ev) => {
    setRows((prev) => {
      const others = prev.filter((r) => r.id !== row.id);
      return ev === "INSERT" ? [row, ...others].slice(0, max) : prev.map((r) => (r.id === row.id ? row : r));
    });
    setFresh((s) => new Set(s).add(row.id));
  });
  if (rows.length === 0) return <p className="text-sm text-slate-500">No items yet.</p>;
  return (
    <div className="overflow-x-auto">
      <table className="w-full text-sm">
        <thead className="text-left text-xs uppercase text-slate-500">
          <tr>
            <th className="py-1 pr-3">Time</th>
            {showDevice && <th className="pr-3">Bin</th>}
            <th className="pr-3">Result</th>
            <th className="pr-3">Camera</th>
            <th className="pr-3">Metal</th>
            <th className="pr-3">Card</th>
          </tr>
        </thead>
        <tbody>
          {rows.map((r) => (
            <tr key={r.id} className={`border-t border-slate-100 ${fresh.has(r.id) ? "bg-emerald-50" : ""}`}>
              <td className="py-1.5 pr-3 whitespace-nowrap">{fmtTime(r.device_ts ?? r.received_at)}</td>
              {showDevice && <td className="pr-3">{r.device_id}</td>}
              <td className="pr-3">
                <ClassBadge cls={r.final_class} />
                {r.compartment === 0 && <span className="ml-1 text-xs text-red-600">not sorted</span>}
              </td>
              <td className="pr-3 whitespace-nowrap text-slate-600">
                {r.fomo_class} {r.fomo_class !== "none" && `${Math.round(r.confidence * 100)}%`}
                {r.objects > 1 && ` ×${r.objects}`}
              </td>
              <td className="pr-3">{r.inductive ? "yes" : "–"}</td>
              <td className="pr-3 font-mono text-xs">{r.uid ?? "–"}</td>
            </tr>
          ))}
        </tbody>
      </table>
    </div>
  );
}
