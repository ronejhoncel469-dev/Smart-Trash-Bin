import type { Metadata } from "next";
import { notFound } from "next/navigation";

import { ActionForm } from "@/components/action-form";
import { Card, ClassBadge, Stat, btnGhost, fmtTime, inputCls } from "@/components/ui";
import { createClient } from "@/lib/supabase/server";

import { assignCard, markCardLost, updateStudent } from "../../actions";

export const metadata: Metadata = { title: "Student" };
export const dynamic = "force-dynamic";

export default async function StudentPage({ params }: { params: Promise<{ id: string }> }) {
  const { id } = await params;
  const supabase = await createClient();
  const [{ data: p }, { data: b }, { data: cards }, { data: events }, { data: ledger }] = await Promise.all([
    supabase.from("profiles").select("*").eq("id", id).maybeSingle(),
    supabase.from("student_balances").select("*").eq("user_id", id).maybeSingle(),
    supabase.from("rfid_cards").select("*").eq("user_id", id).order("registered_at", { ascending: false }),
    supabase.from("disposal_events").select("*").eq("user_id", id).order("received_at", { ascending: false }).limit(30),
    supabase.from("points_ledger").select("*").eq("user_id", id).order("created_at", { ascending: false }).limit(30),
  ]);
  if (!p) notFound();

  return (
    <>
      <h1 className="text-xl font-bold">{p.full_name}</h1>
      <div className="grid gap-3 sm:grid-cols-3">
        <Stat label="Balance" value={`${b?.balance ?? 0} pts = ₱${b?.balance ?? 0}`} />
        <Stat label="Counted items" value={b?.counted_items ?? 0} />
        <Stat label="Next point" value={`${b?.progress ?? 0}/${b?.items_per_point ?? 5}`} />
      </div>

      <Card title="Profile">
        <ActionForm action={updateStudent} className="grid gap-2 sm:grid-cols-2">
          <input type="hidden" name="id" value={p.id} />
          <label className="text-sm">
            Full name
            <input name="full_name" defaultValue={p.full_name} required className={`${inputCls} block w-full`} />
          </label>
          <label className="text-sm">
            Student no.
            <input name="student_no" defaultValue={p.student_no ?? ""} required className={`${inputCls} block w-full`} />
          </label>
          <label className="text-sm">
            Course / year
            <input name="course_year" defaultValue={p.course_year ?? ""} className={`${inputCls} block w-full`} />
          </label>
          <label className="text-sm">
            Section
            <input name="section" defaultValue={p.section ?? ""} className={`${inputCls} block w-full`} />
          </label>
          <label className="text-sm sm:col-span-2">
            New password (leave empty to keep)
            <input name="password" type="password" minLength={8} className={`${inputCls} block w-full`} />
          </label>
        </ActionForm>
      </Card>

      <Card title="RFID cards">
        <ul className="mb-3 divide-y divide-slate-100 text-sm">
          {(cards ?? []).map((c) => (
            <li key={c.uid} className="flex items-center gap-2 py-1.5">
              <span className="font-mono">{c.uid}</span>
              <span className={c.status === "active" ? "text-emerald-700" : "text-red-700"}>{c.status}</span>
              {c.status === "active" && (
                <form action={markCardLost} className="ml-auto">
                  <input type="hidden" name="uid" value={c.uid} />
                  <input type="hidden" name="user_id" value={id} />
                  <button className={btnGhost}>Mark lost</button>
                </form>
              )}
            </li>
          ))}
          {(cards ?? []).length === 0 && <li className="py-1.5 text-slate-500">No card yet.</li>}
        </ul>
        <ActionForm action={assignCard} className="flex flex-wrap items-center gap-2" submit="Assign / replace card">
          <input type="hidden" name="user_id" value={id} />
          <input name="uid" required placeholder="Card UID, e.g. 04A1B2C3" className={`${inputCls} font-mono`} aria-label="Card UID" />
        </ActionForm>
        <p className="mt-2 text-xs text-slate-500">
          Replacing: mark the old card lost, then assign the new one. Items made earlier with an unassigned card are added to
          this student automatically (relink).
        </p>
      </Card>

      <div className="grid gap-4 md:grid-cols-2">
        <Card title="Recent items">
          <ul className="divide-y divide-slate-100 text-sm">
            {(events ?? []).map((e) => (
              <li key={e.id} className="flex justify-between py-1">
                <ClassBadge cls={e.final_class} />
                <span className="text-slate-500">{fmtTime(e.received_at)}</span>
              </li>
            ))}
          </ul>
        </Card>
        <Card title="Points ledger">
          <ul className="divide-y divide-slate-100 text-sm">
            {(ledger ?? []).map((l) => (
              <li key={l.id} className="flex justify-between py-1">
                <span>
                  {l.reason} {l.note && l.note !== "auto" ? `· ${l.note}` : ""}
                </span>
                <span className={`tabular-nums ${l.delta < 0 ? "text-red-700" : "text-emerald-700"}`}>
                  {l.delta > 0 ? "+" : ""}
                  {l.delta}
                </span>
              </li>
            ))}
          </ul>
        </Card>
      </div>
    </>
  );
}
