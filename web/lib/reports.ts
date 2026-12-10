// Pure report helpers (unit-tested in tests/reports.test.ts). They feed the
// Reports page and the CSV exports that fill docs/TEST_RESULTS.md.
export const CLASSES = ["plastic", "paper", "metal", "unknown"] as const;
export type Cls = (typeof CLASSES)[number];

export interface AnalysisRow {
  received_at: string;
  device_ts: string | null;
  final_class: string;
  vision_class: string;
  test_label: string | null;
  compartment: number;
  upload_latency_s: number | null;
}

/** "YYYY-MM-DD" in Asia/Manila. */
export function manilaDay(iso: string): string {
  return new Date(iso).toLocaleDateString("en-CA", { timeZone: "Asia/Manila" });
}

/** ISO week label "YYYY-Www" (Manila date). */
export function isoWeek(iso: string): string {
  const d = new Date(`${manilaDay(iso)}T00:00:00Z`);
  const day = (d.getUTCDay() + 6) % 7;
  d.setUTCDate(d.getUTCDate() - day + 3);
  const firstThursday = new Date(Date.UTC(d.getUTCFullYear(), 0, 4));
  const week = 1 + Math.round(((d.getTime() - firstThursday.getTime()) / 86400000 - 3 + ((firstThursday.getUTCDay() + 6) % 7)) / 7);
  return `${d.getUTCFullYear()}-W${String(week).padStart(2, "0")}`;
}

export type Bucket = { key: string } & Record<Cls, number>;

export function countsBy(rows: AnalysisRow[], keyOf: (r: AnalysisRow) => string): Bucket[] {
  const m = new Map<string, Bucket>();
  for (const r of rows) {
    const k = keyOf(r);
    const b = m.get(k) ?? { key: k, plastic: 0, paper: 0, metal: 0, unknown: 0 };
    if ((CLASSES as readonly string[]).includes(r.final_class)) b[r.final_class as Cls]++;
    m.set(k, b);
  }
  return [...m.values()].sort((a, b) => a.key.localeCompare(b.key));
}

/** matrix[truth][predicted] over labelled rows. */
export function confusion(rows: AnalysisRow[], pick: (r: AnalysisRow) => string) {
  const matrix: Record<Cls, Record<Cls, number>> = Object.fromEntries(
    CLASSES.map((t) => [t, Object.fromEntries(CLASSES.map((p) => [p, 0]))]),
  ) as Record<Cls, Record<Cls, number>>;
  let n = 0;
  let correct = 0;
  for (const r of rows) {
    const t = r.test_label as Cls | null;
    const p = pick(r) as Cls;
    if (!t || !(CLASSES as readonly string[]).includes(t) || !(CLASSES as readonly string[]).includes(p)) continue;
    matrix[t][p]++;
    n++;
    if (t === p) correct++;
  }
  return { matrix, n, accuracy: n ? correct / n : null };
}

export function percentile(values: number[], p: number): number | null {
  if (values.length === 0) return null;
  const s = [...values].sort((a, b) => a - b);
  const i = Math.min(s.length - 1, Math.max(0, Math.ceil((p / 100) * s.length) - 1));
  return s[i];
}

export function toCsv(rows: Record<string, unknown>[]): string {
  if (rows.length === 0) return "";
  const cols = Object.keys(rows[0]);
  const esc = (v: unknown) => {
    let s = v == null ? "" : typeof v === "object" ? JSON.stringify(v) : String(v);
    // Text a spreadsheet would run as a formula gets a leading ' (OWASP CSV
    // injection). Numbers and the anonymous card mark "-" stay as they are.
    if (typeof v === "string" && /^[=+\-@\t\r]/.test(s) && s !== "-" && !/^-\d+(\.\d+)?$/.test(s)) s = `'${s}`;
    return /[",\r\n]/.test(s) ? `"${s.replace(/"/g, '""')}"` : s;
  };
  return [cols.join(","), ...rows.map((r) => cols.map((c) => esc(r[c])).join(","))].join("\n") + "\n";
}
