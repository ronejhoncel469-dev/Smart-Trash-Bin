// Small presentational helpers shared by admin and student pages.
import Link from "next/link";

export const CLASS_COLORS: Record<string, string> = {
  plastic: "bg-plastic",
  paper: "bg-paper",
  metal: "bg-metal",
  unknown: "bg-unknown",
};

export function Card({ title, children, className = "" }: { title?: string; children: React.ReactNode; className?: string }) {
  return (
    <section className={`rounded-2xl bg-white p-4 shadow-sm ring-1 ring-slate-200 ${className}`}>
      {title && <h2 className="mb-3 font-semibold text-slate-700">{title}</h2>}
      {children}
    </section>
  );
}

export function Stat({ label, value, hint }: { label: string; value: React.ReactNode; hint?: string }) {
  return (
    <div className="rounded-xl bg-slate-50 p-3">
      <div className="text-xs uppercase tracking-wide text-slate-500">{label}</div>
      <div className="text-xl font-semibold tabular-nums">{value}</div>
      {hint && <div className="text-xs text-slate-500">{hint}</div>}
    </div>
  );
}

export function ClassBadge({ cls }: { cls: string }) {
  return (
    <span className={`inline-block rounded-full px-2 py-0.5 text-xs font-medium capitalize text-white ${CLASS_COLORS[cls] ?? "bg-slate-500"}`}>
      {cls}
    </span>
  );
}

export function FillGauge({ label, pct, full = 85 }: { label: string; pct: number | null; full?: number }) {
  const v = Math.max(0, Math.min(100, pct ?? 0));
  const color = v >= full ? "bg-red-600" : v >= full - 20 ? "bg-amber-500" : "bg-emerald-600";
  return (
    <div>
      <div className="mb-1 flex justify-between text-sm">
        <span className="capitalize">{label}</span>
        <span className="tabular-nums">{pct == null ? "–" : `${v}%`}</span>
      </div>
      <div
        className="h-3 overflow-hidden rounded-full bg-slate-200"
        role="meter"
        aria-label={`${label} fill`}
        aria-valuemin={0}
        aria-valuemax={100}
        aria-valuenow={v}
      >
        <div className={`h-full ${color} transition-all`} style={{ width: `${v}%` }} />
      </div>
    </div>
  );
}

export function ProgressBar({ value, max }: { value: number; max: number }) {
  const pct = max > 0 ? Math.round((value / max) * 100) : 0;
  return (
    <div className="h-4 overflow-hidden rounded-full bg-slate-200" role="progressbar" aria-valuenow={value} aria-valuemin={0} aria-valuemax={max}>
      <div className="h-full bg-brand transition-all" style={{ width: `${pct}%` }} />
    </div>
  );
}

export function Nav({ links, right }: { links: { href: string; label: string }[]; right?: React.ReactNode }) {
  return (
    <header className="sticky top-0 z-10 border-b border-slate-200 bg-white/90 backdrop-blur">
      <div className="mx-auto flex max-w-6xl items-center gap-1 overflow-x-auto px-3 py-2">
        <span className="mr-2 font-bold text-brand">♻ Smart Bin</span>
        <nav className="flex gap-1 text-sm">
          {links.map((l) => (
            <Link key={l.href} href={l.href} className="whitespace-nowrap rounded-lg px-2.5 py-1.5 hover:bg-slate-100">
              {l.label}
            </Link>
          ))}
        </nav>
        <div className="ml-auto">{right}</div>
      </div>
    </header>
  );
}

export function fmtTime(iso: string | null | undefined): string {
  if (!iso) return "–";
  return new Date(iso).toLocaleString("en-PH", { dateStyle: "medium", timeStyle: "short", timeZone: "Asia/Manila" });
}

export const inputCls = "rounded-lg border border-slate-300 px-3 py-1.5 text-sm";
export const btnCls = "rounded-lg bg-brand px-3 py-1.5 text-sm font-semibold text-white hover:opacity-90 disabled:opacity-50";
export const btnGhost = "rounded-lg px-3 py-1.5 text-sm ring-1 ring-slate-300 hover:bg-slate-50";
