import type { Metadata } from "next";

import { EventFeed, type FeedEvent } from "@/components/live/event-feed";
import { LiveRefresh } from "@/components/live/live-refresh";
import { Card, ProgressBar, fmtTime } from "@/components/ui";
import { requireUser } from "@/lib/auth";
import { createClient } from "@/lib/supabase/server";

export const metadata: Metadata = { title: "My points" };
export const dynamic = "force-dynamic";

export default async function MePage() {
  const me = await requireUser();
  const supabase = await createClient();
  const [{ data: b }, { data: events }, { data: redemptions }, { data: settings }] = await Promise.all([
    supabase.from("student_balances").select("*").eq("user_id", me.id).maybeSingle(),
    supabase.from("disposal_events").select("*").eq("user_id", me.id).order("received_at", { ascending: false }).limit(20),
    supabase
      .from("points_ledger")
      .select("*")
      .eq("user_id", me.id)
      .neq("reason", "EARNED")
      .order("created_at", { ascending: false })
      .limit(20),
    supabase.from("app_settings").select("peso_per_point").maybeSingle(),
  ]);
  const balance = b?.balance ?? 0;
  const per = b?.items_per_point ?? 5;
  const progress = b?.progress ?? 0;
  const peso = Number(settings?.peso_per_point ?? 1);

  return (
    <>
      <div className="flex items-center justify-between">
        <h1 className="text-xl font-bold">Hi, {me.full_name.split(" ")[0]}!</h1>
        <LiveRefresh tables={["points_ledger"]} />
      </div>
      <Card>
        <div className="flex flex-wrap items-end justify-between gap-2">
          <div>
            <div className="text-sm text-slate-500">Points balance</div>
            <div className="text-4xl font-bold tabular-nums">{balance}</div>
          </div>
          <div className="text-right">
            <div className="text-sm text-slate-500">Worth</div>
            <div className="text-3xl font-semibold text-brand">₱{(balance * peso).toFixed(2)}</div>
          </div>
        </div>
        <div className="mt-4">
          <div className="mb-1 flex justify-between text-sm">
            <span>Next point</span>
            <span className="tabular-nums">
              {progress}/{per} plastic or metal items
            </span>
          </div>
          <ProgressBar value={progress} max={per} />
        </div>
        <p className="mt-3 text-sm text-slate-600">
          {b?.counted_items ?? 0} items counted so far · {b?.earned ?? 0} points earned in total
        </p>
      </Card>

      <Card title="My latest items">
        <EventFeed initial={(events ?? []) as FeedEvent[]} max={20} showDevice={false} />
      </Card>

      <Card title="Cash-outs and adjustments">
        {(redemptions ?? []).length === 0 && <p className="text-sm text-slate-500">None yet. Ask the admin to redeem your points.</p>}
        <ul className="divide-y divide-slate-100 text-sm">
          {(redemptions ?? []).map((r) => (
            <li key={r.id} className="flex justify-between py-1.5">
              <span>
                {r.reason === "REDEEMED" ? "Cash-out" : "Adjustment"} {r.note ? `· ${r.note}` : ""}
              </span>
              <span className="tabular-nums">
                {r.delta > 0 ? "+" : ""}
                {r.delta} pts · {fmtTime(r.created_at)}
              </span>
            </li>
          ))}
        </ul>
      </Card>
    </>
  );
}
