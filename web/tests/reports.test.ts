import { describe, expect, it } from "vitest";

import { confusion, countsBy, isoWeek, manilaDay, percentile, toCsv, type AnalysisRow } from "../lib/reports";

const row = (over: Partial<AnalysisRow>): AnalysisRow => ({
  received_at: "2026-12-10T03:00:00Z",
  device_ts: null,
  final_class: "plastic",
  vision_class: "plastic",
  test_label: null,
  compartment: 1,
  upload_latency_s: null,
  ...over,
});

describe("reports", () => {
  it("days are in Manila time", () => {
    expect(manilaDay("2026-12-09T17:30:00Z")).toBe("2026-12-10"); // 01:30 PHT
    expect(isoWeek("2026-12-10T03:00:00Z")).toBe("2026-W50");
    expect(isoWeek("2027-01-01T03:00:00Z")).toBe("2026-W53");
  });

  it("counts per day", () => {
    const b = countsBy([row({}), row({ final_class: "metal" }), row({ received_at: "2026-12-11T03:00:00Z" })], (r) =>
      manilaDay(r.received_at),
    );
    expect(b).toEqual([
      { key: "2026-12-10", plastic: 1, paper: 0, metal: 1, unknown: 0 },
      { key: "2026-12-11", plastic: 1, paper: 0, metal: 0, unknown: 0 },
    ]);
  });

  it("confusion: fusion fixes metal the camera missed", () => {
    const rows = [
      row({ test_label: "metal", vision_class: "unknown", final_class: "metal" }),
      row({ test_label: "metal", vision_class: "metal", final_class: "metal" }),
      row({ test_label: "paper", vision_class: "paper", final_class: "paper" }),
      row({ test_label: "plastic", vision_class: "paper", final_class: "paper" }),
      row({ test_label: null }),
    ];
    const v = confusion(rows, (r) => r.vision_class);
    const f = confusion(rows, (r) => r.final_class);
    expect(v.n).toBe(4);
    expect(v.accuracy).toBe(0.5);
    expect(f.accuracy).toBe(0.75);
    expect(v.matrix.metal.unknown).toBe(1);
    expect(f.matrix.plastic.paper).toBe(1);
  });

  it("percentiles and csv", () => {
    expect(percentile([5, 1, 3, 2, 4], 50)).toBe(3);
    expect(percentile([], 95)).toBeNull();
    expect(toCsv([{ a: 1, b: 'x,"y"' }])).toBe('a,b\n1,"x,""y"""\n');
  });
});

import { startOfTodayManila } from "../lib/time";

describe("time", () => {
  it("start of today in Manila", () => {
    // 2026-12-09T17:30Z is 01:30 on Dec 10 in Manila -> midnight Manila = 2026-12-09T16:00Z
    expect(startOfTodayManila(Date.parse("2026-12-09T17:30:00Z"))).toBe("2026-12-09T16:00:00.000Z");
    expect(startOfTodayManila(Date.parse("2026-12-10T15:59:00Z"))).toBe("2026-12-09T16:00:00.000Z");
  });
});
