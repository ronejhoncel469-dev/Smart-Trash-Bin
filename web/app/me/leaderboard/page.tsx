import type { Metadata } from "next";

import { Card, inputCls } from "@/components/ui";
import { requireUser } from "@/lib/auth";
import { createClient } from "@/lib/supabase/server";

export const metadata: Metadata = { title: "Leaderboard" };
export const dynamic = "force-dynamic";

export default async function LeaderboardPage({ searchParams }: { searchParams: Promise<{ scope?: string }> }) {
  const me = await requireUser();
  const { scope = "all" } = await searchParams;
  const supabase = await createClient();
  const { data } = await supabase.rpc("leaderboard", {
    p_course: scope === "course" || scope === "section" ? me.course_year : null,
    p_section: scope === "section" ? me.section : null,
    p_limit: 50,
  });
  return (
    <Card title="Leaderboard (points earned)">
      <form className="mb-3 flex items-center gap-2 text-sm">
        <label htmlFor="scope">Show</label>
        <select id="scope" name="scope" defaultValue={scope} className={inputCls}>
          <option value="all">Everyone</option>
          <option value="course">My course ({me.course_year ?? "–"})</option>
          <option value="section">My section ({me.section ?? "–"})</option>
        </select>
        <button className="rounded-lg px-3 py-1.5 ring-1 ring-slate-300">Go</button>
      </form>
      <ol className="divide-y divide-slate-100">
        {((data ?? []) as { rank: number; display_name: string; course_year: string; section: string; points: number }[]).map((r, i) => (
          <li key={i} className="flex items-center gap-3 py-2">
            <span className="w-8 text-right font-bold tabular-nums text-slate-500">{r.rank}</span>
            <span className="flex-1">
              {r.display_name}
              <span className="ml-2 text-xs text-slate-500">
                {r.course_year} {r.section}
              </span>
            </span>
            <span className="font-semibold tabular-nums">{r.points}</span>
          </li>
        ))}
      </ol>
    </Card>
  );
}
