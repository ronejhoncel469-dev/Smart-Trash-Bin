import type { Metadata } from "next";
import Link from "next/link";

import { LoginForm } from "./login-form";

export const metadata: Metadata = { title: "Sign in" };

export default async function LoginPage({ searchParams }: { searchParams: Promise<{ next?: string }> }) {
  const { next } = await searchParams;
  return (
    <main className="mx-auto flex min-h-dvh max-w-sm flex-col justify-center gap-6 px-4">
      <div className="text-center">
        <div className="mx-auto mb-3 grid size-14 place-items-center rounded-2xl bg-brand text-2xl text-white" aria-hidden>
          ♻
        </div>
        <h1 className="text-2xl font-bold">Smart Waste Bin</h1>
        <p className="text-sm text-slate-600">Sort right, earn points: 5 plastic or metal items = ₱1</p>
      </div>
      <LoginForm next={next ?? ""} />
      <p className="text-center text-sm">
        <Link className="text-teal-700 underline" href="/guide">
          How to sort
        </Link>
      </p>
    </main>
  );
}
