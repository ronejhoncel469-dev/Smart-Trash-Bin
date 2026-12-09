// Pure generators for realistic bin traffic (unit-tested in gen.test.ts).

export type FinalClass = "plastic" | "paper" | "metal" | "unknown";

export interface SimEvent {
  seq: number;
  ts: number;
  uid: string;
  fomo_class: string;
  conf: number;
  objects: number;
  inductive: boolean;
  final_class: FinalClass;
  compartment: number;
}

const COMPARTMENT: Record<FinalClass, number> = { plastic: 1, paper: 2, metal: 3, unknown: 4 };

/** Small deterministic PRNG so runs are reproducible with --seed. */
export function rng(seed: number): () => number {
  let s = seed >>> 0 || 1;
  return () => {
    s ^= s << 13;
    s ^= s >>> 17;
    s ^= s << 5;
    return (s >>> 0) / 4294967296;
  };
}

export function makeEvent(seq: number, ts: number, uid: string, r: () => number): SimEvent {
  const roll = r();
  const final: FinalClass = roll < 0.45 ? "plastic" : roll < 0.7 ? "paper" : roll < 0.88 ? "metal" : "unknown";
  const inductive = final === "metal";
  // vision sometimes misses metal: the inductive sensor saves it (fusion)
  const fomo = final === "metal" && r() < 0.25 ? "none" : final === "unknown" ? (r() < 0.5 ? "unknown" : "none") : final;
  const rejected = r() < 0.03; // two items at once
  return {
    seq,
    ts,
    uid,
    fomo_class: fomo,
    conf: fomo === "none" ? 0 : Math.round((0.6 + r() * 0.39) * 100) / 100,
    objects: rejected ? 2 : fomo === "none" ? 0 : 1,
    inductive,
    final_class: final,
    compartment: rejected ? 0 : COMPARTMENT[final],
  };
}

export function countsForPoints(e: SimEvent): boolean {
  return (e.final_class === "plastic" || e.final_class === "metal") && e.compartment >= 1 && e.compartment <= 4;
}

/** Splits into batches of <= max, oldest first (what the firmware does). */
export function batches<T>(items: T[], max: number): T[][] {
  const out: T[][] = [];
  for (let i = 0; i < items.length; i += max) out.push(items.slice(i, i + max));
  return out;
}

/** Fisher-Yates shuffle of the batch order (tests the server's acked_seq rule). */
export function shuffled<T>(items: T[], r: () => number): T[] {
  const a = items.slice();
  for (let i = a.length - 1; i > 0; i--) {
    const j = Math.floor(r() * (i + 1));
    [a[i], a[j]] = [a[j], a[i]];
  }
  return a;
}
