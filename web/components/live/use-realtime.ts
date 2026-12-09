"use client";

import type { RealtimePostgresChangesPayload } from "@supabase/supabase-js";
import { useEffect } from "react";

import { browserClient } from "@/lib/supabase/client";

/**
 * Subscribes to INSERT/UPDATE on a table via Supabase Realtime (RLS applies:
 * students only receive their own rows). Calls onChange with the new row.
 */
export function useRealtime<T extends Record<string, unknown>>(
  table: string,
  onChange: (row: T, event: "INSERT" | "UPDATE") => void,
  filter?: string,
) {
  useEffect(() => {
    const supabase = browserClient();
    const channel = supabase
      .channel(`rt-${table}-${filter ?? "all"}`)
      .on(
        "postgres_changes",
        { event: "*", schema: "public", table, ...(filter ? { filter } : {}) },
        (payload: RealtimePostgresChangesPayload<T>) => {
          if (payload.eventType === "INSERT" || payload.eventType === "UPDATE") {
            onChange(payload.new as T, payload.eventType);
          }
        },
      )
      .subscribe();
    return () => {
      supabase.removeChannel(channel);
    };
    // eslint-disable-next-line react-hooks/exhaustive-deps
  }, [table, filter]);
}
