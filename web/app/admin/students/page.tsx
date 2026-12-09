import type { Metadata } from "next";
import Link from "next/link";

import { ActionForm } from "@/components/action-form";
import { LiveRefresh } from "@/components/live/live-refresh";
import { Card, btnGhost, fmtTime, inputCls } from "@/components/ui";
import { createClient } from "@/lib/supabase/server";
import { isFuture, isoAgo } from "@/lib/time";

import { assignCard, createStudent, startEnroll } from "../actions";

export const metadata: Metadata = { title: "Students" };
export const dynamic = "force-dynamic";

export default async function StudentsPage() {
  const supabase = await createClient();
  const since = isoAgo(15 * 60_000);
  const [{ data: students }, { data: cards }, { data: devices }, { data: taps }] = await Promise.all([
    supabase.from("student_balances").select("*").order("full_name"),
    supabase.from("rfid_cards").select("uid, user_id, status"),
    supabase.from("devices").select("id, name, enroll_mode_until"),
    supabase.from("card_taps").select("*").gte("received_at", since).order("received_at", { ascending: false }),
  ]);
  const cardsByUser = new Map<string, string[]>();
  for (const c of cards ?? []) {
    if (c.user_id && c.status === "active") cardsByUser.set(c.user_id, [...(cardsByUser.get(c.user_id) ?? []), c.uid]);
  }
  const unassigned = new Set((cards ?? []).filter((c) => c.status === "unassigned").map((c) => c.uid));
  const enrolling = (devices ?? []).filter((d) => isFuture(d.enroll_mode_until));
  const pendingTaps = (taps ?? []).filter((t) => unassigned.has(t.uid));

  return (
    <>
      <div className="flex items-center justify-between">
        <h1 className="text-xl font-bold">Students</h1>
        <LiveRefresh tables={["card_taps"]} />
      </div>

      <Card title="Enroll a card">
        <p className="mb-2 text-sm text-slate-600">
          Turn on enroll mode, then tap the new card on the bin. It appears below within a few seconds (the bin uploads taps
          right away); pick the student to link it to.
        </p>
        <div className="mb-3 flex flex-wrap gap-2">
          {(devices ?? []).map((d) => (
            <form key={d.id} action={startEnroll}>
              <input type="hidden" name="device_id" value={d.id} />
              <button className={btnGhost}>Enroll mode on {d.name} (2 min)</button>
            </form>
          ))}
          {enrolling.map((d) => (
            <span key={d.id} className="rounded-full bg-emerald-100 px-2 py-1 text-xs text-emerald-800">
              {d.name}: enrolling until {fmtTime(d.enroll_mode_until)}
            </span>
          ))}
        </div>
        {pendingTaps.length === 0 && <p className="text-sm text-slate-500">No unknown card tapped in the last 15 minutes.</p>}
        {pendingTaps.map((t) => (
          <ActionForm key={t.id} action={assignCard} className="flex flex-wrap items-center gap-2 border-t border-slate-100 py-2" submit="Link card">
            <span className="font-mono">{t.uid}</span>
            <span className="text-sm text-slate-500">{fmtTime(t.received_at)}</span>
            <input type="hidden" name="uid" value={t.uid} />
            <select name="user_id" required className={inputCls} aria-label="student">
              <option value="">Choose student…</option>
              {(students ?? []).map((s) => (
                <option key={s.user_id} value={s.user_id}>
                  {s.full_name} ({s.student_no})
                </option>
              ))}
            </select>
          </ActionForm>
        ))}
      </Card>

      <Card title="Add a student">
        <ActionForm action={createStudent} className="grid gap-2 sm:grid-cols-3" submit="Create account">
          <input name="full_name" required placeholder="Full name" className={inputCls} aria-label="Full name" />
          <input name="student_no" required placeholder="Student no. (2021-00123)" className={inputCls} aria-label="Student number" />
          <input name="password" type="password" required minLength={8} placeholder="Initial password" className={inputCls} aria-label="Initial password" />
          <input name="course_year" placeholder="Course & year (BSCpE 4)" className={inputCls} aria-label="Course and year" />
          <input name="section" placeholder="Section (A)" className={inputCls} aria-label="Section" />
        </ActionForm>
      </Card>

      <Card title={`All students (${students?.length ?? 0})`}>
        <div className="overflow-x-auto">
          <table className="w-full text-sm">
            <thead className="text-left text-xs uppercase text-slate-500">
              <tr>
                <th className="py-1 pr-3">Name</th>
                <th className="pr-3">Student no.</th>
                <th className="pr-3">Course / section</th>
                <th className="pr-3">Cards</th>
                <th className="pr-3 text-right">Points</th>
              </tr>
            </thead>
            <tbody>
              {(students ?? []).map((s) => (
                <tr key={s.user_id} className="border-t border-slate-100">
                  <td className="py-1.5 pr-3">
                    <Link className="text-teal-700 underline" href={`/admin/students/${s.user_id}`}>
                      {s.full_name}
                    </Link>
                  </td>
                  <td className="pr-3">{s.student_no}</td>
                  <td className="pr-3">
                    {s.course_year} {s.section}
                  </td>
                  <td className="pr-3 font-mono text-xs">{(cardsByUser.get(s.user_id) ?? []).join(", ") || "–"}</td>
                  <td className="pr-3 text-right tabular-nums">{s.balance}</td>
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      </Card>
    </>
  );
}
