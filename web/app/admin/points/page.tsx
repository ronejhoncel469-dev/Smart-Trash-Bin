import type { Metadata } from "next";

import { ActionForm } from "@/components/action-form";
import { Card, fmtTime, inputCls } from "@/components/ui";
import { createClient } from "@/lib/supabase/server";

import { recordPoints } from "../actions";

export const metadata: Metadata = { title: "Points" };
export const dynamic = "force-dynamic";

export default async function PointsPage() {
  const supabase = await createClient();
  const [{ data: balances }, { data: recent }] = await Promise.all([
    supabase.from("student_balances").select("*").order("balance", { ascending: false }),
    supabase
      .from("points_ledger")
      .select("id, user_id, delta, reason, note, created_at")
      .neq("reason", "EARNED")
      .order("created_at", { ascending: false })
      .limit(30),
  ]);
  const names = new Map((balances ?? []).map((b) => [b.user_id, b.full_name]));
  const total = (balances ?? []).reduce((a, b) => a + b.balance, 0);

  return (
    <>
      <h1 className="text-xl font-bold">Points</h1>
      <Card title="Cash-out or adjust">
        <ActionForm action={recordPoints} className="grid gap-2 sm:grid-cols-4" submit="Record">
          <select name="user_id" required className={inputCls} aria-label="student">
            <option value="">Student…</option>
            {(balances ?? []).map((b) => (
              <option key={b.user_id} value={b.user_id}>
                {b.full_name} ({b.balance} pts)
              </option>
            ))}
          </select>
          <select name="kind" className={inputCls} aria-label="type">
            <option value="REDEEMED">Cash-out (redeem)</option>
            <option value="ADJUST">Manual adjustment (+/−)</option>
          </select>
          <input name="amount" type="number" step={1} required placeholder="Points" className={inputCls} aria-label="points" />
          <input name="note" placeholder="Reason (required for adjustments)" className={inputCls} aria-label="reason" />
        </ActionForm>
        <p className="mt-2 text-xs text-slate-500">1 point = ₱1. Balances can never go below zero.</p>
      </Card>

      <Card title={`Balances (total outstanding: ${total} pts = ₱${total})`}>
        <div className="overflow-x-auto">
          <table className="w-full text-sm">
            <thead className="text-left text-xs uppercase text-slate-500">
              <tr>
                <th className="py-1 pr-3">Student</th>
                <th className="pr-3">Course</th>
                <th className="pr-3 text-right">Items</th>
                <th className="pr-3 text-right">Earned</th>
                <th className="pr-3 text-right">Balance</th>
              </tr>
            </thead>
            <tbody>
              {(balances ?? []).map((b) => (
                <tr key={b.user_id} className="border-t border-slate-100">
                  <td className="py-1.5 pr-3">{b.full_name}</td>
                  <td className="pr-3">
                    {b.course_year} {b.section}
                  </td>
                  <td className="pr-3 text-right tabular-nums">{b.counted_items}</td>
                  <td className="pr-3 text-right tabular-nums">{b.earned}</td>
                  <td className="pr-3 text-right font-semibold tabular-nums">{b.balance}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </Card>

      <Card title="Recent redemptions and adjustments">
        <ul className="divide-y divide-slate-100 text-sm">
          {(recent ?? []).map((r) => (
            <li key={r.id} className="flex flex-wrap justify-between gap-2 py-1.5">
              <span>
                {names.get(r.user_id) ?? r.user_id} · {r.reason} {r.note ? `· ${r.note}` : ""}
              </span>
              <span className="tabular-nums">
                {r.delta > 0 ? "+" : ""}
                {r.delta} · {fmtTime(r.created_at)}
              </span>
            </li>
          ))}
        </ul>
      </Card>
    </>
  );
}
