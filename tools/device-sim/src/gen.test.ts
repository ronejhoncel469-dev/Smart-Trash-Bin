import assert from "node:assert/strict";
import { test } from "node:test";

import { batches, countsForPoints, makeEvent, rng, shuffled } from "./gen.ts";

test("events are valid and deterministic", () => {
  const a = makeEvent(1, 1765000000, "04A1B2C3", rng(7));
  const b = makeEvent(1, 1765000000, "04A1B2C3", rng(7));
  assert.deepEqual(a, b);
  for (let i = 1; i <= 500; i++) {
    const e = makeEvent(i, 0, "-", rng(i));
    assert.ok(e.conf >= 0 && e.conf <= 1);
    assert.ok(e.compartment >= 0 && e.compartment <= 4);
    if (e.final_class === "metal") assert.equal(e.inductive, true);
  }
});

test("batches are <= 20 and keep order", () => {
  const b = batches([...Array(45).keys()], 20);
  assert.deepEqual(b.map((x) => x.length), [20, 20, 5]);
  assert.equal(b[2][4], 44);
});

test("shuffle keeps every item", () => {
  const s = shuffled([...Array(30).keys()], rng(3));
  assert.deepEqual([...s].sort((x, y) => x - y), [...Array(30).keys()]);
});

test("points rule", () => {
  const e = makeEvent(1, 0, "-", rng(1));
  assert.equal(countsForPoints({ ...e, final_class: "plastic", compartment: 1 }), true);
  assert.equal(countsForPoints({ ...e, final_class: "plastic", compartment: 0 }), false);
  assert.equal(countsForPoints({ ...e, final_class: "paper", compartment: 2 }), false);
});
