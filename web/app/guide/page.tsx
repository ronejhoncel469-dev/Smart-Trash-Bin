import type { Metadata } from "next";
import Link from "next/link";

import { ClassBadge } from "@/components/ui";

export const metadata: Metadata = { title: "How to sort" };

const STEPS = [
  "Tap your school RFID card on the reader. The screen shows your name and points (optional: you can sort without a card, but you will not earn points).",
  "Drop ONE item into the chamber and close it. Two items at once are refused (\"One item at a time\").",
  "The camera and the metal sensor check the item. The tray turns and drops it into the right compartment.",
  "Plastic and metal count for points: every 5 items = 1 point = ₱1. Paper and unknown items are sorted but earn no points.",
  "If a compartment is full the bin keeps your item out and tells you. Please keep it and try later.",
];

export default function GuidePage() {
  return (
    <main className="mx-auto max-w-2xl space-y-6 px-4 py-8">
      <h1 className="text-2xl font-bold">How to sort</h1>
      <ol className="list-decimal space-y-3 pl-5">
        {STEPS.map((s) => (
          <li key={s}>{s}</li>
        ))}
      </ol>
      <div className="grid gap-3 sm:grid-cols-2">
        <div className="rounded-xl bg-white p-4 ring-1 ring-slate-200">
          <ClassBadge cls="plastic" /> <p className="mt-2 text-sm">Bottles, cups, food containers (empty, rinsed).</p>
        </div>
        <div className="rounded-xl bg-white p-4 ring-1 ring-slate-200">
          <ClassBadge cls="metal" /> <p className="mt-2 text-sm">Cans and small metal items (detected by the metal sensor).</p>
        </div>
        <div className="rounded-xl bg-white p-4 ring-1 ring-slate-200">
          <ClassBadge cls="paper" /> <p className="mt-2 text-sm">Paper, cartons, receipts (dry).</p>
        </div>
        <div className="rounded-xl bg-white p-4 ring-1 ring-slate-200">
          <ClassBadge cls="unknown" /> <p className="mt-2 text-sm">Anything else, or items the bin is not sure about.</p>
        </div>
      </div>
      <p>
        <Link href="/" className="text-teal-700 underline">
          Back
        </Link>
      </p>
    </main>
  );
}
