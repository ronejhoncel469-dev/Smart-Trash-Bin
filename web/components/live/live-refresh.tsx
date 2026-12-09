"use client";

import { useRouter } from "next/navigation";
import { useRef } from "react";

import { useRealtime } from "./use-realtime";

/** Re-renders the server page (router.refresh) when any of the tables change. */
export function LiveRefresh({ tables, debounceMs = 500 }: { tables: string[]; debounceMs?: number }) {
  const router = useRouter();
  const timer = useRef<ReturnType<typeof setTimeout> | null>(null);
  const kick = () => {
    if (timer.current) clearTimeout(timer.current);
    timer.current = setTimeout(() => router.refresh(), debounceMs);
  };
  return (
    <>
      {tables.map((t) => (
        <Sub key={t} table={t} onChange={kick} />
      ))}
      <span className="inline-flex items-center gap-1 text-xs text-emerald-700" aria-live="polite">
        <span className="size-2 animate-pulse rounded-full bg-emerald-500" /> live
      </span>
    </>
  );
}

function Sub({ table, onChange }: { table: string; onChange: () => void }) {
  useRealtime(table, onChange);
  return null;
}
