"use client";

import { useActionState } from "react";

import type { ActionState } from "@/app/admin/actions";

/** A form bound to a server action that returns {ok|error|secret}. */
export function ActionForm({
  action,
  children,
  className = "space-y-3",
  submit = "Save",
}: {
  action: (prev: ActionState, form: FormData) => Promise<ActionState>;
  children: React.ReactNode;
  className?: string;
  submit?: string;
}) {
  const [state, formAction, pending] = useActionState(action, {});
  return (
    <form action={formAction} className={className}>
      {children}
      <div className="flex flex-wrap items-center gap-3">
        <button disabled={pending} className="rounded-lg bg-brand px-3 py-1.5 text-sm font-semibold text-white disabled:opacity-50">
          {pending ? "Working…" : submit}
        </button>
        {state.ok && (
          <span role="status" className="text-sm text-emerald-700">
            {state.ok}
          </span>
        )}
        {state.error && (
          <span role="alert" className="text-sm text-red-700">
            {state.error}
          </span>
        )}
      </div>
      {state.secret && (
        <pre className="overflow-x-auto rounded-lg bg-slate-900 p-3 text-sm text-emerald-300 select-all">{state.secret}</pre>
      )}
    </form>
  );
}
